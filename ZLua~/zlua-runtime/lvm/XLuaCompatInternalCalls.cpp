// Copyright 2026 Code Philosophy (ZXLua compatibility extension)

#include "XLuaCompatInternalCalls.h"

#include "LuaAppDomain.h"
#include "LuaEnv.h"

#include "../LuaConsts.h"
#include "../marshal/ArrayMarshal.h"
#include "../marshal/DelegateMarshal.h"
#include "../marshal/ObjectMarshal.h"
#include "../marshal/ObjectRegistry.h"
#include "../marshal/PrimitiveMarshal.h"
#include "../marshal/StringMarshal.h"
#include "../marshal/StructMarshal.h"
#include "../marshal/TypedMarshal.h"
#include "../utils/LuaException.h"
#include "../utils/LuaStackGuard.h"
#include "../utils/LuaUtil.h"
#include "../utils/MetadataUtil.h"

#include "gc/GarbageCollector.h"
#include "gc/WriteBarrier.h"
#include "utils/StringUtils.h"
#include "vm/Array.h"
#include "vm/Class.h"
#include "vm/Exception.h"
#include "vm/InternalCalls.h"
#include "vm/Object.h"
#include "vm/Reflection.h"
#include "vm/Runtime.h"
#include "vm/String.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace zlua
{

static inline lua_State* RequireActiveState()
{
    LuaEnv::EnsureMainThread();
    lua_State* L = LuaEnv::GetState();
    if (ZLUA_UNLIKELY(L == nullptr))
        LuaException::Throw("ZLua is not initialized.");
    return L;
}

static std::string ManagedStringToUtf8(Il2CppString* str)
{
    if (str == nullptr)
        return std::string();
    return il2cpp::utils::StringUtils::Utf16ToUtf8(il2cpp::utils::StringUtils::GetChars(str), il2cpp::utils::StringUtils::GetLength(str));
}

static void SetChunkEnv(lua_State* L, int funcIdx, int envTableRef, bool isLoadedChunk)
{
    if (envTableRef <= 0)
        return;

    const int absFunc = lua_absindex(L, funcIdx);
    lua_rawgeti(L, LUA_REGISTRYINDEX, envTableRef);
    if (!lua_istable(L, -1))
    {
        lua_pop(L, 1);
        il2cpp::vm::Exception::Raise(il2cpp::vm::Exception::GetArgumentException("env", "Environment must be a Lua table."));
    }
#if ZLUA_USE_LUAJIT || (ZLUA_LUA_API_FAMILY < 502)
    lua_setfenv(L, absFunc);
#else
    int upIdx = 1;
    int envUpIdx = 0;
    while (true)
    {
        const char* name = lua_getupvalue(L, absFunc, upIdx);
        if (name == nullptr)
            break;
        lua_pop(L, 1);
        if (std::strcmp(name, "_ENV") == 0)
        {
            envUpIdx = upIdx;
            break;
        }
        if (isLoadedChunk && upIdx == 1 && name[0] == '\0')
        {
            envUpIdx = 1;
        }
        upIdx++;
    }
    if (envUpIdx == 0)
    {
        // Share the Lua polyfill's weak-key store without touching captured locals.
        lua_getfield(L, LUA_REGISTRYINDEX, "zlua.xlua.fenv");
        if (lua_istable(L, -1))
        {
            lua_pushvalue(L, absFunc);
            lua_pushvalue(L, -3); // env below the fallback table and function
            lua_rawset(L, -3);
        }
        lua_pop(L, 2);
        return;
    }
    if (isLoadedChunk)
    {
        if (lua_setupvalue(L, absFunc, envUpIdx) == nullptr)
        {
            lua_pop(L, 1);
        }
        return;
    }

    // Detach _ENV from sibling closures via a fresh 1-upvalue Lua closure + lua_upvaluejoin.
    const int envIdx = lua_gettop(L);
    static const char kHolderChunk[] = "local e = ...; return function() return e end";
    if (luaL_loadbuffer(L, kHolderChunk, sizeof(kHolderChunk) - 1, "=zlua_envholder") != LUA_OK)
    {
        const std::string err = LuaUtil::FormatErrorObject(L, -1);
        lua_pop(L, 2);
        LuaException::Throw(err);
    }
    lua_pushvalue(L, envIdx);
    if (ProtectedLuaCall(L, 1, 1, 0) != LUA_OK)
    {
        const std::string err = LuaUtil::FormatErrorObject(L, -1);
        lua_pop(L, 2);
        LuaException::Throw(err);
    }
    const int holderIdx = lua_gettop(L);
    lua_upvaluejoin(L, absFunc, envUpIdx, holderIdx, 1);
    lua_pop(L, 2); // holder + env
#endif
}

static void PushManagedAny(lua_State* L, Il2CppObject* obj)
{
    if (obj == nullptr)
    {
        lua_pushnil(L);
        return;
    }

    // Match the XLua boxed API without changing ZLua's native-sized integer marshal.
    if (MetadataUtil::IsIntPtrClass(obj->klass))
    {
        lua_pushlightuserdata(L, *static_cast<void**>(ZLuaObjectUnbox(obj)));
        return;
    }

    if (MetadataUtil::IsByteArrayClass(obj->klass))
    {
        ArrayMarshal::PushAsBytes(L, reinterpret_cast<Il2CppArray*>(obj));
        return;
    }

    if (MetadataUtil::IsValueTypeClass(obj->klass))
    {
        TypedMarshal::PushByType(L, ZLuaObjectUnbox(obj), &obj->klass->byval_arg);
        return;
    }

    if (obj->klass == il2cpp_defaults.string_class)
    {
        StringMarshal::Push(L, reinterpret_cast<Il2CppString*>(obj));
        return;
    }

    ObjectMarshal::Push(L, obj);
}

struct LuaSingleRefGuard
{
    lua_State* L;
    int ref;
    LuaSingleRefGuard(lua_State* state, int r) : L(state), ref(r) {}
    ~LuaSingleRefGuard()
    {
        if (ref > 0)
            luaL_unref(L, LUA_REGISTRYINDEX, ref);
    }
    int Release()
    {
        const int r = ref;
        ref = LUA_NOREF;
        return r;
    }
};

static Il2CppObject* CreateXLuaWrapperSafe(lua_State* L, int idx, Il2CppObject* (*factory)(int32_t))
{
    LuaSingleRefGuard refGuard(L, LuaUtil::ToLuaRef(L, idx));
    Il2CppObject* obj = factory(refGuard.ref);
    if (obj != nullptr)
        refGuard.Release();
    return obj;
}

static Il2CppObject* PopUntypedManaged(lua_State* L, int idx)
{
    switch (lua_type(L, idx))
    {
    case LUA_TNIL:
    case LUA_TNONE:
        return nullptr;
    case LUA_TBOOLEAN:
    {
        bool v = lua_toboolean(L, idx) != 0;
        return il2cpp::vm::Object::Box(il2cpp_defaults.boolean_class, &v);
    }
    case LUA_TNUMBER:
    {
        if (lua_isinteger(L, idx))
        {
            int64_t v = zlua_to_int64(L, idx);
            return il2cpp::vm::Object::Box(il2cpp_defaults.int64_class, &v);
        }
        double d = lua_tonumber(L, idx);
        return il2cpp::vm::Object::Box(il2cpp_defaults.double_class, &d);
    }
    case LUA_TSTRING:
        return reinterpret_cast<Il2CppObject*>(StringMarshal::Pop(L, idx));
    case LUA_TTABLE:
        return CreateXLuaWrapperSafe(L, idx, MetadataUtil::CreateXLuaTable);
    case LUA_TFUNCTION:
        return CreateXLuaWrapperSafe(L, idx, MetadataUtil::CreateXLuaFunction);
    case LUA_TUSERDATA:
    {
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
        {
            void* rawKlass = nullptr;
            float f[3];
            if (zlua_try_read_zvec_any(L, idx, &rawKlass, f, nullptr) && rawKlass != nullptr)
                return il2cpp::vm::Object::Box(static_cast<Il2CppClass*>(rawKlass), f);
        }
#endif
        ByValUserDataHeader* byVal = StructMarshal::GetByValHeader(L, idx);
        if (byVal != nullptr && byVal->klass != nullptr)
            return il2cpp::vm::Object::Box(byVal->klass, byVal->Payload());
        ZLuaObjectUserData* ud = ObjectRegistry::TryGetUserData(L, idx);
        if (ud != nullptr)
            return MetadataUtil::UnwrapXLuaRawObject(ud->obj);
        return CreateXLuaWrapperSafe(L, idx, MetadataUtil::CreateXLuaUserData);
    }
    case LUA_TLIGHTUSERDATA:
    {
        intptr_t ptr = reinterpret_cast<intptr_t>(lua_touserdata(L, idx));
        return il2cpp::vm::Object::Box(il2cpp_defaults.int_class, &ptr);
    }
    default:
        return nullptr;
    }
}

static Il2CppObject* PopTypedManaged(lua_State* L, int idx, Il2CppClass* targetKlass)
{
    const int luaType = lua_type(L, idx);
    if (luaType == LUA_TNIL || luaType == LUA_TNONE)
        return nullptr;

    if (targetKlass == nullptr || targetKlass == il2cpp_defaults.object_class)
        return PopUntypedManaged(L, idx);

    il2cpp::vm::Class::Init(targetKlass);

    if (targetKlass == MetadataUtil::GetXLuaTableClass())
    {
        if (luaType != LUA_TTABLE)
            return nullptr;
        return CreateXLuaWrapperSafe(L, idx, MetadataUtil::CreateXLuaTable);
    }

    if (targetKlass == MetadataUtil::GetXLuaFunctionClass())
    {
        if (luaType != LUA_TFUNCTION)
            return nullptr;
        return CreateXLuaWrapperSafe(L, idx, MetadataUtil::CreateXLuaFunction);
    }

    if (targetKlass == MetadataUtil::GetXLuaUserDataClass())
    {
        if (luaType != LUA_TUSERDATA)
            return nullptr;
        return CreateXLuaWrapperSafe(L, idx, MetadataUtil::CreateXLuaUserData);
    }

    if (luaType == LUA_TLIGHTUSERDATA && MetadataUtil::IsIntPtrClass(targetKlass->nullabletype ? targetKlass->element_class : targetKlass))
        return PopUntypedManaged(L, idx);

    if (targetKlass == MetadataUtil::GetByteArrayClass() && luaType == LUA_TSTRING)
    {
        return reinterpret_cast<Il2CppObject*>(ArrayMarshal::PopFromBytes(L, idx, targetKlass));
    }

    if (MetadataUtil::IsValueTypeClass(targetKlass))
    {
        const int32_t sz = MetadataUtil::GetValueSize(&targetKlass->byval_arg);
        void* buf = alloca(sz > 0 ? (size_t)sz : sizeof(void*));
        std::memset(buf, 0, sz > 0 ? (size_t)sz : sizeof(void*));
        TypedMarshal::PopByType(L, idx, buf, &targetKlass->byval_arg);
        if (targetKlass->nullabletype && !il2cpp::vm::Object::NullableHasValue(targetKlass, buf))
            return nullptr;
        if (targetKlass->nullabletype)
            return il2cpp::vm::Object::Box(targetKlass->element_class, MetadataUtil::GetNullableValue(buf, targetKlass));
        return il2cpp::vm::Object::Box(targetKlass, buf);
    }

    if (targetKlass == il2cpp_defaults.string_class)
    {
        return reinterpret_cast<Il2CppObject*>(StringMarshal::Pop(L, idx));
    }

    if (luaType == LUA_TTABLE && targetKlass->rank == 0 && targetKlass != MetadataUtil::GetXLuaBaseClass())
    {
        // Delegate Dictionary<,> / List<> / POCO class conversion to managed XLua.LuaTable.CastToType(Type).
        Il2CppObject* tblObj = CreateXLuaWrapperSafe(L, idx, MetadataUtil::CreateXLuaTable);
        if (tblObj != nullptr)
        {
            static const MethodInfo* s_castToTypeMethod = nullptr;
            static const MethodInfo* s_disposeMethod = nullptr;
            if (s_castToTypeMethod == nullptr)
                s_castToTypeMethod = MetadataUtil::FindMethod(MetadataUtil::GetXLuaTableClass(), "CastToType", 1, false);
            if (s_disposeMethod == nullptr)
                s_disposeMethod = MetadataUtil::FindMethod(MetadataUtil::GetXLuaBaseClass(), "Dispose", 0, false);

            Il2CppObject* castRes = nullptr;
            Il2CppException* exc = nullptr;
            if (s_castToTypeMethod != nullptr)
            {
                Il2CppReflectionType* rt = il2cpp::vm::Reflection::GetTypeObject(&targetKlass->byval_arg);
                void* params[1] = { rt };
                castRes = il2cpp::vm::Runtime::Invoke(s_castToTypeMethod, tblObj, params, &exc);
            }
            if (s_disposeMethod != nullptr)
            {
                Il2CppException* dispExc = nullptr;
                il2cpp::vm::Runtime::Invoke(s_disposeMethod, tblObj, nullptr, &dispExc);
            }
            if (exc != nullptr)
                LuaException::Throw(exc);
            return castRes;
        }
    }

    return ObjectMarshal::Pop(L, idx, targetKlass);
}

static bool TryPopEntryManaged(lua_State* L, int idx, Il2CppClass* entryKlass, Il2CppObject** outObj)
{
    *outObj = nullptr;
    const int luaType = lua_type(L, idx);
    if (entryKlass == nullptr || entryKlass == il2cpp_defaults.object_class)
    {
        *outObj = PopUntypedManaged(L, idx);
        return true;
    }
    if (entryKlass == il2cpp_defaults.string_class)
    {
        if (luaType != LUA_TSTRING)
            return false;
        *outObj = reinterpret_cast<Il2CppObject*>(StringMarshal::Pop(L, idx));
        return true;
    }
    if (entryKlass == il2cpp_defaults.boolean_class)
    {
        if (luaType == LUA_TBOOLEAN)
        {
            bool b = lua_toboolean(L, idx) != 0;
            *outObj = il2cpp::vm::Object::Box(entryKlass, &b);
            return true;
        }
        if (luaType == LUA_TUSERDATA)
        {
            try
            {
                *outObj = PopTypedManaged(L, idx, entryKlass);
                return *outObj != nullptr;
            }
            catch (...)
            {
                return false;
            }
        }
        return false;
    }
    if (entryKlass == MetadataUtil::GetXLuaTableClass())
    {
        if (luaType != LUA_TTABLE)
            return false;
        *outObj = CreateXLuaWrapperSafe(L, idx, MetadataUtil::CreateXLuaTable);
        return *outObj != nullptr;
    }
    if (entryKlass == MetadataUtil::GetXLuaFunctionClass())
    {
        if (luaType != LUA_TFUNCTION)
            return false;
        *outObj = CreateXLuaWrapperSafe(L, idx, MetadataUtil::CreateXLuaFunction);
        return *outObj != nullptr;
    }
    if (entryKlass == MetadataUtil::GetXLuaUserDataClass())
    {
        if (luaType != LUA_TUSERDATA)
            return false;
        *outObj = CreateXLuaWrapperSafe(L, idx, MetadataUtil::CreateXLuaUserData);
        return *outObj != nullptr;
    }
    if (MetadataUtil::IsIntPtrClass(entryKlass->nullabletype ? entryKlass->element_class : entryKlass))
    {
        if (luaType != LUA_TLIGHTUSERDATA)
            return false;
        *outObj = PopUntypedManaged(L, idx);
        return true;
    }
    if (MetadataUtil::IsSystemDecimalClass(entryKlass))
    {
        if (luaType != LUA_TNUMBER && luaType != LUA_TUSERDATA)
            return false;
        try
        {
            *outObj = PopTypedManaged(L, idx, entryKlass);
            return *outObj != nullptr;
        }
        catch (...)
        {
            return false;
        }
    }
    if (MetadataUtil::IsValueTypeClass(entryKlass) && entryKlass->byval_arg.type != IL2CPP_TYPE_VALUETYPE && entryKlass->byval_arg.type != IL2CPP_TYPE_GENERICINST)
    {
        if (luaType != LUA_TNUMBER && luaType != LUA_TUSERDATA)
            return false;
        try
        {
            *outObj = PopTypedManaged(L, idx, entryKlass);
            return *outObj != nullptr;
        }
        catch (...)
        {
            return false;
        }
    }
    try
    {
        *outObj = PopTypedManaged(L, idx, entryKlass);
        return *outObj != nullptr;
    }
    catch (...)
    {
        return false;
    }
}

static Il2CppArray* PopResultsToObjectArray(lua_State* L, int baseTop, Il2CppArray* returnTypes)
{
    const int top = lua_gettop(L);
    const int count = returnTypes == nullptr ? top - baseTop : std::min(top - baseTop, static_cast<int>(returnTypes->max_length));
    if (count <= 0)
        return nullptr;
    if (ZLUA_UNLIKELY(!lua_checkstack(L, 12)))
        LuaException::Throw("zlua: Lua stack overflow");

    Il2CppArray* arr = il2cpp::vm::Array::New(il2cpp_defaults.object_class, (il2cpp_array_size_t)count);
    for (int i = 0; i < count; ++i)
    {
        Il2CppClass* targetKlass = nullptr;
        if (returnTypes != nullptr)
        {
            Il2CppReflectionType* rt = il2cpp_array_get(returnTypes, Il2CppReflectionType*, i);
            if (rt != nullptr)
                targetKlass = il2cpp::vm::Class::FromIl2CppType(rt->type);
        }
        Il2CppObject* val = (targetKlass == il2cpp_defaults.void_class)
            ? nullptr
            : PopTypedManaged(L, baseTop + 1 + i, targetKlass);
        il2cpp_array_setref(arr, i, val);
    }
    return arr;
}

static bool LuaIl2CppAppDomain_IsInitializedInternal()
{
    return LuaAppDomain::IsInitialized();
}

static int64_t LuaIl2CppAppDomain_GetDomainIdInternal()
{
    return LuaEnv::GetState() != nullptr ? static_cast<int64_t>(LuaEnv::GetDomainId()) : 0;
}

static void LuaIl2CppAppDomain_EnsureInitializedInternal(Il2CppDelegate* moduleLoader)
{
    LuaAppDomain::EnsureInitializedFromManaged(moduleLoader);
}

static Il2CppDelegate* LuaIl2CppAppDomain_GetModuleLoaderInternal()
{
    return LuaAppDomain::GetModuleLoaderFromManaged();
}

static void LuaIl2CppAppDomain_SetModuleLoaderInternal(Il2CppDelegate* moduleLoader)
{
    LuaAppDomain::SetModuleLoaderFromManaged(moduleLoader);
}

static void LuaIl2CppAppDomain_ShutdownForXLuaInternal()
{
    LuaAppDomain::ShutdownFromManaged();
}

static Il2CppArray* LuaIl2CppAppDomain_DoStringInternal(Il2CppArray* chunk, Il2CppString* chunkName, int32_t envTableRef)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    const int baseTop = guard.GetTop();

    const int errFunc = LuaEnv::PushErrorHandler();
    const char* buf = chunk != nullptr && chunk->max_length > 0
        ? reinterpret_cast<const char*>(il2cpp::vm::Array::GetFirstElementAddress(chunk))
        : "";
    const size_t len = chunk != nullptr ? static_cast<size_t>(chunk->max_length) : 0;
    const std::string name = chunkName != nullptr ? ManagedStringToUtf8(chunkName) : "chunk";

    if (luaL_loadbuffer(L, buf, len, name.c_str()) != LUA_OK)
    {
        const std::string err = LuaUtil::FormatErrorObject(L, -1);
        LuaException::Throw(err);
    }

    if (envTableRef > 0)
        SetChunkEnv(L, -1, envTableRef, true);

    if (ProtectedLuaCall(L, 0, LUA_MULTRET, errFunc) != LUA_OK)
    {
        const std::string err = LuaUtil::FormatErrorObject(L, -1);
        LuaException::Throw(err);
    }

    lua_remove(L, errFunc);
    return PopResultsToObjectArray(L, baseTop, nullptr);
}

