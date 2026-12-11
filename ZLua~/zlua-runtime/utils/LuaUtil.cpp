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

#include <cmath>
#include <limits>
#include <string>

#include "LuaUtil.h"

#include "../lvm/LuaEnv.h"
#include "LuaException.h"
#include "LuaStackGuard.h"

#include "utils/StringUtils.h"
#include "vm/Type.h"

namespace zlua
{
int ProtectedLuaCall(lua_State* L, int nargs, int nresults, int errfunc)
{
    StructPayloadProtectedCallScope scope;
    return lua_pcall(L, nargs, nresults, errfunc);
}

int ProtectedLuaDoString(lua_State* L, const char* chunk)
{
    StructPayloadProtectedCallScope scope;
    const int status = luaL_loadstring(L, chunk);
    return status == LUA_OK ? lua_pcall(L, 0, LUA_MULTRET, 0) : status;
}

bool LuaUtil::IsStrictLuaInteger(lua_State* L, int index, lua_Integer& value)
{
    if (lua_isinteger(L, index))
    {
        value = lua_tointeger(L, index);
        return true;
    }
    if (lua_type(L, index) != LUA_TNUMBER)
        return false;

    const lua_Number number = lua_tonumber(L, index);
    if (!std::isfinite(number))
        return false;
    lua_Number intPart = 0.0;
    if (std::modf(number, &intPart) != 0.0)
        return false;
    const double minInt = static_cast<double>(std::numeric_limits<lua_Integer>::min());
    if (intPart < minInt || intPart >= -minInt)
        return false;

    value = static_cast<lua_Integer>(intPart);
    return true;
}

// int LuaUtil::PCallClosureRefAt(lua_State* L, int closureRef, const int* argStackIndices, int argCount, int resultCount)
// {
//     IL2CPP_ASSERT(closureRef != LUA_NOREF);

//     lua_rawgeti(L, LUA_REGISTRYINDEX, closureRef);
//     for (int i = 0; i < argCount; ++i)
//         lua_pushvalue(L, argStackIndices[i]);
//     if (lua_pcall(L, argCount, resultCount, 0) != LUA_OK)
//         return lua_error(L);
//     return resultCount;
// }

// Keep metamethod execution below a native protected-call boundary. This callback
// must not own C++ resources that a Lua longjmp could bypass on other backends.
static int ErrorObjectToString(lua_State* L)
{
    luaL_tolstring(L, 1, nullptr);
    return 1;
}

std::string LuaUtil::FormatErrorObject(lua_State* L, int index)
{
    index = lua_absindex(L, index);
    LuaStackGuard guard(L);
    lua_pushcfunction(L, ErrorObjectToString);
    lua_pushvalue(L, index);
    if (ProtectedLuaCall(L, 1, 1, 0) == LUA_OK)
    {
        size_t len = 0;
        const char* str = lua_tolstring(L, -1, &len);
        if (str != nullptr && len != 0)
            return std::string(str, len);
    }

    // Describe the original object without invoking its metamethod again, or
    // trying to stringify the secondary error object produced by the conversion.
    return std::string("lua pcall failed (error object is ") + luaL_typename(L, index) + ")";
}

void LuaUtil::ThrowPCallError(lua_State* L)
{
    LuaException::Throw(FormatErrorObject(L, -1));
}

void LuaUtil::ThrowPCallErrorAndPop(lua_State* L, int popCount)
{
    std::string msg = FormatErrorObject(L, -1);
    lua_pop(L, popCount);
    LuaException::Throw(msg);
}

static int ProtectedGetFieldTrampoline(lua_State* L)
{
    lua_gettable(L, 1);
    return 1;
}

int LuaUtil::ProtectedGetField(lua_State* L, int tableIndex, const char* key)
{
    const int absIdx = lua_absindex(L, tableIndex);
    if (ZLUA_UNLIKELY(!lua_checkstack(L, 4)))
        LuaException::Throw("zlua: Lua stack overflow");
    if (lua_istable(L, absIdx))
    {
        if (lua_getmetatable(L, absIdx) == 0)
        {
            lua_pushstring(L, key);
            lua_rawget(L, absIdx);
            return lua_type(L, -1);
        }
        lua_pop(L, 1);
    }
    lua_pushcfunction(L, ProtectedGetFieldTrampoline);
    lua_pushvalue(L, absIdx);
    lua_pushstring(L, key);
    if (ProtectedLuaCall(L, 2, 1, 0) != LUA_OK)
    {
        std::string err = FormatErrorObject(L, -1);
        lua_pop(L, 1);
        LuaException::Throw(err);
    }
    return lua_type(L, -1);
}
} // namespace zlua
