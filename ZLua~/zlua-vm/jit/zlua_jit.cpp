/*
** ZLuaVM Embedded Native JIT Core:
**   - Strict W^X executable code slab allocator:
**       * Windows: VirtualAlloc/VirtualProtect + FlushInstructionCache
**       * macOS Apple Silicon (ARM64): MAP_JIT + pthread_jit_write_protect_np + sys_icache_invalidate
**       * macOS Intel (x86-64): MAP_JIT + mprotect(RW/RX) + sys_icache_invalidate
**       * Android / Linux: mmap + mprotect(RW/RX) + __builtin___clear_cache
**   - Bytecode + ZLuaICSlot analyzer -> LoopIR & DirectCIR
**   - Runtime compilation trigger, dispatch, Deopt resume, and lifecycle teardown
*/
#define LUA_CORE

#include "../lprefix.h"
#include "zlua_jit.h"
#include "zlua_jit_ir.h"

#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE && ZLUA_VM_NATIVE_JIT

#include <limits.h>
#include <new>
#include <stdlib.h>
#include <string.h>

#include "../lfunc.h"
#include "../lobject.h"
#include "../lopcodes.h"
#include "../lstate.h"
#include "../lstring.h"
#include "../ltable.h"
#include "../zlua_fastmt.h"
#include "../zlua_ic.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#define ZLUA_JIT_MACOS_ARM64_WX 0
#else
#include <sys/mman.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <TargetConditionals.h>
#include <libkern/OSCacheControl.h>
#if !TARGET_OS_IPHONE && (defined(__aarch64__) || defined(__arm64__))
#include <pthread.h>
#define ZLUA_JIT_MACOS_ARM64_WX 1
#else
#define ZLUA_JIT_MACOS_ARM64_WX 0
#endif
#else
#define ZLUA_JIT_MACOS_ARM64_WX 0
#endif
#endif