static Il2CppObject* LuaIl2CppAppDomain_LoadStringInternal(Il2CppArray* chunk, Il2CppString* chunkName, int32_t envTableRef, Il2CppReflectionType* returnType)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);

    const char* buf = chunk != nullptr && chunk->max_length > 0
        ? reinterpret_cast<const char*>(il2cpp::vm::Array::GetFirstElementAddress(chunk))
        : "";
    const size_t len = chunk != nullptr ? static_cast<size_t>(chunk->max_length) : 0;
    const std::string name = chunkName != nullptr ? ManagedStringToUtf8(chunkName) : "chunk";

    if (luaL_loadbuffer(L, buf, len, name.c_str()) != LUA_OK)
    {
        const std::string err = LuaUtil::FormatErrorObject(L, -1);
        LuaException::Throw(err);
    }

    if (envTableRef > 0)
        SetChunkEnv(L, -1, envTableRef, true);

    Il2CppClass* retKlass = returnType != nullptr ? il2cpp::vm::Class::FromIl2CppType(returnType->type) : nullptr;
    if (retKlass == MetadataUtil::GetXLuaFunctionClass())
    {
        const int luaRef = LuaUtil::ToLuaRef(L);
        try
        {
            Il2CppObject* wrapper = MetadataUtil::CreateXLuaFunction(luaRef);
            if (wrapper == nullptr)
                luaL_unref(L, LUA_REGISTRYINDEX, luaRef);
            return wrapper;
        }
        catch (...)
        {
            luaL_unref(L, LUA_REGISTRYINDEX, luaRef);
            throw;
        }
    }
    if (retKlass != nullptr && MetadataUtil::IsDelegateClass(retKlass))
    {
        const int ownedRef = LuaUtil::ToLuaRef(L, -1);
        struct OwnedRefGuard
        {
            lua_State* state;
            int ref;
            ~OwnedRefGuard()
            {
                if (ref != LUA_NOREF)
                    luaL_unref(state, LUA_REGISTRYINDEX, ref);
            }
        } refGuard{L, ownedRef};
        Il2CppDelegate* created = DelegateMarshal::CreateFromFuncRef(L, retKlass, ownedRef, /*allowNilValueReturn*/ true);
        refGuard.ref = LUA_NOREF;
        return reinterpret_cast<Il2CppObject*>(created);
    }

    il2cpp::vm::Exception::Raise(il2cpp::vm::Exception::GetInvalidOperationException("returnType is not a delegate type nor LuaFunction"));
    return nullptr;
}

