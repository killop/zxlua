// Copyright 2026 Code Philosophy
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#pragma once

#include <climits>

#include "../ZLuaCommon.h"

namespace zlua
{
enum class LuaMarshalType : uint8_t
{
    Default = 0,
    UserData,
    Bytes,
    OpaqueValue,
    UnpackedValues,
    Table,
    /// Return-only: ByObj UserData with viewKlass = runtime actual type (not declared type).
    ActualTypeUserData,
};

enum class MetaTableKind : uint8_t
{
    ReferenceByObj,
    StructByObj,
    StructByVal,
    Static,
};

struct MarshalMetaInfo;
/// needsWriteBarrierOnWriteReference: destination is a GC-tracked slot (not stack/alloca).
/// Distinct from MarshalMetaInfo::needsWriteBarrier (type itself embeds managed refs).
typedef void (*FnMarshalLua2Cs)(lua_State* L, int valueIdx, void* address, bool needsWriteBarrierOnWriteReference, const MarshalMetaInfo* ctx);
typedef void (*FnMarshalCs2Lua)(lua_State* L, void* address, const MarshalMetaInfo* ctx);

/// Pre-resolved Table / UnpackedValues member (no name lookup on hot path).
struct CompositeMember
{
    const char* clrName;
    union
    {
        const FieldInfo* field;
        const PropertyInfo* property;
    };
    const MarshalMetaInfo* memberMeta;
    /// Offset into valuetype payload (excludes Il2CppObject header). Valid when isField.
    int32_t fieldOffset;
    bool optional;
    bool isField;
};

struct MarshalMetaInfo
{
    FnMarshalLua2Cs lua2csWriter;
    FnMarshalCs2Lua cs2luaWriter;
    const Il2CppType* type;
    Il2CppClass* typeKlass; // declared type for marshal facade (class/interface/object/array/struct/...)
    const CompositeMember* members;
    int32_t size;
    int luaByValRefIndex;
    int luaByObjRefIndex;
    /// Matches MarshalMeta metatable-ref epoch when luaBy*RefIndex are valid for the current lua_State.
    int luaMetatableRefEpoch;
    /// Cached ZLuaVM inline Vec2/Vec3 fullTt (>0 = tag, -1 = ineligible, 0 = unchecked; invalidated with epoch).
    int luaInlineVecTag;
    uint16_t stackSlots; // Default/Table/... = 1; UnpackedValues = memberCount
    uint16_t memberCount;
    bool passByValue;
    /// Precomputed: writing this type into GC-tracked memory needs a write barrier.
    /// Reference types always; valuetypes only when they embed references.
    /// Callers still pass false when the destination is stack / alloca.
    bool needsWriteBarrier;
    LuaMarshalType marshalType;
};

struct FieldMarshalCtx
{
    const FieldInfo* field;
    const MarshalMetaInfo* meta;

