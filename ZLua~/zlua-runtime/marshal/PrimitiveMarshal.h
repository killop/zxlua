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

#include "../ZLuaCommon.h"

#include <cstdint>

#if ZLUA_FAST_METATABLE
extern "C"
{
#include "lua/zlua_fastmt.h"
}
#endif

struct Il2CppType;

namespace zlua
{
class PrimitiveMarshal
{
  public:
    NORETURN IL2CPP_NO_INLINE static void ThrowTypeMismatch(int idx, const char* expectedName);
    NORETURN IL2CPP_NO_INLINE static void ThrowIntegerOutOfRange(
        int idx, int64_t value, int64_t minV, int64_t maxV, const char* typeName);
    NORETURN IL2CPP_NO_INLINE static void ThrowNumberOutOfRange(int idx, double value, const char* typeName);

    IL2CPP_NO_INLINE static bool PopBoolSlow(lua_State* L, int idx);
    IL2CPP_NO_INLINE static int64_t PopInt64Slow(lua_State* L, int idx, const char* typeName);
    IL2CPP_NO_INLINE static double PopDoubleSlow(lua_State* L, int idx);
    IL2CPP_NO_INLINE static void PushBoxedInt64(lua_State* L, int64_t v);
    IL2CPP_NO_INLINE static void PushBoxedUInt64(lua_State* L, uint64_t v);

    static inline int64_t PopCheckedInt64(lua_State* L, int idx, const char* typeName)
    {
        if (ZLUA_UNLIKELY(lua_type(L, idx) != LUA_TNUMBER))
            return PopInt64Slow(L, idx, typeName);
        int64_t value = 0;
        if (ZLUA_UNLIKELY(!zlua_try_to_int64(L, idx, &value)))
            ThrowNumberOutOfRange(idx, static_cast<double>(lua_tonumber(L, idx)), typeName);
        return value;
    }

    static inline void ExpectLuaType(lua_State* L, int idx, int expectedType, const char* expectedName)
    {
        if (ZLUA_UNLIKELY(lua_type(L, idx) != expectedType))
            ThrowTypeMismatch(idx, expectedName);
    }

    static inline void PushBool(lua_State* L, bool v)
    {
        lua_pushboolean(L, v ? 1 : 0);
    }

    static inline bool PopBool(lua_State* L, int idx)
    {
        if (ZLUA_UNLIKELY(lua_type(L, idx) != LUA_TBOOLEAN))
            return PopBoolSlow(L, idx);
        return lua_toboolean(L, idx) != 0;
    }

    static inline void PushInt8(lua_State* L, int8_t v)
    {
        lua_pushinteger(L, (lua_Integer)v);
    }

    static inline int8_t PopInt8(lua_State* L, int idx)
    {
        const int64_t value = PopCheckedInt64(L, idx, "System.SByte");
        if (ZLUA_UNLIKELY(value < INT8_MIN || value > INT8_MAX))
            ThrowIntegerOutOfRange(idx, value, INT8_MIN, INT8_MAX, "System.SByte");
        return static_cast<int8_t>(value);
    }

    static inline void PushUInt8(lua_State* L, uint8_t v)
    {
        lua_pushinteger(L, (lua_Integer)v);
    }

    static inline uint8_t PopUInt8(lua_State* L, int idx)
    {
        const int64_t value = PopCheckedInt64(L, idx, "System.Byte");
        if (ZLUA_UNLIKELY(value < 0 || value > static_cast<int64_t>(UINT8_MAX)))
            ThrowIntegerOutOfRange(idx, value, 0, UINT8_MAX, "System.Byte");
        return static_cast<uint8_t>(value);
    }

    static inline void PushInt16(lua_State* L, int16_t v)
    {
        lua_pushinteger(L, (lua_Integer)v);
    }

    static inline int16_t PopInt16(lua_State* L, int idx)
    {
        const int64_t value = PopCheckedInt64(L, idx, "System.Int16");
        if (ZLUA_UNLIKELY(value < INT16_MIN || value > INT16_MAX))
            ThrowIntegerOutOfRange(idx, value, INT16_MIN, INT16_MAX, "System.Int16");
        return static_cast<int16_t>(value);
    }

    static inline void PushUInt16(lua_State* L, uint16_t v)
    {
        lua_pushinteger(L, (lua_Integer)v);
    }

    static inline uint16_t PopUInt16(lua_State* L, int idx)
    {
        const int64_t value = PopCheckedInt64(L, idx, "System.UInt16");
        if (ZLUA_UNLIKELY(value < 0 || value > static_cast<int64_t>(UINT16_MAX)))
            ThrowIntegerOutOfRange(idx, value, 0, UINT16_MAX, "System.UInt16");
        return static_cast<uint16_t>(value);
    }

    static inline void PushInt32(lua_State* L, int32_t v)
    {
        lua_pushinteger(L, v);
    }