static int32_t LuaIl2CppAppDomain_GetGlobalTableRefInternal()
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
#if ZLUA_USE_LUAJIT || (ZLUA_LUA_API_FAMILY < 502)
    lua_pushvalue(L, LUA_GLOBALSINDEX);
#else
    lua_pushglobaltable(L);
#endif
    return LuaUtil::ToLuaRef(L);
}

static int32_t LuaIl2CppAppDomain_NewTableRefInternal()
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    lua_createtable(L, 0, 0);
    return LuaUtil::ToLuaRef(L);
}

static int32_t LuaIl2CppAppDomain_CloneRefInternal(int32_t luaRef)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, luaRef);
    return LuaUtil::ToLuaRef(L);
}

static void LuaIl2CppAppDomain_ReleaseRefInternal(int64_t domainId, int32_t luaRef, bool fromFinalizer)
{
    if (luaRef <= 0 || domainId <= 0)
        return;
    const uintptr_t expectedDomain = static_cast<uintptr_t>(domainId);
    if (fromFinalizer)
    {
        LuaEnv::AddPendingRef(expectedDomain, luaRef);
        return;
    }
    LuaEnv::EnsureMainThread();
    lua_State* L = LuaEnv::GetState();
    if (L != nullptr && LuaEnv::GetDomainId() == expectedDomain)
        luaL_unref(L, LUA_REGISTRYINDEX, luaRef);
}

static bool LuaIl2CppAppDomain_RefEqualsInternal(int32_t refA, int32_t refB)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, refA);
    lua_rawgeti(L, LUA_REGISTRYINDEX, refB);
    return lua_rawequal(L, -1, -2) != 0;
}

static int32_t LuaIl2CppAppDomain_RefHashCodeInternal(int32_t luaRef)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, luaRef);
    const uint64_t p = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(lua_topointer(L, -1)));
    return static_cast<int32_t>(static_cast<uint32_t>(p ^ (p >> 32)));
}

static int ProtectedGetTableTrampoline(lua_State* L)
{
    lua_gettable(L, 1);
    return 1;
}

static int ProtectedSetTableTrampoline(lua_State* L)
{
    lua_settable(L, 1);
    return 0;
}

// Expects [tbl, key] on stack top; replaces key with tbl[key].
static void ProtectedTableGet(lua_State* L)
{
    if (lua_istable(L, -2))
    {
        if (lua_getmetatable(L, -2) == 0)
        {
            lua_rawget(L, -2);
            return;
        }
        lua_pop(L, 1);
    }

    const int keyIdx = lua_gettop(L);
    const int tblIdx = keyIdx - 1;
    lua_pushcfunction(L, ProtectedGetTableTrampoline);
    lua_pushvalue(L, tblIdx);
    lua_pushvalue(L, keyIdx);
    if (ProtectedLuaCall(L, 2, 1, 0) != LUA_OK)
    {
        const std::string err = LuaUtil::FormatErrorObject(L, -1);
        lua_pop(L, 2); // err + key
        LuaException::Throw(err);
    }
    lua_remove(L, keyIdx);
}

// Expects [tbl, key, val] on stack top; pops key and val, leaving tbl on top.
static void ProtectedTableSet(lua_State* L)
{
    const int keyType = lua_type(L, -2);
    if (keyType == LUA_TNIL)
    {
        lua_pop(L, 2);
        il2cpp::vm::Exception::Raise(il2cpp::vm::Exception::GetArgumentNullException("key"));
    }
    if (keyType == LUA_TNUMBER && std::isnan(lua_tonumber(L, -2)))
    {
        lua_pop(L, 2);
        il2cpp::vm::Exception::Raise(il2cpp::vm::Exception::GetArgumentException("key", "Lua table key cannot be NaN."));
    }

    if (lua_istable(L, -3))
    {
        if (lua_getmetatable(L, -3) == 0)
        {
            lua_rawset(L, -3);
            return;
        }
        lua_pop(L, 1);
    }

    const int valIdx = lua_gettop(L);
    const int keyIdx = valIdx - 1;
    const int tblIdx = valIdx - 2;
    lua_pushcfunction(L, ProtectedSetTableTrampoline);
    lua_pushvalue(L, tblIdx);
    lua_pushvalue(L, keyIdx);
    lua_pushvalue(L, valIdx);
    if (ProtectedLuaCall(L, 3, 0, 0) != LUA_OK)
    {
        const std::string err = LuaUtil::FormatErrorObject(L, -1);
        lua_pop(L, 3); // err + val + key
        LuaException::Throw(err);
    }
    lua_pop(L, 2); // val + key
}

static Il2CppObject* LuaIl2CppAppDomain_TableGetInternal(int32_t tableRef, Il2CppObject* key, Il2CppReflectionType* valueType, bool ownOnly, bool* found)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    if (ZLUA_UNLIKELY(!lua_checkstack(L, 12)))
        LuaException::Throw("zlua: Lua stack overflow");
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    PushManagedAny(L, key);
    if (ownOnly)
        lua_rawget(L, -2);
    else
        ProtectedTableGet(L);
    if (lua_isnil(L, -1))
    {
        *found = false;
        return nullptr;
    }
    *found = true;
    Il2CppClass* valKlass = valueType != nullptr ? il2cpp::vm::Class::FromIl2CppType(valueType->type) : nullptr;
    return PopTypedManaged(L, -1, valKlass);
}

static Il2CppObject* LuaIl2CppAppDomain_ListElementInternal(int32_t tableRef, int32_t index, Il2CppReflectionType* valueType,
                                                         bool convertTables, bool* accepted)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    if (ZLUA_UNLIKELY(!lua_checkstack(L, 12)))
        LuaException::Throw("zlua: Lua stack overflow");
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    lua_rawgeti(L, -1, index);
    Il2CppClass* klass = il2cpp::vm::Class::FromIl2CppType(valueType->type);
    const int kind = lua_type(L, -1);
    if (kind == LUA_TNIL || (kind == LUA_TTABLE && convertTables))
    {
        *accepted = true;
        return PopTypedManaged(L, -1, klass);
    }
    Il2CppObject* value = nullptr;
    *accepted = TryPopEntryManaged(L, -1, klass, &value);
    return value;
}

static void LuaIl2CppAppDomain_TableSetInternal(int32_t tableRef, Il2CppObject* key, Il2CppObject* value)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    if (ZLUA_UNLIKELY(!lua_checkstack(L, 12)))
        LuaException::Throw("zlua: Lua stack overflow");
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    PushManagedAny(L, key);
    PushManagedAny(L, value);
    ProtectedTableSet(L);
}

