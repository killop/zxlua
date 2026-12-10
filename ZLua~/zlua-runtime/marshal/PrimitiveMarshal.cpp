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

#include "../utils/LuaException.h"

#include <cstdint>

namespace zlua
{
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

uint64_t PrimitiveMarshal::PopUInt64(lua_State* L, int idx)
{
    ExpectLuaType(L, idx, LUA_TNUMBER, "number");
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
} // namespace zlua
