/*
** ZLua sealed-metatable and V3 extreme fast-path support for PUC-Rio Lua 5.3 VM.
*/
#define LUA_CORE

#include "lprefix.h"

#include <limits.h>
#include <stdint.h>
#include <string.h>

#include "lua.h"
#include "lauxlib.h"

#include "lapi.h"
#include "ldebug.h"
#include "ldo.h"
#include "lfunc.h"
#include "lgc.h"
#include "lobject.h"
#include "lstate.h"
#include "lstring.h"
#include "ltable.h"
#include "ltm.h"
#include "zlua_fastmt.h"
#include "zlua_ic.h"

#if ZLUA_FAST_METATABLE

#if defined(ZLUA_VM)
ZLuaRuntimeLayout g_zlua_rt_layout = { 0, 0, 0, 0, 0, 0 };

LUA_API void zlua_ic_set_runtime_layout (uint32_t objPtrOffsetInUd,
                                         uint32_t byValPooledOffset,
                                         uint32_t byValPayloadOffset,
                                         uint32_t arrayLenOffset,
                                         uint32_t arrayDataOffset) {
  g_zlua_rt_layout.objPtrOffsetInUd = objPtrOffsetInUd;
  g_zlua_rt_layout.byValPooledOffset = byValPooledOffset;
  g_zlua_rt_layout.byValPayloadOffset = byValPayloadOffset;
  g_zlua_rt_layout.arrayLenOffset = arrayLenOffset;
  g_zlua_rt_layout.arrayDataOffset = arrayDataOffset;
  g_zlua_rt_layout.initialized = 1;
}

LUA_API void zlua_ic_invalidate_all (lua_State *L) {
  if (L != NULL && G(L) != NULL) {
    if (++G(L)->zlua_ic_epoch == 0)
      G(L)->zlua_ic_epoch = 1;
  }
}
#endif

/* Defined in lapi.c - thin wrapper around static index2addr. */
TValue *zlua_index2value (lua_State *L, int idx);

LUA_API void zlua_mt_seal_kind (lua_State *L, int mtIndex, int kind) {
  Table *mt;
  const TValue *idx;
  const TValue *nidx;
  TValue *o;
  lua_lock(L);
  o = zlua_index2value(L, mtIndex);
  api_check(L, ttistable(o), "table expected");
  mt = hvalue(o);
  idx = luaH_getshortstr(mt, G(L)->tmname[TM_INDEX]);
  nidx = luaH_getshortstr(mt, G(L)->tmname[TM_NEWINDEX]);
  if (ttisnil(idx) || !ttistable(idx)) {
    lua_unlock(L);
    luaL_error(L, "zlua_mt_seal: __index must be a table");
  }
  if (ttisnil(nidx) || !ttistable(nidx)) {
    lua_unlock(L);
    luaL_error(L, "zlua_mt_seal: __newindex must be a table");
  }
  setobj(L, &mt->zlua_index, idx);
  setobj(L, &mt->zlua_newindex, nidx);
  luaC_barrierback(L, mt, idx);
  luaC_barrierback(L, mt, nidx);
  mt->zlua_mt_kind = (lu_byte)kind;
  lua_unlock(L);
}

LUA_API void zlua_mt_seal (lua_State *L, int mtIndex) {
  zlua_mt_seal_kind(L, mtIndex, 1);
}

LUA_API void zlua_mt_unseal (lua_State *L, int mtIndex) {
  TValue *o;
  lua_lock(L);
  o = zlua_index2value(L, mtIndex);
  if (ttistable(o)) {
    Table *mt = hvalue(o);
    mt->zlua_mt_kind = 0;
    setnilvalue(&mt->zlua_index);
    setnilvalue(&mt->zlua_newindex);
#if defined(ZLUA_VM)
    zlua_ic_invalidate_all(L);
#endif
  }
  lua_unlock(L);
}

#define zlua_next_ci(L) ((L)->ci = ((L)->ci->next ? (L)->ci->next : luaE_extendCI(L)))

LUA_API void zlua_fast_enter_frame (lua_State *L, ZLuaFastFrame *frame) {
  CallInfo *ci;
  StkId frameFunc;
  frame->prevCi = L->ci;
  frame->origTopOff = savestack(L, L->top);
  luaD_checkstack(L, LUA_MINSTACK + 2);
  frameFunc = L->top;
  setnilvalue(frameFunc);
  L->top = frameFunc + 1;
  ci = zlua_next_ci(L);
  ci->nresults = 0;
  ci->func = frameFunc;
  ci->top = L->top + LUA_MINSTACK;
  lua_assert(ci->top <= L->stack_last);
  ci->callstatus = 0;
}