// Raw-only fast lookup (never invokes __index, avoiding double __index on fallback).
static void PushTableAndRawGetFieldByIl2CppString(lua_State* L, int32_t tableRef, Il2CppString* key)
{
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    if (key == nullptr)
    {
        lua_pushnil(L);
        return;
    }
    const Il2CppChar* chars = il2cpp::utils::StringUtils::GetChars(key);
    const int32_t len = il2cpp::utils::StringUtils::GetLength(key);
    if (len < 128)
    {
        char buf[128];
        int32_t i = 0;
        for (; i < len; ++i)
        {
            const Il2CppChar c = chars[i];
            if (c == 0 || c > 0x7F)
                break;
            buf[i] = static_cast<char>(c);
        }
        if (i == len)
        {
            lua_pushlstring(L, buf, static_cast<size_t>(len));
            lua_rawget(L, -2);
            return;
        }
    }
    StringMarshal::Push(L, key);
    lua_rawget(L, -2);
}

static bool TryWriteAsciiKey(Il2CppString* key, char* buf, int32_t cap, size_t* outLen = nullptr)
{
    if (key == nullptr)
        return false;
    const Il2CppChar* chars = il2cpp::utils::StringUtils::GetChars(key);
    const int32_t len = il2cpp::utils::StringUtils::GetLength(key);
    if (len >= cap)
        return false;
    for (int32_t i = 0; i < len; ++i)
    {
        const Il2CppChar c = chars[i];
        if (c == 0 || c > 0x7F)
            return false;
        buf[i] = static_cast<char>(c);
    }
    buf[len] = '\0';
    if (outLen != nullptr)
        *outLen = static_cast<size_t>(len);
    return true;
}

static constexpr int32_t kFastTblKeyBufCap = 41; // LUAI_MAXSHORTLEN (40) + NUL

#if defined(ZLUA_VM) && defined(ZLUA_FASTMT_V3)
static constexpr uint32_t kTblKeyCacheSize = 64;
static Il2CppString** s_tblKeyCsRoots = nullptr;
static const void* s_tblKeyLuaStrs[kTblKeyCacheSize] = {};
static uintptr_t s_tblKeyDomainId = 0;
static int s_tblKeyLuaRootsRef = LUA_NOREF;

static void ResetTblKeyCache(lua_State* L, uintptr_t curDomain)
{
    if (s_tblKeyCsRoots == nullptr)
    {
        s_tblKeyCsRoots = static_cast<Il2CppString**>(
            il2cpp::gc::GarbageCollector::AllocateFixed(kTblKeyCacheSize * sizeof(Il2CppString*), nullptr));
    }
    if (s_tblKeyCsRoots != nullptr)
    {
        for (uint32_t i = 0; i < kTblKeyCacheSize; ++i)
        {
            il2cpp::gc::WriteBarrier::GenericStoreNull(&s_tblKeyCsRoots[i]);
            s_tblKeyLuaStrs[i] = nullptr;
        }
    }
    if (!lua_checkstack(L, 2))
    {
        s_tblKeyLuaRootsRef = LUA_NOREF;
        s_tblKeyDomainId = 0;
        return;
    }
    lua_createtable(L, static_cast<int>(kTblKeyCacheSize), 0);
    s_tblKeyLuaRootsRef = luaL_ref(L, LUA_REGISTRYINDEX);
    s_tblKeyDomainId = curDomain;
}

static inline const void* TryGetCachedLuaShortStr(lua_State* L, Il2CppString* key)
{
    if (ZLUA_UNLIKELY(key == nullptr))
        return nullptr;
    const uintptr_t curDomain = LuaEnv::GetDomainId();
    if (ZLUA_UNLIKELY(s_tblKeyDomainId != curDomain || s_tblKeyCsRoots == nullptr || s_tblKeyLuaRootsRef == LUA_NOREF))
    {
        ResetTblKeyCache(L, curDomain);
        if (s_tblKeyCsRoots == nullptr || s_tblKeyLuaRootsRef == LUA_NOREF)
            return nullptr;
    }
    const uint32_t slot = static_cast<uint32_t>((reinterpret_cast<uintptr_t>(key) >> 4) & (kTblKeyCacheSize - 1));
    if (ZLUA_LIKELY(s_tblKeyCsRoots[slot] == key))
        return s_tblKeyLuaStrs[slot];

    char fastBuf[kFastTblKeyBufCap];
    size_t fastLen = 0;
    if (!TryWriteAsciiKey(key, fastBuf, kFastTblKeyBufCap, &fastLen))
        return nullptr;

    void* ts = zlua_fast_intern_shortstr(L, fastBuf, fastLen, s_tblKeyLuaRootsRef, static_cast<int>(slot + 1));
    if (ts == nullptr)
        return nullptr;
    s_tblKeyLuaStrs[slot] = ts;
    il2cpp::gc::WriteBarrier::GenericStore(&s_tblKeyCsRoots[slot], key);
    return ts;
}
#endif

void XLuaCompatInternalCalls::ShutdownState()
{
#if defined(ZLUA_VM) && defined(ZLUA_FASTMT_V3)
    if (s_tblKeyCsRoots != nullptr)
    {
        for (uint32_t i = 0; i < kTblKeyCacheSize; ++i)
        {
            il2cpp::gc::WriteBarrier::GenericStoreNull(&s_tblKeyCsRoots[i]);
            s_tblKeyLuaStrs[i] = nullptr;
        }
    }
    else
    {
        std::memset(s_tblKeyLuaStrs, 0, sizeof(s_tblKeyLuaStrs));
    }
    s_tblKeyLuaRootsRef = LUA_NOREF;
    s_tblKeyDomainId = 0;
#endif
}

static bool LuaIl2CppAppDomain_TableTryGetIntByStringInternal(int32_t tableRef, Il2CppString* key, int32_t* value)
{
    lua_State* L = RequireActiveState();
#if defined(ZLUA_VM) && defined(ZLUA_FASTMT_V3)
    if (const void* ts = TryGetCachedLuaShortStr(L, key))
    {
        const int rc = zlua_fast_tbl_get_i32_ts(L, tableRef, ts, value);
        if (ZLUA_LIKELY(rc > 0))
            return true;
        if (rc == 0)
        {
            *value = 0;
            return false;
        }
    }
#elif defined(ZLUA_FASTMT_V3)
    char fastBuf[kFastTblKeyBufCap];
    size_t fastLen = 0;
    if (ZLUA_LIKELY(TryWriteAsciiKey(key, fastBuf, kFastTblKeyBufCap, &fastLen)))
    {
        const int rc = zlua_fast_tbl_get_i32(L, tableRef, fastBuf, fastLen, value);
        if (ZLUA_LIKELY(rc > 0))
            return true;
        if (rc == 0)
        {
            *value = 0;
            return false;
        }
    }
#endif
    LuaStackGuard guard(L);
    if (ZLUA_UNLIKELY(!lua_checkstack(L, 4)))
        LuaException::Throw("zlua: Lua stack overflow");
    PushTableAndRawGetFieldByIl2CppString(L, tableRef, key);
#if defined(ZLUA_FASTMT_V2)
    int32_t fastVal;
    if (ZLUA_LIKELY(zlua_fast_pop_i32(L, -1, &fastVal)))
    {
        *value = fastVal;
        return true;
    }
#endif
    if (lua_type(L, -1) == LUA_TNUMBER)
    {
        if (lua_isinteger(L, -1))
        {
            const int64_t lv = zlua_to_int64(L, -1);
            if (lv >= INT32_MIN && lv <= INT32_MAX)
            {
                *value = static_cast<int32_t>(lv);
                return true;
            }
        }
        else
        {
            const double dv = lua_tonumber(L, -1);
            if (std::isfinite(dv) && dv >= static_cast<double>(INT32_MIN) && dv <= static_cast<double>(INT32_MAX))
            {
                *value = static_cast<int32_t>(dv);
                return true;
            }
        }
    }
    *value = 0;
    return false;
}

static bool LuaIl2CppAppDomain_TableTryGetLongByStringInternal(int32_t tableRef, Il2CppString* key, int64_t* value)
{
    lua_State* L = RequireActiveState();
#if defined(ZLUA_VM) && defined(ZLUA_FASTMT_V3)
    if (const void* ts = TryGetCachedLuaShortStr(L, key))
    {
        const int rc = zlua_fast_tbl_get_i64_ts(L, tableRef, ts, value);
        if (ZLUA_LIKELY(rc > 0))
            return true;
        if (rc == 0)
        {
            *value = 0;
            return false;
        }
    }
#elif defined(ZLUA_FASTMT_V3)
    char fastBuf[kFastTblKeyBufCap];
    size_t fastLen = 0;
    if (ZLUA_LIKELY(TryWriteAsciiKey(key, fastBuf, kFastTblKeyBufCap, &fastLen)))
    {
        const int rc = zlua_fast_tbl_get_i64(L, tableRef, fastBuf, fastLen, value);
        if (ZLUA_LIKELY(rc > 0))
            return true;
        if (rc == 0)
        {
            *value = 0;
            return false;
        }
    }
#endif
    LuaStackGuard guard(L);
    if (ZLUA_UNLIKELY(!lua_checkstack(L, 4)))
        LuaException::Throw("zlua: Lua stack overflow");
    PushTableAndRawGetFieldByIl2CppString(L, tableRef, key);
#if defined(ZLUA_FASTMT_V2)
    int64_t fastVal;
    if (ZLUA_LIKELY(zlua_fast_pop_i64(L, -1, &fastVal)))
    {
        *value = fastVal;
        return true;
    }
#endif
    if (lua_type(L, -1) == LUA_TNUMBER)
    {
        if (lua_isinteger(L, -1))
        {
            *value = zlua_to_int64(L, -1);
            return true;
        }
        const double dv = lua_tonumber(L, -1);
        if (std::isfinite(dv) && dv >= -9223372036854775808.0 && dv < 9223372036854775808.0)
        {
            *value = static_cast<int64_t>(dv);
            return true;
        }
    }
#if ZLUA_USE_LUAJIT || (ZLUA_LUA_API_FAMILY < 503)
    else if (lua_type(L, -1) == LUA_TUSERDATA)
    {
        try
        {
            *value = PrimitiveMarshal::PopInt64(L, -1);
            return true;
        }
        catch (...)
        {
        }
    }
#endif
    *value = 0;
    return false;
}

