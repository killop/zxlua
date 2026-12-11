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

#include "PrimitiveMarshal.h"

#include "ObjectMarshal.h"
#include "ObjectRegistry.h"
#include "StructMarshal.h"
#include "../LuaConsts.h"
#include "../utils/LuaException.h"
#include "../utils/MetadataUtil.h"

#include "vm/Class.h"
#include "vm/Object.h"
#include "vm/Runtime.h"

#include <cmath>
#include <cstdint>
#include <cstring>

namespace zlua
{
static Il2CppObject* TryGetUnwrappedUserDataObject(lua_State* L, int idx)
{
    if (lua_type(L, idx) != LUA_TUSERDATA)
        return nullptr;
    ZLuaObjectUserData* ud = ObjectRegistry::TryGetUserData(L, idx);
    if (ud == nullptr || ud->obj == nullptr)
        return nullptr;
    Il2CppObject* obj = ud->obj;
    if (MetadataUtil::IsXLuaRawObject(obj))
        return MetadataUtil::UnwrapXLuaRawObject(obj);
    return obj;
}

static bool TryReadBoxedNumeric(Il2CppObject* obj, int64_t* outI64, uint64_t* outU64, double* outF64, bool* outIsU64, bool* outIsF64)
{
    if (obj == nullptr || obj->klass == nullptr)
        return false;
    void* data = ZLuaObjectUnbox(obj);
    *outIsU64 = false;
    *outIsF64 = false;
    switch (obj->klass->byval_arg.type)
    {
    case IL2CPP_TYPE_I1: *outI64 = *static_cast<int8_t*>(data); return true;
    case IL2CPP_TYPE_U1: *outI64 = *static_cast<uint8_t*>(data); *outU64 = *static_cast<uint8_t*>(data); return true;
    case IL2CPP_TYPE_I2: *outI64 = *static_cast<int16_t*>(data); return true;
    case IL2CPP_TYPE_U2: *outI64 = *static_cast<uint16_t*>(data); *outU64 = *static_cast<uint16_t*>(data); return true;
    case IL2CPP_TYPE_CHAR: *outI64 = *static_cast<uint16_t*>(data); *outU64 = *static_cast<uint16_t*>(data); return true;
    case IL2CPP_TYPE_I4: *outI64 = *static_cast<int32_t*>(data); return true;
    case IL2CPP_TYPE_U4: *outI64 = *static_cast<uint32_t*>(data); *outU64 = *static_cast<uint32_t*>(data); return true;
    case IL2CPP_TYPE_I8: *outI64 = *static_cast<int64_t*>(data); return true;
    case IL2CPP_TYPE_U8: *outU64 = *static_cast<uint64_t*>(data); *outIsU64 = true; return true;
    case IL2CPP_TYPE_R4: *outF64 = *static_cast<float*>(data); *outIsF64 = true; return true;
    case IL2CPP_TYPE_R8: *outF64 = *static_cast<double*>(data); *outIsF64 = true; return true;
    case IL2CPP_TYPE_VALUETYPE:
        if (MetadataUtil::IsSystemDecimalClass(obj->klass))
        {
            const MethodInfo* toDouble = MetadataUtil::GetDecimalToDouble();
            if (toDouble != nullptr)
            {
                if (!toDouble->klass->cctor_finished_or_no_cctor)
                    il2cpp::vm::Runtime::ClassInit(toDouble->klass);
                ZLuaEnsureInvokable(toDouble);
                void* params[1] = { data };
                double dv = 0.0;
                toDouble->invoker_method(toDouble->methodPointer, toDouble, nullptr, params, &dv);
                *outF64 = dv;
                *outIsF64 = true;
                return true;
            }
        }
        return false;
    default: return false;
    }
}

NORETURN IL2CPP_NO_INLINE void PrimitiveMarshal::ThrowTypeMismatch(int idx, const char* expectedName)
{
    LuaException::ThrowFormat("zlua argument mismatch: expected %s at index %d", expectedName, idx);
}

NORETURN IL2CPP_NO_INLINE void PrimitiveMarshal::ThrowIntegerOutOfRange(
    int idx, int64_t value, int64_t minV, int64_t maxV, const char* typeName)
{
    LuaException::ThrowFormat(
        "zlua argument mismatch: integer %lld out of %s range [%lld, %lld] at index %d",
        static_cast<long long>(value),
        typeName,
        static_cast<long long>(minV),
        static_cast<long long>(maxV),
        idx);
}

NORETURN IL2CPP_NO_INLINE void PrimitiveMarshal::ThrowNumberOutOfRange(int idx, double value, const char* typeName)
{
    LuaException::ThrowFormat(
        "zlua argument mismatch: number %g out of %s range at index %d",
        value,
        typeName,
        idx);
}

IL2CPP_NO_INLINE bool PrimitiveMarshal::PopBoolSlow(lua_State* L, int idx)
{
    Il2CppObject* obj = TryGetUnwrappedUserDataObject(L, idx);
    if (obj != nullptr && obj->klass == il2cpp_defaults.boolean_class)
        return *static_cast<uint8_t*>(ZLuaObjectUnbox(obj)) != 0;
    ThrowTypeMismatch(idx, "boolean");
}

IL2CPP_NO_INLINE int64_t PrimitiveMarshal::PopInt64Slow(lua_State* L, int idx, const char* typeName)
{
    Il2CppObject* obj = TryGetUnwrappedUserDataObject(L, idx);
    int64_t i64 = 0;
    uint64_t u64 = 0;
    double f64 = 0.0;
    bool isU64 = false;
    bool isF64 = false;
    if (TryReadBoxedNumeric(obj, &i64, &u64, &f64, &isU64, &isF64))
    {
        if (isU64)
        {
            if (u64 > static_cast<uint64_t>(INT64_MAX))
                ThrowNumberOutOfRange(idx, static_cast<double>(u64), typeName);
            return static_cast<int64_t>(u64);
        }
        if (isF64)
        {
            if (!std::isfinite(f64) || f64 < -9223372036854775808.0 || f64 >= 9223372036854775808.0)
                ThrowNumberOutOfRange(idx, f64, typeName);
            return static_cast<int64_t>(f64);
        }
        return i64;
    }
    ThrowTypeMismatch(idx, "number");
}

IL2CPP_NO_INLINE double PrimitiveMarshal::PopDoubleSlow(lua_State* L, int idx)
{
    Il2CppObject* obj = TryGetUnwrappedUserDataObject(L, idx);
    int64_t i64 = 0;
    uint64_t u64 = 0;
    double f64 = 0.0;
    bool isU64 = false;
    bool isF64 = false;
    if (TryReadBoxedNumeric(obj, &i64, &u64, &f64, &isU64, &isF64))
    {
        if (isF64) return f64;
        if (isU64) return static_cast<double>(u64);
        return static_cast<double>(i64);
    }
    ThrowTypeMismatch(idx, "number");
}

template<typename Integer>
static void PushCachedBoxedInteger(lua_State* L, Integer value, Il2CppClass* klass)
{
    if (ZLUA_UNLIKELY(!lua_checkstack(L, 8)))
        LuaException::Throw("zlua: Lua stack overflow in PushCachedBoxedInteger");
    // Each integer type has a private weak-value table in this Lua state's registry.
    static char registryKey;
    lua_pushlightuserdata(L, &registryKey);
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (lua_isnil(L, -1))
    {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_newtable(L);
        lua_pushstring(L, LuaConsts::WeakModeValue);
        lua_setfield(L, -2, LuaConsts::MetaMode);
        lua_setmetatable(L, -2);
        lua_pushlightuserdata(L, &registryKey);
        lua_pushvalue(L, -2);
        lua_rawset(L, LUA_REGISTRYINDEX);
    }

    // Using the full object representation avoids rounding adjacent keys to the same Lua number.
    const char* bytes = reinterpret_cast<const char*>(&value);
    lua_pushlstring(L, bytes, sizeof(value));
    lua_rawget(L, -2);
    ZLuaObjectUserData* cached = ObjectRegistry::TryGetUserData(L, -1);
    if (cached == nullptr || cached->obj == nullptr || cached->viewKlass != klass)
    {
        lua_pop(L, 1);
        ObjectMarshal::Push(L, il2cpp::vm::Object::Box(klass, &value), klass);
        lua_pushlstring(L, bytes, sizeof(value));
        lua_pushvalue(L, -2);
        lua_rawset(L, -4);
    }
    lua_remove(L, -2);
}

IL2CPP_NO_INLINE void PrimitiveMarshal::PushBoxedInt64(lua_State* L, int64_t v)
{
    PushCachedBoxedInteger(L, v, il2cpp_defaults.int64_class);
}

IL2CPP_NO_INLINE void PrimitiveMarshal::PushBoxedUInt64(lua_State* L, uint64_t v)
{
    PushCachedBoxedInteger(L, v, il2cpp_defaults.uint64_class);
}

uint64_t PrimitiveMarshal::PopUInt64(lua_State* L, int idx)
{
    if (ZLUA_UNLIKELY(lua_type(L, idx) != LUA_TNUMBER))
    {
        Il2CppObject* obj = TryGetUnwrappedUserDataObject(L, idx);
        int64_t i64 = 0;
        uint64_t u64 = 0;
        double f64 = 0.0;
        bool isU64 = false;
        bool isF64 = false;
        if (TryReadBoxedNumeric(obj, &i64, &u64, &f64, &isU64, &isF64))
        {
            if (isU64) return u64;
            if (isF64)
            {
                if (!std::isfinite(f64) || f64 < 0.0 || f64 >= 18446744073709551616.0)
                    ThrowNumberOutOfRange(idx, f64, "System.UInt64");
                return static_cast<uint64_t>(f64);
            }
            return static_cast<uint64_t>(i64);
        }
        ThrowTypeMismatch(idx, "number");
    }
    uint64_t value = 0;
    if (ZLUA_UNLIKELY(!zlua_try_to_uint64(L, idx, &value)))
        ThrowNumberOutOfRange(idx, static_cast<double>(lua_tonumber(L, idx)), "System.UInt64");
    return value;
}

void* PrimitiveMarshal::PopPointer(lua_State* L, int idx)
{
    int type = lua_type(L, idx);
    if (type == LUA_TLIGHTUSERDATA)
    {
        return lua_touserdata(L, idx);
    }
    if (type == LUA_TNIL)
    {
        return nullptr;
    }
    LuaException::ThrowFormat("zlua argument mismatch: expected lightuserdata or nil for pointer at index %d", idx);
    return nullptr;
}

void PrimitiveMarshal::PushDecimal(lua_State* L, const void* decAddr)
{
    const MethodInfo* toDouble = MetadataUtil::GetDecimalToDouble();
    if (ZLUA_UNLIKELY(toDouble == nullptr))
        LuaException::Throw("zlua: System.Decimal.ToDouble metadata not available");
    if (!toDouble->klass->cctor_finished_or_no_cctor)
        il2cpp::vm::Runtime::ClassInit(toDouble->klass);
    ZLuaEnsureInvokable(toDouble);
    void* params[1] = { const_cast<void*>(decAddr) };
    double dv = 0.0;
    toDouble->invoker_method(toDouble->methodPointer, toDouble, nullptr, params, &dv);
    lua_pushnumber(L, static_cast<lua_Number>(dv));
}

static void ConstructDecimalFromDouble(int idx, double value, void* outDecAddr)
{
    if (!std::isfinite(value))
        PrimitiveMarshal::ThrowNumberOutOfRange(idx, value, "System.Decimal");
    Il2CppClass* decKlass = MetadataUtil::GetDecimalClass();
    const MethodInfo* ctor = MetadataUtil::GetDecimalCtorDouble();
    if (ZLUA_UNLIKELY(decKlass == nullptr || ctor == nullptr))
        LuaException::Throw("zlua: System.Decimal(double) constructor metadata not available");
    std::memset(outDecAddr, 0, static_cast<size_t>(MetadataUtil::GetInstanceSizeWithoutHeader(decKlass)));
    void* params[1] = { &value };
    Il2CppException* exc = nullptr;
    il2cpp::vm::Runtime::Invoke(ctor, outDecAddr, params, &exc);
    if (exc != nullptr)
        LuaException::Throw(exc);
}

static bool TryConstructDecimalDirectlyFromUInt64(Il2CppClass* decKlass, uint64_t absValue, bool isNegative, void* outDecAddr)
{
    if (decKlass == nullptr || outDecAddr == nullptr)
        return false;

    static const Il2CppClass* s_cachedKlass = nullptr;
    static int32_t s_flagsOff = -1;
    static int32_t s_loOff = -1;
    static int32_t s_midOff = -1;
    if (s_cachedKlass != decKlass)
    {
        MetadataUtil::EnsureFields(decKlass);
        auto findOff = [decKlass](const char* a, const char* b) -> int32_t
        {
            const FieldInfo* f = il2cpp::vm::Class::GetFieldFromName(decKlass, a);
            if (f == nullptr && b != nullptr)
                f = il2cpp::vm::Class::GetFieldFromName(decKlass, b);
            if (f == nullptr || f->offset < static_cast<int32_t>(sizeof(Il2CppObject)))
                return -1;
            return f->offset - static_cast<int32_t>(sizeof(Il2CppObject));
        };
        s_flagsOff = findOff("flags", "_flags");
        s_loOff = findOff("lo", "_lo");
        s_midOff = findOff("mid", "_mid");
        s_cachedKlass = decKlass;
    }

    if (s_flagsOff < 0 || s_loOff < 0 || s_midOff < 0)
        return false;

    const size_t decSize = static_cast<size_t>(MetadataUtil::GetInstanceSizeWithoutHeader(decKlass));
    if (static_cast<size_t>(s_flagsOff) + sizeof(uint32_t) > decSize
        || static_cast<size_t>(s_loOff) + sizeof(uint32_t) > decSize
        || static_cast<size_t>(s_midOff) + sizeof(uint32_t) > decSize)
        return false;

    std::memset(outDecAddr, 0, decSize);
    auto* bytes = reinterpret_cast<uint8_t*>(outDecAddr);
    const uint32_t flagsVal = (isNegative && absValue != 0) ? 0x80000000u : 0u;
    const uint32_t loVal = static_cast<uint32_t>(absValue & 0xFFFFFFFFULL);
    const uint32_t midVal = static_cast<uint32_t>(absValue >> 32);
    std::memcpy(bytes + s_flagsOff, &flagsVal, sizeof(uint32_t));
    std::memcpy(bytes + s_loOff, &loVal, sizeof(uint32_t));
    std::memcpy(bytes + s_midOff, &midVal, sizeof(uint32_t));
    return true;
}

static void ConstructDecimalFromInt64(int64_t value, void* outDecAddr)
{
    Il2CppClass* decKlass = MetadataUtil::GetDecimalClass();
    const MethodInfo* ctor = MetadataUtil::GetDecimalCtorInt64();
    if (ZLUA_LIKELY(decKlass != nullptr && ctor != nullptr))
    {
        std::memset(outDecAddr, 0, static_cast<size_t>(MetadataUtil::GetInstanceSizeWithoutHeader(decKlass)));
        void* params[1] = { &value };
        Il2CppException* exc = nullptr;
        il2cpp::vm::Runtime::Invoke(ctor, outDecAddr, params, &exc);
        if (exc != nullptr)
            LuaException::Throw(exc);
        return;
    }
    const bool neg = value < 0;
    const uint64_t absVal = neg
        ? (static_cast<uint64_t>(-(value + 1)) + 1ULL)
        : static_cast<uint64_t>(value);
    if (TryConstructDecimalDirectlyFromUInt64(decKlass, absVal, neg, outDecAddr))
        return;
    LuaException::Throw("zlua: System.Decimal(Int64) constructor and field metadata not available");
}

static void ConstructDecimalFromUInt64(uint64_t value, void* outDecAddr)
{
    Il2CppClass* decKlass = MetadataUtil::GetDecimalClass();
    const MethodInfo* ctor = MetadataUtil::GetDecimalCtorUInt64();
    if (ZLUA_LIKELY(decKlass != nullptr && ctor != nullptr))
    {
        std::memset(outDecAddr, 0, static_cast<size_t>(MetadataUtil::GetInstanceSizeWithoutHeader(decKlass)));
        void* params[1] = { &value };
        Il2CppException* exc = nullptr;
        il2cpp::vm::Runtime::Invoke(ctor, outDecAddr, params, &exc);
        if (exc != nullptr)
            LuaException::Throw(exc);
        return;
    }
    if (TryConstructDecimalDirectlyFromUInt64(decKlass, value, false, outDecAddr))
        return;
    LuaException::Throw("zlua: System.Decimal(UInt64) constructor and field metadata not available");
}

bool PrimitiveMarshal::CanConvertBoxedNumberToDecimal(lua_State* L, int idx)
{
    ZLuaObjectUserData* ud = ObjectRegistry::TryGetUserData(L, idx);
    // Only the declared numeric view participates in numeric overload resolution.
    if (ud == nullptr || ud->obj == nullptr || ud->viewKlass != ud->obj->klass
        || !il2cpp::vm::Class::IsValuetype(ud->viewKlass) || ud->viewKlass->byval_arg.type == IL2CPP_TYPE_VALUETYPE)
        return false;

    int64_t i64 = 0;
    uint64_t u64 = 0;
    double f64 = 0.0;
    bool isU64 = false;
    bool isF64 = false;
    return TryReadBoxedNumeric(ud->obj, &i64, &u64, &f64, &isU64, &isF64)
        && (!isF64 || std::isfinite(f64));
}

void PrimitiveMarshal::PopDecimal(lua_State* L, int idx, void* outDecAddr)
{
    const int luaType = lua_type(L, idx);
    if (ZLUA_LIKELY(luaType == LUA_TNUMBER))
    {
#if !ZLUA_USE_LUAJIT && (ZLUA_LUA_API_FAMILY >= 503)
        if (lua_isinteger(L, idx))
        {
            ConstructDecimalFromInt64(zlua_to_int64(L, idx), outDecAddr);
            return;
        }
#endif
        ConstructDecimalFromDouble(idx, static_cast<double>(lua_tonumber(L, idx)), outDecAddr);
        return;
    }

    Il2CppClass* decKlass = MetadataUtil::GetDecimalClass();
    if (luaType == LUA_TUSERDATA && decKlass != nullptr)
    {
        const size_t decSize = static_cast<size_t>(MetadataUtil::GetInstanceSizeWithoutHeader(decKlass));
        ByValUserDataHeader* byVal = StructMarshal::GetByValHeader(L, idx);
        if (byVal != nullptr && byVal->klass == decKlass)
        {
            std::memcpy(outDecAddr, byVal->Payload(), decSize);
            return;
        }
        Il2CppObject* obj = TryGetUnwrappedUserDataObject(L, idx);
        if (obj != nullptr && obj->klass == decKlass)
        {
            std::memcpy(outDecAddr, ZLuaObjectUnbox(obj), decSize);
            return;
        }
        int64_t i64 = 0;
        uint64_t u64 = 0;
        double f64 = 0.0;
        bool isU64 = false;
        bool isF64 = false;
        if (TryReadBoxedNumeric(obj, &i64, &u64, &f64, &isU64, &isF64))
        {
            if (isF64)
                ConstructDecimalFromDouble(idx, f64, outDecAddr);
            else if (isU64)
                ConstructDecimalFromUInt64(u64, outDecAddr);
            else
                ConstructDecimalFromInt64(i64, outDecAddr);
            return;
        }
    }

    ThrowTypeMismatch(idx, "System.Decimal");
}
} // namespace zlua