LUA_API void zlua_fast_leave_frame (lua_State *L, const ZLuaFastFrame *frame) {
  L->ci = cast(CallInfo *, frame->prevCi);
  L->top = restorestack(L, frame->origTopOff);
}

LUA_API int zlua_fast_pop_i32 (lua_State *L, int idx, int32_t *out) {
  const TValue *o = zlua_index2value(L, idx);
  if (ttisinteger(o)) {
    lua_Integer v = ivalue(o);
    if (v >= INT32_MIN && v <= INT32_MAX) {
      *out = (int32_t)v;
      return 1;
    }
  }
  return 0;
}

LUA_API int zlua_fast_pop_i64 (lua_State *L, int idx, int64_t *out) {
  const TValue *o = zlua_index2value(L, idx);
  if (ttisinteger(o)) {
    *out = (int64_t)ivalue(o);
    return 1;
  }
  return 0;
}

LUA_API int zlua_fast_pop_f64 (lua_State *L, int idx, double *out) {
  const TValue *o = zlua_index2value(L, idx);
  if (ttisfloat(o)) {
    *out = (double)fltvalue(o);
    return 1;
  }
  if (ttisinteger(o)) {
    *out = (double)ivalue(o);
    return 1;
  }
  return 0;
}

static void zlua_attach_ud_metatable (lua_State *L, Udata *u, int mtRef) {
  const TValue *mtv = luaH_getint(hvalue(&G(L)->l_registry), mtRef);
  if (ttistable(mtv)) {
    Table *mt = hvalue(mtv);
    u->metatable = mt;
    luaC_objbarrier(L, u, mt);
    if (gfasttm(G(L), mt, TM_GC) != NULL)
      luaC_checkfinalizer(L, obj2gco(u), mt);
  }
}

LUA_API void zlua_fast_push_blittable (lua_State *L, int mtRef,
                                       const void *hdr, size_t hdrSize,
                                       const void *payload, size_t payloadSize) {
  Udata *u;
  char *dst;
  lua_lock(L);
  luaD_checkstack(L, 1);
  u = luaS_newudata(L, hdrSize + payloadSize);
  dst = (char *)getudatamem(u);
  memcpy(dst, hdr, hdrSize);
  if (payloadSize > 0)
    memcpy(dst + hdrSize, payload, payloadSize);
  zlua_attach_ud_metatable(L, u, mtRef);
  setuvalue(L, L->top, u);
  L->top++;
  luaC_checkGC(L);
  lua_unlock(L);
}

#if defined(_MSC_VER)
#define ZLUA_FAST_INLINE static __forceinline
#elif defined(__GNUC__) || defined(__clang__)
#define ZLUA_FAST_INLINE static __inline__ __attribute__((always_inline))
#else
#define ZLUA_FAST_INLINE static
#endif

ZLUA_FAST_INLINE const TValue *zlua_tbl_lookup_ascii (lua_State *L, int tableRef,
                                                      const char *key, size_t len,
                                                      Table **outTbl) {
  Table *reg = hvalue(&G(L)->l_registry);
  const TValue *tv = luaH_getint(reg, tableRef);
  if (len <= LUAI_MAXSHORTLEN && ttistable(tv)) {
    Table *h = hvalue(tv);
    TString *ts = luaS_newlstr(L, key, len);
    *outTbl = h;
    return luaH_getshortstr(h, ts);
  }
  *outTbl = NULL;
  return NULL;
}

LUA_API int zlua_fast_tbl_get_i32 (lua_State *L, int tableRef, const char *key, size_t len, int32_t *out) {
  Table *h = NULL;
  const TValue *slot = zlua_tbl_lookup_ascii(L, tableRef, key, len, &h);
  int rc = -1;
  if (h != NULL) {
    if (!ttisnil(slot)) {
      if (ttisinteger(slot)) {
        lua_Integer v = ivalue(slot);
        if (v >= INT32_MIN && v <= INT32_MAX) {
          *out = (int32_t)v;
          rc = 1;
        }
      }
    }
    else if (h->metatable == NULL) {
      rc = 0;
    }
    luaC_checkGC(L);
  }
  return rc;
}

LUA_API int zlua_fast_tbl_get_i64 (lua_State *L, int tableRef, const char *key, size_t len, int64_t *out) {
  Table *h = NULL;
  const TValue *slot = zlua_tbl_lookup_ascii(L, tableRef, key, len, &h);
  int rc = -1;
  if (h != NULL) {
    if (!ttisnil(slot)) {
      if (ttisinteger(slot)) {
        *out = (int64_t)ivalue(slot);
        rc = 1;
      }
    }
    else if (h->metatable == NULL) {
      rc = 0;
    }
    luaC_checkGC(L);
  }
  return rc;
}

