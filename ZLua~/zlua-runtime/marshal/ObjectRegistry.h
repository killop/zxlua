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
#include "../utils/LuaException.h"
#include "MarshalDefs.h"

namespace zlua
{
class ObjectRegistry
{
  public:
    static void Initialize(lua_State* L);
    static void Shutdown(lua_State* L);

    /* viewKlass: declared-type facade for metatable / (identity, view) cache. */
    static void Push(lua_State* L, Il2CppObject* obj, Il2CppClass* viewKlass, int metatableRefIndex);
    static Il2CppObject* Pop(lua_State* L, int idx);

    static inline ZLuaObjectUserData* TryGetUserData(lua_State* L, int idx)
    {
        if (ZLUA_UNLIKELY(lua_type(L, idx) != LUA_TUSERDATA))
            return nullptr;
        if (ZLUA_UNLIKELY(zlua_rawlen(L, idx) < sizeof(ZLuaObjectUserData)))
            return nullptr;
        ZLuaObjectUserData* ud = static_cast<ZLuaObjectUserData*>(lua_touserdata(L, idx));
        if (ZLUA_UNLIKELY(ud == nullptr || !ud->header.IsByObj()))
            return nullptr;
        return ud;
    }

    static inline Il2CppObject* PopThis(lua_State* L, int idx)
    {
        ZLuaObjectUserData* ud = TryGetUserData(L, idx);
        if (ZLUA_UNLIKELY(ud == nullptr))
            LuaException::Throw("zlua argument mismatch: expected C# object instance as self");
        if (ZLUA_UNLIKELY(ud->obj == nullptr))
            LuaException::Throw("zlua: object userdata has been released");
        return ud->obj;
    }

    static bool CastInPlace(lua_State* L, int idx, Il2CppClass* targetKlass);
    static void ReleaseObject(lua_State* L, int idx);

    static int OnReleaseObjectUserData(lua_State* L);
};
} // namespace zlua
