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

IL2CPP_NO_INLINE void PrimitiveMarshal::PushBoxedInt64(lua_State* L, int64_t v)
{
    Il2CppObject* boxed = il2cpp::vm::Object::Box(il2cpp_defaults.int64_class, &v);
    ObjectMarshal::Push(L, boxed, il2cpp_defaults.int64_class);
}

IL2CPP_NO_INLINE void PrimitiveMarshal::PushBoxedUInt64(lua_State* L, uint64_t v)
{
    Il2CppObject* boxed = il2cpp::vm::Object::Box(il2cpp_defaults.uint64_class, &v);
    ObjectMarshal::Push(L, boxed, il2cpp_defaults.uint64_class);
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

void PrimitiveMarshal::PopDecimal(lua_State* L, int idx, void* outDecAddr)
{
    const int luaType = lua_type(L, idx);
    if (ZLUA_LIKELY(luaType == LUA_TNUMBER))
    {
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
            double dv = isF64 ? f64 : (isU64 ? static_cast<double>(u64) : static_cast<double>(i64));
            ConstructDecimalFromDouble(idx, dv, outDecAddr);
            return;
        }
    }

    ThrowTypeMismatch(idx, "System.Decimal");
}
} // namespace zlua