LUA_API int zlua_fast_tbl_get_f64 (lua_State *L, int tableRef, const char *key, size_t len, double *out) {
  Table *h = NULL;
  const TValue *slot = zlua_tbl_lookup_ascii(L, tableRef, key, len, &h);
  int rc = -1;
  if (h != NULL) {
    if (!ttisnil(slot)) {
      if (ttisfloat(slot)) {
        *out = (double)fltvalue(slot);
        rc = 1;
      }
      else if (ttisinteger(slot)) {
        *out = (double)ivalue(slot);
        rc = 1;
      }
    }
    else if (h->metatable == NULL) {
      rc = 0;
    }
    luaC_checkGC(L);
  }
  return rc;
}

LUA_API int zlua_fast_tbl_get_bool (lua_State *L, int tableRef, const char *key, size_t len, int *out) {
  Table *h = NULL;
  const TValue *slot = zlua_tbl_lookup_ascii(L, tableRef, key, len, &h);
  int rc = -1;
  if (h != NULL) {
    if (!ttisnil(slot)) {
      if (ttisboolean(slot)) {
        *out = bvalue(slot) ? 1 : 0;
        rc = 1;
      }
    }
    else if (h->metatable == NULL) {
      rc = 0;
    }
    luaC_checkGC(L);
  }
  return rc;
}

LUA_API int zlua_fast_tbl_set_i32 (lua_State *L, int tableRef, const char *key, size_t len, int32_t val) {
  Table *h = NULL;
  const TValue *slot = zlua_tbl_lookup_ascii(L, tableRef, key, len, &h);
  int rc = 0;
  if (h != NULL) {
    if (!ttisnil(slot)) {
      invalidateTMcache(h);
      setivalue(cast(TValue *, slot), (lua_Integer)val);
      rc = 1;
    }
    luaC_checkGC(L);
  }
  return rc;
}

LUA_API int zlua_fast_tbl_set_i64 (lua_State *L, int tableRef, const char *key, size_t len, int64_t val) {
  Table *h = NULL;
  const TValue *slot = zlua_tbl_lookup_ascii(L, tableRef, key, len, &h);
  int rc = 0;
  if (h != NULL) {
    if (!ttisnil(slot)) {
      invalidateTMcache(h);
      setivalue(cast(TValue *, slot), (lua_Integer)val);
      rc = 1;
    }
    luaC_checkGC(L);
  }
  return rc;
}

LUA_API int zlua_fast_tbl_set_f64 (lua_State *L, int tableRef, const char *key, size_t len, double val) {
  Table *h = NULL;
  const TValue *slot = zlua_tbl_lookup_ascii(L, tableRef, key, len, &h);
  int rc = 0;
  if (h != NULL) {
    if (!ttisnil(slot)) {
      invalidateTMcache(h);
      setfltvalue(cast(TValue *, slot), (lua_Number)val);
      rc = 1;
    }
    luaC_checkGC(L);
  }
  return rc;
}

LUA_API int zlua_fast_tbl_set_bool (lua_State *L, int tableRef, const char *key, size_t len, int val) {
  Table *h = NULL;
  const TValue *slot = zlua_tbl_lookup_ascii(L, tableRef, key, len, &h);
  int rc = 0;
  if (h != NULL) {
    if (!ttisnil(slot)) {
      invalidateTMcache(h);
      setbvalue(cast(TValue *, slot), val != 0);
      rc = 1;
    }
    luaC_checkGC(L);
  }
  return rc;
}

LUA_API void *zlua_fast_intern_shortstr (lua_State *L, const char *key, size_t len, int rootTblRef, int slotIdx) {
  if (len > LUAI_MAXSHORTLEN)
    return NULL;
  Table *reg = hvalue(&G(L)->l_registry);
  const TValue *rtv = luaH_getint(reg, rootTblRef);
  if (!ttistable(rtv))
    return NULL;
  TString *ts = luaS_newlstr(L, key, len);
  Table *rootTbl = hvalue(rtv);
  TValue v;
  setsvalue(L, &v, ts);
  luaH_setint(L, rootTbl, slotIdx, &v);
  luaC_barrierback(L, rootTbl, &v);
  luaC_checkGC(L);
  return ts;
}

LUA_API int zlua_fast_tbl_get_i32_ts (lua_State *L, int tableRef, const void *ts, int32_t *out) {
  Table *reg = hvalue(&G(L)->l_registry);
  const TValue *tv = luaH_getint(reg, tableRef);
  if (ttistable(tv)) {
    Table *h = hvalue(tv);
    const TValue *slot = luaH_getshortstr(h, cast(TString *, cast(void *, ts)));
    if (!ttisnil(slot)) {
      if (ttisinteger(slot)) {
        lua_Integer v = ivalue(slot);
        if (v >= INT32_MIN && v <= INT32_MAX) {
          *out = (int32_t)v;
          return 1;
        }
      }
      return -1;
    }
    return (h->metatable == NULL) ? 0 : -1;
  }
  return -1;
}

