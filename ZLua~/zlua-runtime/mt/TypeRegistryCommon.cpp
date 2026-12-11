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

#include "TypeRegistryCommon.h"

#include <cstring>
#include <vector>

#include "MetaBinding.h"
#include "InstanceTarget.h"
#include "TypeRegistry.h"

#include "../LuaConsts.h"
#include "../utils/LuaStackGuard.h"
#include "../utils/LuaUtil.h"
#include "../utils/MetadataUtil.h"
#include "../utils/LuaException.h"
#include "../bridge/PropertyBridge.h"
#include "../bridge/MethodBridge.h"
#include "../bridge/DelegateBridge.h"
#include "../marshal/ObjectMarshal.h"
#include "../marshal/DelegateMarshal.h"
#include "../marshal/StructMarshal.h"
#include "../marshal/StructRegistry.h"
#include "../marshal/StringMarshal.h"
#include "../marshal/TypedMarshal.h"
#include "../marshal/ObjectRegistry.h"
#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE
#include "lua/zlua_ic.h"
#endif

#if ZLUA_FAST_METATABLE
#include "FastMetatable.h"
#endif

#include "il2cpp-api-types.h"
#include "il2cpp-blob.h"
#include "vm/Class.h"
#include "vm/Field.h"
#include "vm/MetadataCache.h"
#include "vm/Object.h"
#include "vm/Reflection.h"
#include "vm/Runtime.h"