static bool LuaIl2CppAppDomain_TableTryGetFloatByStringInternal(int32_t tableRef, Il2CppString* key, float* value)
{
    lua_State* L = RequireActiveState();
#if defined(ZLUA_VM) && defined(ZLUA_FASTMT_V3)
    if (const void* ts = TryGetCachedLuaShortStr(L, key))
    {
        double fastVal;
        const int rc = zlua_fast_tbl_get_f64_ts(L, tableRef, ts, &fastVal);
        if (ZLUA_LIKELY(rc > 0))
        {
            *value = static_cast<float>(fastVal);
            return true;
        }
        if (rc == 0)
        {
            *value = 0.0f;
            return false;
        }
    }
#elif defined(ZLUA_FASTMT_V3)
    char fastBuf[kFastTblKeyBufCap];
    size_t fastLen = 0;
    if (ZLUA_LIKELY(TryWriteAsciiKey(key, fastBuf, kFastTblKeyBufCap, &fastLen)))
    {
        double fastVal;
        const int rc = zlua_fast_tbl_get_f64(L, tableRef, fastBuf, fastLen, &fastVal);
        if (ZLUA_LIKELY(rc > 0))
        {
            *value = static_cast<float>(fastVal);
            return true;
        }
        if (rc == 0)
        {
            *value = 0.0f;
            return false;
        }
    }
#endif
    LuaStackGuard guard(L);
    if (ZLUA_UNLIKELY(!lua_checkstack(L, 4)))
        LuaException::Throw("zlua: Lua stack overflow");
    PushTableAndRawGetFieldByIl2CppString(L, tableRef, key);
#if defined(ZLUA_FASTMT_V2)
    double fastVal;
    if (ZLUA_LIKELY(zlua_fast_pop_f64(L, -1, &fastVal)))
    {
        *value = static_cast<float>(fastVal);
        return true;
    }
#endif
    if (lua_type(L, -1) == LUA_TNUMBER)
    {
        *value = static_cast<float>(lua_tonumber(L, -1));
        return true;
    }
    *value = 0.0f;
    return false;
}

static bool LuaIl2CppAppDomain_TableTryGetDoubleByStringInternal(int32_t tableRef, Il2CppString* key, double* value)
{
    lua_State* L = RequireActiveState();
#if defined(ZLUA_VM) && defined(ZLUA_FASTMT_V3)
    if (const void* ts = TryGetCachedLuaShortStr(L, key))
    {
        const int rc = zlua_fast_tbl_get_f64_ts(L, tableRef, ts, value);
        if (ZLUA_LIKELY(rc > 0))
            return true;
        if (rc == 0)
        {
            *value = 0.0;
            return false;
        }
    }
#elif defined(ZLUA_FASTMT_V3)
    char fastBuf[kFastTblKeyBufCap];
    size_t fastLen = 0;
    if (ZLUA_LIKELY(TryWriteAsciiKey(key, fastBuf, kFastTblKeyBufCap, &fastLen)))
    {
        const int rc = zlua_fast_tbl_get_f64(L, tableRef, fastBuf, fastLen, value);
        if (ZLUA_LIKELY(rc > 0))
            return true;
        if (rc == 0)
        {
            *value = 0.0;
            return false;
        }
    }
#endif
    LuaStackGuard guard(L);
    if (ZLUA_UNLIKELY(!lua_checkstack(L, 4)))
        LuaException::Throw("zlua: Lua stack overflow");
    PushTableAndRawGetFieldByIl2CppString(L, tableRef, key);
#if defined(ZLUA_FASTMT_V2)
    double fastVal;
    if (ZLUA_LIKELY(zlua_fast_pop_f64(L, -1, &fastVal)))
    {
        *value = fastVal;
        return true;
    }
#endif
    if (lua_type(L, -1) == LUA_TNUMBER)
    {
        *value = lua_tonumber(L, -1);
        return true;
    }
    *value = 0.0;
    return false;
}

static bool LuaIl2CppAppDomain_TableTryGetBoolByStringInternal(int32_t tableRef, Il2CppString* key, bool* value)
{
    lua_State* L = RequireActiveState();
#if defined(ZLUA_VM) && defined(ZLUA_FASTMT_V3)
    if (const void* ts = TryGetCachedLuaShortStr(L, key))
    {
        int fastVal;
        const int rc = zlua_fast_tbl_get_bool_ts(L, tableRef, ts, &fastVal);
        if (ZLUA_LIKELY(rc > 0))
        {
            *value = fastVal != 0;
            return true;
        }
        if (rc == 0)
        {
            *value = false;
            return false;
        }
    }
#elif defined(ZLUA_FASTMT_V3)
    char fastBuf[kFastTblKeyBufCap];
    size_t fastLen = 0;
    if (ZLUA_LIKELY(TryWriteAsciiKey(key, fastBuf, kFastTblKeyBufCap, &fastLen)))
    {
        int fastVal;
        const int rc = zlua_fast_tbl_get_bool(L, tableRef, fastBuf, fastLen, &fastVal);
        if (ZLUA_LIKELY(rc > 0))
        {
            *value = fastVal != 0;
            return true;
        }
        if (rc == 0)
        {
            *value = false;
            return false;
        }
    }
#endif
    LuaStackGuard guard(L);
    if (ZLUA_UNLIKELY(!lua_checkstack(L, 4)))
        LuaException::Throw("zlua: Lua stack overflow");
    PushTableAndRawGetFieldByIl2CppString(L, tableRef, key);
    if (lua_type(L, -1) == LUA_TBOOLEAN)
    {
        *value = lua_toboolean(L, -1) != 0;
        return true;
    }
    *value = false;
    return false;
}

static bool LuaIl2CppAppDomain_TableTryGetStringByStringInternal(int32_t tableRef, Il2CppString* key, Il2CppString** value)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    PushTableAndRawGetFieldByIl2CppString(L, tableRef, key);
    const int vt = lua_type(L, -1);
    if (vt == LUA_TSTRING)
    {
        Il2CppString* s = StringMarshal::Pop(L, -1);
        il2cpp::gc::WriteBarrier::GenericStore(value, s);
        return true;
    }
    if (vt == LUA_TNIL)
    {
        if (lua_getmetatable(L, -2) == 0)
        {
            il2cpp::gc::WriteBarrier::GenericStoreNull(value);
            return true;
        }
        lua_pop(L, 1);
    }
    il2cpp::gc::WriteBarrier::GenericStoreNull(value);
    return false;
}

