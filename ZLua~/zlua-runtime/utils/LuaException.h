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
#include "../marshal/StructRegistry.h"

namespace zlua
{
class LuaException : Il2CppObject
{
public:
    NORETURN static void Throw(const char* message);
    NORETURN static void Throw(const std::string& message);
    NORETURN static void ThrowFormat(const char* fmt, ...);
    NORETURN static void Throw(Il2CppException* e);
    static int CallLuaError(lua_State* L, Il2CppException* ex);
    static int CallLuaError(lua_State* L, Il2CppExceptionWrapper& e);
};

#define ZLUA_TRY_BEGIN()                                                                                                                                                           \
    Il2CppException* _zluaCaughtException = nullptr;                                                                                                                               \
    try                                                                                                                                                                            \
    {                                                                                                                                                                              \
        ::zlua::StructPayloadCallScope structPayloadCallScope;
#define ZLUA_TRY_END(L)                                                                                                                                                            \
    }                                                                                                                                                                              \
    catch (Il2CppExceptionWrapper & e)                                                                                                                                             \
    {                                                                                                                                                                              \
        _zluaCaughtException = e.ex;                                                                                                                                               \
    }                                                                                                                                                                              \
    return ::zlua::LuaException::CallLuaError((L), _zluaCaughtException);
} // namespace zlua