namespace zlua
{

Il2CppObject* TypeRegistryCommon::GetByObjThis(lua_State* L, int index)
{
    Il2CppObject* obj = ObjectMarshal::PopByObjThis(L, index);
    IL2CPP_ASSERT(obj != nullptr);
    return obj;
}

void TypeRegistryCommon::RegisterNativeInstanceMethod(lua_State* L, TypeBinding* binding, const char* name, lua_CFunction fn)
{
    if (binding->byobjInstanceMap.find(name) != binding->byobjInstanceMap.end())
        LuaException::ThrowFormat("zlua: duplicate instance method: %s", name);

    lua_pushcfunction(L, fn);
    MetaInfo info = {};
    info.kind = MetaKind::Method;
    info.closureRef = luaL_ref(L, LUA_REGISTRYINDEX);
    binding->byobjInstanceMap[name] = info;
}

int TypeRegistryCommon::TypeTableToString(lua_State* L)
{
    lua_pushstring(L, LuaConsts::FullName);
    lua_rawget(L, 1);
    if (!lua_isstring(L, -1))
    {
        lua_pop(L, 1);
        lua_pushliteral(L, "<C# Type>");
    }
    return 1;
}

int TypeRegistryCommon::ObjectInstanceToString(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    Il2CppObject* obj = ObjectMarshal::PopByObjThis(L, 1);
    IL2CPP_ASSERT(obj != nullptr);
    const MethodInfo* toStringMethod = il2cpp::vm::Object::GetVirtualMethod(obj, MetadataUtil::GetObjectToStringMethod());
    Il2CppException* ex = nullptr;
    Il2CppObject* str = il2cpp::vm::Runtime::Invoke(toStringMethod, obj, nullptr, &ex);
    if (ex != nullptr)
        LuaException::Throw(ex);
    StringMarshal::Push(L, (Il2CppString*)str);
    return 1;
    ZLUA_TRY_END(L)
}

int TypeRegistryCommon::ByValInstanceToString(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    Il2CppObject* boxed = nullptr;
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
    {
        void* rawKlass = nullptr;
        float f[3];
        if (zlua_try_read_zvec_any(L, 1, &rawKlass, f, nullptr) && rawKlass != nullptr)
        {
            boxed = il2cpp::vm::Object::Box(static_cast<Il2CppClass*>(rawKlass), f);
        }
    }
#endif
    if (boxed == nullptr)
    {
        ByValUserDataHeader* header = StructMarshal::GetByValHeader(L, 1);
        if (header == nullptr || header->klass == nullptr)
            LuaException::Throw("zlua: expected struct userdata for __tostring");
        boxed = il2cpp::vm::Object::Box(header->klass, header->Payload());
    }
    const MethodInfo* toStringMethod = il2cpp::vm::Object::GetVirtualMethod(boxed, MetadataUtil::GetObjectToStringMethod());
    Il2CppException* ex = nullptr;
    Il2CppObject* str = il2cpp::vm::Runtime::Invoke(toStringMethod, boxed, nullptr, &ex);
    if (ex != nullptr)
        LuaException::Throw(ex);
    StringMarshal::Push(L, (Il2CppString*)str);
    return 1;
    ZLUA_TRY_END(L)
}

static int ObjectInstanceEquals(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    if (lua_type(L, 1) != LUA_TUSERDATA || lua_type(L, 2) != LUA_TUSERDATA)
    {
        lua_pushboolean(L, 0);
        return 1;
    }

    ZLuaObjectUserData* ud1 = ObjectRegistry::TryGetUserData(L, 1);
    ZLuaObjectUserData* ud2 = ObjectRegistry::TryGetUserData(L, 2);
    if (ud1 == nullptr || ud2 == nullptr)
    {
        lua_pushboolean(L, 0);
        return 1;
    }

    if (ud1->obj == ud2->obj)
    {
        lua_pushboolean(L, 1);
        return 1;
    }

    if (ud1->obj == nullptr || ud2->obj == nullptr)
    {
        lua_pushboolean(L, 0);
        return 1;
    }

    static const MethodInfo* s_objectEqualsMethod = nullptr;
    if (s_objectEqualsMethod == nullptr)
        s_objectEqualsMethod = il2cpp::vm::Class::GetMethodFromName(il2cpp_defaults.object_class, "Equals", 1);

    if (s_objectEqualsMethod != nullptr)
    {
        const MethodInfo* eqMethod = il2cpp::vm::Object::GetVirtualMethod(ud1->obj, s_objectEqualsMethod);
        void* eqThis = MetadataUtil::IsValueTypeClass(eqMethod->klass) ? ZLuaObjectUnbox(ud1->obj) : (void*)ud1->obj;
        void* params[1] = { ud2->obj };
        Il2CppException* ex = nullptr;
        Il2CppObject* res = il2cpp::vm::Runtime::Invoke(eqMethod, eqThis, params, &ex);
        if (ex != nullptr)
            LuaException::Throw(ex);
        bool eq = res != nullptr && *reinterpret_cast<bool*>(ZLuaObjectUnbox(res));
        lua_pushboolean(L, eq ? 1 : 0);
        return 1;
    }

    lua_pushboolean(L, 0);
    return 1;
    ZLUA_TRY_END(L)
}

Il2CppClass* TypeRegistryCommon::ResolveTypeArg(lua_State* L, int index)
{
    int t = lua_type(L, index);
    if (t == LUA_TSTRING)
    {
        const char* typeName = lua_tostring(L, index);
        return MetadataUtil::FindTypeAcrossAssemblies(typeName);
    }

    if (t == LUA_TTABLE)
    {
        const int absIdx = lua_absindex(L, index);
        lua_pushstring(L, LuaConsts::Klass);
        lua_rawget(L, absIdx);
        Il2CppClass* klass = (Il2CppClass*)lua_touserdata(L, -1);
        lua_pop(L, 1);
        return klass;
    }

    if (t == LUA_TUSERDATA)
    {
        ZLuaObjectUserData* ud = ObjectRegistry::TryGetUserData(L, index);
        if (ud != nullptr && ud->obj != nullptr &&
            il2cpp::vm::Object::IsInst(ud->obj, il2cpp_defaults.systemtype_class) != nullptr)
        {
            return il2cpp::vm::Class::FromSystemType(reinterpret_cast<Il2CppReflectionType*>(ud->obj));
        }
    }

    return nullptr;
}

int TypeRegistryCommon::InvokeOpenGenericTypeCall(lua_State* L, Il2CppClass* genericDef)
{
    const Il2CppMetadataGenericContainerHandle container = il2cpp::vm::Class::GetGenericContainer(genericDef);
    const uint32_t expectedCount = il2cpp::vm::MetadataCache::GetGenericContainerCount(container);
    const int argCount = lua_gettop(L) - 1;
    if ((uint32_t)argCount != expectedCount)
        LuaException::ThrowFormat("zlua: generic arg count mismatch for %s: expected %u, got %d",
                                  MetadataUtil::GetTypeFullName(genericDef), expectedCount, argCount);
    std::vector<const Il2CppType*> typeArgs((size_t)argCount);
    for (int i = 0; i < argCount; ++i)
    {
        Il2CppClass* argClass = ResolveTypeArg(L, i + 2);
        if (argClass == nullptr)
            LuaException::ThrowFormat("zlua: generic arg %d is not a type", i + 1);
        typeArgs[(size_t)i] = &argClass->byval_arg;
    }

    Il2CppClass* closedType = il2cpp::vm::MetadataCache::GetGenericInstanceType(genericDef, typeArgs.data(), (uint32_t)argCount);
    if (closedType == nullptr)
        LuaException::ThrowFormat("zlua: failed to construct closed generic type from %s", MetadataUtil::GetTypeFullName(genericDef));

    TypeRegistry::PushInternedTypeTable(L, closedType);
    return 1;
}

bool TypeRegistryCommon::TryInvokeSiblingGenericTypeCall(lua_State* L, Il2CppClass* klass)
{
    if (klass == nullptr || il2cpp::vm::Class::IsGeneric(klass) || il2cpp::vm::Class::IsInflated(klass))
        return false;

    const int argCount = lua_gettop(L) - 1;
    if (argCount < 1)
        return false;

    std::vector<const Il2CppType*> typeArgs((size_t)argCount);
    for (int i = 0; i < argCount; ++i)
    {
        Il2CppClass* argClass = ResolveTypeArg(L, i + 2);
        if (argClass == nullptr)
            return false;
        typeArgs[(size_t)i] = &argClass->byval_arg;
    }

    std::string siblingName = MetadataUtil::GetLuaFullName(klass);
    siblingName.push_back('`');
    siblingName += std::to_string(argCount);
    Il2CppClass* siblingGeneric = MetadataUtil::FindTypeAcrossAssemblies(siblingName.c_str());
    if (siblingGeneric == nullptr || !ZLuaIsGenericTypeDefinition(siblingGeneric))
        return false;

    Il2CppClass* closedType = il2cpp::vm::MetadataCache::GetGenericInstanceType(siblingGeneric, typeArgs.data(), (uint32_t)argCount);
    if (closedType == nullptr)
        return false;

    TypeRegistry::PushInternedTypeTable(L, closedType);
    return true;
}

static bool TryResolveStaticExtra(lua_State* L, TypeBinding* binding, const char* key)
{
    if (binding == nullptr || binding->klass == nullptr || key == nullptr || key[0] == '\0')
        return false;

    if (std::strcmp(key, "UnderlyingSystemType") == 0)
    {
        Il2CppReflectionType* rt = il2cpp::vm::Reflection::GetTypeObject(&binding->klass->byval_arg);
        ObjectMarshal::Push(L, reinterpret_cast<Il2CppObject*>(rt));
        return true;
    }

    const size_t keyLen = std::strlen(key);
    bool hasNestedGeneric = false;
    for (Il2CppClass* walk = binding->klass; walk != nullptr; walk = walk->parent)
    {
        il2cpp::vm::Class::Init(walk);
        void* iter = nullptr;
        while (Il2CppClass* nested = il2cpp::vm::Class::GetNestedTypes(walk, &iter))
        {
            if (nested->name == nullptr)
                continue;
            if (std::strcmp(nested->name, key) == 0)
            {
                TypeRegistry::PushInternedTypeTable(L, nested);
                return true;
            }
            if (!hasNestedGeneric && std::strncmp(nested->name, key, keyLen) == 0 && nested->name[keyLen] == '`')
            {
                hasNestedGeneric = true;
            }
        }
    }

    if (hasNestedGeneric)
    {
        if (lua_getglobal(L, "__zlua_xlua_make_ns_table") == LUA_TFUNCTION)
        {
            std::string nestedFqn = MetadataUtil::GetLuaFullName(binding->klass);
            nestedFqn.push_back('+');
            nestedFqn += key;
            lua_pushstring(L, nestedFqn.c_str());
            LuaUtil::PCall(L, 1, 1, 0);
            return true;
        }
        lua_pop(L, 1);
    }

    return false;
}

static int UnaryOperatorWrapper(lua_State* L)
{
    // Lua 5.2+ passes (a, a) to __unm / __bnot; forward only the first argument to the 1-arg C# operator.
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_pushvalue(L, 1);
    lua_call(L, 1, 1);
    return 1;
}

static int EqualityOperatorWrapper(lua_State* L)
{
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_pushvalue(L, 1);
    lua_pushvalue(L, 2);
    if (lua_pcall(L, 2, 1, 0) != LUA_OK)
    {
        const char* err = lua_tostring(L, -1);
        if (err != nullptr &&
            (std::strstr(err, "zlua argument mismatch") != nullptr ||
             std::strstr(err, "zlua: no matching overload") != nullptr ||
             std::strstr(err, "zlua: no overload") != nullptr ||
             std::strstr(err, "zlua: argument mismatch") != nullptr))
        {
            lua_pop(L, 1);
            lua_pushboolean(L, 0);
            return 1;
        }
        return lua_error(L);
    }
    return 1;
}

static void BindOperatorsToInstanceMetatable(lua_State* L, TypeBinding* binding, int mtIndex, bool skipEquality = false)
{
    if (binding == nullptr)
        return;

    struct OpMapping
    {
        const char* csName;
        const char* luaMeta;
        bool isUnary;
    };

    static const OpMapping kOpMappings[] = {
        { "op_Addition", LuaConsts::MetaAdd, false },
        { "op_Subtraction", LuaConsts::MetaSub, false },
        { "op_Multiply", LuaConsts::MetaMul, false },
        { "op_Division", LuaConsts::MetaDiv, false },
        { "op_Modulus", LuaConsts::MetaMod, false },
        { "op_UnaryNegation", LuaConsts::MetaUnm, true },
        { "op_Equality", LuaConsts::MetaEq, false },
        { "op_LessThan", LuaConsts::MetaLt, false },
        { "op_LessThanOrEqual", LuaConsts::MetaLe, false },
#if !ZLUA_USE_LUAJIT && (ZLUA_LUA_API_FAMILY >= 503)
        { "op_BitwiseAnd", LuaConsts::MetaBand, false },
        { "op_BitwiseOr", LuaConsts::MetaBor, false },
        { "op_ExclusiveOr", LuaConsts::MetaBxor, false },
        { "op_OnesComplement", LuaConsts::MetaBnot, true },
        { "op_LeftShift", LuaConsts::MetaShl, false },
        { "op_RightShift", LuaConsts::MetaShr, false },
#endif
    };

    for (size_t i = 0; i < sizeof(kOpMappings) / sizeof(kOpMappings[0]); ++i)
    {
        const bool isEq = std::strcmp(kOpMappings[i].luaMeta, LuaConsts::MetaEq) == 0;
        if (isEq && skipEquality)
            continue;

        auto it = binding->staticMap.find(kOpMappings[i].csName);
        if (it == binding->staticMap.end() || it->second.kind != MetaKind::Method)
            continue;

        LuaUtil::PushRef(L, it->second.closureRef);
        if (kOpMappings[i].isUnary)
        {
            lua_pushcclosure(L, UnaryOperatorWrapper, 1);
        }
        else if (isEq)
        {
            lua_pushcclosure(L, EqualityOperatorWrapper, 1);
        }
        lua_setfield(L, mtIndex, kOpMappings[i].luaMeta);
    }
}

static void BindEnumerablePairs(lua_State* L, Il2CppClass* klass, int mtIndex)
{
    Il2CppClass* iEnumerable = MetadataUtil::GetIEnumerableClass();
    if (iEnumerable == nullptr || klass == nullptr)
        return;
    if (!il2cpp::vm::Class::IsAssignableFrom(iEnumerable, klass))
        return;

    if (lua_getglobal(L, "__zlua_xlua_enumerable_pairs") == LUA_TFUNCTION)
    {
        lua_setfield(L, mtIndex, LuaConsts::MetaPairs);
    }
    else
    {
        lua_pop(L, 1);
    }
}

static int DelegateCombineOrRemove(lua_State* L, bool isAdd)
{
    ZLUA_TRY_BEGIN()
    Il2CppClass* delegateClass = (Il2CppClass*)lua_touserdata(L, lua_upvalueindex(1));
    IL2CPP_ASSERT(delegateClass != nullptr);

    Il2CppDelegate* d1 = DelegateMarshal::Pop(L, 1, delegateClass);
    Il2CppDelegate* d2 = DelegateMarshal::Pop(L, 2, delegateClass);

    const MethodInfo* method = isAdd ? MetadataUtil::GetDelegateCombineMethod() : MetadataUtil::GetDelegateRemoveMethod();
    if (method == nullptr)
        LuaException::Throw("zlua: System.Delegate Combine/Remove method not found");

    void* params[2] = { d1, d2 };
    Il2CppException* ex = nullptr;
    Il2CppObject* res = il2cpp::vm::Runtime::Invoke(method, nullptr, params, &ex);
    if (ex != nullptr)
        LuaException::Throw(ex);

    if (res == nullptr)
        lua_pushnil(L);
    else
        ObjectMarshal::Push(L, res, delegateClass);
    return 1;
    ZLUA_TRY_END(L)
}

static int DelegateInstanceAdd(lua_State* L)
{
    return DelegateCombineOrRemove(L, true);
}

static int DelegateInstanceSub(lua_State* L)
{
    return DelegateCombineOrRemove(L, false);
}

void TypeRegistryCommon::WriteCommonTypeFields(lua_State* L, Il2CppClass* klass, int typeTableIndex, TypeBinding* binding)
{
    const std::string fullName = MetadataUtil::GetLuaFullName(klass);
    lua_pushstring(L, fullName.c_str());
    lua_setfield(L, typeTableIndex, LuaConsts::FullName);
    lua_pushlightuserdata(L, klass);
    lua_setfield(L, typeTableIndex, LuaConsts::Klass);
}

void TypeRegistryCommon::RegisterStaticLiteralFields(lua_State* L, Il2CppClass* klass, int typeTableIndex)
{
    LuaStackGuard stackGuard(L);
    const int absTypeTable = lua_absindex(L, typeTableIndex);
    int targetTable = absTypeTable;
    if (lua_getmetatable(L, absTypeTable) != 0)
    {
        const int smtIndex = lua_gettop(L);
        lua_getfield(L, smtIndex, LuaConsts::MetaIndex);
        if (lua_istable(L, -1))
        {
            // FastMetatable mode: store literals on __index memberTable so reads stay O(1)
            // while writes route through __newindex and reject mutation (B-M11).
            targetTable = lua_gettop(L);
        }
        else
        {
            // Legacy C __index mode: StaticIndex falls back to rawget(smt, key), while writes hit StaticNewIndex.
            lua_pop(L, 1);
            targetTable = smtIndex;
        }
    }

    MetadataUtil::EnsureFields(klass);
    for (uint16_t i = 0; i < klass->field_count; ++i)
    {
        FieldInfo* field = klass->fields + i;
        if (!MetadataUtil::IsStaticLiteralField(field))
            continue;
        lua_pushstring(L, field->name);
        lua_rawget(L, targetTable);
        const bool exists = !lua_isnil(L, -1);
        lua_pop(L, 1);
        if (exists)
            continue;

        uint8_t value[8] = {};
        il2cpp::vm::Field::GetDefaultFieldValue(field, value);

        const Il2CppType* type = field->type;
    restart:
        switch (type->type)
        {
        case IL2CPP_TYPE_BOOLEAN:
        case IL2CPP_TYPE_CHAR:
        case IL2CPP_TYPE_I1:
        case IL2CPP_TYPE_U1:
        case IL2CPP_TYPE_I2:
        case IL2CPP_TYPE_U2:
        case IL2CPP_TYPE_I4:
        case IL2CPP_TYPE_U4:
        case IL2CPP_TYPE_I8:
        case IL2CPP_TYPE_U8:
        case IL2CPP_TYPE_R4:
        case IL2CPP_TYPE_R8:
        case IL2CPP_TYPE_STRING:
        {
            TypedMarshal::PushByType(L, value, type);
            break;
        }
        case IL2CPP_TYPE_VALUETYPE:
        case IL2CPP_TYPE_GENERICINST:
        {
            Il2CppClass* fieldKlass = il2cpp::vm::Class::FromIl2CppType(field->type);
            if (fieldKlass->enumtype)
            {
                type = il2cpp::vm::Class::GetEnumBaseType(fieldKlass);
                goto restart;
            }
            continue;
        }
        default:
            continue;
        }
        lua_pushstring(L, field->name);
        lua_insert(L, -2);
        lua_rawset(L, targetTable);
    }
}

static void FillInstanceMetatable(lua_State* L, TypeBinding* binding, int typeTableIndex, int mtIndex, const char* userDataKind, lua_CFunction gc, lua_CFunction tostring,
                                  lua_CFunction instanceIndex, lua_CFunction instanceNewIndex, bool forceSlowDispatch)
{
    lua_pushvalue(L, typeTableIndex);
    lua_setfield(L, mtIndex, LuaConsts::Type);

    if (userDataKind != nullptr)
    {
        lua_pushstring(L, userDataKind);
        lua_setfield(L, mtIndex, LuaConsts::UdKind);
    }

#if ZLUA_FAST_METATABLE
    if (forceSlowDispatch)
    {
        lua_pushlightuserdata(L, binding);
        lua_pushcclosure(L, instanceIndex, 1);
        lua_setfield(L, mtIndex, LuaConsts::MetaIndex);

        lua_pushlightuserdata(L, binding);
        lua_pushcclosure(L, instanceNewIndex, 1);
        lua_setfield(L, mtIndex, LuaConsts::MetaNewIndex);
    }
#else
    (void)forceSlowDispatch;
    lua_pushlightuserdata(L, binding);
    lua_pushcclosure(L, instanceIndex, 1);
    lua_setfield(L, mtIndex, LuaConsts::MetaIndex);

    lua_pushlightuserdata(L, binding);
    lua_pushcclosure(L, instanceNewIndex, 1);
    lua_setfield(L, mtIndex, LuaConsts::MetaNewIndex);
#endif

    if (gc != nullptr)
    {
        lua_pushcfunction(L, gc);
        lua_setfield(L, mtIndex, LuaConsts::MetaGc);
    }

    if (tostring != nullptr)
    {
        lua_pushcfunction(L, tostring);
        lua_setfield(L, mtIndex, LuaConsts::MetaToString);
    }
}

#if ZLUA_FAST_METATABLE
/// When __index is a table, Lua only returns nil on miss unless the table has its own __index.
static int FastMemberTableIndexMiss(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    TypeBinding* binding = (TypeBinding*)lua_touserdata(L, lua_upvalueindex(1));
    const FastInstanceKind kind = (FastInstanceKind)(int)lua_tonumber(L, lua_upvalueindex(2));
    const char* key = lua_tostring(L, 2);
    if (key == nullptr)
        return 0;

    const bool isStatic = kind == FastInstanceKind::Static;
    if (isStatic && TryResolveStaticExtra(L, binding, key))
    {
        // Cache on the static member table (arg 1) for O(1) subsequent lookups.
        lua_pushvalue(L, 2);
        lua_pushvalue(L, -2);
        lua_rawset(L, 1);
#if defined(ZLUA_VM)
        zlua_ic_invalidate_all(L);
#endif
        return 1;
    }

    if (std::strchr(key, '(') == nullptr)
        return 0;

    const bool isByVal = kind == FastInstanceKind::StructByVal;
    return MetaBinding::TryResolveSignatureMethodAndPush(L, binding, key, isStatic, isByVal);
    ZLUA_TRY_END(L)
}

static void AttachMemberTableSignatureMiss(lua_State* L, TypeBinding* binding, FastInstanceKind kind, int memberTableIndex)
{
    lua_newtable(L);
    lua_pushlightuserdata(L, binding);
    lua_pushnumber(L, (lua_Number)(int)kind);
    lua_pushcclosure(L, FastMemberTableIndexMiss, 2);
    lua_setfield(L, -2, LuaConsts::MetaIndex);
    lua_setmetatable(L, memberTableIndex);
}

static void AttachFastInstanceIndexTables(lua_State* L, TypeBinding* binding, const NameMetaMap* map, FastInstanceKind kind, int mtIndex, bool sealNow = true)
{
    lua_newtable(L); /* memberTable */
    lua_newtable(L); /* setterTable */
    const int setterTableIndex = lua_gettop(L);
    const int memberTableIndex = setterTableIndex - 1;
    FastMetatable::FillMemberTables(L, binding, map, kind, memberTableIndex, setterTableIndex);
    AttachMemberTableSignatureMiss(L, binding, kind, memberTableIndex);
    lua_pushvalue(L, memberTableIndex);
    lua_setfield(L, mtIndex, LuaConsts::MetaIndex);
    lua_pushvalue(L, setterTableIndex);
    lua_setfield(L, mtIndex, LuaConsts::MetaNewIndex);
    lua_pop(L, 2);
    lua_pushstring(L, MetadataUtil::GetTypeFullName(binding->klass));
    lua_setfield(L, mtIndex, "__zlua_typename");
    if (sealNow)
    {
        FastMetatable::SealMetatable(L, mtIndex);
    }
}
#endif

static int DelegateInstanceCall(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const MethodMarshalCtx* invokeCtx = (const MethodMarshalCtx*)lua_touserdata(L, lua_upvalueindex(1));
    IL2CPP_ASSERT(invokeCtx != nullptr);

    Il2CppObject* obj = TypeRegistryCommon::GetByObjThis(L, 1);
    IL2CPP_ASSERT(obj != nullptr);
    IL2CPP_ASSERT(MetadataUtil::IsDelegateClass(obj->klass));

    Il2CppDelegate* delegate = reinterpret_cast<Il2CppDelegate*>(obj);
    const int luaArgCount = lua_gettop(L) - 1;
    if (luaArgCount < invokeCtx->minLuaArity || (!HasParamsArray(invokeCtx) && luaArgCount > invokeCtx->luaArity))
    {
        MethodBridge::ThrowArityMismatch(invokeCtx, luaArgCount);
    }

    return MethodBridge::InvokeLua2Cs(L, delegate, 2, invokeCtx);
    ZLUA_TRY_END(L)
}

static const MetaInfo* LookupMeta(const NameMetaMap* map, const char* key)
{
    NameMetaMap::const_iterator it = map->find(key);
    if (it == map->end())
        return nullptr;
    return &it->second;
}

static const char* BindingTypeName(const TypeBinding* binding)
{
    return MetadataUtil::GetTypeFullName(binding->klass);
}

static int ErrorMemberNotFound(lua_State* L, const TypeBinding* binding, const char* key)
{
    (void)L;
    LuaException::ThrowFormat("zlua: member not found: %s.%s", BindingTypeName(binding), key != nullptr ? key : "");
}

using ResolveInstanceFieldFn = void* (*)(lua_State*, int, int32_t);
using ResolveInstanceMethodTargetFn = void* (*)(lua_State*, int);

template <MetaTableKind kind>
void* ResolveInstanceFieldAddress(lua_State* L, int index, const FieldMarshalCtx& ctx)
{
    switch (kind)
    {
    case MetaTableKind::ReferenceByObj:
    case MetaTableKind::StructByObj:
    {
        return InstanceTarget::ResolveByObjFieldAddress(L, index, ctx.instanceOffsetIncludingHeader);
    }
    case MetaTableKind::StructByVal:
    {
        return InstanceTarget::ResolveByValFieldAddress(L, index, ctx.instanceOffsetIncludingHeader - sizeof(Il2CppObject));
    }
    default:
        IL2CPP_ASSERT(false);
        return nullptr;
    }
}

template <ResolveInstanceMethodTargetFn resolveMethodTarget, MetaTableKind kind>
static int DispatchInstanceIndex(lua_State* L)
{
    TypeBinding* binding = (TypeBinding*)lua_touserdata(L, lua_upvalueindex(1));
    const NameMetaMap* map = kind == MetaTableKind::StructByVal ? &binding->byvalInstanceMap : &binding->byobjInstanceMap;
    const char* key = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : nullptr;
    if (key != nullptr)
    {
        const MetaInfo* info = LookupMeta(map, key);
        if (info != nullptr)
        {
            switch (info->kind)
            {
            case MetaKind::Method:
                return LuaUtil::PushRef(L, info->closureRef);
            case MetaKind::Field:
            {
                const FieldMarshalCtx& field = *info->field;
                const MarshalMetaInfo* meta = field.meta;
                FnMarshalCs2Lua writer = meta->cs2luaWriter;
                if (writer == nullptr)
                    LuaException::ThrowFormat("zlua: field is write-only: %s.%s", BindingTypeName(binding), key);
                void* fieldPtr = ResolveInstanceFieldAddress<kind>(L, 1, field);
                IL2CPP_ASSERT(fieldPtr != nullptr);
                writer(L, fieldPtr, meta);
                return 1;
            }
            case MetaKind::Property:
            {
                if (info->property->getter == nullptr)
                    LuaException::ThrowFormat("zlua: property has no getter: %s.%s", BindingTypeName(binding), key);
                void* target = resolveMethodTarget(L, 1);
                IL2CPP_ASSERT(target != nullptr);
                PropertyBridge::InvokeGetter(L, target, info->property);
                return 1;
            }
            default:
                break;
            }
        }

        if (std::strchr(key, '(') != nullptr)
        {
            const bool isByVal = kind == MetaTableKind::StructByVal;
            if (MetaBinding::TryResolveSignatureMethodAndPush(L, binding, key, /*isStatic*/ false, isByVal) == 1)
                return 1;
        }
    }

    // xLua indexer fallback: obj[key] -> get_Item(self, key)
    const MetaInfo* getItem = LookupMeta(map, "get_Item");
    if (getItem != nullptr && getItem->kind == MetaKind::Method)
    {
        LuaUtil::PushRef(L, getItem->closureRef);
        lua_pushvalue(L, 1);
        lua_pushvalue(L, 2);
        LuaUtil::PCall(L, 2, 1, 0);
        return 1;
    }

    return ErrorMemberNotFound(L, binding, key);
}

template <ResolveInstanceMethodTargetFn resolveMethodTarget, MetaTableKind kind>
static int DispatchInstanceNewIndex(lua_State* L)
{
    TypeBinding* binding = (TypeBinding*)lua_touserdata(L, lua_upvalueindex(1));
    const NameMetaMap* map = kind == MetaTableKind::StructByVal ? &binding->byvalInstanceMap : &binding->byobjInstanceMap;
    const char* key = lua_type(L, 2) == LUA_TSTRING ? lua_tostring(L, 2) : nullptr;
    const MetaInfo* info = key != nullptr ? LookupMeta(map, key) : nullptr;
    if (info == nullptr)
    {
        // xLua indexer fallback: obj[key] = value -> set_Item(self, key, value)
        const MetaInfo* setItem = LookupMeta(map, "set_Item");
        if (setItem != nullptr && setItem->kind == MetaKind::Method)
        {
            LuaUtil::PushRef(L, setItem->closureRef);
            lua_pushvalue(L, 1);
            lua_pushvalue(L, 2);
            lua_pushvalue(L, 3);
            LuaUtil::PCall(L, 3, 0, 0);
            return 0;
        }
        return ErrorMemberNotFound(L, binding, key);
    }

    switch (info->kind)
    {
    case MetaKind::Field:
    {
        const FieldMarshalCtx& field = *info->field;
        const MarshalMetaInfo* meta = field.meta;
        FnMarshalLua2Cs writer = meta->lua2csWriter;
        if (field.isReadOnly || writer == nullptr)
            LuaException::ThrowFormat("zlua: field is read-only: %s.%s", BindingTypeName(binding), key);
        void* fieldPtr = ResolveInstanceFieldAddress<kind>(L, 1, field);
        IL2CPP_ASSERT(fieldPtr != nullptr);
        writer(L, 3, fieldPtr, meta->needsWriteBarrier, meta);
        return 0;
    }
    case MetaKind::Property:
    {
        if (info->property->setter == nullptr)
            LuaException::ThrowFormat("zlua: property is read-only: %s.%s", BindingTypeName(binding), key);
        void* target = resolveMethodTarget(L, 1);
        IL2CPP_ASSERT(target != nullptr);
        PropertyBridge::InvokeSetter(L, target, 3, info->property);
        return 0;
    }
    default:
        LuaException::ThrowFormat("zlua: cannot assign to method: %s.%s", BindingTypeName(binding), key);
    }
}

int StaticIndex(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    TypeBinding* binding = (TypeBinding*)lua_touserdata(L, lua_upvalueindex(1));
    if (lua_type(L, 2) != LUA_TSTRING)
        LuaException::Throw("zlua: static member key must be a string");
    const char* key = lua_tostring(L, 2);
    const MetaInfo* info = LookupMeta(&binding->staticMap, key);
    if (info != nullptr)
    {
        switch (info->kind)
        {
        case MetaKind::Method:
            return LuaUtil::PushRef(L, info->closureRef);
        case MetaKind::Field:
        {
            const FieldMarshalCtx& field = *info->field;
            const MarshalMetaInfo* meta = field.meta;
            FnMarshalCs2Lua writer = meta->cs2luaWriter;
            if (writer == nullptr)
            {
                LuaException::ThrowFormat("zlua: field is write-only: %s.%s", BindingTypeName(binding), key);
            }
            if (field.field != nullptr && field.field->parent != nullptr && !field.field->parent->cctor_finished_or_no_cctor)
            {
                il2cpp::vm::Runtime::ClassInit(field.field->parent);
            }
            if (field.staticAddress != nullptr)
            {
                writer(L, field.staticAddress, meta);
            }
            else if (field.field != nullptr)
            {
                void* buf = alloca(static_cast<size_t>(meta->size));
                std::memset(buf, 0, static_cast<size_t>(meta->size));
                il2cpp::vm::Field::StaticGetValue(const_cast<FieldInfo*>(field.field), buf);
                writer(L, buf, meta);
            }
            else
            {
                LuaException::ThrowFormat("zlua: static field storage unavailable: %s.%s", BindingTypeName(binding), key);
            }
            return 1;
        }
        case MetaKind::Property:
        {
            if (info->property->getter == nullptr)
                LuaException::ThrowFormat("zlua: property has no getter: %s.%s", BindingTypeName(binding), key);
            PropertyBridge::InvokeGetter(L, nullptr, info->property);
            return 1;
        }
        default:
            break;
        }
    }

    if (TryResolveStaticExtra(L, binding, key))
        return 1;

    if (key != nullptr && std::strchr(key, '(') != nullptr)
    {
        if (MetaBinding::TryResolveSignatureMethodAndPush(L, binding, key, /*isStatic*/ true, /*isByVal*/ false) == 1)
            return 1;
    }

    // Extras such as _default / __call live on the static metatable (SMT), not the type table.
    if (lua_getmetatable(L, 1) == 0)
        return ErrorMemberNotFound(L, binding, key);

    lua_pushvalue(L, 2);
    lua_rawget(L, -2);
    if (lua_isnil(L, -1))
        return ErrorMemberNotFound(L, binding, key);
    return 1;
    ZLUA_TRY_END(L)
}

static int DispatchStaticNewIndex(lua_State* L, TypeBinding* binding, const NameMetaMap* map)
{
    if (lua_type(L, 2) != LUA_TSTRING)
        LuaException::Throw("zlua: static member key must be a string");
    const char* key = lua_tostring(L, 2);
    const MetaInfo* info = LookupMeta(map, key);
    if (info == nullptr)
        return ErrorMemberNotFound(L, binding, key);

    switch (info->kind)
    {
    case MetaKind::Field:
    {
        const FieldMarshalCtx& field = *info->field;
        const MarshalMetaInfo* meta = field.meta;
        FnMarshalLua2Cs writer = meta->lua2csWriter;
        if (field.isReadOnly || writer == nullptr)
            LuaException::ThrowFormat("zlua: field is read-only: %s.%s", BindingTypeName(binding), key);
        if (field.field != nullptr && field.field->parent != nullptr && !field.field->parent->cctor_finished_or_no_cctor)
        {
            il2cpp::vm::Runtime::ClassInit(field.field->parent);
        }
        if (field.staticAddress != nullptr)
        {
            writer(L, 3, field.staticAddress, meta->needsWriteBarrier, meta);
        }
        else if (field.field != nullptr)
        {
            void* buf = alloca(static_cast<size_t>(meta->size));
            std::memset(buf, 0, static_cast<size_t>(meta->size));
            writer(L, 3, buf, false, meta);
            void* fieldVal = (MetadataUtil::IsReferenceType(field.field->type) || MetadataUtil::IsPointerType(field.field->type))
                                 ? *reinterpret_cast<void**>(buf)
                                 : buf;
            il2cpp::vm::Field::StaticSetValue(const_cast<FieldInfo*>(field.field), fieldVal);
        }
        else
        {
            LuaException::ThrowFormat("zlua: static field storage unavailable: %s.%s", BindingTypeName(binding), key);
        }
        return 0;
    }
    case MetaKind::Property:
    {
        if (info->property->setter == nullptr)
            LuaException::ThrowFormat("zlua: property is read-only: %s.%s", BindingTypeName(binding), key);
        PropertyBridge::InvokeSetter(L, nullptr, 3, info->property);
        return 0;
    }
    default:
        LuaException::ThrowFormat("zlua: cannot assign to method: %s.%s", BindingTypeName(binding), key);
    }
}

int InstanceByValIndex(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    return DispatchInstanceIndex<InstanceTarget::ResolveByValMethodTarget, MetaTableKind::StructByVal>(L);
    ZLUA_TRY_END(L);
}

int InstanceByObjIndex(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    return DispatchInstanceIndex<InstanceTarget::ResolveByObjValueTypeMethodTarget, MetaTableKind::ReferenceByObj>(L);
    ZLUA_TRY_END(L);
}

int TypeRegistryCommon::DispatchReferenceInstanceIndex(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    return DispatchInstanceIndex<InstanceTarget::ResolveByObjReferenceMethodTarget, MetaTableKind::ReferenceByObj>(L);
    ZLUA_TRY_END(L)
}

int TypeRegistryCommon::DispatchReferenceInstanceNewIndex(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    return DispatchInstanceNewIndex<InstanceTarget::ResolveByObjReferenceMethodTarget, MetaTableKind::ReferenceByObj>(L);
    ZLUA_TRY_END(L)
}

int InstanceReferenceIndex(lua_State* L)
{
    return TypeRegistryCommon::DispatchReferenceInstanceIndex(L);
}

int InstanceByValNewIndex(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    return DispatchInstanceNewIndex<InstanceTarget::ResolveByValMethodTarget, MetaTableKind::StructByVal>(L);
    ZLUA_TRY_END(L);
}

int InstanceByObjNewIndex(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    return DispatchInstanceNewIndex<InstanceTarget::ResolveByObjValueTypeMethodTarget, MetaTableKind::ReferenceByObj>(L);
    ZLUA_TRY_END(L);
}

int InstanceReferenceNewIndex(lua_State* L)
{
    return TypeRegistryCommon::DispatchReferenceInstanceNewIndex(L);
}

int StaticNewIndex(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    TypeBinding* binding = (TypeBinding*)lua_touserdata(L, lua_upvalueindex(1));
    return DispatchStaticNewIndex(L, binding, &binding->staticMap);
    ZLUA_TRY_END(L)
}

void TypeRegistryCommon::AttachByValInstanceMetatable(lua_State* L, Il2CppClass* klass, int typeTableIndex, lua_CFunction tostring, TypeBinding* binding)
{
    lua_newtable(L);

    LuaStackGuard stackGuard(L);
    const int mtIndex = stackGuard.GetTop();
    const bool hasIndexer = MetaBinding::HasIndexer(binding);
    FillInstanceMetatable(L, binding, typeTableIndex, mtIndex, LuaConsts::UdKindByVal, klass->has_references ? StructRegistry::OnReleaseByValUserData : nullptr,
                          tostring != nullptr ? tostring : ByValInstanceToString, InstanceByValIndex, InstanceByValNewIndex, hasIndexer);
    BindOperatorsToInstanceMetatable(L, binding, mtIndex);
    BindEnumerablePairs(L, klass, mtIndex);
#if ZLUA_FAST_METATABLE
#if defined(ZLUA_FASTMT_V2)
    AttachFastInstanceIndexTables(L, binding, &binding->byvalInstanceMap, FastInstanceKind::StructByVal, mtIndex, /*sealNow*/ !hasIndexer);
    if (hasIndexer)
    {
        auto getIt = binding->byvalInstanceMap.find("get_Item");
        if (getIt != binding->byvalInstanceMap.end() && getIt->second.kind == MetaKind::Method)
        {
            LuaUtil::PushRef(L, getIt->second.closureRef);
            lua_rawseti(L, mtIndex, 1);
        }
        auto setIt = binding->byvalInstanceMap.find("set_Item");
        if (setIt != binding->byvalInstanceMap.end() && setIt->second.kind == MetaKind::Method)
        {
            LuaUtil::PushRef(L, setIt->second.closureRef);
            lua_rawseti(L, mtIndex, 2);
        }
        FastMetatable::SealMetatableWithKind(L, mtIndex, 2);
    }
#else
    if (!hasIndexer)
    {
        AttachFastInstanceIndexTables(L, binding, &binding->byvalInstanceMap, FastInstanceKind::StructByVal, mtIndex);
    }
#endif
#endif

    lua_setfield(L, typeTableIndex, LuaConsts::ByValInstanceMt);
}

void TypeRegistryCommon::AttachByObjInstanceMetatable(lua_State* L, Il2CppClass* klass, int typeTableIndex, lua_CFunction tostring, TypeBinding* binding)
{
    lua_newtable(L);

    LuaStackGuard stackGuard(L);
    const int mtIndex = stackGuard.GetTop();
    const bool hasIndexer = MetaBinding::HasIndexer(binding);
    FillInstanceMetatable(L, binding, typeTableIndex, mtIndex, LuaConsts::UdKindByObj, ObjectRegistry::OnReleaseObjectUserData,
                          tostring != nullptr ? tostring : ObjectInstanceToString, InstanceByObjIndex, InstanceByObjNewIndex, hasIndexer);
    lua_pushcfunction(L, ObjectInstanceEquals);
    lua_setfield(L, mtIndex, LuaConsts::MetaEq);
    // Boxed value types keep ObjectInstanceEquals (op_Equality takes ByVal structs and would reject ByObj).
    BindOperatorsToInstanceMetatable(L, binding, mtIndex, /*skipEquality*/ true);
    BindEnumerablePairs(L, klass, mtIndex);
#if ZLUA_FAST_METATABLE
#if defined(ZLUA_FASTMT_V2)
    AttachFastInstanceIndexTables(L, binding, &binding->byobjInstanceMap, FastInstanceKind::StructByObj, mtIndex, /*sealNow*/ !hasIndexer);
    if (hasIndexer)
    {
        auto getIt = binding->byobjInstanceMap.find("get_Item");
        if (getIt != binding->byobjInstanceMap.end() && getIt->second.kind == MetaKind::Method)
        {
            LuaUtil::PushRef(L, getIt->second.closureRef);
            lua_rawseti(L, mtIndex, 1);
        }
        auto setIt = binding->byobjInstanceMap.find("set_Item");
        if (setIt != binding->byobjInstanceMap.end() && setIt->second.kind == MetaKind::Method)
        {
            LuaUtil::PushRef(L, setIt->second.closureRef);
            lua_rawseti(L, mtIndex, 2);
        }
        FastMetatable::SealMetatableWithKind(L, mtIndex, 2);
    }
#else
    if (!hasIndexer)
    {
        AttachFastInstanceIndexTables(L, binding, &binding->byobjInstanceMap, FastInstanceKind::StructByObj, mtIndex);
    }
#endif
#endif
    lua_setfield(L, typeTableIndex, LuaConsts::ByObjInstanceMt);
}

void TypeRegistryCommon::AttachReferenceInstanceMetatable(lua_State* L, Il2CppClass* klass, int typeTableIndex, TypeBinding* binding)
{
    lua_newtable(L);

    LuaStackGuard stackGuard(L);
    const int mtIndex = stackGuard.GetTop();
    const bool hasIndexer = MetaBinding::HasIndexer(binding);
    FillInstanceMetatable(L, binding, typeTableIndex, mtIndex, LuaConsts::UdKindByObj, ObjectRegistry::OnReleaseObjectUserData,
                          ObjectInstanceToString, InstanceReferenceIndex, InstanceReferenceNewIndex, hasIndexer);
    lua_pushcfunction(L, ObjectInstanceEquals);
    lua_setfield(L, mtIndex, LuaConsts::MetaEq);
    BindOperatorsToInstanceMetatable(L, binding, mtIndex, /*skipEquality*/ false);
    BindEnumerablePairs(L, klass, mtIndex);
    if (MetadataUtil::IsDelegateClass(klass) &&
        !il2cpp::vm::Class::IsAbstract(klass) &&
        !ZLuaIsGenericTypeDefinition(klass) &&
        il2cpp::vm::Runtime::GetDelegateInvoke(klass) != nullptr)
    {
        const MethodMarshalCtx* invokeCtx = DelegateBridge::GetOrCreateInvokeMarshalCtx(L, klass);
        lua_pushlightuserdata(L, (void*)invokeCtx);
        lua_pushcclosure(L, DelegateInstanceCall, 1);
        lua_setfield(L, mtIndex, LuaConsts::MetaCall);

        lua_pushlightuserdata(L, klass);
        lua_pushcclosure(L, DelegateInstanceAdd, 1);
        lua_setfield(L, mtIndex, LuaConsts::MetaAdd);

        lua_pushlightuserdata(L, klass);
        lua_pushcclosure(L, DelegateInstanceSub, 1);
        lua_setfield(L, mtIndex, LuaConsts::MetaSub);
    }
#if ZLUA_FAST_METATABLE
#if defined(ZLUA_FASTMT_V2)
    AttachFastInstanceIndexTables(L, binding, &binding->byobjInstanceMap, FastInstanceKind::ReferenceByObj, mtIndex, /*sealNow*/ !hasIndexer);
    if (hasIndexer)
    {
        auto getIt = binding->byobjInstanceMap.find("get_Item");
        if (getIt != binding->byobjInstanceMap.end() && getIt->second.kind == MetaKind::Method)
        {
            LuaUtil::PushRef(L, getIt->second.closureRef);
            lua_rawseti(L, mtIndex, 1);
        }
        auto setIt = binding->byobjInstanceMap.find("set_Item");
        if (setIt != binding->byobjInstanceMap.end() && setIt->second.kind == MetaKind::Method)
        {
            LuaUtil::PushRef(L, setIt->second.closureRef);
            lua_rawseti(L, mtIndex, 2);
        }
        FastMetatable::SealMetatableWithKind(L, mtIndex, 2);
    }
#else
    if (!hasIndexer)
    {
        AttachFastInstanceIndexTables(L, binding, &binding->byobjInstanceMap, FastInstanceKind::ReferenceByObj, mtIndex);
    }
#endif
#endif
    lua_setfield(L, typeTableIndex, LuaConsts::ByObjInstanceMt);
}

void TypeRegistryCommon::AttachArrayInstanceMetatable(lua_State* L, Il2CppClass* klass, int typeTableIndex, TypeBinding* binding,
                                                      lua_CFunction arrayIndex, lua_CFunction arrayNewIndex, lua_CFunction arrayLen)
{
    lua_newtable(L);

    LuaStackGuard stackGuard(L);
    const int mtIndex = stackGuard.GetTop();
    // Arrays use unsealed C __index/__newindex so integer arr[i] / arr[i]=v work seamlessly alongside string members.
    FillInstanceMetatable(L, binding, typeTableIndex, mtIndex, LuaConsts::UdKindByObj, ObjectRegistry::OnReleaseObjectUserData,
                          ObjectInstanceToString, arrayIndex, arrayNewIndex, /*forceSlowDispatch*/ true);
    lua_pushcfunction(L, ObjectInstanceEquals);
    lua_setfield(L, mtIndex, LuaConsts::MetaEq);
    if (arrayLen != nullptr)
    {
        lua_pushcfunction(L, arrayLen);
        lua_setfield(L, mtIndex, LuaConsts::MetaLen);
    }
    BindEnumerablePairs(L, klass, mtIndex);
#if ZLUA_FAST_METATABLE && defined(ZLUA_FASTMT_V2)
    // Only 0-based SZARRAY (T[]) may use FastMetatable kind 3; bounded 1D T[*] needs lower_bound adjustment.
    if (klass->byval_arg.type == IL2CPP_TYPE_SZARRAY && klass->rank == 1)
    {
        AttachFastInstanceIndexTables(L, binding, &binding->byobjInstanceMap, FastInstanceKind::ReferenceByObj, mtIndex, /*sealNow*/ false);
        lua_pushlightuserdata(L, binding);
        lua_pushcclosure(L, arrayIndex, 1);
        lua_rawseti(L, mtIndex, 1);
        lua_pushlightuserdata(L, binding);
        lua_pushcclosure(L, arrayNewIndex, 1);
        lua_rawseti(L, mtIndex, 2);
        FastMetatable::SealMetatableWithKind(L, mtIndex, 3);
    }
#endif
    lua_setfield(L, typeTableIndex, LuaConsts::ByObjInstanceMt);
}

void TypeRegistryCommon::AttachStaticTypeMetatable(lua_State* L, Il2CppClass* klass, int typeTableIndex, lua_CFunction callFn, lua_CFunction extraFn, const char* extraFieldName,
                                                   TypeBinding* binding)
{
    lua_newtable(L);

    LuaStackGuard stackGuard(L);
    const int smtIndex = stackGuard.GetTop();

    if (callFn != nullptr)
    {
        lua_pushlightuserdata(L, binding);
        lua_pushcclosure(L, callFn, 1);
        lua_setfield(L, smtIndex, LuaConsts::MetaCall);
    }

    if (extraFn != nullptr && extraFieldName != nullptr)
    {
        lua_pushlightuserdata(L, klass);
        lua_pushcclosure(L, extraFn, 1);
        lua_setfield(L, smtIndex, extraFieldName);
    }

    lua_pushcfunction(L, TypeTableToString);
    lua_setfield(L, smtIndex, LuaConsts::MetaToString);

#if ZLUA_FAST_METATABLE
    lua_newtable(L); /* memberTable */
    lua_newtable(L); /* setterTable */
    const int setterTableIndex = lua_gettop(L);
    const int memberTableIndex = setterTableIndex - 1;
    FastMetatable::FillMemberTables(L, binding, &binding->staticMap, FastInstanceKind::Static, memberTableIndex, setterTableIndex);
    AttachMemberTableSignatureMiss(L, binding, FastInstanceKind::Static, memberTableIndex);
    lua_pushvalue(L, memberTableIndex);
    lua_setfield(L, smtIndex, LuaConsts::MetaIndex);
    lua_pushvalue(L, setterTableIndex);
    lua_setfield(L, smtIndex, LuaConsts::MetaNewIndex);
    lua_pop(L, 2);
    lua_pushstring(L, MetadataUtil::GetTypeFullName(binding->klass));
    lua_setfield(L, smtIndex, "__zlua_typename");
    FastMetatable::SealMetatable(L, smtIndex);
#else
    lua_pushlightuserdata(L, binding);
    lua_pushcclosure(L, StaticIndex, 1);
    lua_setfield(L, smtIndex, LuaConsts::MetaIndex);

    lua_pushlightuserdata(L, binding);
    lua_pushcclosure(L, StaticNewIndex, 1);
    lua_setfield(L, smtIndex, LuaConsts::MetaNewIndex);
#endif

    lua_setmetatable(L, typeTableIndex);
}

} // namespace zlua