LUA_API int zlua_fast_tbl_get_i64_ts (lua_State *L, int tableRef, const void *ts, int64_t *out) {
  Table *reg = hvalue(&G(L)->l_registry);
  const TValue *tv = luaH_getint(reg, tableRef);
  if (ttistable(tv)) {
    Table *h = hvalue(tv);
    const TValue *slot = luaH_getshortstr(h, cast(TString *, cast(void *, ts)));
    if (!ttisnil(slot)) {
      if (ttisinteger(slot)) {
        *out = (int64_t)ivalue(slot);
        return 1;
      }
      return -1;
    }
    return (h->metatable == NULL) ? 0 : -1;
  }
  return -1;
}

LUA_API int zlua_fast_tbl_get_f64_ts (lua_State *L, int tableRef, const void *ts, double *out) {
  Table *reg = hvalue(&G(L)->l_registry);
  const TValue *tv = luaH_getint(reg, tableRef);
  if (ttistable(tv)) {
    Table *h = hvalue(tv);
    const TValue *slot = luaH_getshortstr(h, cast(TString *, cast(void *, ts)));
    if (!ttisnil(slot)) {
      if (ttisfloat(slot)) { *out = (double)fltvalue(slot); return 1; }
      if (ttisinteger(slot)) { *out = (double)ivalue(slot); return 1; }
      return -1;
    }
    return (h->metatable == NULL) ? 0 : -1;
  }
  return -1;
}

LUA_API int zlua_fast_tbl_get_bool_ts (lua_State *L, int tableRef, const void *ts, int *out) {
  Table *reg = hvalue(&G(L)->l_registry);
  const TValue *tv = luaH_getint(reg, tableRef);
  if (ttistable(tv)) {
    Table *h = hvalue(tv);
    const TValue *slot = luaH_getshortstr(h, cast(TString *, cast(void *, ts)));
    if (!ttisnil(slot)) {
      if (ttisboolean(slot)) { *out = bvalue(slot) ? 1 : 0; return 1; }
      return -1;
    }
    return (h->metatable == NULL) ? 0 : -1;
  }
  return -1;
}

LUA_API int zlua_fast_tbl_set_i32_ts (lua_State *L, int tableRef, const void *ts, int32_t val) {
  Table *reg = hvalue(&G(L)->l_registry);
  const TValue *tv = luaH_getint(reg, tableRef);
  if (ttistable(tv)) {
    Table *h = hvalue(tv);
    const TValue *slot = luaH_getshortstr(h, cast(TString *, cast(void *, ts)));
    if (!ttisnil(slot)) {
      invalidateTMcache(h);
      setivalue(cast(TValue *, slot), (lua_Integer)val);
      return 1;
    }
  }
  return 0;
}

LUA_API int zlua_fast_tbl_set_i64_ts (lua_State *L, int tableRef, const void *ts, int64_t val) {
  Table *reg = hvalue(&G(L)->l_registry);
  const TValue *tv = luaH_getint(reg, tableRef);
  if (ttistable(tv)) {
    Table *h = hvalue(tv);
    const TValue *slot = luaH_getshortstr(h, cast(TString *, cast(void *, ts)));
    if (!ttisnil(slot)) {
      invalidateTMcache(h);
      setivalue(cast(TValue *, slot), (lua_Integer)val);
      return 1;
    }
  }
  return 0;
}

LUA_API int zlua_fast_tbl_set_f64_ts (lua_State *L, int tableRef, const void *ts, double val) {
  Table *reg = hvalue(&G(L)->l_registry);
  const TValue *tv = luaH_getint(reg, tableRef);
  if (ttistable(tv)) {
    Table *h = hvalue(tv);
    const TValue *slot = luaH_getshortstr(h, cast(TString *, cast(void *, ts)));
    if (!ttisnil(slot)) {
      invalidateTMcache(h);
      setfltvalue(cast(TValue *, slot), (lua_Number)val);
      return 1;
    }
  }
  return 0;
}

LUA_API int zlua_fast_tbl_set_bool_ts (lua_State *L, int tableRef, const void *ts, int val) {
  Table *reg = hvalue(&G(L)->l_registry);
  const TValue *tv = luaH_getint(reg, tableRef);
  if (ttistable(tv)) {
    Table *h = hvalue(tv);
    const TValue *slot = luaH_getshortstr(h, cast(TString *, cast(void *, ts)));
    if (!ttisnil(slot)) {
      invalidateTMcache(h);
      setbvalue(cast(TValue *, slot), val != 0);
      return 1;
    }
  }
  return 0;
}

