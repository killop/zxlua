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
#include "../marshal/MarshalDefs.h"

namespace zlua
{
class LuaEnv
{
public:
    static lua_State* g_state;
    static uintptr_t g_domainId;
    static int g_errorHandlerRef;
    static int g_collectGarbageRef;

    static void EnsureMainThreadSlow(int8_t& cachedFlag);
    static void ThrowInvokeStateError(const LuaMethod* luaMethod);

    static inline void EnsureMainThread()
    {
        static thread_local int8_t s_isMainThread = -1;
        if (ZLUA_UNLIKELY(s_isMainThread != 1))
            EnsureMainThreadSlow(s_isMainThread);
    }

    static void Initialize();
    static void Shutdown();

    static inline lua_State* GetState()
    {
        return g_state;
    }

    // Main-thread only. Never reused, even if lua_State allocations reuse addresses.
    static inline uintptr_t GetDomainId()
    {
        return g_domainId;
    }

    /// Validate that <paramref name="target"/> (LuaMethod) still belongs to the active state and is not disposed.
    static inline lua_State* GetStateForInvoke(Il2CppObject* target)
    {
        EnsureMainThread();
        lua_State* L = g_state;
        const LuaMethod* luaMethod = reinterpret_cast<const LuaMethod*>(target);
        if (ZLUA_UNLIKELY(L == nullptr || luaMethod->domainId != g_domainId || luaMethod->disposed != 0))
            ThrowInvokeStateError(luaMethod);
        return L;
    }

    static inline int GetErrorHandlerRef()
    {
        IL2CPP_ASSERT(g_errorHandlerRef != LUA_NOREF);
        return g_errorHandlerRef;
    }

    static inline int GetCollectGarbageRef()
    {
        return g_collectGarbageRef;
    }

    static inline int PushErrorHandler()
    {
        IL2CPP_ASSERT(g_errorHandlerRef != LUA_NOREF);
        lua_rawgeti(g_state, LUA_REGISTRYINDEX, g_errorHandlerRef);
        return lua_gettop(g_state);
    }

    static void DoStringIgnoreResult(const char* chunk);

    static void AddPendingRef(uintptr_t domainId, int refIndex);
    static void ProcessPendingRefReleases();

private:
    static void RegisterGlobals();
    static void RegisterLibs();
    static void RegisterPrintCallback();
    static void RegisterZLuaApi();
    static void InitDebugLogMethod();
    static void InitErrorHandlerRef();
};
} // namespace zlua