    static inline int32_t PopInt32(lua_State* L, int idx)
    {
#if defined(ZLUA_FASTMT_V2)
        int32_t fastVal;
        if (ZLUA_LIKELY(zlua_fast_pop_i32(L, idx, &fastVal)))
            return fastVal;
#endif
        const int64_t value = PopCheckedInt64(L, idx, "System.Int32");
        if (ZLUA_UNLIKELY(value < INT32_MIN || value > INT32_MAX))
            ThrowIntegerOutOfRange(idx, value, INT32_MIN, INT32_MAX, "System.Int32");
        return static_cast<int32_t>(value);
    }

    static inline void PushInt64(lua_State* L, int64_t v)
    {
#if !ZLUA_USE_LUAJIT && (ZLUA_LUA_API_FAMILY >= 503)
        lua_pushinteger(L, static_cast<lua_Integer>(v));
#else
        if (v >= -9007199254740992LL && v <= 9007199254740992LL)
            lua_pushnumber(L, static_cast<lua_Number>(v));
        else
            PushBoxedInt64(L, v);
#endif
    }

    static inline int64_t PopInt64(lua_State* L, int idx)
    {
#if defined(ZLUA_FASTMT_V2)
        int64_t fastVal;
        if (ZLUA_LIKELY(zlua_fast_pop_i64(L, idx, &fastVal)))
            return fastVal;
#endif
        return PopCheckedInt64(L, idx, "System.Int64");
    }

    static inline void PushUInt32(lua_State* L, uint32_t v)
    {
        lua_pushinteger(L, (lua_Integer)v);
    }

    static inline uint32_t PopUInt32(lua_State* L, int idx)
    {
        const int64_t value = PopCheckedInt64(L, idx, "System.UInt32");
        if (ZLUA_UNLIKELY(value < 0 || value > static_cast<int64_t>(UINT32_MAX)))
            ThrowIntegerOutOfRange(idx, value, 0, static_cast<int64_t>(UINT32_MAX), "System.UInt32");
        return static_cast<uint32_t>(value);
    }

    static inline void PushUInt64(lua_State* L, uint64_t v)
    {
#if !ZLUA_USE_LUAJIT && (ZLUA_LUA_API_FAMILY >= 503)
        lua_pushinteger(L, static_cast<lua_Integer>(v));
#else
        if (v <= 9007199254740992ULL)
            lua_pushnumber(L, static_cast<lua_Number>(v));
        else
            PushBoxedUInt64(L, v);
#endif
    }

    static uint64_t PopUInt64(lua_State* L, int idx);

    static inline void PushFloat(lua_State* L, float v)
    {
        lua_pushnumber(L, v);
    }

    static inline float PopFloat(lua_State* L, int idx)
    {
#if defined(ZLUA_FASTMT_V2)
        double fastVal;
        if (ZLUA_LIKELY(zlua_fast_pop_f64(L, idx, &fastVal)))
            return static_cast<float>(fastVal);
#endif
        if (ZLUA_UNLIKELY(lua_type(L, idx) != LUA_TNUMBER))
            return static_cast<float>(PopDoubleSlow(L, idx));
        return (float)lua_tonumber(L, idx);
    }

    static inline void PushDouble(lua_State* L, double v)
    {
        lua_pushnumber(L, v);
    }

    static inline double PopDouble(lua_State* L, int idx)
    {
#if defined(ZLUA_FASTMT_V2)
        double fastVal;
        if (ZLUA_LIKELY(zlua_fast_pop_f64(L, idx, &fastVal)))
            return fastVal;
#endif
        if (ZLUA_UNLIKELY(lua_type(L, idx) != LUA_TNUMBER))
            return PopDoubleSlow(L, idx);
        return lua_tonumber(L, idx);
    }

    static inline void PushIntPtr(lua_State* L, intptr_t v)
    {
        PushInt64(L, static_cast<int64_t>(v));
    }

    static inline intptr_t PopIntPtr(lua_State* L, int idx)
    {
        const int64_t value = PopCheckedInt64(L, idx, "System.IntPtr");
        if (ZLUA_UNLIKELY(value < static_cast<int64_t>(INTPTR_MIN) || value > static_cast<int64_t>(INTPTR_MAX)))
            ThrowIntegerOutOfRange(idx, value, static_cast<int64_t>(INTPTR_MIN), static_cast<int64_t>(INTPTR_MAX), "System.IntPtr");
        return static_cast<intptr_t>(value);
    }

    static inline void PushUIntPtr(lua_State* L, uintptr_t v)
    {
        PushUInt64(L, static_cast<uint64_t>(v));
    }

    static inline uintptr_t PopUIntPtr(lua_State* L, int idx)
    {
        const uint64_t value = PopUInt64(L, idx);
        if (ZLUA_UNLIKELY(value > static_cast<uint64_t>(UINTPTR_MAX)))
            ThrowNumberOutOfRange(idx, static_cast<double>(value), "System.UIntPtr");
        return static_cast<uintptr_t>(value);
    }

    static inline void PushPointer(lua_State* L, void* p)
    {
        lua_pushlightuserdata(L, p);
    }

    static void* PopPointer(lua_State* L, int idx);

    static void PushDecimal(lua_State* L, const void* decAddr);
    static bool CanConvertBoxedNumberToDecimal(lua_State* L, int idx);
    static void PopDecimal(lua_State* L, int idx, void* outDecAddr);
};
} // namespace zlua