typedef struct ZLuaCallS {
  StkId func;
  int nresults;
} ZLuaCallS;

static void zlua_f_call (lua_State *L, void *ud) {
  ZLuaCallS *c = cast(ZLuaCallS *, ud);
  luaD_callnoyield(L, c->func, c->nresults);
}

LUA_API int zlua_fast_pcall_prim (lua_State *L, int errRef, int funcRef,
                                  int nargs, const ZLuaFastVal *args,
                                  int expectedRetTag, ZLuaFastVal *outRet) {
  Table *reg = hvalue(&G(L)->l_registry);
  StkId base = L->top;
  ptrdiff_t baseOff = savestack(L, base);
  int needed = nargs + 4;
  int i;
  ZLuaCallS c;
  int status;
  if (L->stack_last - base <= needed) {
    if (!lua_checkstack(L, needed)) {
      /* EXTRA_STACK guarantees >= 2 slots for ThrowPCallErrorAndPop(L, 2). */
      setnilvalue(L->top);
      setsvalue2s(L, L->top + 1, luaS_newliteral(L, "zlua: Lua stack overflow"));
      L->top += 2;
      return LUA_ERRMEM;
    }
    base = restorestack(L, baseOff);
  }
  if (!isLua(L->ci) && L->ci->top < base + needed)
    L->ci->top = base + needed;
  setobj2s(L, base, luaH_getint(reg, errRef));
  setobj2s(L, base + 1, luaH_getint(reg, funcRef));
  for (i = 0; i < nargs; i++) {
    int t = args[i].tag;
    if (t == 1) { setivalue(base + 2 + i, args[i].u.i); }
    else if (t == 2) { setfltvalue(base + 2 + i, args[i].u.n); }
    else { setbvalue(base + 2 + i, args[i].u.b); }
  }
  L->top = base + 2 + nargs;
  c.func = base + 1;
  c.nresults = (expectedRetTag != 0) ? 1 : 0;
  status = luaD_pcall(L, zlua_f_call, &c, savestack(L, c.func), baseOff);
  base = restorestack(L, baseOff);
  if (status != LUA_OK)
    return status;
  if (expectedRetTag == 0) {
    L->top = base;
    return LUA_OK;
  }
  {
    const TValue *rv = base + 1;
    if (expectedRetTag == 1) {
      if (ttisinteger(rv)) {
        lua_Integer v = ivalue(rv);
        if (v >= INT32_MIN && v <= INT32_MAX) {
          outRet->u.i = v;
          L->top = base;
          return LUA_OK;
        }
      }
    }
    else if (expectedRetTag == 2) {
      if (ttisinteger(rv)) {
        outRet->u.i = ivalue(rv);
        L->top = base;
        return LUA_OK;
      }
    }
    else if (expectedRetTag == 3) {
      if (ttisfloat(rv)) {
        outRet->u.n = fltvalue(rv);
        L->top = base;
        return LUA_OK;
      }
      if (ttisinteger(rv)) {
        outRet->u.n = (lua_Number)ivalue(rv);
        L->top = base;
        return LUA_OK;
      }
    }
    else if (expectedRetTag == 4) {
      if (ttisboolean(rv)) {
        outRet->u.b = bvalue(rv) ? 1 : 0;
        L->top = base;
        return LUA_OK;
      }
    }
    else if (expectedRetTag == 5) {
      if (ttisinteger(rv)) {
        lua_Integer v = ivalue(rv);
        if (v >= 0 && v <= (lua_Integer)UINT32_MAX) {
          outRet->u.i = v;
          L->top = base;
          return LUA_OK;
        }
      }
    }
  }
  return -1;
}

LUA_API int zlua_fast_prepare_call (lua_State *L, int errRef, int funcRef, int nargs) {
  Table *reg = hvalue(&G(L)->l_registry);
  StkId base;
  int needed = (nargs + 4 < LUA_MINSTACK) ? LUA_MINSTACK : (nargs + 4);
  int errIdx;
  if (!lua_checkstack(L, needed))
    return -1;
  base = L->top;
  errIdx = cast_int(base - (L->ci->func + 1)) + 1;
  setobj2s(L, base, luaH_getint(reg, errRef));
  setobj2s(L, base + 1, luaH_getint(reg, funcRef));
  L->top = base + 2;
  return errIdx;
}

LUA_API void *zlua_fast_delegate_cache_get_tv (lua_State *L, int cacheRef, const TValue *funcv, void *delegateClass) {
  Table *reg = hvalue(&G(L)->l_registry);
  const TValue *cachev = luaH_getint(reg, cacheRef);
  if (ttistable(cachev)) {
    const TValue *subv = luaH_get(hvalue(cachev), funcv);
    if (ttistable(subv)) {
      TValue keyv;
      const TValue *udv;
      setpvalue(&keyv, delegateClass);
      udv = luaH_get(hvalue(subv), &keyv);
      if (ttisfulluserdata(udv))
        return getudatamem(uvalue(udv));
    }
  }
  return NULL;
}

