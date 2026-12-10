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

#include "TypeRegistryValueType.h"
#include "TypeRegistryCommon.h"
#include "MetaBinding.h"
#include "MetaTableCache.h"
#if ZLUA_FAST_METATABLE
#include "FastMetatable.h"
#endif

#include "../LuaConsts.h"
#include "../utils/MetadataUtil.h"
#include "../utils/LuaStackGuard.h"
#include "../utils/LuaException.h"
#include "../bridge/MethodBridge.h"
#include "../marshal/MethodOverloadResolver.h"
#include "../marshal/StructMarshal.h"
#include "../marshal/TypedMarshal.h"
#include "il2cpp-config.h"
#include "vm/Class.h"
#include "vm/Field.h"

#include <cctype>
#include <cstring>

namespace zlua
{

// TODO: optimize this
static int CreateValueTypeInstance(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    TypeBinding* binding = (TypeBinding*)lua_touserdata(L, lua_upvalueindex(1));
    Il2CppClass* klass = binding->klass;

    if (ZLuaIsGenericTypeDefinition(klass))
    {
        return TypeRegistryCommon::InvokeOpenGenericTypeCall(L, klass);
    }

    int argStartIdx = 2;
    int argCount = lua_gettop(L) - argStartIdx + 1;
    if (argCount < 0)
        argCount = 0;

    const MethodMarshalCtx* targetMethodCtx = nullptr;
    if (binding->uniqueCtorMethod != nullptr)
    {
        const MethodMarshalCtx* ctx = binding->uniqueCtorMethod;
        const int32_t minArity = GetMinLuaArity(ctx);
        const int32_t maxArity = GetMaxLuaArity(ctx);
        if (argCount == 0 && minArity > 0)
        {
            StructMarshal::PushZeroedValue(L, klass);
            return 1;
        }
        if (argCount < minArity || argCount > maxArity)
        {
            if (!HasParamsArray(ctx) && minArity == ctx->luaArity)
                LuaException::ThrowFormat("zlua: argument mismatch: constructor expects %d argument(s), but %d were given", ctx->luaArity, argCount);
            if (HasParamsArray(ctx))
                LuaException::ThrowFormat("zlua: argument mismatch: constructor expects at least %d argument(s), but %d were given", minArity, argCount);
            LuaException::ThrowFormat("zlua: argument mismatch: constructor expects %d..%d argument(s), but %d were given", minArity, ctx->luaArity, argCount);
        }
        targetMethodCtx = ctx;
    }
    else if (binding->ctorGroups != nullptr)
    {
        const MethodGroups* groups = binding->ctorGroups;
        MethodOverloadResolutionResult result = MethodOverloadResolver::Resolve(L, groups, argStartIdx, argCount);
        if (result.kind == MethodOverloadResolutionKind::Ambiguous)
        {
            LuaException::ThrowFormat("zlua: ambiguous constructor found: %s.%s", klass->namespaze, klass->name);
        }
        targetMethodCtx = result.method;
    }

    if (targetMethodCtx == nullptr)
    {
        if (argCount == 0)
        {
            StructMarshal::PushZeroedValue(L, klass);
            return 1;
        }
        if (TypeRegistryCommon::TryInvokeSiblingGenericTypeCall(L, klass))
        {
            return 1;
        }
        LuaException::ThrowFormat("zlua: no constructor found for type: %s", klass->name);
    }
    // Same as reference ctors: do not push the ByVal userdata before reading Lua args
    // (optional defaults would otherwise consume the temporary as a parameter).
    const size_t payloadSize = (size_t)MetadataUtil::GetInstanceSizeWithoutHeader(klass);
    void* payload = alloca(payloadSize);
    std::memset(payload, 0, payloadSize);
    int ret = targetMethodCtx->lua2CsInvoker(L, payload, argStartIdx, targetMethodCtx->method, targetMethodCtx);
    IL2CPP_ASSERT(ret == 0);
    (void)ret;
    int mtRef = binding->byValMetatableRef;
    if (ZLUA_UNLIKELY(mtRef <= 0))
    {
        mtRef = MetaTableCache::GetOrCreateByValMetatableRef(L, klass);
        binding->byValMetatableRef = mtRef;
    }
    StructMarshal::PushValue(L, payload, klass, mtRef);
    return 1;
    ZLUA_TRY_END(L);
}

static int InvokeStructDefault(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    Il2CppClass* klass = (Il2CppClass*)lua_touserdata(L, lua_upvalueindex(1));

    if (lua_gettop(L) != 0)
        LuaException::ThrowFormat("zlua: %s.%s expects no arguments", MetadataUtil::GetTypeFullName(klass), LuaConsts::Default);

    StructMarshal::PushZeroedValue(L, klass);
    return 1;
    ZLUA_TRY_END(L);
}

static int CreateNullableInstance(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    TypeBinding* nullableBinding = (TypeBinding*)lua_touserdata(L, lua_upvalueindex(1));
    Il2CppClass* nullableKlass = nullableBinding->klass;
    IL2CPP_ASSERT(nullableKlass != nullptr && nullableKlass->nullabletype);

    const int argCount = lua_gettop(L) - 1;
    if (argCount == 0 || (argCount == 1 && lua_isnil(L, 2)))
    {
        lua_pushnil(L);
        return 1;
    }
    if (argCount != 1)
    {
        LuaException::ThrowFormat("zlua: Nullable<%s> constructor expects 0 or 1 argument, got %d",
                                  MetadataUtil::GetTypeFullName(nullableKlass->element_class), argCount);
    }

    const int32_t nullableSize = MetadataUtil::GetValueSize(&nullableKlass->byval_arg);
    void* buf = alloca(static_cast<size_t>(nullableSize > 0 ? nullableSize : sizeof(void*)));
    std::memset(buf, 0, static_cast<size_t>(nullableSize > 0 ? nullableSize : sizeof(void*)));
    StructMarshal::PopNullableValue(L, 2, nullableKlass, buf);
    StructMarshal::PushNullableValue(L, buf, nullableKlass, LUA_NOREF);
    return 1;
    ZLUA_TRY_END(L)
}

void AttachNullableStaticTypeMetatable(lua_State* L, int typeTableIndex, lua_CFunction callFn, TypeBinding* nullableBinding)
{
    lua_newtable(L);

    LuaStackGuard stackGuard(L);
    const int smtIndex = stackGuard.GetTop();

    if (callFn != nullptr)
    {
        lua_pushlightuserdata(L, nullableBinding);
        lua_pushcclosure(L, callFn, 1);
        lua_setfield(L, smtIndex, LuaConsts::MetaCall);
    }

    lua_pushcfunction(L, TypeRegistryCommon::TypeTableToString);
    lua_setfield(L, smtIndex, LuaConsts::MetaToString);

    lua_setmetatable(L, typeTableIndex);
}

static bool EqualsIgnoreCase(const char* a, const char* b)
{
    if (a == nullptr || b == nullptr)
        return false;
    while (*a && *b)
    {
        if (std::tolower(static_cast<unsigned char>(*a)) != std::tolower(static_cast<unsigned char>(*b)))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

static int EnumCastFrom(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    Il2CppClass* klass = (Il2CppClass*)lua_touserdata(L, lua_upvalueindex(1));
    IL2CPP_ASSERT(klass != nullptr && klass->enumtype);

    int t = lua_type(L, 1);
    if (t == LUA_TNUMBER)
    {
        int64_t v = zlua_to_int64(L, 1);
        lua_pushinteger(L, (lua_Integer)v);
        return 1;
    }

    if (t == LUA_TSTRING)
    {
        const char* name = lua_tostring(L, 1);
        MetadataUtil::EnsureFields(klass);
        FieldInfo* matched = nullptr;
        for (uint16_t i = 0; i < klass->field_count; ++i)
        {
            FieldInfo* field = klass->fields + i;
            if (!MetadataUtil::IsStaticLiteralField(field))
                continue;
            if (std::strcmp(field->name, name) == 0)
            {
                matched = field;
                break;
            }
            if (matched == nullptr && EqualsIgnoreCase(field->name, name))
            {
                matched = field;
            }
        }
        if (matched != nullptr)
        {
            uint8_t value[8];
            std::memset(value, 0, sizeof(value));
            il2cpp::vm::Field::GetDefaultFieldValue(matched, value);
            TypedMarshal::PushByType(L, value, il2cpp::vm::Class::GetEnumBaseType(klass));
            return 1;
        }
        LuaException::ThrowFormat("invalid enum name '%s' for %s", name != nullptr ? name : "", MetadataUtil::GetTypeFullName(klass));
    }

    LuaException::ThrowFormat("cannot cast %s to enum %s", lua_typename(L, t), MetadataUtil::GetTypeFullName(klass));
    return 0;
    ZLUA_TRY_END(L)
}

void TypeRegistryValueType::CreateTypeTable(lua_State* L, Il2CppClass* klass)
{
    IL2CPP_ASSERT(!klass->nullabletype);
    TypeBinding* binding = MetaBinding::EnsureBinding(L, klass);
    lua_newtable(L);

    LuaStackGuard stackGuard(L);
    const int typeTableIndex = stackGuard.GetTop();
    TypeRegistryCommon::WriteCommonTypeFields(L, klass, typeTableIndex, binding);
    TypeRegistryCommon::RegisterStaticLiteralFields(L, klass, typeTableIndex);

    lua_pushboolean(L, 1);
    lua_setfield(L, typeTableIndex, LuaConsts::Struct);

    TypeRegistryCommon::AttachByValInstanceMetatable(L, klass, typeTableIndex, TypeRegistryCommon::ByValInstanceToString, binding);
    TypeRegistryCommon::AttachByObjInstanceMetatable(L, klass, typeTableIndex, TypeRegistryCommon::ObjectInstanceToString, binding);
#if ZLUA_FAST_METATABLE && defined(ZLUA_FASTMT_V3)
    TypeRegistryCommon::AttachStaticTypeMetatable(L, klass, typeTableIndex, zlua_fast_call_struct_ctor, InvokeStructDefault, LuaConsts::Default, binding);
#else
    TypeRegistryCommon::AttachStaticTypeMetatable(L, klass, typeTableIndex, CreateValueTypeInstance, InvokeStructDefault, LuaConsts::Default, binding);
#endif
}

void TypeRegistryValueType::CreateNullableTypeTable(lua_State* L, Il2CppClass* klass)
{
    IL2CPP_ASSERT(klass->nullabletype);
    TypeBinding* binding = MetaBinding::EnsureBinding(L, klass);
    lua_newtable(L);

    LuaStackGuard stackGuard(L);
    const int typeTableIndex = stackGuard.GetTop();
    TypeRegistryCommon::WriteCommonTypeFields(L, klass, typeTableIndex, binding);

    lua_pushboolean(L, 1);
    lua_setfield(L, typeTableIndex, LuaConsts::Nullable);
    AttachNullableStaticTypeMetatable(L, typeTableIndex, CreateNullableInstance, binding);
}

void TypeRegistryValueType::CreateEnumTypeTable(lua_State* L, Il2CppClass* klass)
{
    IL2CPP_ASSERT(klass->enumtype);
    TypeBinding* binding = MetaBinding::EnsureBinding(L, klass);

    lua_newtable(L);

    LuaStackGuard stackGuard(L);
    const int typeTableIndex = stackGuard.GetTop();
    TypeRegistryCommon::WriteCommonTypeFields(L, klass, typeTableIndex, binding);

    lua_pushboolean(L, 1);
    lua_setfield(L, typeTableIndex, LuaConsts::Enum);

    // RegisterEnumConstants(L, klass, typeTableIndex);
    TypeRegistryCommon::RegisterStaticLiteralFields(L, klass, typeTableIndex);

    lua_pushlightuserdata(L, klass);
    lua_pushcclosure(L, EnumCastFrom, 1);
    lua_setfield(L, typeTableIndex, "__CastFrom");

    // TypeRegistryCommon::AttachByValInstanceMetatable(L, klass, typeTableIndex, EnumInstanceToString, binding);
    TypeRegistryCommon::AttachByObjInstanceMetatable(L, klass, typeTableIndex, TypeRegistryCommon::ObjectInstanceToString, binding);
    TypeRegistryCommon::AttachStaticTypeMetatable(L, klass, typeTableIndex, nullptr, nullptr, nullptr, binding);
}
} // namespace zlua

#if ZLUA_FAST_METATABLE && defined(ZLUA_FASTMT_V3)
extern "C" LUA_API int zlua_fast_call_struct_ctor(lua_State* L)
{
    return zlua::CreateValueTypeInstance(L);
}
#endif
