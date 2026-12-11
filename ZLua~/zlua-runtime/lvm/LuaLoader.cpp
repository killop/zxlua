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

#include "LuaLoader.h"

#include "LuaEnv.h"

#include "../utils/LuaException.h"
#include "../utils/MetadataUtil.h"

#include "vm/Runtime.h"
#include "vm/String.h"
#include "vm/Exception.h"
#include "vm/Array.h"
#include "vm/Class.h"
#include "vm/Field.h"
#include "gc/GarbageCollector.h"

namespace zlua
{
static Il2CppDelegate* s_ModuleLoader = nullptr;
static const MethodInfo* s_moduleLoaderInvoker = nullptr;

void LuaLoader::RegisterRoots()
{
    // Process-lifetime GC root for the slot; Clear()/SetModuleLoader null or replace the pointer
    // so the previous loader is not retained across Reset (see LuaEnv::Shutdown).
    il2cpp::gc::GarbageCollector::RegisterRoot((char*)&s_ModuleLoader, sizeof(Il2CppDelegate*));
}

void LuaLoader::SetModuleLoader(Il2CppDelegate* moduleLoader)
{
    if (moduleLoader == nullptr)
    {
        Clear();
        return;
    }
    s_ModuleLoader = moduleLoader;
    s_moduleLoaderInvoker = il2cpp::vm::Runtime::GetDelegateInvoke(s_ModuleLoader->object.klass);
    IL2CPP_ASSERT(s_moduleLoaderInvoker);
}

Il2CppDelegate* LuaLoader::GetModuleLoader()
{
    return s_ModuleLoader;
}

void LuaLoader::Clear()
{
    s_ModuleLoader = nullptr;
    s_moduleLoaderInvoker = nullptr;
}

static const MethodInfo* FindStreamingLoader()
{
    const Il2CppAssembly* assembly = MetadataUtil::ResolveAssembly("ZLua.Common");
    Il2CppClass* env = assembly ? il2cpp::vm::Class::FromName(assembly->image, "XLua", "LuaEnv") : nullptr;
    return env ? MetadataUtil::FindMethod(env, "LoadStreamingModule", 1, true) : nullptr;
}

static bool LoadModuleSource(const char* moduleName, bool streaming, std::string& source, std::string& chunkName, bool& hasChunkName)
{
    hasChunkName = false;
    chunkName.clear();
    if (s_ModuleLoader == nullptr)
    {
        return false;
    }

    const MethodInfo* loader = s_moduleLoaderInvoker;
    Il2CppObject* target = reinterpret_cast<Il2CppObject*>(s_ModuleLoader);
    if (streaming)
    {
        static const MethodInfo* streamingLoader = FindStreamingLoader();
        if (streamingLoader == nullptr)
            return false;
        loader = streamingLoader;
        target = nullptr;
    }
    Il2CppString* moduleNameStr = il2cpp::vm::String::New(moduleName);
    void* params[1] = {moduleNameStr};
    Il2CppException* exc = nullptr;
    Il2CppObject* result = il2cpp::vm::Runtime::Invoke(loader, target, params, &exc);
    if (exc != nullptr)
    {
        LuaException::Throw(exc);
    }

    if (result == nullptr)
    {
        return false;
    }

    // Unwrap optional ZLua.LuaModuleSource { Source, ChunkName } wrapper for custom loader chunk names.
    if (result->klass != nullptr &&
        std::strcmp(result->klass->namespaze, "ZLua") == 0 &&
        std::strcmp(result->klass->name, "LuaModuleSource") == 0)
    {
        FieldInfo* srcField = il2cpp::vm::Class::GetFieldFromName(result->klass, "Source");
        FieldInfo* nameField = il2cpp::vm::Class::GetFieldFromName(result->klass, "ChunkName");
        Il2CppObject* innerSource = nullptr;
        Il2CppString* innerChunkName = nullptr;
        if (srcField != nullptr)
            il2cpp::vm::Field::GetValue(result, srcField, &innerSource);
        if (nameField != nullptr)
            il2cpp::vm::Field::GetValue(result, nameField, &innerChunkName);
        if (innerChunkName != nullptr)
        {
            chunkName = il2cpp::utils::StringUtils::Utf16ToUtf8(
                il2cpp::utils::StringUtils::GetChars(innerChunkName),
                il2cpp::utils::StringUtils::GetLength(innerChunkName));
            hasChunkName = !chunkName.empty();
        }
        result = innerSource;
        if (result == nullptr)
        {
            return false;
        }
    }

    switch (result->klass->byval_arg.type)
    {
    case IL2CPP_TYPE_STRING:
    {
        Il2CppString* sourceStr = (Il2CppString*)result;
        source = il2cpp::utils::StringUtils::Utf16ToUtf8(il2cpp::utils::StringUtils::GetChars(sourceStr), il2cpp::utils::StringUtils::GetLength(sourceStr));
        return true;
    }
    case IL2CPP_TYPE_SZARRAY:
    {
        // Loader may return UTF-8 source as System.Byte[]; reject char[] / other element types.
        Il2CppArray* byteArray = (Il2CppArray*)result;
        if (!MetadataUtil::IsByteArrayClass(byteArray->klass))
        {
            LuaException::ThrowFormat(
                "Lua module loader must return string or byte[], got %s.%s",
                byteArray->klass->namespaze,
                byteArray->klass->name);
        }
        source.assign(
            reinterpret_cast<const char*>(il2cpp::vm::Array::GetFirstElementAddress(byteArray)),
            static_cast<size_t>(byteArray->max_length));
        return true;
    }
    default:
    {
        LuaException::Throw("Unsupported module source type");
        return false;
    }
    }
}

static int ZLuaLoadModule(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    if (lua_type(L, 1) != LUA_TSTRING)
        LuaException::Throw("zlua: module name must be a string");
    const char* moduleName = lua_tostring(L, 1);
    std::string source;
    std::string chunkName;
    bool hasChunkName = false;
    if (!LoadModuleSource(moduleName, lua_toboolean(L, 2) != 0, source, chunkName, hasChunkName))
    {
        lua_pushnil(L);
        return 1;
    }
    lua_pushlstring(L, source.c_str(), source.size());
    if (hasChunkName)
    {
        lua_pushlstring(L, chunkName.c_str(), chunkName.size());
        return 2;
    }
    return 1;
    ZLUA_TRY_END(L)
}

void LuaLoader::InstallHooks()
{
    lua_State* L = LuaEnv::GetState();
    lua_pushcfunction(L, ZLuaLoadModule);
    lua_setglobal(L, "__zlua_load_module");

    const char* installSearcherChunk = R"(
local function zlua_module_searcher(modname, streaming)
    local src, chunkname = __zlua_load_module(modname, streaming)
    if src == nil then
        return nil
    end
    local name = chunkname or ('@' .. modname:gsub('%.', '/') .. '.lua')
    local chunk, err = (loadstring or load)(src, name)
    if not chunk then
        error(err, 2)
    end
    return chunk
end

local searchers = package.searchers or package.loaders
table.insert(searchers, 2, zlua_module_searcher)
table.insert(searchers, function(modname) return zlua_module_searcher(modname, true) end)
)";
    LuaEnv::DoStringIgnoreResult(installSearcherChunk);
}
} // namespace zlua