LUA_API void *zlua_fast_delegate_cache_get (lua_State *L, int cacheRef, int funcIdx, void *delegateClass) {
  return zlua_fast_delegate_cache_get_tv(L, cacheRef, zlua_index2value(L, funcIdx), delegateClass);
}

LUA_API const TValue *zlua_tbl_getshortstr (const Table *t, const TString *key) {
  return luaH_getshortstr(cast(Table *, cast(void *, t)), cast(TString *, cast(void *, key)));
}

LUA_API int zlua_vm_try_fast_call (lua_State *L, const CClosure *cl, StkId func, int nresults) {
  int callKind;
  const void *ctx;
  int nargs = cast_int(L->top - func) - 1;
  ZLuaFastCallResult callRes;
  ptrdiff_t funcOff;
  ptrdiff_t origTopOff;
  int i;
  lua_CFunction f = cl->f;

  if (nargs < 0 || nargs > 5)
    return 0;

  if (f == zlua_fast_call_instance) {
    if (nargs > 4)
      return 0;
    callKind = 2;
    ctx = (cl->nupvalues >= 3 && ttislightuserdata(&cl->upvalue[2])) ? pvalue(&cl->upvalue[2]) : NULL;
  }
  else if (f == zlua_fast_call_static) {
    if (nargs > 4)
      return 0;
    callKind = 1;
    ctx = (cl->nupvalues >= 3 && ttislightuserdata(&cl->upvalue[2])) ? pvalue(&cl->upvalue[2]) : NULL;
  }
  else if (f == zlua_fast_call_overload) {
    if (nargs > 4)
      return 0;
    callKind = 3;
    ctx = (cl->nupvalues >= 3 && ttislightuserdata(&cl->upvalue[2])) ? pvalue(&cl->upvalue[2]) : NULL;
  }
  else if (f == zlua_fast_call_event) {
    if (nargs > 3)
      return 0;
    callKind = 5;
    ctx = (cl->nupvalues >= 1 && ttislightuserdata(&cl->upvalue[0])) ? pvalue(&cl->upvalue[0]) : NULL;
  }
  else {
    callKind = 4;
    ctx = (cl->nupvalues >= 1 && ttislightuserdata(&cl->upvalue[0])) ? pvalue(&cl->upvalue[0]) : NULL;
  }
  if (ctx == NULL)
    return 0;

  funcOff = savestack(L, func);
  origTopOff = savestack(L, L->top);
  luaD_checkstack(L, LUA_MINSTACK);
  func = restorestack(L, funcOff);
  {
    CallInfo *ci = zlua_next_ci(L);
    ci->nresults = nresults;
    ci->func = func;
    ci->top = L->top + LUA_MINSTACK;
    lua_assert(ci->top <= L->stack_last);
    ci->callstatus = 0;
    callRes.status = 0;
    zlua_fast_invoke_method(L, callKind, ctx, nargs, func + 1, &callRes);
    L->ci = ci->previous;
  }
  if (callRes.status == 0) {
    L->top = restorestack(L, origTopOff);
    return 0;
  }

  func = restorestack(L, funcOff);
  if (callRes.retTag == 5) {
    if (nresults != 0) {
      Udata *u = luaS_newudata(L, callRes.u.blit.totalSize);
      memcpy(getudatamem(u), callRes.u.blit.buf, callRes.u.blit.totalSize);
      zlua_attach_ud_metatable(L, u, callRes.u.blit.mtRef);
      func = restorestack(L, funcOff);
      setuvalue(L, func, u);
      for (i = 1; i < nresults; i++)
        setnilvalue(func + i);
      L->top = (nresults == LUA_MULTRET) ? (func + 1) : (func + nresults);
      luaC_checkGC(L);
      return 1;
    }
    L->top = func;
    return 1;
  }
  else {
    int nret = 1;
    if (callRes.retTag == 0) {
      nret = 0;
    }
    else if (nresults != 0) {
      if (callRes.retTag == 1) { setivalue(func, callRes.u.i); }
      else if (callRes.retTag == 2) { setfltvalue(func, callRes.u.n); }
      else if (callRes.retTag == 3) { setbvalue(func, callRes.u.b); }
    }
    for (i = nret; i < nresults; i++)
      setnilvalue(func + i);
    L->top = (nresults == LUA_MULTRET) ? (func + nret) : (func + nresults);
    return 1;
  }
}