static void LuaIl2CppAppDomain_TableSetIntByStringInternal(int32_t tableRef, Il2CppString* key, int32_t value)
{
    lua_State* L = RequireActiveState();
    if (key == nullptr)
        il2cpp::vm::Exception::Raise(il2cpp::vm::Exception::GetArgumentNullException("key"));
#if defined(ZLUA_VM) && defined(ZLUA_FASTMT_V3)
    if (const void* ts = TryGetCachedLuaShortStr(L, key))
    {
        if (ZLUA_LIKELY(zlua_fast_tbl_set_i32_ts(L, tableRef, ts, value)))
            return;
    }
#elif defined(ZLUA_FASTMT_V3)
    char fastBuf[kFastTblKeyBufCap];
    size_t fastLen = 0;
    if (ZLUA_LIKELY(TryWriteAsciiKey(key, fastBuf, kFastTblKeyBufCap, &fastLen)))
    {
        if (ZLUA_LIKELY(zlua_fast_tbl_set_i32(L, tableRef, fastBuf, fastLen, value)))
            return;
    }
#endif
    LuaStackGuard guard(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    StringMarshal::Push(L, key);
    lua_pushinteger(L, value);
    ProtectedTableSet(L);
}

static void LuaIl2CppAppDomain_TableSetLongByStringInternal(int32_t tableRef, Il2CppString* key, int64_t value)
{
    lua_State* L = RequireActiveState();
    if (key == nullptr)
        il2cpp::vm::Exception::Raise(il2cpp::vm::Exception::GetArgumentNullException("key"));
#if defined(ZLUA_VM) && defined(ZLUA_FASTMT_V3)
    if (const void* ts = TryGetCachedLuaShortStr(L, key))
    {
        if (ZLUA_LIKELY(zlua_fast_tbl_set_i64_ts(L, tableRef, ts, value)))
            return;
    }
#elif defined(ZLUA_FASTMT_V3)
    char fastBuf[kFastTblKeyBufCap];
    size_t fastLen = 0;
    if (ZLUA_LIKELY(TryWriteAsciiKey(key, fastBuf, kFastTblKeyBufCap, &fastLen)))
    {
        if (ZLUA_LIKELY(zlua_fast_tbl_set_i64(L, tableRef, fastBuf, fastLen, value)))
            return;
    }
#endif
    LuaStackGuard guard(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    StringMarshal::Push(L, key);
    PrimitiveMarshal::PushInt64(L, value);
    ProtectedTableSet(L);
}

static void LuaIl2CppAppDomain_TableSetFloatByStringInternal(int32_t tableRef, Il2CppString* key, float value)
{
    lua_State* L = RequireActiveState();
    if (key == nullptr)
        il2cpp::vm::Exception::Raise(il2cpp::vm::Exception::GetArgumentNullException("key"));
#if defined(ZLUA_VM) && defined(ZLUA_FASTMT_V3)
    if (const void* ts = TryGetCachedLuaShortStr(L, key))
    {
        if (ZLUA_LIKELY(zlua_fast_tbl_set_f64_ts(L, tableRef, ts, static_cast<double>(value))))
            return;
    }
#elif defined(ZLUA_FASTMT_V3)
    char fastBuf[kFastTblKeyBufCap];
    size_t fastLen = 0;
    if (ZLUA_LIKELY(TryWriteAsciiKey(key, fastBuf, kFastTblKeyBufCap, &fastLen)))
    {
        if (ZLUA_LIKELY(zlua_fast_tbl_set_f64(L, tableRef, fastBuf, fastLen, static_cast<double>(value))))
            return;
    }
#endif
    LuaStackGuard guard(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    StringMarshal::Push(L, key);
    lua_pushnumber(L, value);
    ProtectedTableSet(L);
}

static void LuaIl2CppAppDomain_TableSetDoubleByStringInternal(int32_t tableRef, Il2CppString* key, double value)
{
    lua_State* L = RequireActiveState();
    if (key == nullptr)
        il2cpp::vm::Exception::Raise(il2cpp::vm::Exception::GetArgumentNullException("key"));
#if defined(ZLUA_VM) && defined(ZLUA_FASTMT_V3)
    if (const void* ts = TryGetCachedLuaShortStr(L, key))
    {
        if (ZLUA_LIKELY(zlua_fast_tbl_set_f64_ts(L, tableRef, ts, value)))
            return;
    }
#elif defined(ZLUA_FASTMT_V3)
    char fastBuf[kFastTblKeyBufCap];
    size_t fastLen = 0;
    if (ZLUA_LIKELY(TryWriteAsciiKey(key, fastBuf, kFastTblKeyBufCap, &fastLen)))
    {
        if (ZLUA_LIKELY(zlua_fast_tbl_set_f64(L, tableRef, fastBuf, fastLen, value)))
            return;
    }
#endif
    LuaStackGuard guard(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    StringMarshal::Push(L, key);
    lua_pushnumber(L, value);
    ProtectedTableSet(L);
}

static void LuaIl2CppAppDomain_TableSetBoolByStringInternal(int32_t tableRef, Il2CppString* key, bool value)
{
    lua_State* L = RequireActiveState();
    if (key == nullptr)
        il2cpp::vm::Exception::Raise(il2cpp::vm::Exception::GetArgumentNullException("key"));
#if defined(ZLUA_VM) && defined(ZLUA_FASTMT_V3)
    if (const void* ts = TryGetCachedLuaShortStr(L, key))
    {
        if (ZLUA_LIKELY(zlua_fast_tbl_set_bool_ts(L, tableRef, ts, value ? 1 : 0)))
            return;
    }
#elif defined(ZLUA_FASTMT_V3)
    char fastBuf[kFastTblKeyBufCap];
    size_t fastLen = 0;
    if (ZLUA_LIKELY(TryWriteAsciiKey(key, fastBuf, kFastTblKeyBufCap, &fastLen)))
    {
        if (ZLUA_LIKELY(zlua_fast_tbl_set_bool(L, tableRef, fastBuf, fastLen, value ? 1 : 0)))
            return;
    }
#endif
    LuaStackGuard guard(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    StringMarshal::Push(L, key);
    lua_pushboolean(L, value ? 1 : 0);
    ProtectedTableSet(L);
}

static void LuaIl2CppAppDomain_TableSetStringByStringInternal(int32_t tableRef, Il2CppString* key, Il2CppString* value)
{
    lua_State* L = RequireActiveState();
    if (key == nullptr)
        il2cpp::vm::Exception::Raise(il2cpp::vm::Exception::GetArgumentNullException("key"));
    LuaStackGuard guard(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    StringMarshal::Push(L, key);
    if (value == nullptr)
        lua_pushnil(L);
    else
        StringMarshal::Push(L, value);
    ProtectedTableSet(L);
}

static bool LuaIl2CppAppDomain_TableTryGetIntByIntInternal(int32_t tableRef, int32_t key, int32_t* value)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    lua_pushinteger(L, key);
    lua_rawget(L, -2);
    if (lua_type(L, -1) == LUA_TNUMBER)
    {
        if (lua_isinteger(L, -1))
        {
            const int64_t lv = zlua_to_int64(L, -1);
            if (lv >= INT32_MIN && lv <= INT32_MAX)
            {
                *value = static_cast<int32_t>(lv);
                return true;
            }
        }
        else
        {
            const double dv = lua_tonumber(L, -1);
            if (std::isfinite(dv) && dv >= static_cast<double>(INT32_MIN) && dv <= static_cast<double>(INT32_MAX))
            {
                *value = static_cast<int32_t>(dv);
                return true;
            }
        }
    }
    *value = 0;
    return false;
}

static bool LuaIl2CppAppDomain_TableTryGetDoubleByIntInternal(int32_t tableRef, int32_t key, double* value)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    lua_pushinteger(L, key);
    lua_rawget(L, -2);
    if (lua_type(L, -1) == LUA_TNUMBER)
    {
        *value = lua_tonumber(L, -1);
        return true;
    }
    *value = 0.0;
    return false;
}

static bool LuaIl2CppAppDomain_TableTryGetStringByIntInternal(int32_t tableRef, int32_t key, Il2CppString** value)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    lua_pushinteger(L, key);
    lua_rawget(L, -2);
    const int vt = lua_type(L, -1);
    if (vt == LUA_TSTRING)
    {
        Il2CppString* s = StringMarshal::Pop(L, -1);
        il2cpp::gc::WriteBarrier::GenericStore(value, s);
        return true;
    }
    if (vt == LUA_TNIL)
    {
        if (lua_getmetatable(L, -2) == 0)
        {
            il2cpp::gc::WriteBarrier::GenericStoreNull(value);
            return true;
        }
        lua_pop(L, 1);
    }
    il2cpp::gc::WriteBarrier::GenericStoreNull(value);
    return false;
}

static void LuaIl2CppAppDomain_TableSetIntByIntInternal(int32_t tableRef, int32_t key, int32_t value)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    lua_pushinteger(L, key);
    lua_pushinteger(L, value);
    ProtectedTableSet(L);
}

static void LuaIl2CppAppDomain_TableSetDoubleByIntInternal(int32_t tableRef, int32_t key, double value)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    lua_pushinteger(L, key);
    lua_pushnumber(L, value);
    ProtectedTableSet(L);
}

static void LuaIl2CppAppDomain_TableSetStringByIntInternal(int32_t tableRef, int32_t key, Il2CppString* value)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    lua_pushinteger(L, key);
    if (value == nullptr)
        lua_pushnil(L);
    else
        StringMarshal::Push(L, value);
    ProtectedTableSet(L);
}

static bool LuaIl2CppAppDomain_TableContainsKeyInternal(int32_t tableRef, Il2CppObject* key)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    PushManagedAny(L, key);
    ProtectedTableGet(L);
    return !lua_isnil(L, -1);
}

static std::vector<std::string> SplitDotPath(const std::string& path)
{
    std::vector<std::string> parts;
    size_t start = 0;
    while (true)
    {
        size_t pos = path.find('.', start);
        if (pos == std::string::npos)
        {
            parts.push_back(path.substr(start));
            break;
        }
        parts.push_back(path.substr(start, pos - start));
        start = pos + 1;
    }
    return parts;
}

static Il2CppObject* LuaIl2CppAppDomain_TableGetInPathInternal(int32_t tableRef, Il2CppString* path, Il2CppReflectionType* valueType, bool* found)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    if (ZLUA_UNLIKELY(!lua_checkstack(L, 12)))
        LuaException::Throw("zlua: Lua stack overflow");
    if (path == nullptr)
        il2cpp::vm::Exception::Raise(il2cpp::vm::Exception::GetArgumentNullException("path"));
    std::string pathStr = ManagedStringToUtf8(path);

    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    std::vector<std::string> parts = SplitDotPath(pathStr);
    for (const std::string& part : parts)
    {
        const int curType = lua_type(L, -1);
        if (curType != LUA_TTABLE && curType != LUA_TUSERDATA)
        {
            *found = false;
            return nullptr;
        }
        lua_pushlstring(L, part.c_str(), part.size());
        ProtectedTableGet(L);
        lua_remove(L, -2);
        if (lua_isnil(L, -1))
        {
            *found = false;
            return nullptr;
        }
    }

    *found = true;
    Il2CppClass* valKlass = valueType != nullptr ? il2cpp::vm::Class::FromIl2CppType(valueType->type) : nullptr;
    return PopTypedManaged(L, -1, valKlass);
}

static void LuaIl2CppAppDomain_TableSetInPathInternal(int32_t tableRef, Il2CppString* path, Il2CppObject* value)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    if (ZLUA_UNLIKELY(!lua_checkstack(L, 12)))
        LuaException::Throw("zlua: Lua stack overflow");
    if (path == nullptr)
        il2cpp::vm::Exception::Raise(il2cpp::vm::Exception::GetArgumentNullException("path"));
    std::string pathStr = ManagedStringToUtf8(path);

    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    std::vector<std::string> parts = SplitDotPath(pathStr);
    for (size_t i = 0; i + 1 < parts.size(); ++i)
    {
        lua_pushlstring(L, parts[i].c_str(), parts[i].size());
        ProtectedTableGet(L);
        const int curType = lua_type(L, -1);
        if (curType != LUA_TTABLE && curType != LUA_TUSERDATA)
            LuaException::ThrowFormat("SetInPath failed: '%s' in '%s' is not indexable", parts[i].c_str(), pathStr.c_str());
        lua_remove(L, -2);
    }

    const std::string& leaf = parts.back();
    lua_pushlstring(L, leaf.c_str(), leaf.size());
    PushManagedAny(L, value);
    ProtectedTableSet(L);
}

static int32_t LuaIl2CppAppDomain_TableLengthInternal(int32_t tableRef)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
#if ZLUA_USE_LUAJIT || (ZLUA_LUA_API_FAMILY < 502)
    return static_cast<int32_t>(lua_objlen(L, -1));
#else
    return static_cast<int32_t>(lua_rawlen(L, -1));
#endif
}

