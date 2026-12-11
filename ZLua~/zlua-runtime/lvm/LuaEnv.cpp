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

#include <string>
#include <vector>

#include "LuaEnv.h"
#include "vm/Thread.h"
#include "vm/Exception.h"

#include "LuaGlobalRefs.h"
#include "LuaLoader.h"
#include "ZLuaLib.h"
#include "XLuaCompatLib.h"
#include "XLuaCompatInternalCalls.h"

#include "../marshal/DelegateMarshal.h"
#include "../marshal/ObjectRegistry.h"
#include "../marshal/StringMarshal.h"
#include "../marshal/StructMarshal.h"
#include "../marshal/StructRegistry.h"
#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE
#include "lua/zlua_ic.h"
#endif
#include "../marshal/MarshalDefs.h"
#include "../marshal/MarshalMeta.h"
#include "../marshal/OpaqueValueMarshal.h"
#include "../utils/MetadataUtil.h"
#include "../mt/AssemblyRegistry.h"
#include "../mt/MetaBinding.h"
#include "../mt/MetaTableCache.h"
#include "../mt/TypeRegistry.h"
#include "../utils/LuaException.h"
#include "../utils/LuaUtil.h"

#include "vm/Runtime.h"
#include "vm/String.h"
#include "vm/Exception.h"
#include "os/Mutex.h"