LUA_API void zlua_vm_call_getter (lua_State *L, const TValue *f,
                                  const TValue *obj, StkId res) {
  ptrdiff_t result = savestack(L, res);
  TValue fCopy = *f;
  TValue objCopy = *obj;
  const CClosure *cl = clCvalue(&fCopy);
  const void *ctx = (cl->nupvalues >= 1 && ttislightuserdata(&cl->upvalue[0]))
                        ? pvalue(&cl->upvalue[0]) : NULL;
  if (ctx != NULL) {
    void *udata = ttisfulluserdata(&objCopy) ? getudatamem(uvalue(&objCopy)) : NULL;
    lua_Integer outInt = 0;
    lua_Number outNum = 0;
    int outBool = 0;
    ZLuaFastBlitInfo outBlit;
    int rc = zlua_fast_direct_get(L, ctx, udata, &outInt, &outNum, &outBool, &outBlit);
    if (rc != 0) {
      if (rc == 1) { res = restorestack(L, result); setivalue(res, outInt); return; }
      if (rc == 2) { res = restorestack(L, result); setfltvalue(res, outNum); return; }
      if (rc == 3) { res = restorestack(L, result); setbvalue(res, outBool); return; }
      if (rc == 5) {
        size_t totalSize = outBlit.hdrSize + outBlit.payloadSize;
        Udata *u = luaS_newudata(L, totalSize);
        char *dst = (char *)getudatamem(u);
        memcpy(dst, outBlit.hdr, outBlit.hdrSize);
        memcpy(dst + outBlit.hdrSize, outBlit.payload, outBlit.payloadSize);
        zlua_attach_ud_metatable(L, u, outBlit.mtRef);
        res = restorestack(L, result);
        setuvalue(L, res, u);
        luaC_checkGC(L);
        return;
      }
      if (rc == 4) { res = restorestack(L, result); setobjs2s(L, res, --L->top); return; }
    }
  }
  {
    StkId func = L->top;
    setobj2s(L, func, &fCopy);
    setobj2s(L, func + 1, &objCopy);
    L->top += 2;
    if (isLua(L->ci))
      luaD_call(L, func, 1);
    else
      luaD_callnoyield(L, func, 1);
    res = restorestack(L, result);
    setobjs2s(L, res, --L->top);
  }
}

LUA_API void zlua_vm_call_setter (lua_State *L, const TValue *f,
                                  const TValue *obj, StkId val) {
  TValue fCopy = *f;
  TValue objCopy = *obj;
  TValue valCopy = *val;
  const CClosure *cl = clCvalue(&fCopy);
  const void *ctx = (cl->nupvalues >= 1 && ttislightuserdata(&cl->upvalue[0]))
                        ? pvalue(&cl->upvalue[0]) : NULL;
  if (ctx != NULL) {
    int valTag = 0;
    lua_Integer intVal = 0;
    lua_Number numVal = 0;
    int boolVal = 0;
    if (ttisinteger(&valCopy)) { valTag = 1; intVal = ivalue(&valCopy); }
    else if (ttisfloat(&valCopy)) { valTag = 2; numVal = fltvalue(&valCopy); }
    else if (ttisboolean(&valCopy)) { valTag = 3; boolVal = bvalue(&valCopy); }
    if (valTag != 0) {
      void *udata = ttisfulluserdata(&objCopy) ? getudatamem(uvalue(&objCopy)) : NULL;
      if (zlua_fast_direct_set(L, ctx, udata, valTag, intVal, numVal, boolVal))
        return;
    }
  }
  {
    StkId func = L->top;
    setobj2s(L, func, &fCopy);
    setobj2s(L, func + 1, &objCopy);
    setobj2s(L, func + 2, &valCopy);
    L->top += 3;
    if (isLua(L->ci))
      luaD_call(L, func, 0);
    else
      luaD_callnoyield(L, func, 0);
  }
}