static void LuaIl2CppAppDomain_TableSetMetaTableInternal(int32_t tableRef, int32_t metaTableRef)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    if (metaTableRef > 0)
        lua_rawgeti(L, LUA_REGISTRYINDEX, metaTableRef);
    else
        lua_pushnil(L);
    lua_setmetatable(L, -2);
}

static Il2CppObject* LuaIl2CppAppDomain_TableCastInternal(int32_t tableRef, Il2CppReflectionType* targetType)
{
    lua_State* L = RequireActiveState();
    if (targetType == nullptr)
        return nullptr;
    Il2CppClass* klass = il2cpp::vm::Class::FromIl2CppType(targetType->type);
    if (klass != nullptr && klass->rank == 1 && klass->byval_arg.type == IL2CPP_TYPE_SZARRAY)
    {
        LuaStackGuard guard(L);
        lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
        return reinterpret_cast<Il2CppObject*>(ArrayMarshal::PopFromTable(L, -1, klass));
    }
    return nullptr;
}

struct LuaRefListGuard
{
    lua_State* L;
    std::vector<int> refs;
    explicit LuaRefListGuard(lua_State* state) : L(state) {}
    ~LuaRefListGuard()
    {
        for (int r : refs)
        {
            if (r > 0)
                luaL_unref(L, LUA_REGISTRYINDEX, r);
        }
    }
};

static Il2CppArray* LuaIl2CppAppDomain_TableGetKeysInternal(int32_t tableRef, Il2CppReflectionType* keyType)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    if (ZLUA_UNLIKELY(!lua_checkstack(L, 12)))
        LuaException::Throw("zlua: Lua stack overflow");
    Il2CppClass* keyKlass = keyType != nullptr ? il2cpp::vm::Class::FromIl2CppType(keyType->type) : il2cpp_defaults.object_class;

    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    const int tblIdx = lua_gettop(L);

    LuaRefListGuard keyRefs(L);
    lua_pushnil(L);
    while (lua_next(L, tblIdx) != 0)
    {
        lua_pop(L, 1); // pop value
        lua_pushvalue(L, -1); // dup key
        keyRefs.refs.push_back(luaL_ref(L, LUA_REGISTRYINDEX));
    }

    Il2CppArray* tempArr = il2cpp::vm::Array::New(il2cpp_defaults.object_class, (il2cpp_array_size_t)keyRefs.refs.size());
    il2cpp_array_size_t outCount = 0;
    for (size_t i = 0; i < keyRefs.refs.size(); ++i)
    {
        const int r = keyRefs.refs[i];
        keyRefs.refs[i] = LUA_NOREF;
        lua_rawgeti(L, LUA_REGISTRYINDEX, r);
        luaL_unref(L, LUA_REGISTRYINDEX, r);
        Il2CppObject* k = nullptr;
        if (TryPopEntryManaged(L, -1, keyKlass, &k))
        {
            il2cpp_array_setref(tempArr, outCount, k);
            outCount++;
        }
        lua_pop(L, 1);
    }

    if (outCount == tempArr->max_length)
        return tempArr;

    Il2CppArray* shrunk = il2cpp::vm::Array::New(il2cpp_defaults.object_class, outCount);
    for (il2cpp_array_size_t i = 0; i < outCount; ++i)
        il2cpp_array_setref(shrunk, i, il2cpp_array_get(tempArr, Il2CppObject*, i));
    return shrunk;
}

static void LuaIl2CppAppDomain_TableGetEntriesInternal(int32_t tableRef, Il2CppReflectionType* keyType, Il2CppReflectionType* valueType,
                                                       Il2CppArray** keysOut, Il2CppArray** valuesOut)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    if (ZLUA_UNLIKELY(!lua_checkstack(L, 12)))
        LuaException::Throw("zlua: Lua stack overflow");
    Il2CppClass* keyKlass = keyType != nullptr ? il2cpp::vm::Class::FromIl2CppType(keyType->type) : il2cpp_defaults.object_class;
    Il2CppClass* valKlass = valueType != nullptr ? il2cpp::vm::Class::FromIl2CppType(valueType->type) : il2cpp_defaults.object_class;

    lua_rawgeti(L, LUA_REGISTRYINDEX, tableRef);
    const int tblIdx = lua_gettop(L);

    LuaRefListGuard refGuard(L);
    lua_pushnil(L);
    while (lua_next(L, tblIdx) != 0)
    {
        int valRef = luaL_ref(L, LUA_REGISTRYINDEX); // pops value
        refGuard.refs.push_back(valRef);
        lua_pushvalue(L, -1); // dup key
        int keyRef = luaL_ref(L, LUA_REGISTRYINDEX);
        refGuard.refs.push_back(keyRef);
    }

    const size_t pairCount = refGuard.refs.size() / 2;
    Il2CppArray* kArr = il2cpp::vm::Array::New(il2cpp_defaults.object_class, (il2cpp_array_size_t)pairCount);
    Il2CppArray* vArr = il2cpp::vm::Array::New(il2cpp_defaults.object_class, (il2cpp_array_size_t)pairCount);
    il2cpp_array_size_t outCount = 0;

    for (size_t i = 0; i < pairCount; ++i)
    {
        const int valRef = refGuard.refs[i * 2];
        const int keyRef = refGuard.refs[i * 2 + 1];
        refGuard.refs[i * 2] = LUA_NOREF;
        refGuard.refs[i * 2 + 1] = LUA_NOREF;

        lua_rawgeti(L, LUA_REGISTRYINDEX, keyRef);
        lua_rawgeti(L, LUA_REGISTRYINDEX, valRef);
        luaL_unref(L, LUA_REGISTRYINDEX, keyRef);
        luaL_unref(L, LUA_REGISTRYINDEX, valRef);

        Il2CppObject* k = nullptr;
        Il2CppObject* v = nullptr;
        if (TryPopEntryManaged(L, -2, keyKlass, &k) && TryPopEntryManaged(L, -1, valKlass, &v))
        {
            il2cpp_array_setref(kArr, outCount, k);
            il2cpp_array_setref(vArr, outCount, v);
            outCount++;
        }
        lua_pop(L, 2);
    }

    if (outCount != kArr->max_length)
    {
        Il2CppArray* kShrunk = il2cpp::vm::Array::New(il2cpp_defaults.object_class, outCount);
        Il2CppArray* vShrunk = il2cpp::vm::Array::New(il2cpp_defaults.object_class, outCount);
        for (il2cpp_array_size_t i = 0; i < outCount; ++i)
        {
            il2cpp_array_setref(kShrunk, i, il2cpp_array_get(kArr, Il2CppObject*, i));
            il2cpp_array_setref(vShrunk, i, il2cpp_array_get(vArr, Il2CppObject*, i));
        }
        kArr = kShrunk;
        vArr = vShrunk;
    }

    il2cpp::gc::WriteBarrier::GenericStore(keysOut, kArr);
    il2cpp::gc::WriteBarrier::GenericStore(valuesOut, vArr);
}

static Il2CppArray* LuaIl2CppAppDomain_FunctionCallInternal(int32_t funcRef, Il2CppArray* args, Il2CppArray* returnTypes)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    const int baseTop = guard.GetTop();

    const int nArgs = args != nullptr ? static_cast<int>(args->max_length) : 0;
    // Request the actual result count, preserving short returns and explicit trailing nil.
    const int nResults = returnTypes != nullptr && returnTypes->max_length == 0 ? 0 : LUA_MULTRET;
    const int neededSlots = nArgs + 4;
    if (ZLUA_UNLIKELY(!lua_checkstack(L, neededSlots)))
        LuaException::Throw("zlua: Lua stack overflow");

    const int errFunc = LuaEnv::PushErrorHandler();
    lua_rawgeti(L, LUA_REGISTRYINDEX, funcRef);

    if (args != nullptr)
    {
        for (int i = 0; i < nArgs; ++i)
        {
            Il2CppObject* arg = il2cpp_array_get(args, Il2CppObject*, i);
            PushManagedAny(L, arg);
        }
    }

    if (ProtectedLuaCall(L, nArgs, nResults, errFunc) != LUA_OK)
    {
        const std::string err = LuaUtil::FormatErrorObject(L, -1);
        LuaException::Throw(err);
    }

    lua_remove(L, errFunc);
    return PopResultsToObjectArray(L, baseTop, returnTypes);
}

static Il2CppObject* LuaIl2CppAppDomain_FunctionCastDelegateInternal(int32_t funcRef, Il2CppReflectionType* delegateType, bool allowNilValueReturn)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    if (delegateType == nullptr)
        il2cpp::vm::Exception::Raise(il2cpp::vm::Exception::GetArgumentNullException("delegateType"));

    Il2CppClass* delegateKlass = il2cpp::vm::Class::FromIl2CppType(delegateType->type);
    lua_rawgeti(L, LUA_REGISTRYINDEX, funcRef);
    if (lua_type(L, -1) != LUA_TFUNCTION)
        il2cpp::vm::Exception::Raise(il2cpp::vm::Exception::GetInvalidCastException("Lua reference is not a function"));

    if (!allowNilValueReturn)
        return reinterpret_cast<Il2CppObject*>(DelegateMarshal::Pop(L, -1, delegateKlass));

    const int ownedRef = LuaUtil::ToLuaRef(L, -1);
    struct OwnedRefGuard
    {
        lua_State* state;
        int ref;
        ~OwnedRefGuard()
        {
            if (ref != LUA_NOREF)
                luaL_unref(state, LUA_REGISTRYINDEX, ref);
        }
    } refGuard{L, ownedRef};
    Il2CppDelegate* created = DelegateMarshal::CreateFromFuncRef(L, delegateKlass, ownedRef, /*allowNilValueReturn*/ true);
    refGuard.ref = LUA_NOREF;
    return reinterpret_cast<Il2CppObject*>(created);
}

static void LuaIl2CppAppDomain_FunctionSetEnvInternal(int32_t funcRef, int32_t envTableRef)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, funcRef);
    SetChunkEnv(L, -1, envTableRef, false);
}