namespace zlua_jit {

/* =========================================================================
** 1. W^X Executable Code Slab Allocator
**    Never maps RWX except macOS Apple Silicon's hardware per-thread W^X
**    MAP_JIT single-region reservation (toggled via pthread_jit_write_protect_np).
** ========================================================================= */

static constexpr size_t kMaxCodePoolBytes = 4u * 1024u * 1024u; /* 4 MiB executable budget */

#if ZLUA_JIT_MACOS_ARM64_WX
/*
** Apple Silicon Hardened Runtime with com.apple.security.cs.allow-jit permits
** ONLY ONE MAP_JIT region per process. Reserve a single process-wide 4 MiB
** MAP_JIT arena once, bump-allocate from it, and reset the cursor when all
** CodePools are destroyed (e.g. LuaEnv Reset/Shutdown).
*/
static uint8_t *g_macosJitArena = NULL;
static size_t   g_macosJitArenaCap = 0;
static size_t   g_macosJitArenaUsed = 0;
static bool     g_macosJitArenaFailed = false;
static uint32_t g_macosJitActivePools = 0;
#endif

struct CodeSlab {
  uint8_t *mem;
  size_t   cap;
  size_t   used;
  bool     isExec;
  bool     sealed; /* set true if RX transition ever failed, preventing further writes */
};

struct CodePool {
  JitVec<CodeSlab> slabs;
  size_t totalCap = 0;
};

static size_t GetPageSize () {
#if defined(_WIN32)
  SYSTEM_INFO si;
  GetSystemInfo(&si);
  return si.dwPageSize ? (size_t)si.dwPageSize : 4096u;
#else
  long ps = sysconf(_SC_PAGESIZE);
  return ps > 0 ? (size_t)ps : 4096u;
#endif
}

CodePool *CreateCodePool () {
  CodePool *pool = new (std::nothrow) CodePool();
#if ZLUA_JIT_MACOS_ARM64_WX
  if (pool != NULL)
    g_macosJitActivePools++;
#endif
  return pool;
}

void DestroyCodePool (CodePool *pool) {
  if (pool == NULL)
    return;
#if ZLUA_JIT_MACOS_ARM64_WX
  if (g_macosJitActivePools > 0 && --g_macosJitActivePools == 0) {
    /* All Lua states destroyed: safe to reuse the single process-wide MAP_JIT arena. */
    g_macosJitArenaUsed = 0;
  }
#else
  for (size_t i = 0; i < pool->slabs.size(); ++i) {
    CodeSlab &s = pool->slabs[i];
    if (s.mem != NULL) {
#if defined(_WIN32)
      VirtualFree(s.mem, 0, MEM_RELEASE);
#else
      munmap(s.mem, s.cap);
#endif
    }
  }
#endif
  delete pool;
}

void *CommitCode (CodePool *pool, const uint8_t *code, size_t size) {
  if (pool == NULL || code == NULL || size == 0 || size > kMaxCodePoolBytes)
    return NULL;
  if (size > ((size_t)-1) - 15u)
    return NULL;
  const size_t alignedSize = (size + 15u) & ~((size_t)15u);

#if ZLUA_JIT_MACOS_ARM64_WX
  if (g_macosJitArena == NULL) {
    if (g_macosJitArenaFailed)
      return NULL;
    size_t pageSz = GetPageSize();
    size_t cap = (kMaxCodePoolBytes + pageSz - 1u) & ~(pageSz - 1u);
    void *p = mmap(NULL, cap, PROT_READ | PROT_WRITE | PROT_EXEC,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_JIT, -1, 0);
    if (p == MAP_FAILED) {
      g_macosJitArenaFailed = true;
      return NULL;
    }
    g_macosJitArena = (uint8_t *)p;
    g_macosJitArenaCap = cap;
    g_macosJitArenaUsed = 0;
  }
  if (g_macosJitArenaCap - g_macosJitArenaUsed < alignedSize)
    return NULL;
  uint8_t *dst = g_macosJitArena + g_macosJitArenaUsed;
  pthread_jit_write_protect_np(0);
  memcpy(dst, code, size);
  pthread_jit_write_protect_np(1);
  sys_icache_invalidate(dst, size);
  g_macosJitArenaUsed += alignedSize;
  return dst;
#else
  CodeSlab *target = NULL;
  for (size_t i = 0; i < pool->slabs.size(); ++i) {
    if (!pool->slabs[i].sealed && pool->slabs[i].cap - pool->slabs[i].used >= alignedSize) {
      target = &pool->slabs[i];
      break;
    }
  }
  if (target == NULL) {
    size_t pageSz = GetPageSize();
    size_t cap = 65536u;
    if (alignedSize > cap) {
      if (alignedSize > ((size_t)-1) - pageSz)
        return NULL;
      cap = (alignedSize + pageSz - 1u) & ~(pageSz - 1u);
    }
    if (pool->totalCap > kMaxCodePoolBytes || cap > kMaxCodePoolBytes - pool->totalCap)
      return NULL;
    uint8_t *mem = NULL;
#if defined(_WIN32)
    mem = (uint8_t *)VirtualAlloc(NULL, cap, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
#else
    int flags = MAP_PRIVATE | MAP_ANONYMOUS;
#if defined(__APPLE__) && defined(MAP_JIT)
    flags |= MAP_JIT;
#endif
    void *p = mmap(NULL, cap, PROT_READ | PROT_WRITE, flags, -1, 0);
#if defined(__APPLE__) && defined(MAP_JIT)
    if (p == MAP_FAILED) {
      /* Fallback for non-Hardened legacy macOS x86-64 builds where MAP_JIT may be rejected. */
      p = mmap(NULL, cap, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    }
#endif
    if (p != MAP_FAILED)
      mem = (uint8_t *)p;
#endif
    if (mem == NULL)
      return NULL;
    CodeSlab slab;
    slab.mem = mem;
    slab.cap = cap;
    slab.used = 0;
    slab.isExec = false;
    slab.sealed = false;
    if (!pool->slabs.push_back(slab)) {
#if defined(_WIN32)
      VirtualFree(mem, 0, MEM_RELEASE);
#else
      munmap(mem, cap);
#endif
      return NULL;
    }
    pool->totalCap += cap;
    target = &pool->slabs.back();
  }

  uint8_t *dst = target->mem + target->used;

  /* Strict W^X: transition RX -> RW before writing. */
  if (target->isExec) {
#if defined(_WIN32)
    DWORD oldProt = 0;
    if (!VirtualProtect(target->mem, target->cap, PAGE_READWRITE, &oldProt))
      return NULL;
#else
    if (mprotect(target->mem, target->cap, PROT_READ | PROT_WRITE) != 0)
      return NULL;
#endif
    target->isExec = false;
  }

  memcpy(dst, code, size);

  /* Strict W^X: transition RW -> RX before executing. */
#if defined(_WIN32)
  DWORD oldProt = 0;
  if (!VirtualProtect(target->mem, target->cap, PAGE_EXECUTE_READ, &oldProt)) {
    target->sealed = true;
    return NULL;
  }
  FlushInstructionCache(GetCurrentProcess(), dst, size);
#else
  if (mprotect(target->mem, target->cap, PROT_READ | PROT_EXEC) != 0) {
    target->sealed = true;
    return NULL;
  }
#if defined(__APPLE__)
  sys_icache_invalidate(dst, size);
#elif defined(__GNUC__) || defined(__clang__)
  __builtin___clear_cache((char *)dst, (char *)dst + size);
#endif
#endif
  target->used += alignedSize;
  target->isExec = true;
  return dst;
#endif
}

static CodePool *EnsureCodePool (lua_State *L) {
  global_State *g = G(L);
  if (g->zlua_jit_pool == NULL)
    g->zlua_jit_pool = CreateCodePool();
  return (CodePool *)g->zlua_jit_pool;
}

/* =========================================================================
** 2. Compiled Loop Metadata stored in Proto::zlua_jit_code
** ========================================================================= */

struct CompiledLoopMeta {
  int loopStartPc;
  int forLoopPc;
  int forBaseReg;
  uint32_t compiledEpoch;
  uint32_t consecDeopts;
  bool hasExternalCalls;
  ZLuaJitLoopEntry entry;
};

/* =========================================================================
** 3. Bytecode + IC Loop Analyzer -> LoopIR
** ========================================================================= */

enum RegAbsKind : uint8_t {
  RS_UNKNOWN = 0,
  RS_VREG,          /* value in ir.vreg[vreg] (or kVRegLoopIdx) */
  RS_IMM_I64,       /* compile-time constant integer */
  RS_IMM_F64,       /* compile-time constant double */
  RS_IMM_STR,       /* compile-time constant TString* */
  RS_CONST_TABLE,   /* compile-time verified Table* (for static/namespace chains) */
  RS_CONST_CCLOSURE,/* compile-time verified CClosure* (from OP_SELF / OP_GETTABUP) */
  RS_REG_FUNC_REF,  /* Lua register holding a function closure (for Event cb) */
};

struct RegAbs {
  RegAbsKind  kind;
  ValType     valType;
  uint8_t     vreg;
  uint8_t     luaRegRef;
  uint16_t    originPc;
  int32_t     fullTt;
  int64_t     immI64;
  double      immF64;
  const void *ptr;      /* Table*, CClosure*, TString*, or expected mt */
};

struct LoopBuilder {
  lua_State         *L;
  const LClosure    *cl;
  const Proto       *p;
  const TValue      *base;
  const TValue      *k;
  const ZLuaICSlot  *icTab;
  LoopIR            *ir;

  RegAbs   regs[kMaxVRegs];
  int      upvalObjSlot[64];     /* upval idx -> hoisted vreg, or -1 */
  const void *upvalObjMt[64];    /* expected metatable for hoisted upvalObjSlot */
  int      upvalVecSlot[64];     /* upval idx -> hoisted vreg, or -1 */
  const void *upvalTblPtr[64];   /* expected Table* for guarded upval table, or NULL */
  uint32_t curLiveMask;
  uint32_t writtenMask;
  uint32_t funcRefMask;          /* bitmask of Lua regs bound as RS_REG_FUNC_REF */
  int      lastSideEffectPc;     /* last pc that wrote an outer reg or executed a side effect */
  int      lastDeoptPc;          /* last pc that can deopt mid-loop */

  bool AddGuard (const EntryGuard &g) {
    if (ir->numGuards >= kMaxGuards)
      return false;
    ir->guards[ir->numGuards++] = g;
    return true;
  }

  bool RequireObjKlass (uint8_t objVReg, const void *expectedKlass) {
    if (expectedKlass == NULL)
      return true;
    for (int gi = 0; gi < ir->numGuards; ++gi) {
      EntryGuard &g = ir->guards[gi];
      if ((g.kind == JG_REG_OBJ || g.kind == JG_UPVAL_OBJ) && g.vreg == objVReg) {
        if (g.ptrB == NULL) {
          g.ptrB = expectedKlass;
          return true;
        }
        return g.ptrB == expectedKlass;
      }
    }
    return false;
  }

  bool CheckNotFuncRef (int r) const {
    return r < 0 || r >= 32 || (funcRefMask & (1u << r)) == 0;
  }

  bool CheckAndSetVRegType (int v, ValType vt, int32_t fullTt = 0) {
    if (v < 0 || v >= kMaxVRegs) return false;
    if (!CheckNotFuncRef(v)) return false;
    if (ir->vregType[v] != JV_NONE) {
      if (ir->vregType[v] != vt) return false;
      if (vt == JV_ZVEC3 && ir->vregFullTt[v] != fullTt) return false;
    }
    ir->vregType[v] = vt;
    if (vt == JV_ZVEC3) ir->vregFullTt[v] = fullTt;
    return true;
  }

  static bool OpCanDeopt (IROpKind k) {
    switch (k) {
      case JOP_OBJ_SET_I32:
      case JOP_SZARRAY_GET_I32:
      case JOP_SZARRAY_SET_I32:
      case JOP_LIST_GET_I32:
      case JOP_LIST_SET_I32:
      case JOP_CALL_INST_I4_I4_R4:
      case JOP_CALL_INST_OBJ_R4:
      case JOP_CALL_INST_I4_R4:
      case JOP_CALL_STATIC_I4_I4_R4:
      case JOP_CALL_INST_V3_RV3:
      case JOP_CALL_INST_STR_R4:
      case JOP_CALL_EVENT:
        return true;
      default:
        return false;
    }
  }

  static bool OpHasSideEffect (IROpKind k) {
    switch (k) {
      case JOP_OBJ_SET_I32:
      case JOP_OBJ_SET_I64:
      case JOP_OBJ_SET_F32:
      case JOP_OBJ_SET_F64:
      case JOP_SZARRAY_SET_I32:
      case JOP_LIST_SET_I32:
      case JOP_CALL_INST_I4_I4_R4:
      case JOP_CALL_INST_OBJ_R4:
      case JOP_CALL_INST_I4_R4:
      case JOP_CALL_STATIC_I4_I4_R4:
      case JOP_CALL_INST_V3_RV3:
      case JOP_CALL_INST_STR_R4:
      case JOP_CALL_EVENT:
        return true;
      default:
        return false;
    }
  }

  bool AddOp (const IROp &opIn) {
    if (ir->numOps >= kMaxOps)
      return false;
    IROp op = opIn;
    op.liveMask = curLiveMask;
    ir->ops[ir->numOps++] = op;
    if (op.dst < ir->maxLuaReg) {
      curLiveMask |= (1u << op.dst);
      writtenMask |= (1u << op.dst);
      ir->vregModified[op.dst] = true;
      if (op.dst < ir->forBaseReg && (int)op.luaPc > lastSideEffectPc)
        lastSideEffectPc = (int)op.luaPc;
    }
    if (OpHasSideEffect(op.op) && (int)op.luaPc > lastSideEffectPc)
      lastSideEffectPc = (int)op.luaPc;
    if (OpCanDeopt(op.op) && (int)op.luaPc > lastDeoptPc)
      lastDeoptPc = (int)op.luaPc;
    return true;
  }

  /* Verify reading a loop temp (r >= forBaseReg+4) does not cross an earlier deopt while unmaterialized. */
  bool CheckRegSafeAfterDeopt (int r) const {
    if (r < ir->forBaseReg + 4 || r >= ir->maxLuaReg)
      return true;
    const RegAbs &ra = regs[r];
    if (ra.originPc >= ir->loopStartPc && (int)ra.originPc < lastDeoptPc) {
      if (ra.kind != RS_VREG || (curLiveMask & (1u << r)) == 0)
        return false;
    }
    return true;
  }

  int AllocTempVReg (ValType vt, int32_t fullTt = 0) {
    if (ir->numVRegs >= kMaxVRegs)
      return -1;
    int v = ir->numVRegs++;
    ir->vregType[v] = vt;
    ir->vregFullTt[v] = fullTt;
    ir->vregModified[v] = false;
    ir->vregIsLuaReg[v] = false;
    return v;
  }

  bool EnsureLuaRegLoaded (int r) {
    if (r < 0 || r >= ir->maxLuaReg)
      return false;
    if (r == ir->forBaseReg + 3) {
      regs[r] = {};
      regs[r].kind = RS_VREG;
      regs[r].valType = JV_I64;
      regs[r].vreg = kVRegLoopIdx;
      return true;
    }
    if (regs[r].kind != RS_UNKNOWN)
      return CheckRegSafeAfterDeopt(r);

    const TValue *tv = base + r;
    if (ttisinteger(tv)) {
      if (!CheckAndSetVRegType(r, JV_I64)) return false;
      EntryGuard g{};
      g.kind = JG_REG_I64;
      g.vreg = (uint8_t)r;
      g.luaRegOrUv = (uint8_t)r;
      if (!AddGuard(g)) return false;
      curLiveMask |= (1u << r);
      regs[r] = {};
      regs[r].kind = RS_VREG;
      regs[r].valType = JV_I64;
      regs[r].vreg = (uint8_t)r;
      return true;
    }
    if (ttisfloat(tv)) {
      if (!CheckAndSetVRegType(r, JV_F64)) return false;
      EntryGuard g{};
      g.kind = JG_REG_F64;
      g.vreg = (uint8_t)r;
      g.luaRegOrUv = (uint8_t)r;
      g.allowIntCoerce = 0; /* Strict LUA_TNUMFLT: never silently demote int64 to double! */
      if (!AddGuard(g)) return false;
      curLiveMask |= (1u << r);
      regs[r] = {};
      regs[r].kind = RS_VREG;
      regs[r].valType = JV_F64;
      regs[r].vreg = (uint8_t)r;
      return true;
    }
#if ZLUA_VM_INLINE_VEC
    if (ttis_zvec3(tv)) {
      if (!CheckAndSetVRegType(r, JV_ZVEC3, rttype(tv))) return false;
      EntryGuard g{};
      g.kind = JG_REG_ZVEC3;
      g.vreg = (uint8_t)r;
      g.luaRegOrUv = (uint8_t)r;
      g.u32A = (uint32_t)rttype(tv);
      if (!AddGuard(g)) return false;
      curLiveMask |= (1u << r);
      regs[r] = {};
      regs[r].kind = RS_VREG;
      regs[r].valType = JV_ZVEC3;
      regs[r].vreg = (uint8_t)r;
      regs[r].fullTt = rttype(tv);
      return true;
    }
#endif
    if (ttisfulluserdata(tv) && uvalue(tv)->metatable != NULL &&
        uvalue(tv)->metatable->zlua_mt_kind != 0 &&
        uvalue(tv)->len >= g_zlua_rt_layout.objPtrOffsetInUd + sizeof(void *)) {
      const uint8_t *ud = (const uint8_t *)getudatamem(uvalue(tv));
      const void *obj = *(const void * const *)(ud + g_zlua_rt_layout.objPtrOffsetInUd);
      if (obj == NULL) return false;
      if (!CheckAndSetVRegType(r, JV_PTR)) return false;
      EntryGuard g{};
      g.kind = JG_REG_OBJ;
      g.vreg = (uint8_t)r;
      g.luaRegOrUv = (uint8_t)r;
      g.ptrA = uvalue(tv)->metatable;
      g.ptrB = NULL;
      if (!AddGuard(g)) return false;
      regs[r] = {};
      regs[r].kind = RS_VREG;
      regs[r].valType = JV_PTR;
      regs[r].vreg = (uint8_t)r;
      regs[r].ptr = uvalue(tv)->metatable;
      return true;
    }
    if (ttisfunction(tv)) {
      EntryGuard g{};
      g.kind = JG_REG_FUNC;
      g.vreg = 0xFF;
      g.luaRegOrUv = (uint8_t)r;
      if (!AddGuard(g)) return false;
      if (r < 32) funcRefMask |= (1u << r);
      regs[r] = {};
      regs[r].kind = RS_REG_FUNC_REF;
      regs[r].luaRegRef = (uint8_t)r;
      return true;
    }
    return false;
  }

  int HoistUpvalObj (int uvIdx, const void *expectedMt, const void *expectedKlass = NULL) {
    if (uvIdx < 0 || uvIdx >= 64 || uvIdx >= cl->p->sizeupvalues)
      return -1;
    if (upvalObjSlot[uvIdx] >= 0) {
      if (upvalObjMt[uvIdx] != expectedMt)
        return -1;
      if (expectedKlass != NULL && !RequireObjKlass((uint8_t)upvalObjSlot[uvIdx], expectedKlass))
        return -1;
      return upvalObjSlot[uvIdx];
    }
    const TValue *uv = cl->upvals[uvIdx]->v;
    if (!ttisfulluserdata(uv) || uvalue(uv)->metatable != (const Table *)expectedMt ||
        uvalue(uv)->metatable == NULL || uvalue(uv)->metatable->zlua_mt_kind == 0 ||
        uvalue(uv)->len < g_zlua_rt_layout.objPtrOffsetInUd + sizeof(void *))
      return -1;
    const uint8_t *ud = (const uint8_t *)getudatamem(uvalue(uv));
    const void *obj = *(const void * const *)(ud + g_zlua_rt_layout.objPtrOffsetInUd);
    if (obj == NULL)
      return -1;
    if (expectedKlass != NULL && *(const void * const *)obj != expectedKlass)
      return -1;
    int v = AllocTempVReg(JV_PTR);
    if (v < 0) return -1;
    EntryGuard g{};
    g.kind = JG_UPVAL_OBJ;
    g.vreg = (uint8_t)v;
    g.luaRegOrUv = (uint8_t)uvIdx;
    g.ptrA = expectedMt;
    g.ptrB = expectedKlass;
    if (!AddGuard(g)) return -1;
    upvalObjSlot[uvIdx] = v;
    upvalObjMt[uvIdx] = expectedMt;
    return v;
  }

#if ZLUA_VM_INLINE_VEC
  int HoistUpvalVec3 (int uvIdx) {
    if (uvIdx < 0 || uvIdx >= 64 || uvIdx >= cl->p->sizeupvalues)
      return -1;
    if (upvalVecSlot[uvIdx] >= 0)
      return upvalVecSlot[uvIdx];
    const TValue *uv = cl->upvals[uvIdx]->v;
    if (!ttis_zvec3(uv))
      return -1;
    int v = AllocTempVReg(JV_ZVEC3, rttype(uv));
    if (v < 0) return -1;
    EntryGuard g{};
    g.kind = JG_UPVAL_ZVEC3;
    g.vreg = (uint8_t)v;
    g.luaRegOrUv = (uint8_t)uvIdx;
    g.u32A = (uint32_t)rttype(uv);
    if (!AddGuard(g)) return -1;
    upvalVecSlot[uvIdx] = v;
    return v;
  }
#endif

  bool ResolveRK (int rk, RegAbs &out) {
    if (ISK(rk)) {
      const TValue *kv = k + INDEXK(rk);
      out = {};
      if (ttisinteger(kv)) {
        out.kind = RS_IMM_I64;
        out.valType = JV_I64;
        out.immI64 = ivalue(kv);
        return true;
      }
      if (ttisfloat(kv)) {
        out.kind = RS_IMM_F64;
        out.valType = JV_F64;
        out.immF64 = fltvalue(kv);
        return true;
      }
      if (ttisshrstring(kv)) {
        out.kind = RS_IMM_STR;
        out.ptr = tsvalue(kv);
        return true;
      }
      return false;
    }
    if (!EnsureLuaRegLoaded(rk))
      return false;
    out = regs[rk];
    return true;
  }

  bool EmitFieldGetFromObj (int dst, int objVReg, const ZLuaICSlot *ic, int pc) {
    IROp op{};
    op.dst = (uint8_t)dst;
    op.srcA = (uint8_t)objVReg;
    op.u32A = ic->u32A;
    op.luaPc = (uint16_t)pc;
    op.deoptRestartPc = (uint16_t)pc;
    switch (ic->kind) {
      case ZLUA_IC_OBJ_FIELD_I32: op.op = JOP_OBJ_GET_I32; if (!CheckAndSetVRegType(dst, JV_I64)) return false; break;
      case ZLUA_IC_OBJ_FIELD_I64: op.op = JOP_OBJ_GET_I64; if (!CheckAndSetVRegType(dst, JV_I64)) return false; break;
      case ZLUA_IC_OBJ_FIELD_F32: op.op = JOP_OBJ_GET_F32; if (!CheckAndSetVRegType(dst, JV_F64)) return false; break;
      case ZLUA_IC_OBJ_FIELD_F64: op.op = JOP_OBJ_GET_F64; if (!CheckAndSetVRegType(dst, JV_F64)) return false; break;
#if ZLUA_VM_INLINE_VEC
      case ZLUA_IC_OBJ_FIELD_ZVEC3:
        op.op = JOP_OBJ_GET_ZVEC3;
        op.u32B = ic->u32B;
        if (!CheckAndSetVRegType(dst, JV_ZVEC3, (int32_t)ic->u32B)) return false;
        break;
#endif
      default: return false;
    }
    if (!AddOp(op)) return false;
    regs[dst] = {};
    regs[dst].kind = RS_VREG;
    regs[dst].valType = ir->vregType[dst];
    regs[dst].vreg = (uint8_t)dst;
    regs[dst].fullTt = ir->vregFullTt[dst];
    regs[dst].originPc = (uint16_t)pc;
    return true;
  }

  bool EmitFieldSetOnObj (int objVReg, const ZLuaICSlot *ic, const RegAbs &val, int pc) {
    IROp op{};
    op.dst = 0xFF;
    op.srcA = (uint8_t)objVReg;
    op.u32A = ic->u32A;
    op.luaPc = (uint16_t)pc;
    op.deoptRestartPc = (uint16_t)pc;
    if (ic->kind == ZLUA_IC_OBJ_FIELD_I32) {
      if (val.kind == RS_VREG && val.valType == JV_I64) { op.op = JOP_OBJ_SET_I32; op.srcB = val.vreg; }
      else if (val.kind == RS_IMM_I64) { op.op = JOP_OBJ_SET_I32; op.srcB = kVRegImm; op.immI64 = val.immI64; }
      else return false;
    }
    else if (ic->kind == ZLUA_IC_OBJ_FIELD_I64) {
      if (val.kind == RS_VREG && val.valType == JV_I64) { op.op = JOP_OBJ_SET_I64; op.srcB = val.vreg; }
      else if (val.kind == RS_IMM_I64) { op.op = JOP_OBJ_SET_I64; op.srcB = kVRegImm; op.immI64 = val.immI64; }
      else return false;
    }
    else if (ic->kind == ZLUA_IC_OBJ_FIELD_F32 || ic->kind == ZLUA_IC_OBJ_FIELD_F64) {
      if (val.kind == RS_VREG && val.valType == JV_F64) {
        op.op = (ic->kind == ZLUA_IC_OBJ_FIELD_F32) ? JOP_OBJ_SET_F32 : JOP_OBJ_SET_F64;
        op.srcB = val.vreg;
      }
      else return false;
    }
    else {
      return false;
    }
    return AddOp(op);
  }

  bool EmitStaticFieldGet (int dst, const ZLuaICSlot *ic, int pc) {
    IROp op{};
    op.dst = (uint8_t)dst;
    op.ptrA = ic->ptrB; /* staticAddress */
    op.luaPc = (uint16_t)pc;
    op.deoptRestartPc = (uint16_t)pc;
    switch (ic->kind) {
      case ZLUA_IC_STATIC_FIELD_I32: op.op = JOP_STATIC_GET_I32; if (!CheckAndSetVRegType(dst, JV_I64)) return false; break;
      case ZLUA_IC_STATIC_FIELD_I64: op.op = JOP_STATIC_GET_I64; if (!CheckAndSetVRegType(dst, JV_I64)) return false; break;
      case ZLUA_IC_STATIC_FIELD_F32: op.op = JOP_STATIC_GET_F32; if (!CheckAndSetVRegType(dst, JV_F64)) return false; break;
      case ZLUA_IC_STATIC_FIELD_F64: op.op = JOP_STATIC_GET_F64; if (!CheckAndSetVRegType(dst, JV_F64)) return false; break;
      default: return false;
    }
    if (!AddOp(op)) return false;
    regs[dst] = {};
    regs[dst].kind = RS_VREG;
    regs[dst].valType = ir->vregType[dst];
    regs[dst].vreg = (uint8_t)dst;
    regs[dst].originPc = (uint16_t)pc;
    return true;
  }

  bool EmitArrayOrListGet (int dst, int objVReg, const ZLuaICSlot *ic, const RegAbs &idx, int pc) {
    IROp op{};
    op.dst = (uint8_t)dst;
    op.srcA = (uint8_t)objVReg;
    op.luaPc = (uint16_t)pc;
    op.deoptRestartPc = (uint16_t)pc;
    if (idx.kind == RS_VREG && idx.valType == JV_I64) { op.srcB = idx.vreg; }
    else if (idx.kind == RS_IMM_I64) { op.srcB = kVRegImm; op.immI64 = idx.immI64; }
    else return false;

    if (ic->kind == ZLUA_IC_SZARRAY_I32) {
      op.op = JOP_SZARRAY_GET_I32;
    }
    else if (ic->kind == ZLUA_IC_LIST_I32) {
      if (ic->ptrF != NULL && !RequireObjKlass((uint8_t)objVReg, ic->ptrF))
        return false;
      op.op = JOP_LIST_GET_I32;
      op.u32A = ic->u32A; /* _items offset */
      op.u32B = ic->u32B; /* _size offset */
    }
    else {
      return false;
    }
    if (!CheckAndSetVRegType(dst, JV_I64)) return false;
    if (!AddOp(op)) return false;
    regs[dst] = {};
    regs[dst].kind = RS_VREG;
    regs[dst].valType = JV_I64;
    regs[dst].vreg = (uint8_t)dst;
    regs[dst].originPc = (uint16_t)pc;
    return true;
  }

  bool EmitArrayOrListSet (int objVReg, const ZLuaICSlot *ic, const RegAbs &idx, const RegAbs &val, int pc) {
    IROp op{};
    op.dst = 0xFF;
    op.srcA = (uint8_t)objVReg;
    op.luaPc = (uint16_t)pc;
    op.deoptRestartPc = (uint16_t)pc;
    if (idx.kind == RS_VREG && idx.valType == JV_I64) { op.srcB = idx.vreg; }
    else if (idx.kind == RS_IMM_I64) { op.srcB = kVRegImm; op.immI64 = idx.immI64; }
    else return false;

    if (val.kind == RS_VREG && val.valType == JV_I64) { op.srcC = val.vreg; }
    else if (val.kind == RS_IMM_I64) { op.srcC = kVRegImm; op.immI64B = val.immI64; }
    else return false;

    if (ic->kind == ZLUA_IC_SZARRAY_I32) {
      op.op = JOP_SZARRAY_SET_I32;
    }
    else if (ic->kind == ZLUA_IC_LIST_I32) {
      if (ic->ptrF != NULL && !RequireObjKlass((uint8_t)objVReg, ic->ptrF))
        return false;
      op.op = JOP_LIST_SET_I32;
      op.u32A = ic->u32A;
      op.u32B = ic->u32B;
      op.u32C = ic->aux16; /* _version offset */
    }
    else {
      return false;
    }
    return AddOp(op);
  }

  bool GuardUpvalTable (int uvIdx, const void *expectedTbl) {
    if (uvIdx < 0 || uvIdx >= 64 || uvIdx >= cl->p->sizeupvalues || expectedTbl == NULL)
      return false;
    if (upvalTblPtr[uvIdx] != NULL)
      return upvalTblPtr[uvIdx] == expectedTbl;
    EntryGuard g{};
    g.kind = JG_UPVAL_TABLE_PTR;
    g.vreg = 0xFF;
    g.luaRegOrUv = (uint8_t)uvIdx;
    g.ptrA = expectedTbl;
    if (!AddGuard(g)) return false;
    upvalTblPtr[uvIdx] = expectedTbl;
    return true;
  }

  bool Build (int loopStartPc, int forLoopPc, int forBaseReg) {
    /* Bounds-check PCs and maxstacksize BEFORE touching any fixed-size arrays! */
    if (p == NULL || loopStartPc < 0 || loopStartPc >= forLoopPc || forLoopPc >= p->sizecode)
      return false;
    if (forBaseReg < 0 || p->maxstacksize <= forBaseReg + 3 || p->maxstacksize > kMaxVRegs - 6)
      return false;

    const uint32_t curEpoch = G(L)->zlua_ic_epoch;
    memset(ir, 0, sizeof(*ir));
    ir->loopStartPc = loopStartPc;
    ir->forLoopPc = forLoopPc;
    ir->forBaseReg = forBaseReg;
    ir->maxLuaReg = p->maxstacksize;
    ir->numVRegs = ir->maxLuaReg;
    ir->compiledEpoch = curEpoch;
    for (int r = 0; r < ir->maxLuaReg; ++r)
      ir->vregIsLuaReg[r] = true;
    for (int i = 0; i < kMaxVRegs; ++i)
      regs[i] = {};
    for (int i = 0; i < 64; ++i) {
      upvalObjSlot[i] = -1;
      upvalObjMt[i] = NULL;
      upvalVecSlot[i] = -1;
      upvalTblPtr[i] = NULL;
    }
    curLiveMask = 0;
    writtenMask = 0;
    funcRefMask = 0;
    lastSideEffectPc = -1;
    lastDeoptPc = -1;

    if (!ttisinteger(base + forBaseReg) || !ttisinteger(base + forBaseReg + 1) || !ttisinteger(base + forBaseReg + 2))
      return false;
    lua_Integer step = ivalue(base + forBaseReg + 2);
    if (step == 0)
      return false;
    ir->stepSign = (step > 0) ? 1 : -1;

    /* Pre-scan: ensure no branches, calls to arbitrary Lua functions, or inner-closure captures of modified regs. */
    uint32_t preWriteMask = 0;
    bool hasAnyCall = false;
    for (int pc = loopStartPc; pc < forLoopPc; ++pc) {
      Instruction inst = p->code[pc];
      OpCode op = GET_OPCODE(inst);
      int a = GETARG_A(inst);
      switch (op) {
        case OP_MOVE: case OP_LOADK: case OP_GETUPVAL:
        case OP_GETTABUP: case OP_GETTABLE:
        case OP_ADD: case OP_SUB: case OP_MUL: case OP_UNM:
          if (a < 32) preWriteMask |= (1u << a);
          break;
        case OP_SELF:
          if (a < 32) preWriteMask |= (1u << a);
          if (a + 1 < 32) preWriteMask |= (1u << (a + 1));
          break;
        case OP_SETTABUP: case OP_SETTABLE:
          break;
        case OP_CALL:
          hasAnyCall = true;
          if (GETARG_B(inst) == 0) return false;
          if (GETARG_C(inst) < 1 || GETARG_C(inst) > 2) return false; /* 0 or 1 result only; reject MULTRET (0) */
          if (GETARG_C(inst) == 2 && a < 32) preWriteMask |= (1u << a);
          break;
        default:
          return false;
      }
    }
    /* Reject if any inner proto captures a register written inside this loop
    ** (or ANY outer local if the loop invokes C# calls that could invoke closures). */
    for (int pi = 0; pi < p->sizep; ++pi) {
      const Proto *sub = p->p[pi];
      for (int ui = 0; ui < sub->sizeupvalues; ++ui) {
        if (sub->upvalues[ui].instack && sub->upvalues[ui].idx < 32) {
          uint32_t bit = 1u << sub->upvalues[ui].idx;
          if ((preWriteMask & bit) != 0)
            return false;
          if (hasAnyCall && sub->upvalues[ui].idx < forBaseReg)
            return false;
        }
      }
    }
    /* Reject if loop overwrites its own control variables OR external loop index (forBase..forBase+3). */
    if ((preWriteMask & (0xFu << forBaseReg)) != 0)
      return false;

    /* Pre-load any outer local (r < forBaseReg) that is written in the loop so even iteration-1 deopt is 100% sound. */
    for (int r = 0; r < forBaseReg; ++r) {
      if ((preWriteMask & (1u << r)) != 0) {
        if (!EnsureLuaRegLoaded(r))
          return false;
      }
    }

    /* Main single-pass IR lowering over [loopStartPc .. forLoopPc - 1]. */
    for (int pc = loopStartPc; pc < forLoopPc; ++pc) {
      Instruction inst = p->code[pc];
      OpCode op = GET_OPCODE(inst);
      int a = GETARG_A(inst);
      const ZLuaICSlot *ic = icTab + pc;
      if (a < 0 || a >= ir->maxLuaReg || !CheckNotFuncRef(a))
        return false;

      if (op == OP_MOVE) {
        int b = GETARG_B(inst);
        if (!EnsureLuaRegLoaded(b)) return false;
        const RegAbs src = regs[b];
        if (src.kind == RS_IMM_I64 || src.kind == RS_IMM_F64) {
          if (a < forBaseReg) {
            IROp iop{};
            iop.dst = (uint8_t)a;
            iop.luaPc = (uint16_t)pc;
            iop.deoptRestartPc = (uint16_t)pc;
            if (src.kind == RS_IMM_I64) {
              if (!CheckAndSetVRegType(a, JV_I64)) return false;
              iop.op = JOP_LOAD_IMM_I64; iop.immI64 = src.immI64;
            }
            else {
              if (!CheckAndSetVRegType(a, JV_F64)) return false;
              iop.op = JOP_LOAD_IMM_F64; iop.immF64 = src.immF64;
            }
            if (!AddOp(iop)) return false;
            regs[a] = {};
            regs[a].kind = RS_VREG;
            regs[a].valType = ir->vregType[a];
            regs[a].vreg = (uint8_t)a;
            regs[a].originPc = (uint16_t)pc;
          }
          else {
            regs[a] = src;
            regs[a].originPc = (uint16_t)pc;
          }
          continue;
        }
        if (src.kind == RS_REG_FUNC_REF || src.kind == RS_CONST_TABLE || src.kind == RS_CONST_CCLOSURE ||
            src.kind == RS_IMM_STR) {
          if (a < forBaseReg)
            return false; /* Cannot spill non-scalar values back to outer locals. */
          regs[a] = src;
          if (src.originPc < loopStartPc)
            regs[a].originPc = (uint16_t)pc;
          continue;
        }
        if (src.kind == RS_VREG) {
          /* Always emit a true register move (never alias mutable vregs across OP_MOVE!). */
          if (src.valType == JV_PTR) {
            if (a < forBaseReg)
              return false; /* Cannot spill raw Il2CppObject* back to Lua TValue. */
            if (src.vreg < ir->maxLuaReg && (preWriteMask & (1u << src.vreg)) != 0)
              return false;
            /* Immutable hoisted object pointer (outer local or upval): safe to alias for call/field arg setup. */
            regs[a] = src;
            continue;
          }
          IROp iop{};
          iop.dst = (uint8_t)a;
          iop.srcA = src.vreg;
          iop.luaPc = (uint16_t)pc;
          iop.deoptRestartPc = (uint16_t)pc;
          if (src.valType == JV_I64) {
            if (!CheckAndSetVRegType(a, JV_I64)) return false;
            iop.op = JOP_MOVE_I64;
          }
          else if (src.valType == JV_F64) {
            if (!CheckAndSetVRegType(a, JV_F64)) return false;
            iop.op = JOP_MOVE_F64;
          }
          else if (src.valType == JV_ZVEC3) {
            if (!CheckAndSetVRegType(a, JV_ZVEC3, src.fullTt)) return false;
            iop.op = JOP_MOVE_ZVEC3;
          }
          else return false;
          if (!AddOp(iop)) return false;
          regs[a] = {};
          regs[a].kind = RS_VREG;
          regs[a].valType = ir->vregType[a];
          regs[a].vreg = (uint8_t)a;
          regs[a].fullTt = ir->vregFullTt[a];
          regs[a].originPc = (uint16_t)pc;
          continue;
        }
        return false;
      }

      if (op == OP_LOADK) {
        int bx = GETARG_Bx(inst);
        if (bx < 0 || bx >= p->sizek) return false;
        const TValue *kv = k + bx;
        regs[a] = {};
        regs[a].originPc = (uint16_t)pc;
        if (ttisinteger(kv)) {
          regs[a].kind = RS_IMM_I64;
          regs[a].valType = JV_I64;
          regs[a].immI64 = ivalue(kv);
        }
        else if (ttisfloat(kv)) {
          regs[a].kind = RS_IMM_F64;
          regs[a].valType = JV_F64;
          regs[a].immF64 = fltvalue(kv);
        }
        else if (ttisshrstring(kv)) {
          regs[a].kind = RS_IMM_STR;
          regs[a].ptr = tsvalue(kv);
        }
        else {
          return false;
        }
        /* If writing to an outer local (< forBaseReg), materialize into its vreg. */
        if (a < forBaseReg) {
          IROp iop{};
          iop.dst = (uint8_t)a;
          iop.luaPc = (uint16_t)pc;
          iop.deoptRestartPc = (uint16_t)pc;
          if (regs[a].kind == RS_IMM_I64) {
            if (!CheckAndSetVRegType(a, JV_I64)) return false;
            iop.op = JOP_LOAD_IMM_I64; iop.immI64 = regs[a].immI64;
          }
          else if (regs[a].kind == RS_IMM_F64) {
            if (!CheckAndSetVRegType(a, JV_F64)) return false;
            iop.op = JOP_LOAD_IMM_F64; iop.immF64 = regs[a].immF64;
          }
          else return false;
          if (!AddOp(iop)) return false;
          regs[a].kind = RS_VREG;
          regs[a].vreg = (uint8_t)a;
        }
        continue;
      }

      if (op == OP_GETUPVAL) {
        int uvIdx = GETARG_B(inst);
        if (uvIdx < 0 || uvIdx >= cl->p->sizeupvalues || uvIdx >= 64) return false;
        const TValue *uv = cl->upvals[uvIdx]->v;
        regs[a] = {};
        regs[a].originPc = (uint16_t)pc;
        if (ttisfulluserdata(uv) && uvalue(uv)->metatable != NULL) {
          if (a < forBaseReg) return false; /* Cannot spill raw object ptr to outer local. */
          int v = HoistUpvalObj(uvIdx, uvalue(uv)->metatable);
          if (v < 0) return false;
          regs[a].kind = RS_VREG;
          regs[a].valType = JV_PTR;
          regs[a].vreg = (uint8_t)v;
          regs[a].ptr = uvalue(uv)->metatable;
          continue;
        }
#if ZLUA_VM_INLINE_VEC
        if (ttis_zvec3(uv)) {
          int v = HoistUpvalVec3(uvIdx);
          if (v < 0) return false;
          if (a < forBaseReg) {
            if (!CheckAndSetVRegType(a, JV_ZVEC3, rttype(uv))) return false;
            IROp iop{};
            iop.op = JOP_MOVE_ZVEC3;
            iop.dst = (uint8_t)a;
            iop.srcA = (uint8_t)v;
            iop.luaPc = (uint16_t)pc;
            iop.deoptRestartPc = (uint16_t)pc;
            if (!AddOp(iop)) return false;
            regs[a].kind = RS_VREG;
            regs[a].valType = JV_ZVEC3;
            regs[a].vreg = (uint8_t)a;
            regs[a].fullTt = rttype(uv);
          }
          else {
            regs[a].kind = RS_VREG;
            regs[a].valType = JV_ZVEC3;
            regs[a].vreg = (uint8_t)v;
            regs[a].fullTt = rttype(uv);
          }
          continue;
        }
#endif
        if (ttistable(uv)) {
          if (a < forBaseReg) return false;
          if (!GuardUpvalTable(uvIdx, hvalue(uv))) return false;
          regs[a].kind = RS_CONST_TABLE;
          regs[a].ptr = hvalue(uv);
          continue;
        }
        return false;
      }

      if (op == OP_GETTABUP) {
        if (ic->epoch != curEpoch || ic->kind == ZLUA_IC_EMPTY)
          return false;
        int uvIdx = GETARG_B(inst);
        if (uvIdx < 0 || uvIdx >= 64 || uvIdx >= cl->p->sizeupvalues)
          return false;
        RegAbs key;
        if (!ResolveRK(GETARG_C(inst), key)) return false;

        if (ic->kind == ZLUA_IC_LUA_TABLE_SLOT) {
          if (a < forBaseReg) return false;
          /* Verify table identity AND shape_ver BEFORE dereferencing ic->ptrB (prevents UAF after rehash!). */
          const TValue *uv = cl->upvals[uvIdx]->v;
          if (!ttistable(uv) || hvalue(uv) != (const Table *)ic->ptrA)
            return false;
          if (hvalue(uv)->zlua_shape_ver != ic->u32A)
            return false;
          const TValue *sv = (const TValue *)ic->ptrB;
          if (!ttistable(sv)) return false;
          EntryGuard g{};
          g.kind = JG_UPVAL_TABLE_CHAIN;
          g.vreg = 0xFF;
          g.luaRegOrUv = (uint8_t)uvIdx;
          g.u32A = ic->u32A; /* expected shape_ver */
          g.ptrA = ic->ptrA; /* expected Table* */
          g.ptrB = ic->ptrB; /* slot TValue* */
          g.ptrC = hvalue(sv);
          if (!AddGuard(g)) return false;
          regs[a] = {};
          regs[a].kind = RS_CONST_TABLE;
          regs[a].ptr = hvalue(sv);
          regs[a].originPc = (uint16_t)pc;
          continue;
        }
        if (ic->kind >= ZLUA_IC_STATIC_FIELD_I32 && ic->kind <= ZLUA_IC_STATIC_FIELD_F64) {
          const Table *ht = (const Table *)ic->ptrA;
          if (ht == NULL || ht->zlua_shape_ver != ic->u32A) return false;
          if (!GuardUpvalTable(uvIdx, ic->ptrA)) return false;
          if (!EmitStaticFieldGet(a, ic, pc)) return false;
          continue;
        }
        if (ic->kind == ZLUA_IC_STATIC_METHOD) {
          if (a < forBaseReg) return false;
          const Table *ht = (const Table *)ic->ptrA;
          if (ht == NULL || ht->zlua_shape_ver != ic->u32A ||
              ht->metatable == NULL || ht->metatable->zlua_mt_kind == 0 ||
              hvalue(&ht->metatable->zlua_index)->zlua_shape_ver != ic->u32B)
            return false;
          if (!GuardUpvalTable(uvIdx, ic->ptrA)) return false;
          const TValue *sv = (const TValue *)ic->ptrB;
          if (!ttisCclosure(sv)) return false;
          regs[a] = {};
          regs[a].kind = RS_CONST_CCLOSURE;
          regs[a].ptr = clCvalue(sv);
          regs[a].originPc = (uint16_t)pc;
          continue;
        }
        if ((ic->kind >= ZLUA_IC_OBJ_FIELD_I32 && ic->kind <= ZLUA_IC_OBJ_FIELD_F64) ||
            ic->kind == ZLUA_IC_OBJ_FIELD_ZVEC3) {
          int objVReg = HoistUpvalObj(uvIdx, ic->ptrA);
          if (objVReg < 0) return false;
          if (!EmitFieldGetFromObj(a, objVReg, ic, pc)) return false;
          continue;
        }
        if (ic->kind == ZLUA_IC_SZARRAY_I32 || ic->kind == ZLUA_IC_LIST_I32) {
          int objVReg = HoistUpvalObj(uvIdx, ic->ptrA, (ic->kind == ZLUA_IC_LIST_I32) ? ic->ptrF : NULL);
          if (objVReg < 0) return false;
          if (!EmitArrayOrListGet(a, objVReg, ic, key, pc)) return false;
          continue;
        }
        return false;
      }

      if (op == OP_GETTABLE) {
        if (ic->epoch != curEpoch || ic->kind == ZLUA_IC_EMPTY)
          return false;
        int rb = GETARG_B(inst);
        if (!EnsureLuaRegLoaded(rb)) return false;
        const RegAbs tbl = regs[rb];
        RegAbs key;
        if (!ResolveRK(GETARG_C(inst), key)) return false;

        if (ic->kind == ZLUA_IC_LUA_TABLE_SLOT) {
          if (a < forBaseReg) return false;
          if (tbl.kind != RS_CONST_TABLE || tbl.ptr != ic->ptrA) return false;
          /* Verify table shape_ver BEFORE dereferencing ic->ptrB (prevents UAF after rehash!). */
          if (((const Table *)ic->ptrA)->zlua_shape_ver != ic->u32A) return false;
          const TValue *sv = (const TValue *)ic->ptrB;
          if (!ttistable(sv)) return false;
          EntryGuard g{};
          g.kind = JG_TABLE_SLOT_TABLE;
          g.vreg = 0xFF;
          g.u32A = ic->u32A;
          g.ptrA = ic->ptrA;
          g.ptrB = ic->ptrB;
          g.ptrC = hvalue(sv);
          if (!AddGuard(g)) return false;
          regs[a] = {};
          regs[a].kind = RS_CONST_TABLE;
          regs[a].ptr = hvalue(sv);
          regs[a].originPc = (uint16_t)pc;
          continue;
        }
        if (ic->kind >= ZLUA_IC_STATIC_FIELD_I32 && ic->kind <= ZLUA_IC_STATIC_FIELD_F64) {
          if (tbl.kind != RS_CONST_TABLE || tbl.ptr != ic->ptrA) return false;
          if (((const Table *)ic->ptrA)->zlua_shape_ver != ic->u32A) return false;
          if (!EmitStaticFieldGet(a, ic, pc)) return false;
          continue;
        }
#if ZLUA_VM_INLINE_VEC
        if (ic->kind == ZLUA_IC_ZVEC_FIELD) {
          if (tbl.kind != RS_VREG || tbl.valType != JV_ZVEC3 || tbl.fullTt != (int32_t)ic->u32B)
            return false;
          if (!CheckAndSetVRegType(a, JV_F64)) return false;
          IROp iop{};
          iop.op = JOP_ZVEC3_GET_COMP;
          iop.dst = (uint8_t)a;
          iop.srcA = tbl.vreg;
          iop.u32A = ic->u32A; /* 0=x, 1=y, 2=z */
          iop.luaPc = (uint16_t)pc;
          iop.deoptRestartPc = (uint16_t)pc;
          if (!AddOp(iop)) return false;
          regs[a] = {};
          regs[a].kind = RS_VREG;
          regs[a].valType = JV_F64;
          regs[a].vreg = (uint8_t)a;
          regs[a].originPc = (uint16_t)pc;
          continue;
        }
#endif
        if ((ic->kind >= ZLUA_IC_OBJ_FIELD_I32 && ic->kind <= ZLUA_IC_OBJ_FIELD_F64) ||
            ic->kind == ZLUA_IC_OBJ_FIELD_ZVEC3) {
          if (tbl.kind != RS_VREG || tbl.valType != JV_PTR || tbl.ptr != ic->ptrA) return false;
          if (!EmitFieldGetFromObj(a, tbl.vreg, ic, pc)) return false;
          continue;
        }
        if (ic->kind == ZLUA_IC_SZARRAY_I32 || ic->kind == ZLUA_IC_LIST_I32) {
          if (tbl.kind != RS_VREG || tbl.valType != JV_PTR || tbl.ptr != ic->ptrA) return false;
          if (rb >= forBaseReg + 4 && (int)tbl.originPc >= loopStartPc)
            return false; /* Unmaterialized temp pointer cannot resume at pc on bounds deopt. */
          if (!EmitArrayOrListGet(a, tbl.vreg, ic, key, pc)) return false;
          continue;
        }
        return false;
      }

      if (op == OP_SETTABUP) {
        if (ic->epoch != curEpoch || ic->kind == ZLUA_IC_EMPTY)
          return false;
        int uvIdx = a;
        RegAbs key, val;
        if (!ResolveRK(GETARG_B(inst), key) || !ResolveRK(GETARG_C(inst), val))
          return false;
        int objVReg = HoistUpvalObj(uvIdx, ic->ptrA, (ic->kind == ZLUA_IC_LIST_I32) ? ic->ptrF : NULL);
        if (objVReg < 0) return false;
        if (ic->kind >= ZLUA_IC_OBJ_FIELD_I32 && ic->kind <= ZLUA_IC_OBJ_FIELD_F64) {
          if (!EmitFieldSetOnObj(objVReg, ic, val, pc)) return false;
          continue;
        }
        if (ic->kind == ZLUA_IC_SZARRAY_I32 || ic->kind == ZLUA_IC_LIST_I32) {
          if (!EmitArrayOrListSet(objVReg, ic, key, val, pc)) return false;
          continue;
        }
        return false;
      }

      if (op == OP_SETTABLE) {
        if (ic->epoch != curEpoch || ic->kind == ZLUA_IC_EMPTY)
          return false;
        if (!EnsureLuaRegLoaded(a)) return false;
        const RegAbs tbl = regs[a];
        RegAbs key, val;
        if (!ResolveRK(GETARG_B(inst), key) || !ResolveRK(GETARG_C(inst), val))
          return false;
        if (tbl.kind != RS_VREG || tbl.valType != JV_PTR || tbl.ptr != ic->ptrA)
          return false;
        if (a >= forBaseReg + 4 && (int)tbl.originPc >= loopStartPc)
          return false;
        if (ic->kind >= ZLUA_IC_OBJ_FIELD_I32 && ic->kind <= ZLUA_IC_OBJ_FIELD_F64) {
          if (!EmitFieldSetOnObj(tbl.vreg, ic, val, pc)) return false;
          continue;
        }
        if (ic->kind == ZLUA_IC_SZARRAY_I32 || ic->kind == ZLUA_IC_LIST_I32) {
          if (!EmitArrayOrListSet(tbl.vreg, ic, key, val, pc)) return false;
          continue;
        }
        return false;
      }

      if (op == OP_SELF) {
        if (ic->epoch != curEpoch || ic->kind != ZLUA_IC_OBJ_METHOD)
          return false;
        if (a < forBaseReg || a + 1 >= ir->maxLuaReg || !CheckNotFuncRef(a + 1))
          return false;
        int rb = GETARG_B(inst);
        if (!EnsureLuaRegLoaded(rb)) return false;
        const RegAbs recv = regs[rb];
        if (recv.kind != RS_VREG || recv.valType != JV_PTR || recv.ptr != ic->ptrA)
          return false;
        const Table *mt = (const Table *)ic->ptrA;
        if (mt == NULL || mt->zlua_mt_kind == 0 || hvalue(&mt->zlua_index)->zlua_shape_ver != ic->u32A)
          return false;
        const TValue *mv = (const TValue *)ic->ptrB;
        if (!ttisCclosure(mv)) return false;
        regs[a + 1] = recv;
        regs[a] = {};
        regs[a].kind = RS_CONST_CCLOSURE;
        regs[a].ptr = clCvalue(mv);
        regs[a].originPc = (recv.originPc >= loopStartPc && recv.originPc < pc) ? recv.originPc : (uint16_t)pc;
        continue;
      }

      if (op == OP_ADD || op == OP_SUB || op == OP_MUL) {
        RegAbs lhs, rhs;
        if (!ResolveRK(GETARG_B(inst), lhs) || !ResolveRK(GETARG_C(inst), rhs))
          return false;
        IROp iop{};
        iop.dst = (uint8_t)a;
        iop.luaPc = (uint16_t)pc;
        iop.deoptRestartPc = (uint16_t)pc;

#if ZLUA_VM_INLINE_VEC
        if (op != OP_MUL && lhs.kind == RS_VREG && rhs.kind == RS_VREG &&
            lhs.valType == JV_ZVEC3 && rhs.valType == JV_ZVEC3 && lhs.fullTt == rhs.fullTt) {
          unsigned int vflags = zlua_vtype_get_flags(L, lhs.fullTt);
          unsigned int req = (op == OP_ADD) ? ZLUA_VTYPE_COMP_ADD : ZLUA_VTYPE_COMP_SUB;
          if ((vflags & req) == 0) return false;
          if (!CheckAndSetVRegType(a, JV_ZVEC3, lhs.fullTt)) return false;
          iop.op = (op == OP_ADD) ? JOP_ADD_ZVEC3 : JOP_SUB_ZVEC3;
          iop.srcA = lhs.vreg;
          iop.srcB = rhs.vreg;
          if (!AddOp(iop)) return false;
          regs[a] = {};
          regs[a].kind = RS_VREG;
          regs[a].valType = JV_ZVEC3;
          regs[a].vreg = (uint8_t)a;
          regs[a].fullTt = lhs.fullTt;
          regs[a].originPc = (uint16_t)pc;
          continue;
        }
#endif
        if (lhs.valType == JV_I64 && rhs.valType == JV_I64) {
          if (lhs.kind == RS_VREG && rhs.kind == RS_VREG) {
            iop.srcA = lhs.vreg;
            iop.srcB = rhs.vreg;
          }
          else if (lhs.kind == RS_VREG && rhs.kind == RS_IMM_I64) {
            iop.srcA = lhs.vreg;
            iop.srcB = kVRegImm;
            iop.immI64 = rhs.immI64;
          }
          else if (lhs.kind == RS_IMM_I64 && rhs.kind == RS_VREG && op != OP_SUB) {
            iop.srcA = rhs.vreg;
            iop.srcB = kVRegImm;
            iop.immI64 = lhs.immI64;
          }
          else return false;
          if (!CheckAndSetVRegType(a, JV_I64)) return false;
          iop.op = (op == OP_ADD) ? JOP_ADD_I64 : ((op == OP_SUB) ? JOP_SUB_I64 : JOP_MUL_I64);
          if (!AddOp(iop)) return false;
          regs[a] = {};
          regs[a].kind = RS_VREG;
          regs[a].valType = JV_I64;
          regs[a].vreg = (uint8_t)a;
          regs[a].originPc = (uint16_t)pc;
          continue;
        }
        if ((lhs.valType == JV_F64 || lhs.valType == JV_I64) &&
            (rhs.valType == JV_F64 || rhs.valType == JV_I64)) {
          /* Promote integer operand to double if needed. */
          uint8_t lVReg = kVRegImm, rVReg = kVRegImm;
          if (lhs.kind == RS_VREG && lhs.valType == JV_F64) {
            lVReg = lhs.vreg;
          }
          else if (lhs.kind == RS_VREG && lhs.valType == JV_I64) {
            int tv = AllocTempVReg(JV_F64);
            if (tv < 0) return false;
            IROp cvt{}; cvt.op = JOP_I64_TO_F64; cvt.dst = (uint8_t)tv; cvt.srcA = lhs.vreg; cvt.luaPc = (uint16_t)pc; cvt.deoptRestartPc = (uint16_t)pc;
            if (!AddOp(cvt)) return false;
            lVReg = (uint8_t)tv;
          }
          else return false;

          if (rhs.kind == RS_VREG && rhs.valType == JV_F64) {
            rVReg = rhs.vreg;
          }
          else if (rhs.kind == RS_VREG && rhs.valType == JV_I64) {
            int tv = AllocTempVReg(JV_F64);
            if (tv < 0) return false;
            IROp cvt{}; cvt.op = JOP_I64_TO_F64; cvt.dst = (uint8_t)tv; cvt.srcA = rhs.vreg; cvt.luaPc = (uint16_t)pc; cvt.deoptRestartPc = (uint16_t)pc;
            if (!AddOp(cvt)) return false;
            rVReg = (uint8_t)tv;
          }
          else if (rhs.kind == RS_IMM_F64 || rhs.kind == RS_IMM_I64) {
            rVReg = kVRegImm;
            iop.immF64 = (rhs.kind == RS_IMM_F64) ? rhs.immF64 : (double)rhs.immI64;
          }
          else return false;

          if (!CheckAndSetVRegType(a, JV_F64)) return false;
          iop.op = (op == OP_ADD) ? JOP_ADD_F64 : ((op == OP_SUB) ? JOP_SUB_F64 : JOP_MUL_F64);
          iop.srcA = lVReg;
          iop.srcB = rVReg;
          if (!AddOp(iop)) return false;
          regs[a] = {};
          regs[a].kind = RS_VREG;
          regs[a].valType = JV_F64;
          regs[a].vreg = (uint8_t)a;
          regs[a].originPc = (uint16_t)pc;
          continue;
        }
        return false;
      }

      if (op == OP_UNM) {
        int rb = GETARG_B(inst);
        if (!EnsureLuaRegLoaded(rb)) return false;
        const RegAbs src = regs[rb];
#if ZLUA_VM_INLINE_VEC
        if (src.kind == RS_VREG && src.valType == JV_ZVEC3) {
          if ((zlua_vtype_get_flags(L, src.fullTt) & ZLUA_VTYPE_COMP_NEG) == 0)
            return false;
          if (!CheckAndSetVRegType(a, JV_ZVEC3, src.fullTt)) return false;
          IROp iop{};
          iop.op = JOP_NEG_ZVEC3;
          iop.dst = (uint8_t)a;
          iop.srcA = src.vreg;
          iop.luaPc = (uint16_t)pc;
          iop.deoptRestartPc = (uint16_t)pc;
          if (!AddOp(iop)) return false;
          regs[a] = {};
          regs[a].kind = RS_VREG;
          regs[a].valType = JV_ZVEC3;
          regs[a].vreg = (uint8_t)a;
          regs[a].fullTt = src.fullTt;
          regs[a].originPc = (uint16_t)pc;
          continue;
        }
#endif
        return false;
      }

      if (op == OP_CALL) {
        if (ic->epoch != curEpoch || ic->kind == ZLUA_IC_EMPTY)
          return false;
        int b = GETARG_B(inst);
        int nres = GETARG_C(inst) - 1;
        if (a + b > ir->maxLuaReg)
          return false;
        const RegAbs callee = regs[a];
        uint16_t restartPc = (callee.originPc >= loopStartPc && callee.originPc <= pc) ? callee.originPc : (uint16_t)pc;

#if ZLUA_VM_INLINE_VEC
        if (ic->kind == ZLUA_IC_CALL_CTOR_F3) {
          if (callee.kind != RS_CONST_TABLE || callee.ptr != ic->ptrA || b != 4 || (ic->flags & 4) == 0)
            return false;
          if ((ic->aux16 & ZLUA_VTYPE_TRIVIAL_CTOR) == 0)
            return false;
          const RegAbs &x = regs[a + 1], &y = regs[a + 2], &z = regs[a + 3];
          auto isImmNum = [](const RegAbs &ra) { return ra.kind == RS_IMM_I64 || ra.kind == RS_IMM_F64; };
          auto immFloat = [](const RegAbs &ra) { return ra.kind == RS_IMM_F64 ? (float)ra.immF64 : (float)ra.immI64; };
          IROp iop{};
          iop.dst = (nres > 0) ? (uint8_t)a : 0xFF;
          iop.luaPc = (uint16_t)pc;
          iop.deoptRestartPc = restartPc;
          iop.u32B = ic->u32B;
          if (isImmNum(x) && isImmNum(y) && isImmNum(z)) {
            iop.op = JOP_MAKE_ZVEC3_IMM;
            iop.immF3[0] = immFloat(x);
            iop.immF3[1] = immFloat(y);
            iop.immF3[2] = immFloat(z);
          }
          else {
            return false;
          }
          if (nres > 0 && !CheckAndSetVRegType(a, JV_ZVEC3, (int32_t)ic->u32B))
            return false;
          if (!AddOp(iop)) return false;
          if (nres > 0) {
            regs[a] = {};
            regs[a].kind = RS_VREG;
            regs[a].valType = JV_ZVEC3;
            regs[a].vreg = (uint8_t)a;
            regs[a].fullTt = (int32_t)ic->u32B;
            regs[a].originPc = (uint16_t)pc;
          }
          continue;
        }
#endif
        if (callee.kind != RS_CONST_CCLOSURE || callee.ptr != ic->ptrA)
          return false;

        /* Pre-call deopt must safely restart from the call setup without replaying side effects
        ** or jumping to OP_CALL with unmaterialized callee/arg slots. */
        if ((int)restartPc <= lastSideEffectPc)
          return false;
        if (restartPc == (uint16_t)pc && a >= forBaseReg)
          return false;
        for (int ai = a; ai < a + b; ++ai) {
          if (regs[ai].originPc >= loopStartPc && (int)regs[ai].originPc < (int)restartPc)
            return false;
        }

        IROp iop{};
        iop.dst = (nres > 0) ? (uint8_t)a : 0xFF;
        iop.luaPc = (uint16_t)pc;
        iop.deoptRestartPc = restartPc;
        iop.ptrA = ic->ptrB; /* fnPtr */
        iop.ptrB = ic->ptrC; /* MethodInfo* */
        ir->hasExternalCalls = true;

        if (ic->kind == ZLUA_IC_CALL_INST_I4_I4_R4 && b == 4) {
          const RegAbs &self = regs[a + 1], &a0 = regs[a + 2], &a1 = regs[a + 3];
          if (self.kind != RS_VREG || self.valType != JV_PTR || self.ptr != ic->ptrD) return false;
          if (!RequireObjKlass(self.vreg, ic->ptrF)) return false;
          iop.op = JOP_CALL_INST_I4_I4_R4;
          iop.srcA = self.vreg;
          if (a0.kind == RS_VREG && a0.valType == JV_I64) iop.srcB = a0.vreg;
          else if (a0.kind == RS_IMM_I64) { iop.srcB = kVRegImm; iop.immI64 = a0.immI64; }
          else return false;
          if (a1.kind == RS_VREG && a1.valType == JV_I64) iop.srcC = a1.vreg;
          else if (a1.kind == RS_IMM_I64) { iop.srcC = kVRegImm; iop.immI64B = a1.immI64; }
          else return false;
          if (nres > 0 && !CheckAndSetVRegType(a, JV_I64)) return false;
        }
        else if (ic->kind == ZLUA_IC_CALL_INST_OBJ_R4 && b == 3) {
          const RegAbs &self = regs[a + 1], &a0 = regs[a + 2];
          if (self.kind != RS_VREG || self.valType != JV_PTR || self.ptr != ic->ptrD) return false;
          if (a0.kind != RS_VREG || a0.valType != JV_PTR || a0.ptr != ic->ptrE) return false;
          if (!RequireObjKlass(self.vreg, ic->ptrF)) return false;
          iop.op = JOP_CALL_INST_OBJ_R4;
          iop.srcA = self.vreg;
          iop.srcB = a0.vreg;
          if (nres > 0 && !CheckAndSetVRegType(a, JV_I64)) return false;
        }
        else if (ic->kind == ZLUA_IC_CALL_INST_I4_R4 && b == 3) {
          const RegAbs &self = regs[a + 1], &a0 = regs[a + 2];
          if (self.kind != RS_VREG || self.valType != JV_PTR || self.ptr != ic->ptrD) return false;
          if (!RequireObjKlass(self.vreg, ic->ptrF)) return false;
          iop.op = JOP_CALL_INST_I4_R4;
          iop.srcA = self.vreg;
          if (a0.kind == RS_VREG && a0.valType == JV_I64) iop.srcB = a0.vreg;
          else if (a0.kind == RS_IMM_I64) { iop.srcB = kVRegImm; iop.immI64 = a0.immI64; }
          else return false;
          if (nres > 0 && !CheckAndSetVRegType(a, JV_I64)) return false;
        }
        else if (ic->kind == ZLUA_IC_CALL_STATIC_I4_I4_R4 && b == 3) {
          const RegAbs &a0 = regs[a + 1], &a1 = regs[a + 2];
          iop.op = JOP_CALL_STATIC_I4_I4_R4;
          if (a0.kind == RS_VREG && a0.valType == JV_I64) iop.srcA = a0.vreg;
          else if (a0.kind == RS_IMM_I64) { iop.srcA = kVRegImm; iop.immI64 = a0.immI64; }
          else return false;
          if (a1.kind == RS_VREG && a1.valType == JV_I64) iop.srcB = a1.vreg;
          else if (a1.kind == RS_IMM_I64) { iop.srcB = kVRegImm; iop.immI64B = a1.immI64; }
          else return false;
          if (nres > 0 && !CheckAndSetVRegType(a, JV_I64)) return false;
        }
#if ZLUA_VM_INLINE_VEC
        else if (ic->kind == ZLUA_IC_CALL_INST_V3_RV3 && b == 3) {
          const RegAbs &self = regs[a + 1], &a0 = regs[a + 2];
          if (self.kind != RS_VREG || self.valType != JV_PTR || self.ptr != ic->ptrD) return false;
          if (a0.kind != RS_VREG || a0.valType != JV_ZVEC3 || a0.fullTt != (int32_t)ic->u32A) return false;
          if (!RequireObjKlass(self.vreg, ic->ptrF)) return false;
          iop.op = JOP_CALL_INST_V3_RV3;
          iop.srcA = self.vreg;
          iop.srcB = a0.vreg;
          iop.u32B = ic->u32B;
          if (nres > 0 && !CheckAndSetVRegType(a, JV_ZVEC3, (int32_t)ic->u32B)) return false;
        }
#endif
        else if (ic->kind == ZLUA_IC_CALL_INST_STR_R4 && b == 3) {
          const RegAbs &self = regs[a + 1], &a0 = regs[a + 2];
          if (self.kind != RS_VREG || self.valType != JV_PTR || self.ptr != ic->ptrD) return false;
          if (a0.kind != RS_IMM_STR || a0.ptr != ic->ptrE) return false;
          if (!RequireObjKlass(self.vreg, ic->ptrF)) return false;
          iop.op = JOP_CALL_INST_STR_R4;
          iop.srcA = self.vreg;
          iop.ptrC = ic->ptrE; /* TString* */
          if (nres > 0 && !CheckAndSetVRegType(a, JV_I64)) return false;
        }
        else if (ic->kind == ZLUA_IC_CALL_EVENT && b == 4 && nres <= 0) {
          const RegAbs &self = regs[a + 1], &opStr = regs[a + 2], &cb = regs[a + 3];
          if (self.kind != RS_VREG || self.valType != JV_PTR || self.ptr != ic->ptrD) return false;
          if (!RequireObjKlass(self.vreg, ic->ptrF)) return false;
          if (opStr.kind != RS_IMM_STR || opStr.ptr == NULL) return false;
          const TString *ts = (const TString *)opStr.ptr;
          if (ts->shrlen != 1 || (uint8_t)getstr(ts)[0] != (uint8_t)ic->aux16) return false;
          if (cb.kind != RS_REG_FUNC_REF) return false;
          iop.op = JOP_CALL_EVENT;
          iop.dst = 0xFF;
          iop.srcA = self.vreg;
          iop.u32A = cb.luaRegRef;
          iop.ptrC = ic->ptrE; /* handlerKlass */
        }
        else {
          return false;
        }

        if (!AddOp(iop)) return false;
        if (nres > 0) {
          regs[a] = {};
          regs[a].kind = RS_VREG;
          regs[a].valType = ir->vregType[a];
          regs[a].vreg = (uint8_t)a;
          regs[a].fullTt = ir->vregFullTt[a];
          regs[a].originPc = (uint16_t)pc;
        }
        continue;
      }

      return false;
    }

    /* Spill all modified outer locals (< forBaseReg) on normal loop exit. */
    ir->exitSpillMask = writtenMask & ((1u << forBaseReg) - 1u);
    return ir->numOps > 0;
  }
};

/* =========================================================================
** 4. Direct C#->Lua Pure Function Analyzer -> DirectCIR
** ========================================================================= */

static bool AnalyzeDirectC (const Proto *p, DirectCIR &ir) {
  memset(&ir, 0, sizeof(ir));
  if (p == NULL || p->is_vararg || p->sizecode <= 0 || p->sizecode > 24 || p->maxstacksize > 16)
    return false;
  if (p->numparams < 1 || p->numparams > 2)
    return false;

  /* Pass 1: check pure Vec3 identity / move: return param0 (works for Func<Vec3,Vec3>!) */
  if (p->numparams == 1) {
    int cur = 0;
    bool pureId = true;
    for (int pc = 0; pc < p->sizecode; ++pc) {
      Instruction inst = p->code[pc];
      OpCode op = GET_OPCODE(inst);
      if (op == OP_MOVE) {
        if (GETARG_B(inst) == cur) cur = GETARG_A(inst);
        else { pureId = false; break; }
      }
      else if (op == OP_RETURN) {
        if (GETARG_B(inst) == 2 && GETARG_A(inst) == cur) {
          ir.sig = ZLUA_JIT_CSIG_V3_RV3;
          ir.numRegs = (uint8_t)p->maxstacksize;
          ir.retReg = 0;
          DirectCOp dop{};
          dop.op = DC_RET;
          dop.a = 0;
          ir.ops[0] = dop;
          ir.numOps = 1;
          return true;
        }
        pureId = false;
        break;
      }
      else {
        pureId = false;
        break;
      }
    }
    (void)pureId;
  }

  /* Pass 2: straight-line int64 arithmetic for 1 or 2 integer params (e.g. return a + b). */
  bool regIsInt[16];
  for (int i = 0; i < 16; ++i) regIsInt[i] = (i < p->numparams);
  int numOps = 0;
  for (int pc = 0; pc < p->sizecode; ++pc) {
    if (numOps >= 30) return false;
    Instruction inst = p->code[pc];
    OpCode op = GET_OPCODE(inst);
    int a = GETARG_A(inst);
    if (a < 0 || a >= p->maxstacksize || a >= 16) return false;
    if (op == OP_MOVE) {
      int b = GETARG_B(inst);
      if (b < 0 || b >= p->maxstacksize || b >= 16 || !regIsInt[b]) return false;
      DirectCOp dop{};
      dop.op = DC_MOV; dop.dst = (uint8_t)a; dop.a = (uint8_t)b;
      ir.ops[numOps++] = dop;
      regIsInt[a] = true;
    }
    else if (op == OP_LOADK) {
      int bx = GETARG_Bx(inst);
      if (bx < 0 || bx >= p->sizek) return false;
      const TValue *kv = p->k + bx;
      if (!ttisinteger(kv)) return false;
      DirectCOp dop{};
      dop.op = DC_LOAD_IMM_I64; dop.dst = (uint8_t)a; dop.immI64 = ivalue(kv);
      ir.ops[numOps++] = dop;
      regIsInt[a] = true;
    }
    else if (op == OP_ADD || op == OP_SUB || op == OP_MUL) {
      int b = GETARG_B(inst), c = GETARG_C(inst);
      DirectCOp dop{};
      dop.op = (op == OP_ADD) ? DC_ADD_I64 : ((op == OP_SUB) ? DC_SUB_I64 : DC_MUL_I64);
      dop.dst = (uint8_t)a;
      if (!ISK(b) && !ISK(c)) {
        if (b < 0 || b >= p->maxstacksize || b >= 16 || c < 0 || c >= p->maxstacksize || c >= 16 || !regIsInt[b] || !regIsInt[c]) return false;
        dop.a = (uint8_t)b; dop.b = (uint8_t)c;
      }
      else if (!ISK(b) && ISK(c)) {
        int kc = INDEXK(c);
        if (kc < 0 || kc >= p->sizek) return false;
        const TValue *kv = p->k + kc;
        if (b < 0 || b >= p->maxstacksize || b >= 16 || !regIsInt[b] || !ttisinteger(kv)) return false;
        dop.a = (uint8_t)b; dop.b = 0xFF; dop.immI64 = ivalue(kv);
      }
      else if (ISK(b) && !ISK(c) && op != OP_SUB) {
        int kb = INDEXK(b);
        if (kb < 0 || kb >= p->sizek) return false;
        const TValue *kv = p->k + kb;
        if (c < 0 || c >= p->maxstacksize || c >= 16 || !regIsInt[c] || !ttisinteger(kv)) return false;
        dop.a = (uint8_t)c; dop.b = 0xFF; dop.immI64 = ivalue(kv);
      }
      else return false;
      ir.ops[numOps++] = dop;
      regIsInt[a] = true;
    }
    else if (op == OP_UNM) {
      int b = GETARG_B(inst);
      if (b < 0 || b >= p->maxstacksize || b >= 16 || !regIsInt[b]) return false;
      DirectCOp dop{};
      dop.op = DC_NEG_I64; dop.dst = (uint8_t)a; dop.a = (uint8_t)b;
      ir.ops[numOps++] = dop;
      regIsInt[a] = true;
    }
    else if (op == OP_RETURN) {
      if (GETARG_B(inst) != 2 || !regIsInt[a]) return false;
      DirectCOp dop{};
      dop.op = DC_RET; dop.a = (uint8_t)a;
      ir.ops[numOps++] = dop;
      ir.sig = (p->numparams == 2) ? ZLUA_JIT_CSIG_I64_I64_RI64 : ZLUA_JIT_CSIG_I64_RI64;
      ir.numRegs = (uint8_t)p->maxstacksize;
      ir.retReg = (uint8_t)a;
      ir.numOps = (uint8_t)numOps;
      return true;
    }
    else {
      return false;
    }
  }
  return false;
}

} /* namespace zlua_jit */

/* =========================================================================
** 5. Public VM Hooks
** ========================================================================= */

void zlua_jit_close_state (global_State *g) {
  if (g != NULL && g->zlua_jit_pool != NULL) {
    zlua_jit::DestroyCodePool((zlua_jit::CodePool *)g->zlua_jit_pool);
    g->zlua_jit_pool = NULL;
  }
}

void zlua_jit_free_proto (Proto *p) {
  if (p != NULL && p->zlua_jit_code != NULL) {
    delete (zlua_jit::CompiledLoopMeta *)p->zlua_jit_code;
    p->zlua_jit_code = NULL;
  }
}

int zlua_jit_exec_or_compile_loop (lua_State *L, CallInfo *ci, LClosure *cl, int forLoopPc) {
  if (L->hookmask != 0)
    return 0;
  Proto *p = cl->p;
  if (p->zlua_jit_state == ZLUA_JIT_STATE_FAILED)
    return 0;

  zlua_jit::CompiledLoopMeta *meta = (zlua_jit::CompiledLoopMeta *)p->zlua_jit_code;
  if (meta == NULL) {
    if (++p->zlua_hot_count < ZLUA_JIT_HOT_THRESHOLD)
      return 0;
    if (p->zlua_ic == NULL || !g_zlua_rt_layout.initialized) {
      p->zlua_jit_state = ZLUA_JIT_STATE_FAILED;
      return 0;
    }
    const Instruction inst = p->code[forLoopPc];
    const int loopStartPc = forLoopPc + 1 + GETARG_sBx(inst);
    const int forBaseReg = GETARG_A(inst);
    zlua_jit::LoopIR ir;
    zlua_jit::LoopBuilder builder{};
    builder.L = L;
    builder.cl = cl;
    builder.p = p;
    builder.base = ci->u.l.base;
    builder.k = p->k;
    builder.icTab = p->zlua_ic;
    builder.ir = &ir;
    if (!builder.Build(loopStartPc, forLoopPc, forBaseReg)) {
      p->zlua_jit_state = ZLUA_JIT_STATE_FAILED;
      return 0;
    }
    zlua_jit::CodePool *pool = zlua_jit::EnsureCodePool(L);
    if (pool == NULL) {
      p->zlua_jit_state = ZLUA_JIT_STATE_FAILED;
      return 0;
    }
    ZLuaJitLoopEntry entry = NULL;
#if ZLUA_JIT_ARCH_X64
    entry = zlua_jit::EmitLoopX64(pool, ir);
#elif ZLUA_JIT_ARCH_ARM64
    entry = zlua_jit::EmitLoopARM64(pool, ir);
#endif
    if (entry == NULL) {
      p->zlua_jit_state = ZLUA_JIT_STATE_FAILED;
      return 0;
    }
    meta = new (std::nothrow) zlua_jit::CompiledLoopMeta();
    if (meta == NULL) {
      p->zlua_jit_state = ZLUA_JIT_STATE_FAILED;
      return 0;
    }
    meta->loopStartPc = loopStartPc;
    meta->forLoopPc = forLoopPc;
    meta->forBaseReg = forBaseReg;
    meta->compiledEpoch = ir.compiledEpoch;
    meta->consecDeopts = 0;
    meta->hasExternalCalls = ir.hasExternalCalls;
    meta->entry = entry;
    p->zlua_jit_code = meta;
    p->zlua_jit_state = ZLUA_JIT_STATE_COMPILED;
  }

  if (meta->forLoopPc != forLoopPc)
    return 0;
  if (meta->compiledEpoch != G(L)->zlua_ic_epoch) {
    /* Global epoch changed (e.g. setmetatable / xlua.release / table GC): recompile on next hotness. */
    delete meta;
    p->zlua_jit_code = NULL;
    p->zlua_jit_state = ZLUA_JIT_STATE_NONE;
    p->zlua_hot_count = 0;
    return 0;
  }

  ZLuaJitExecCtx ctx;
  ctx.L = L;
  ctx.ci = ci;
  ctx.cl = cl;
  ctx.base = ci->u.l.base;
  ctx.k = p->k;
  ctx.epochPtr = &G(L)->zlua_ic_epoch;
  ctx.pendingExc = NULL;
  ctx.deoptPc = -1;
  ctx.status = 0;

  /* If loop calls C# trampolines, push a lightweight C CallInfo once outside the
  ** loop so any C#->Lua callback has valid L->ci & LUA_MINSTACK headroom, and track
  ** zlua_in_jit_loop so any re-entry immediately bumps zlua_ic_epoch -> clean Deopt. */
  ZLuaFastFrame jitFrame;
  bool pushedFrame = false;
  if (meta->hasExternalCalls) {
    zlua_fast_enter_frame(L, &jitFrame);
    ctx.base = ci->u.l.base;
    pushedFrame = true;
  }
  G(L)->zlua_in_jit_loop++;
  int rc = meta->entry(&ctx);
  G(L)->zlua_in_jit_loop--;
  if (pushedFrame)
    zlua_fast_leave_frame(L, &jitFrame);

  if (rc == 0) {
    /* Loop finished normally: savedpc advances past OP_FORLOOP. */
    meta->consecDeopts = 0;
    ci->u.l.savedpc = p->code + forLoopPc + 1;
    return 1;
  }
  if (rc == 2 && ctx.pendingExc != NULL) {
    /* C# method threw an exception caught cleanly by trampoline: raise inside C++ frame! */
    ci->u.l.savedpc = p->code + ((ctx.deoptPc >= 0) ? ctx.deoptPc : (forLoopPc + 1));
    zlua_rt_raise_pending_exc(L, ctx.pendingExc);
    return 2;
  }
  if (++meta->consecDeopts >= 16u) {
    /* Avoid polymorphic deopt thrashing: discard and re-evaluate on next hotness. */
    delete meta;
    p->zlua_jit_code = NULL;
    p->zlua_jit_state = ZLUA_JIT_STATE_NONE;
    p->zlua_hot_count = 0;
  }
  if (ctx.deoptPc >= 0 && ctx.deoptPc < p->sizecode) {
    ci->u.l.savedpc = p->code + ctx.deoptPc;
    return 2;
  }
  return 0;
}

void zlua_jit_try_compile_direct_c (lua_State *L, Proto *p) {
  if (p == NULL || p->zlua_jit_c_sig != ZLUA_JIT_CSIG_NONE)
    return;
  zlua_jit::DirectCIR ir;
  if (!zlua_jit::AnalyzeDirectC(p, ir)) {
    p->zlua_jit_c_sig = ZLUA_JIT_CSIG_FAILED;
    return;
  }
  zlua_jit::CodePool *pool = zlua_jit::EnsureCodePool(L);
  if (pool == NULL) {
    p->zlua_jit_c_sig = ZLUA_JIT_CSIG_FAILED;
    return;
  }
  void *fn = NULL;
#if ZLUA_JIT_ARCH_X64
  fn = zlua_jit::EmitDirectCX64(pool, ir);
#elif ZLUA_JIT_ARCH_ARM64
  fn = zlua_jit::EmitDirectCARM64(pool, ir);
#endif
  if (fn == NULL) {
    p->zlua_jit_c_sig = ZLUA_JIT_CSIG_FAILED;
    return;
  }
  p->zlua_jit_native_c = fn;
  p->zlua_jit_c_sig = ir.sig;
}

#endif /* ZLUA_VM && ZLUA_FAST_METATABLE && ZLUA_VM_NATIVE_JIT */