LUA_API void zlua_vm_call_indexer_get (lua_State *L, const TValue *f,
                                       const TValue *obj, const TValue *key, StkId res) {
  ptrdiff_t result = savestack(L, res);
  TValue fCopy = *f;
  TValue objCopy = *obj;
  TValue keyCopy = *key;
  if (ttisCclosure(&fCopy)) {
    const CClosure *cl = clCvalue(&fCopy);
    if (cl->f == zlua_fast_call_instance && cl->nupvalues >= 3 && ttislightuserdata(&cl->upvalue[2])) {
      ZLuaFastCallResult callRes;
      ZLuaFastFrame frame;
      zlua_fast_enter_frame(L, &frame);
      callRes.status = 0;
      zlua_fast_invoke_indexer_get(L, pvalue(&cl->upvalue[2]), &objCopy, &keyCopy, &callRes);
      zlua_fast_leave_frame(L, &frame);
      if (callRes.status != 0) {
        if (callRes.retTag == 1) { res = restorestack(L, result); setivalue(res, callRes.u.i); return; }
        if (callRes.retTag == 2) { res = restorestack(L, result); setfltvalue(res, callRes.u.n); return; }
        if (callRes.retTag == 3) { res = restorestack(L, result); setbvalue(res, callRes.u.b); return; }
        if (callRes.retTag == 0) { res = restorestack(L, result); setnilvalue(res); return; }
        if (callRes.retTag == 5) {
          Udata *u = luaS_newudata(L, callRes.u.blit.totalSize);
          memcpy(getudatamem(u), callRes.u.blit.buf, callRes.u.blit.totalSize);
          zlua_attach_ud_metatable(L, u, callRes.u.blit.mtRef);
          res = restorestack(L, result);
          setuvalue(L, res, u);
          luaC_checkGC(L);
          return;
        }
      }
    }
  }
  {
    StkId func = L->top;
    setobj2s(L, func, &fCopy);
    setobj2s(L, func + 1, &objCopy);
    setobj2s(L, func + 2, &keyCopy);
    L->top += 3;
    if (isLua(L->ci))
      luaD_call(L, func, 1);
    else
      luaD_callnoyield(L, func, 1);
    res = restorestack(L, result);
    setobjs2s(L, res, --L->top);
  }
}

LUA_API void zlua_vm_call_indexer_set (lua_State *L, const TValue *f,
                                       const TValue *obj, const TValue *key, StkId val) {
  TValue fCopy = *f;
  TValue objCopy = *obj;
  TValue keyCopy = *key;
  TValue valCopy = *val;
  if (ttisCclosure(&fCopy)) {
    const CClosure *cl = clCvalue(&fCopy);
    if (cl->f == zlua_fast_call_instance && cl->nupvalues >= 3 && ttislightuserdata(&cl->upvalue[2])) {
      ZLuaFastFrame frame;
      int handled;
      zlua_fast_enter_frame(L, &frame);
      handled = zlua_fast_invoke_indexer_set(L, pvalue(&cl->upvalue[2]), &objCopy, &keyCopy, &valCopy);
      zlua_fast_leave_frame(L, &frame);
      if (handled)
        return;
    }
  }
  {
    StkId func = L->top;
    setobj2s(L, func, &fCopy);
    setobj2s(L, func + 1, &objCopy);
    setobj2s(L, func + 2, &keyCopy);
    setobj2s(L, func + 3, &valCopy);
    L->top += 4;
    if (isLua(L->ci))
      luaD_call(L, func, 0);
    else
      luaD_callnoyield(L, func, 0);
  }
}

LUA_API void zlua_vm_array_get (lua_State *L, Table *mt, const TValue *obj,
                                const TValue *key, StkId res) {
  ptrdiff_t result = savestack(L, res);
  void *udata = getudatamem(uvalue(obj));
  lua_Integer outInt = 0;
  lua_Number outNum = 0;
  int outBool = 0;
  int rc = zlua_fast_array_get(L, udata, ivalue(key), &outInt, &outNum, &outBool);
  if (rc != 0) {
    res = restorestack(L, result);
    if (rc == 1) { setivalue(res, outInt); return; }
    if (rc == 2) { setfltvalue(res, outNum); return; }
    if (rc == 3) { setbvalue(res, outBool); return; }
    if (rc == 4) { setobjs2s(L, res, --L->top); return; }
  }
  {
    const TValue *fallback = luaH_getint(mt, 1);
    if (!ttisnil(fallback)) {
      zlua_vm_call_indexer_get(L, fallback, obj, key, restorestack(L, result));
      return;
    }
    luaG_runerror(L, "zlua: array index fallback missing");
  }
}

LUA_API void zlua_vm_array_set (lua_State *L, Table *mt, const TValue *obj,
                                const TValue *key, StkId val) {
  int valTag = 0;
  lua_Integer intVal = 0;
  lua_Number numVal = 0;
  int boolVal = 0;
  if (ttisinteger(val)) { valTag = 1; intVal = ivalue(val); }
  else if (ttisfloat(val)) { valTag = 2; numVal = fltvalue(val); }
  else if (ttisboolean(val)) { valTag = 3; boolVal = bvalue(val); }
  if (valTag != 0) {
    void *udata = getudatamem(uvalue(obj));
    if (zlua_fast_array_set(L, udata, ivalue(key), valTag, intVal, numVal, boolVal))
      return;
  }
  {
    const TValue *fallback = luaH_getint(mt, 2);
    if (!ttisnil(fallback)) {
      zlua_vm_call_indexer_set(L, fallback, obj, key, val);
      return;
    }
    luaG_runerror(L, "zlua: array newindex fallback missing");
  }
}

#endif /* ZLUA_FAST_METATABLE */