namespace zlua
{

#include "../generated/BuiltinScripts.inc"

lua_State* LuaEnv::g_state = nullptr;
uintptr_t LuaEnv::g_domainId = 0;
int LuaEnv::g_errorHandlerRef = LUA_NOREF;
int LuaEnv::g_collectGarbageRef = LUA_NOREF;

static std::vector<int> s_pendingRefReleases;
static baselib::ReentrantLock s_pendingRefReleasesMutex;
static const MethodInfo* s_debugLogMethod = nullptr;

void LuaEnv::EnsureMainThreadSlow(int8_t& cachedFlag)
{
    if (cachedFlag < 0)
    {
        const bool isMain = il2cpp::vm::Thread::Current() != nullptr && il2cpp::vm::Thread::Current() == il2cpp::vm::Thread::Main();
        cachedFlag = isMain ? 1 : 0;
    }
    if (cachedFlag != 1)
        il2cpp::vm::Exception::Raise(il2cpp::vm::Exception::GetInvalidOperationException("ZLua can only be called from the Unity main thread."));
}

void LuaEnv::ThrowInvokeStateError(const LuaMethod* luaMethod)
{
    if (g_state == nullptr)
        LuaException::Throw("ZLua is not initialized. Call LuaAppDomain.Initialize first.");
    if (luaMethod->domainId != g_domainId)
        LuaException::Throw("ZLua domain was Reset; discard old GetFunction delegates and re-bind.");
    if (luaMethod->disposed != 0)
        LuaException::Throw("ZLua LuaMethod has been disposed.");
}

void LuaEnv::RegisterGlobals()
{
    DoStringIgnoreResult("__ZLUA_IL2CPP_PLAYER__=true");
    DoStringIgnoreResult(kZLuaGlobalsLua);
    InitErrorHandlerRef();
}

void LuaEnv::InitDebugLogMethod()
{
    const Il2CppAssembly* assembly = MetadataUtil::ResolveAssembly("UnityEngine.CoreModule");
    Il2CppClass* debugClass = MetadataUtil::ResolveType(assembly, "UnityEngine.Debug");
    s_debugLogMethod = MetadataUtil::FindMethod(debugClass, "Log", 1, true);
    IL2CPP_ASSERT(s_debugLogMethod != nullptr);
}

static void LogToUnity(const char* message)
{
    if (s_debugLogMethod == nullptr)
        return;
    Il2CppString* msgStr = il2cpp::vm::String::New(message);
    void* params[1] = {msgStr};
    Il2CppException* exc = nullptr;
    il2cpp::vm::Runtime::Invoke(s_debugLogMethod, nullptr, params, &exc);
    if (exc != nullptr)
        LuaException::Throw(exc);
}

static int ProtectedToStringThunk(lua_State* L)
{
    luaL_tolstring(L, 1, nullptr);
    return 1;
}

static int ZLuaPrint(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const int count = lua_gettop(L);
    std::string msg;
    for (int i = 1; i <= count; ++i)
    {
        if (i > 1)
            msg.push_back('\t');
        lua_pushcfunction(L, ProtectedToStringThunk);
        lua_pushvalue(L, i);
        if (ProtectedLuaCall(L, 1, 1, 0) != LUA_OK)
        {
            std::string err = LuaUtil::FormatErrorObject(L, -1);
            lua_pop(L, 1);
            LuaException::Throw(err);
        }
        size_t len = 0;
        const char* str = lua_tolstring(L, -1, &len);
        if (str != nullptr)
            msg.append(str, len);
        lua_pop(L, 1);
    }

    // level 1 = first Lua caller of print (same as luaL_where).
    luaL_traceback(L, L, msg.c_str(), 1);
    size_t tbLen = 0;
    const char* tb = lua_tolstring(L, -1, &tbLen);
    std::string line = "[ZLua] ";
    if (tb != nullptr)
        line.append(tb, tbLen);
    lua_pop(L, 1);

    LogToUnity(line.c_str());
    return 0;
    ZLUA_TRY_END(L)
}

void LuaEnv::RegisterPrintCallback()
{
    InitDebugLogMethod();
    lua_pushcfunction(g_state, ZLuaPrint);
    lua_setglobal(g_state, "print");
}

void LuaEnv::RegisterZLuaApi()
{
    ZLuaLib::RegisterGlobals(g_state);
    DoStringIgnoreResult(kZLuaLibLua);
    XLuaCompatLib::RegisterGlobals(g_state);
    DoStringIgnoreResult(kZLuaXLuaCompatLua);
}

void LuaEnv::RegisterLibs()
{
    RegisterPrintCallback();
    RegisterZLuaApi();
}

void LuaEnv::Initialize()
{
    EnsureMainThread();
    IL2CPP_ASSERT(g_state == nullptr);
    // Refuse to wrap: even a pointer-sized counter must never revive an old domain.
    if (g_domainId == UINTPTR_MAX)
        LuaException::Throw("ZLua domain identity space exhausted.");
    lua_State* L = luaL_newstate();
    IL2CPP_ASSERT(L != nullptr);
    {
        il2cpp::os::FastAutoLock lock(&s_pendingRefReleasesMutex);
        ++g_domainId;
        g_state = L;
    }
    try
    {
        // Open standard Lua libraries BEFORE globals.lua so __zluaErrorHandler can capture
        // immutable upvalues for debug.traceback and tostring.
        luaL_openlibs(g_state);
        if (lua_getglobal(g_state, "collectgarbage") == LUA_TFUNCTION)
        {
            g_collectGarbageRef = luaL_ref(g_state, LUA_REGISTRYINDEX);
        }
        else
        {
            lua_pop(g_state, 1);
            g_collectGarbageRef = LUA_NOREF;
        }
        RegisterGlobals();
        RegisterLibs();
        ObjectRegistry::Initialize(g_state);
        StructRegistry::Initialize(g_state);
        MetaTableCache::Initialize(g_state);
#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE
        static_assert(offsetof(ZLuaObjectUserData, header) == 0, "ZLuaVM expects UserDataHeader at offset 0 of ZLuaObjectUserData");
        static_assert(offsetof(ZLuaObjectUserData, obj) + 2 * sizeof(void*) == sizeof(ZLuaObjectUserData),
                      "ZLuaVM expects sizeof(ZLuaObjectUserData) == objPtrOffsetInUd + 2 * sizeof(void*)");
        static_assert(offsetof(ByValUserDataHeader, header) == 0, "ZLuaVM expects UserDataHeader at offset 0 of ByValUserDataHeader");
        static_assert(offsetof(ByValUserDataHeader, klass) == sizeof(ByValUserDataHeader) - sizeof(void*),
                      "ZLuaVM pre-boxing expects ByValUserDataHeader::klass at header tail");
        static_assert(static_cast<uint8_t>(UserDataKind::ByObj) == 1 && static_cast<uint8_t>(UserDataKind::ByVal) == 2,
                      "ZLuaVM header kind tags must match UserDataKind");
        zlua_ic_set_runtime_layout(
            static_cast<uint32_t>(offsetof(ZLuaObjectUserData, obj)),
            static_cast<uint32_t>(offsetof(ByValUserDataHeader, pooled)),
            static_cast<uint32_t>(sizeof(ByValUserDataHeader)),
            static_cast<uint32_t>(offsetof(Il2CppArray, max_length)),
            static_cast<uint32_t>(sizeof(Il2CppArray)));
#endif
        LuaLoader::InstallHooks();
        AssemblyRegistry::InitializeCSharpRoot(g_state);
    }
    catch (...)
    {
        if (g_state != nullptr)
            Shutdown();
        throw;
    }
}

void LuaEnv::Shutdown()
{
    EnsureMainThread();
    IL2CPP_ASSERT(g_state != nullptr);

    ProcessPendingRefReleases();
    StructRegistry::BeginShutdown();
    // Finalizers may call C#, read payloads or construct fresh userdata. Keep
    // loader roots, metatables, object slots and binding contexts valid until
    // lua_close has run every closing callback.
    {
        StructPayloadProtectedCallScope scope;
        lua_close(g_state);
    }
    {
        il2cpp::os::FastAutoLock lock(&s_pendingRefReleasesMutex);
        g_state = nullptr;
        s_pendingRefReleases.clear();
    }

    // The registry no longer exists: clear native caches without luaL_unref.
    LuaLoader::Clear();
    XLuaCompatInternalCalls::ShutdownState();
    XLuaCompatLib::ShutdownState();
    DelegateMarshal::ShutdownState();
    MetaTableCache::Shutdown(nullptr);
    ObjectRegistry::Shutdown(nullptr);
    LuaGlobalRefs::Clear();
    TypeRegistry::Shutdown();
    MetaBinding::ShutdownState();
    MarshalMeta::InvalidateStateRefs();
    OpaqueValueMarshal::ShutdownState();
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
    StructMarshal::ShutdownState();
#endif
    g_errorHandlerRef = LUA_NOREF;
    g_collectGarbageRef = LUA_NOREF;
    StructRegistry::Shutdown(nullptr);
    StringMarshal::ClearScratch();
}

void LuaEnv::InitErrorHandlerRef()
{
    const int oldTop = lua_gettop(g_state);
    if (lua_getglobal(g_state, "__zluaErrorHandler") != LUA_TFUNCTION)
    {
        lua_settop(g_state, oldTop);
        LuaException::Throw("Lua global '__zluaErrorHandler' is not available.");
    }

    g_errorHandlerRef = luaL_ref(g_state, LUA_REGISTRYINDEX);
    lua_settop(g_state, oldTop);
}

void LuaEnv::DoStringIgnoreResult(const char* chunk)
{
    EnsureMainThread();
    const int oldTop = lua_gettop(g_state);
    if (ProtectedLuaDoString(g_state, chunk) != LUA_OK)
    {
        const std::string err = LuaUtil::FormatErrorObject(g_state, -1);
        lua_settop(g_state, oldTop);
        LuaException::Throw(err);
    }
    lua_settop(g_state, oldTop);
}

void LuaEnv::AddPendingRef(uintptr_t domainId, int refIndex)
{
    IL2CPP_ASSERT(refIndex != LUA_NOREF);
    il2cpp::os::FastAutoLock lock(&s_pendingRefReleasesMutex);
    // Finalizer threads must check state ownership under the same lock as enqueue.
    if (g_state == nullptr || g_domainId != domainId)
        return;
    s_pendingRefReleases.push_back(refIndex);
}

void LuaEnv::ProcessPendingRefReleases()
{
    EnsureMainThread();
    lua_State* L = nullptr;
    std::vector<int> toRelease;
    {
        il2cpp::os::FastAutoLock lock(&s_pendingRefReleasesMutex);
        if (g_state == nullptr)
        {
            s_pendingRefReleases.clear();
            return;
        }
        if (s_pendingRefReleases.empty())
            return;
        L = g_state;
        toRelease.swap(s_pendingRefReleases);
    }

    // Perform luaL_unref outside the mutex on a detached list so an exception midway
    // cannot leave already-unreffed indices queued for double-unref on the next tick.
    for (int refIndex : toRelease)
        luaL_unref(L, LUA_REGISTRYINDEX, refIndex);
}
} // namespace zlua