    union
    {
        void* staticAddress;
        int32_t instanceOffsetIncludingHeader;
    };
    bool isReadOnly;
};

struct PropertyMarshalCtx;

typedef void (*FnPropertyGetter)(lua_State* L, void* target, const MethodInfo* method, const PropertyMarshalCtx* ctx);
typedef void (*FnPropertySetter)(lua_State* L, void* target, int valueIdx, const MethodInfo* method, const PropertyMarshalCtx* ctx);

struct PropertyMarshalCtx
{
    // MetaTableKind kind;
    const PropertyInfo* property;
    Il2CppClass* valueTypeKlass;
    FnPropertyGetter getter;
    FnPropertySetter setter;
    const MarshalMetaInfo* meta;
    /* Precomputed: true when accessor is effectively sealed (non-virtual, method final, or klass sealed). */
    bool getterSealed;
    bool setterSealed;
};

struct MethodMarshalCtx;

typedef int (*FnLua2CsInvoker)(lua_State* L, void* target, int argStart, const MethodInfo* method, const MethodMarshalCtx* ctx);

typedef void* (*FnResolveMethodThis)(lua_State*, int);

/// Side data for methods with trailing C# default parameters. Absent methods keep MethodMarshalCtx.defaults == nullptr.
/// Dense trailing region only: slots[i] corresponds to CLR param (firstDefaultParamIndex + i).
struct MethodDefaultArgs
{
    void** defaultValueSlots;          // [defaultParamCount] valuetype native buffers
    Il2CppObject** defaultObjectSlots; // [defaultParamCount]; nullptr if no reference defaults
    int32_t minLuaArity;
    uint8_t firstDefaultParamIndex;
    uint8_t defaultParamCount; // parameters_count - firstDefaultParamIndex
};

enum class FastCallSig : uint8_t
{
    None = 0,
    Static_Void_RetVoid,
    Static_I4_RetI4,
    Static_I4_I4_RetI4,
    Static_F4_F4_RetF4,
    Static_F8_F8_RetF8,
    Static_F2_F2_RetF2,
    Static_F3_F3_RetF3,
    Static_F4S_F4S_RetF4S,
    InstRef_Void_RetVoid,
    InstRef_Void_RetI4,
    InstRef_I4_RetVoid,
    InstRef_I4_RetI4,
    InstRef_I4_I4_RetI4,
    InstRef_I4_I4_RetVoid,
    InstRef_Obj_RetI4,
    InstRef_Obj_RetVoid,
    InstRef_Str_RetI4,
    InstRef_Str_I4_RetVoid,
    InstRef_F2_RetF2,
    InstRef_F3_RetF3,
    InstRef_F4S_RetF4S,
};

struct MethodMarshalCtx
{
    const MethodInfo* method;
    FnResolveMethodThis resolveThis;
    FnLua2CsInvoker lua2CsInvoker;
    const MarshalMetaInfo** paramsMeta; // exclude this
    const MarshalMetaInfo* retMeta;
    const MethodDefaultArgs* defaults; // nullptr when method has no optional defaults
    int32_t luaArity;                  // Σ paramsMeta[i]->stackSlots treating params as 1 slot (extension: from param 1)
    int32_t minLuaArity;               // Precomputed minimum Lua argument count (avoids defaults/params check on hot path)
    /* CLR param index of params T[], or -1. Bind-time only; hot path never re-queries attributes. */
    int32_t paramsParamIndex;
    /* Number of CLR `out` parameters (excluding extension `this`), for trailing xLua out placeholders. */
    uint8_t outParamCount;
    /* Bind-time precomputed byref layout (eliminates per-call custom-attribute metadata lookups). */
    uint64_t outParamMask;        // bit i set iff param i (i < 64) is C# `out`
    uint64_t byRefOutParamMask;   // bit i set iff param i (i < 64) pushes back after Invoke (`out` or non-`in` `ref`, excluding ext `this` & explicit OpaqueValue)
    uint16_t outPushTotalSlots;   // precomputed return + out slot count for pure-`out` fast path (!hasRefParam)
    bool hasRefParam;             // true iff any parameter is `ref`/`in` (byref && !out)
    bool byVal;
    /* Precomputed: true when method is effectively sealed (non-virtual, method final, klass sealed, or byVal). */
    bool sealed;
    /* C# extension method bound as instance (static-as-instance). Set once at Bind. */
    bool isExtension;
    /* True iff every parameter and return value uses LuaMarshalType::Default with stackSlots == 1. */
    bool allDefaultMarshal;
    /* V3 direct VM call fast-path metadata (bind-time precomputed). */
    FastCallSig fastSig;
    Il2CppMethodPointer fastFn;
    Il2CppClass* fastArg0Klass;
    Il2CppClass* fastArg1Klass;
    Il2CppClass* fastRetKlass;
    uint16_t fastRetSize;
};

static inline bool HasParamsArray(const MethodMarshalCtx* ctx)
{
    return ctx->paramsParamIndex >= 0;
}

/// Stack slots pushed for one <c>out</c> after Invoke (arity uses stackSlots==0).
static inline int OutPushSlotCount(const MarshalMetaInfo* paramMeta)
{
    if (paramMeta->marshalType == LuaMarshalType::UnpackedValues)
        return paramMeta->memberCount > 0 ? paramMeta->memberCount : 1;
    return 1;
}

static inline int32_t GetMaxLuaArity(const MethodMarshalCtx* ctx)
{
    return HasParamsArray(ctx) ? INT32_MAX : (ctx->luaArity + static_cast<int32_t>(ctx->outParamCount));
}

static inline int32_t GetMinLuaArity(const MethodMarshalCtx* ctx)
{
    return ctx->minLuaArity;
}

static inline bool HasOptionalDefaults(const MethodMarshalCtx* ctx)
{
    return ctx->defaults != nullptr;
}

static inline bool ParamHasCachedDefault(const MethodMarshalCtx* ctx, uint8_t paramIndex)
{
    return ctx->defaults != nullptr && paramIndex >= ctx->defaults->firstDefaultParamIndex;
}

static inline uint8_t DefaultSlotIndex(const MethodDefaultArgs* defaults, uint8_t paramIndex)
{
    IL2CPP_ASSERT(defaults != nullptr && paramIndex >= defaults->firstDefaultParamIndex);
    return static_cast<uint8_t>(paramIndex - defaults->firstDefaultParamIndex);
}

struct MethodGroup
{
    const MethodMarshalCtx** methods;
    size_t methodCount;
    // O(1) dispatch slots for strictly unambiguous 1-arg overload groups (nullptr = run full resolver).
    const MethodMarshalCtx* fastNumMethod;
    const MethodMarshalCtx* fastStrMethod;
    const MethodMarshalCtx* fastBoolMethod;
};

constexpr size_t kMaxSmallArgCount = 4;

struct MethodGroups
{
    const MethodGroup* smallArgCountMethodGroups[kMaxSmallArgCount + 1];
    const MethodMarshalCtx** largeArgCountMethods;
    size_t largeArgCountMethodCount;
};

enum class UserDataKind : uint8_t
{
    Unknown,
    ByObj,
    ByVal,
};

struct UserDataInfo
{
    UserDataKind kind;
    Il2CppClass* klass;
};

struct UserDataHeader
{
    UserDataKind kind;
    uint8_t magic0;
    uint8_t magic1;