static void LuaIl2CppAppDomain_RegisterTypeAliasInternal(Il2CppReflectionType* targetType, Il2CppString* aliasTypeName)
{
    if (targetType == nullptr || aliasTypeName == nullptr)
        return;
    Il2CppClass* klass = il2cpp::vm::Class::FromIl2CppType(targetType->type);
    std::string aliasStr = ManagedStringToUtf8(aliasTypeName);
    MetadataUtil::RegisterTypeAlias(klass, aliasStr.c_str());
}

static int32_t LuaIl2CppAppDomain_LuaGcInternal(int32_t what, int32_t data)
{
    lua_State* L = RequireActiveState();
    LuaStackGuard guard(L);
    bool pushedGc = false;
    const int gcRef = LuaEnv::GetCollectGarbageRef();
    if (gcRef != LUA_NOREF)
    {
        lua_rawgeti(L, LUA_REGISTRYINDEX, gcRef);
        if (lua_type(L, -1) == LUA_TFUNCTION)
            pushedGc = true;
        else
            lua_pop(L, 1);
    }
    if (!pushedGc && lua_getglobal(L, "collectgarbage") != LUA_TFUNCTION)
        LuaException::Throw("Lua built-in 'collectgarbage' function is not available.");

    // Matches XLua.LuaGCOptions enum values (0..7)
    switch (what)
    {
    case 0: // LUA_GCSTOP
        lua_pushstring(L, "stop");
        ProtectedLuaCall(L, 1, 1, 0);
        return 0;
    case 1: // LUA_GCRESTART
        lua_pushstring(L, "restart");
        ProtectedLuaCall(L, 1, 1, 0);
        return 0;
    case 2: // LUA_GCCOLLECT
        lua_pushstring(L, "collect");
        ProtectedLuaCall(L, 1, 1, 0);
        return 0;
    case 3: // LUA_GCCOUNT
        lua_pushstring(L, "count");
        if (ProtectedLuaCall(L, 1, 1, 0) == LUA_OK && lua_type(L, -1) == LUA_TNUMBER)
            return static_cast<int32_t>(lua_tonumber(L, -1));
        return 0;
    case 4: // LUA_GCCOUNTB
        lua_pushstring(L, "count");
        if (ProtectedLuaCall(L, 1, 1, 0) == LUA_OK && lua_type(L, -1) == LUA_TNUMBER)
        {
            double kb = lua_tonumber(L, -1);
            return static_cast<int32_t>((kb - std::floor(kb)) * 1024.0);
        }
        return 0;
    case 5: // LUA_GCSTEP
        lua_pushstring(L, "step");
        lua_pushinteger(L, data);
        if (ProtectedLuaCall(L, 2, 1, 0) == LUA_OK)
            return lua_toboolean(L, -1) != 0 ? 1 : 0;
        return 0;
    case 6: // LUA_GCSETPAUSE
#if !ZLUA_USE_LUAJIT && (ZLUA_LUA_API_FAMILY >= 505)
        lua_pushstring(L, "param");
        lua_pushstring(L, "pause");
        lua_pushinteger(L, data);
        if (ProtectedLuaCall(L, 3, 1, 0) == LUA_OK && lua_type(L, -1) == LUA_TNUMBER)
            return static_cast<int32_t>(lua_tointeger(L, -1));
        LuaException::Throw(LuaUtil::FormatErrorObject(L, -1));
        return 0;
#else
        lua_pushstring(L, "setpause");
        lua_pushinteger(L, data);
        if (ProtectedLuaCall(L, 2, 1, 0) == LUA_OK && lua_type(L, -1) == LUA_TNUMBER)
            return static_cast<int32_t>(lua_tointeger(L, -1));
        return 200;
#endif
    case 7: // LUA_GCSETSTEPMUL
#if !ZLUA_USE_LUAJIT && (ZLUA_LUA_API_FAMILY >= 505)
        lua_pushstring(L, "param");
        lua_pushstring(L, "stepmul");
        lua_pushinteger(L, data);
        if (ProtectedLuaCall(L, 3, 1, 0) == LUA_OK && lua_type(L, -1) == LUA_TNUMBER)
            return static_cast<int32_t>(lua_tointeger(L, -1));
        LuaException::Throw(LuaUtil::FormatErrorObject(L, -1));
        return 0;
#else
        lua_pushstring(L, "setstepmul");
        lua_pushinteger(L, data);
        if (ProtectedLuaCall(L, 2, 1, 0) == LUA_OK && lua_type(L, -1) == LUA_TNUMBER)
            return static_cast<int32_t>(lua_tointeger(L, -1));
        return 200;
#endif
    default:
        return 0;
    }
}

static int InvokeManagedBuiltinLoader(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    Il2CppObject* delObj = ObjectRegistry::Pop(L, lua_upvalueindex(1));
    if (delObj == nullptr)
        return 0;
    const MethodInfo* invokeMethod = il2cpp::vm::Runtime::GetDelegateInvoke(delObj->klass);
    if (invokeMethod == nullptr)
        return 0;
    intptr_t statePtr = reinterpret_cast<intptr_t>(L);
    void* params[1] = { &statePtr };
    Il2CppException* exc = nullptr;
    Il2CppObject* ret = il2cpp::vm::Runtime::Invoke(invokeMethod, delObj, params, &exc);
    if (exc != nullptr)
        LuaException::Throw(exc);
    if (ret != nullptr)
        return *reinterpret_cast<int32_t*>(ZLuaObjectUnbox(ret));
    return 0;
    ZLUA_TRY_END(L)
}

static uint32_t LuaIl2CppAppDomain_TableGetMutationVersionInternal(int32_t tableRef)
{
#if defined(ZLUA_VM) && defined(ZLUA_FASTMT_V3)
    lua_State* L = RequireActiveState();
    return zlua_table_get_mutation_version(L, tableRef);
#else
    (void)tableRef;
    return 0;
#endif
}

static void LuaIl2CppAppDomain_AddBuiltinLoaderInternal(Il2CppString* name, Il2CppDelegate* initer)
{
    lua_State* L = RequireActiveState();
    if (name == nullptr || initer == nullptr)
        return;

    LuaStackGuard guard(L);
    if (lua_getglobal(L, "package") != LUA_TTABLE)
        return;
    if (lua_getfield(L, -1, "preload") != LUA_TTABLE)
        return;

    std::string modName = ManagedStringToUtf8(name);
    lua_pushlstring(L, modName.c_str(), modName.size());
    ObjectRegistry::Push(L, reinterpret_cast<Il2CppObject*>(initer), initer->object.klass, LUA_NOREF);
    lua_pushcclosure(L, InvokeManagedBuiltinLoader, 1);
    ProtectedTableSet(L);
}

void XLuaCompatInternalCalls::Register()
{
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::IsInitializedInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_IsInitializedInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::GetDomainIdInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_GetDomainIdInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::EnsureInitializedInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_EnsureInitializedInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::GetModuleLoaderInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_GetModuleLoaderInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::SetModuleLoaderInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_SetModuleLoaderInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::ShutdownForXLuaInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_ShutdownForXLuaInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::DoStringInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_DoStringInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::LoadStringInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_LoadStringInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::GetGlobalTableRefInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_GetGlobalTableRefInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::NewTableRefInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_NewTableRefInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::CloneRefInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_CloneRefInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::ReleaseRefInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_ReleaseRefInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::RefEqualsInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_RefEqualsInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::RefHashCodeInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_RefHashCodeInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableGetInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableGetInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::ListElementInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_ListElementInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableSetInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableSetInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableTryGetIntByStringInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableTryGetIntByStringInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableTryGetLongByStringInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableTryGetLongByStringInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableTryGetFloatByStringInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableTryGetFloatByStringInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableTryGetDoubleByStringInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableTryGetDoubleByStringInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableTryGetBoolByStringInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableTryGetBoolByStringInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableTryGetStringByStringInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableTryGetStringByStringInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableSetIntByStringInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableSetIntByStringInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableSetLongByStringInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableSetLongByStringInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableSetFloatByStringInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableSetFloatByStringInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableSetDoubleByStringInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableSetDoubleByStringInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableSetBoolByStringInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableSetBoolByStringInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableSetStringByStringInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableSetStringByStringInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableTryGetIntByIntInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableTryGetIntByIntInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableTryGetDoubleByIntInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableTryGetDoubleByIntInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableTryGetStringByIntInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableTryGetStringByIntInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableSetIntByIntInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableSetIntByIntInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableSetDoubleByIntInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableSetDoubleByIntInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableSetStringByIntInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableSetStringByIntInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableGetMutationVersionInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableGetMutationVersionInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableContainsKeyInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableContainsKeyInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableGetInPathInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableGetInPathInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableSetInPathInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableSetInPathInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableLengthInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableLengthInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableSetMetaTableInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableSetMetaTableInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableCastInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableCastInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableGetKeysInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableGetKeysInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::TableGetEntriesInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_TableGetEntriesInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::FunctionCallInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_FunctionCallInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::FunctionCastDelegateInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_FunctionCastDelegateInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::FunctionSetEnvInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_FunctionSetEnvInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::RegisterTypeAliasInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_RegisterTypeAliasInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::LuaGcInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_LuaGcInternal);
    il2cpp::vm::InternalCalls::Add("ZLua.LuaIl2CppAppDomain::AddBuiltinLoaderInternal", (Il2CppMethodPointer)LuaIl2CppAppDomain_AddBuiltinLoaderInternal);
}

} // namespace zlua