    inline void Init(UserDataKind k)
    {
        kind = k;
        magic0 = 'Z';
        magic1 = 'L';
    }

    inline bool IsByObj() const
    {
        return kind == UserDataKind::ByObj && magic0 == 'Z' && magic1 == 'L';
    }

    inline bool IsByVal() const
    {
        return kind == UserDataKind::ByVal && magic0 == 'Z' && magic1 == 'L';
    }

    inline UserDataKind ValidatedKind() const
    {
        return (magic0 == 'Z' && magic1 == 'L') ? kind : UserDataKind::Unknown;
    }
};

struct ByValUserDataHeader;
uint8_t* GetPooledByValPayload(const ByValUserDataHeader* header);

struct ByValUserDataHeader
{
    UserDataHeader header;
    uint8_t pooled; // Occupies existing padding; klass offset and header size stay unchanged.
    Il2CppClass* klass;

    uint8_t* InlinePayload()
    {
        return reinterpret_cast<uint8_t*>(this + 1);
    }

    const uint8_t* InlinePayload() const
    {
        return reinterpret_cast<const uint8_t*>(this + 1);
    }

    uint8_t* Payload()
    {
        return pooled ? GetPooledByValPayload(this) : InlinePayload();
    }

    const uint8_t* Payload() const
    {
        return pooled ? GetPooledByValPayload(this) : InlinePayload();
    }
};
static_assert(sizeof(ByValUserDataHeader) == 2 * sizeof(void*), "ByVal header layout must stay unchanged");

struct ZLuaObjectUserData
{
    UserDataHeader header;
    uint32_t slotIndex;
    Il2CppObject* obj;
    Il2CppClass* viewKlass; // declared-type facade for IMT / cache key
};

// C# implicit conversion category for overload resolution (METHOD_OVERLOAD_SPEC §3.6).
enum class ConversionKind : uint8_t
{
    None = 0,
    Identity,
    ImplicitNumeric,
    ImplicitEnum,
    NullLiteral,
    ImplicitReference,
    ImplicitExtendedInteger,
    ImplicitBoxing,
    ImplicitArray,
    NotConvertible,
};

enum class MethodOverloadResolutionKind : uint8_t
{
    None = 0,
    BestMatch,
    Ambiguous,
};

struct MethodOverloadResolutionResult
{
    const MethodMarshalCtx* method;
    MethodOverloadResolutionKind kind;
};

struct LuaMethod : Il2CppObject
{
    uintptr_t domainId; // Matches managed LuaMethod._domainId (IntPtr).
    const MethodMarshalCtx* methodMarshalCtx;
    int32_t funcRef;
    int32_t disposed; // Matches managed LuaMethod._disposed (int, Interlocked).
    uintptr_t flags;  // Matches managed LuaMethod._flags (IntPtr); bit 0 = nil return yields default(T) for value types.
};

} // namespace zlua
