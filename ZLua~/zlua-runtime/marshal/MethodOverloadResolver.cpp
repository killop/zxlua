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

#include "MethodOverloadResolver.h"
#include "ArrayMarshal.h"
#include "MarshalDefs.h"
#include "MarshalMeta.h"
#include "ObjectRegistry.h"
#include "PrimitiveMarshal.h"

#include "../mt/MetaBinding.h"
#include "../mt/InstanceTarget.h"
#include "../utils/LuaException.h"
#include "../utils/MetadataUtil.h"

#include "vm/Class.h"
#include "il2cpp-class-internals.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <vector>

namespace zlua
{

static bool FitsIntegerTarget(Il2CppTypeEnum targetType, int64_t iv)
{
    switch (targetType)
    {
    case IL2CPP_TYPE_I1: return iv >= INT8_MIN && iv <= INT8_MAX;
    case IL2CPP_TYPE_U1: return iv >= 0 && iv <= static_cast<int64_t>(UINT8_MAX);
    case IL2CPP_TYPE_I2: return iv >= INT16_MIN && iv <= INT16_MAX;
    case IL2CPP_TYPE_U2:
    case IL2CPP_TYPE_CHAR: return iv >= 0 && iv <= static_cast<int64_t>(UINT16_MAX);
    case IL2CPP_TYPE_I4: return iv >= INT32_MIN && iv <= INT32_MAX;
    case IL2CPP_TYPE_U4: return iv >= 0 && iv <= static_cast<int64_t>(UINT32_MAX);
    case IL2CPP_TYPE_I8: return true;
    case IL2CPP_TYPE_I:
        return iv >= static_cast<int64_t>(INTPTR_MIN) && iv <= static_cast<int64_t>(INTPTR_MAX);
    case IL2CPP_TYPE_U8:
#if !ZLUA_USE_LUAJIT && (ZLUA_LUA_API_FAMILY >= 503)
        // Lua 5.3+ encodes unsigned 64-bit values >= 2^63 as negative signed lua_Integer;
        // GetIntegerTieBreaker prefers signed long over ulong for ordinary negative integers.
        return true;
#else
        return iv >= 0;
#endif
    case IL2CPP_TYPE_U:
#if !ZLUA_USE_LUAJIT && (ZLUA_LUA_API_FAMILY >= 503)
        if (sizeof(uintptr_t) >= sizeof(uint64_t))
            return true;
#endif
        return iv >= 0 && static_cast<uint64_t>(iv) <= static_cast<uint64_t>(UINTPTR_MAX);
    default: return true;
    }
}

static bool FitsFloatToIntegerTarget(Il2CppTypeEnum targetType, double dv)
{
    if (!std::isfinite(dv))
        return false;
    if (targetType == IL2CPP_TYPE_U8)
        return dv >= 0.0 && dv < 18446744073709551616.0;
    if (targetType == IL2CPP_TYPE_U)
    {
        if (sizeof(uintptr_t) >= sizeof(uint64_t))
            return dv >= 0.0 && dv < 18446744073709551616.0;
        return dv >= 0.0 && dv <= static_cast<double>(UINTPTR_MAX);
    }
    if (dv < -9223372036854775808.0 || dv >= 9223372036854775808.0)
        return false;
    if (targetType == IL2CPP_TYPE_I8)
        return true;
    if (targetType == IL2CPP_TYPE_I)
    {
        if (sizeof(intptr_t) >= sizeof(int64_t))
            return true;
        return dv >= static_cast<double>(INTPTR_MIN) && dv <= static_cast<double>(INTPTR_MAX);
    }
    return FitsIntegerTarget(targetType, static_cast<int64_t>(dv));
}

static int GetIntegerTieBreaker(lua_State* L, int slot, const Il2CppType* paramType)
{
    if (paramType == nullptr)
        return 0;
    switch (paramType->type)
    {
    case IL2CPP_TYPE_I4: return 0;
    case IL2CPP_TYPE_U4: return 1;
    case IL2CPP_TYPE_I2:
    case IL2CPP_TYPE_U2: return 2;
    case IL2CPP_TYPE_I1:
    case IL2CPP_TYPE_U1:
    case IL2CPP_TYPE_CHAR: return 3;
    case IL2CPP_TYPE_U8:
    case IL2CPP_TYPE_U:
        if (L != nullptr && lua_type(L, slot) == LUA_TNUMBER && lua_isinteger(L, slot) && zlua_to_int64(L, slot) < 0)
            return 4;
        return 0;
    default: return 0;
    }
}

static ConversionKind GetConversionKind(lua_State* L, int index, const MarshalMetaInfo* paramMeta)
{
    int luaType = lua_type(L, index);
    const Il2CppType* paramType = paramMeta->type;
    if (paramType->byref)
    {
        if (luaType == LUA_TLIGHTUSERDATA)
            return ConversionKind::Identity;
        if (paramMeta->marshalType == LuaMarshalType::OpaqueValue)
            return ConversionKind::NotConvertible;
        Il2CppType bare = *paramType;
        bare.byref = false;
        MarshalMetaInfo bareMeta = *paramMeta;
        bareMeta.type = &bare;
        if (bareMeta.typeKlass == nullptr)
            bareMeta.typeKlass = il2cpp::vm::Class::FromIl2CppType(&bare);
        return GetConversionKind(L, index, &bareMeta);
    }
    // XLua.RawObject (XLua.Cast.*) disambiguates overloads by its wrapped Target runtime class.
    if (luaType == LUA_TUSERDATA)
    {
        ZLuaObjectUserData* rawUd = ObjectRegistry::TryGetUserData(L, index);
        if (rawUd != nullptr && rawUd->obj != nullptr && MetadataUtil::IsXLuaRawObject(rawUd->obj))
        {
            Il2CppClass* rawObjCls = MetadataUtil::GetXLuaRawObjectClass();
            if (rawObjCls == nullptr || paramMeta->typeKlass == il2cpp_defaults.object_class
                || !il2cpp::vm::Class::IsAssignableFrom(rawObjCls, paramMeta->typeKlass))
            {
                Il2CppObject* target = MetadataUtil::UnwrapXLuaRawObject(rawUd->obj);
                if (target == nullptr)
                {
                    if (!il2cpp::vm::Class::IsValuetype(paramMeta->typeKlass) || paramMeta->typeKlass->nullabletype)
                        return ConversionKind::NullLiteral;
                    return ConversionKind::NotConvertible;
                }
                Il2CppClass* targetKlass = target->klass;
                Il2CppClass* expectedKlass = paramMeta->typeKlass->nullabletype
                    ? paramMeta->typeKlass->element_class
                    : paramMeta->typeKlass;
                if (targetKlass == expectedKlass)
                    return ConversionKind::Identity;
                if (il2cpp::vm::Class::IsAssignableFrom(expectedKlass, targetKlass))
                    return expectedKlass == il2cpp_defaults.object_class ? ConversionKind::ImplicitBoxing : ConversionKind::ImplicitReference;
                return ConversionKind::NotConvertible;
            }
        }
    }
    switch (paramType->type)
    {
    case IL2CPP_TYPE_VOID:
    {
        if (luaType == LUA_TNIL)
        {
            return ConversionKind::Identity;
        }
        break;
    }
    case IL2CPP_TYPE_BOOLEAN:
    {
        if (luaType == LUA_TBOOLEAN)
        {
            return ConversionKind::Identity;
        }
        if (luaType == LUA_TUSERDATA)
        {
            UserDataInfo udInfo{};
            if (InstanceTarget::TryGetUserDataInfo(L, index, udInfo) && udInfo.kind == UserDataKind::ByObj &&
                udInfo.klass == il2cpp_defaults.boolean_class)
            {
                return ConversionKind::Identity;
            }
        }
        break;
    }
    case IL2CPP_TYPE_CHAR:
    case IL2CPP_TYPE_I1:
    case IL2CPP_TYPE_U1:
    case IL2CPP_TYPE_I2:
    case IL2CPP_TYPE_U2:
    case IL2CPP_TYPE_I4:
    case IL2CPP_TYPE_U4:
    {
        if (luaType == LUA_TNUMBER)
        {
            if (lua_isinteger(L, index))
            {
                const int64_t iv = zlua_to_int64(L, index);
                if (!FitsIntegerTarget(paramType->type, iv))
                    return ConversionKind::NotConvertible;
                return ConversionKind::Identity;
            }
            double dv = static_cast<double>(lua_tonumber(L, index));
            if (!FitsFloatToIntegerTarget(paramType->type, dv))
                return ConversionKind::NotConvertible;
            return ConversionKind::ImplicitNumeric;
        }
        if (luaType == LUA_TUSERDATA)
        {
            UserDataInfo udInfo{};
            if (InstanceTarget::TryGetUserDataInfo(L, index, udInfo) && udInfo.kind == UserDataKind::ByObj &&
                udInfo.klass == paramMeta->typeKlass)
            {
                return ConversionKind::Identity;
            }
        }
        break;
    }
    case IL2CPP_TYPE_I8:
    case IL2CPP_TYPE_U8:
    case IL2CPP_TYPE_I:
    case IL2CPP_TYPE_U:
    {
        if (luaType == LUA_TNUMBER)
        {
            if (lua_isinteger(L, index))
            {
                const int64_t iv = zlua_to_int64(L, index);
                if (!FitsIntegerTarget(paramType->type, iv))
                    return ConversionKind::NotConvertible;
            }
            else
            {
                double dv = static_cast<double>(lua_tonumber(L, index));
                if (!FitsFloatToIntegerTarget(paramType->type, dv))
                    return ConversionKind::NotConvertible;
            }
            return ConversionKind::ImplicitExtendedInteger;
        }
        if (luaType == LUA_TUSERDATA)
        {
            UserDataInfo udInfo{};
            if (InstanceTarget::TryGetUserDataInfo(L, index, udInfo) && udInfo.kind == UserDataKind::ByObj &&
                udInfo.klass == paramMeta->typeKlass)
            {
                return ConversionKind::Identity;
            }
        }
        break;
    }
    case IL2CPP_TYPE_R4:
    case IL2CPP_TYPE_R8:
    {
        if (luaType == LUA_TNUMBER)
        {
            return lua_isinteger(L, index) ? ConversionKind::ImplicitNumeric : ConversionKind::Identity;
        }
        if (luaType == LUA_TUSERDATA)
        {
            UserDataInfo udInfo{};
            if (InstanceTarget::TryGetUserDataInfo(L, index, udInfo) && udInfo.kind == UserDataKind::ByObj &&
                udInfo.klass == paramMeta->typeKlass)
            {
                return ConversionKind::Identity;
            }
        }
        break;
    }
    case IL2CPP_TYPE_PTR:
    case IL2CPP_TYPE_FNPTR:
    {
        if (luaType == LUA_TLIGHTUSERDATA)
        {
            return ConversionKind::Identity;
        }
        if (luaType == LUA_TNIL)
        {
            return ConversionKind::NullLiteral;
        }
        break;
    }
    case IL2CPP_TYPE_STRING:
    {
        if (luaType == LUA_TSTRING)
        {
            return ConversionKind::Identity;
        }
        if (luaType == LUA_TNIL)
        {
            return ConversionKind::NullLiteral;
        }
        if (luaType == LUA_TUSERDATA)
        {
            UserDataInfo userDataInfo{};
            if (InstanceTarget::TryGetUserDataInfo(L, index, userDataInfo) && paramMeta->typeKlass == userDataInfo.klass)
            {
                IL2CPP_ASSERT(userDataInfo.kind == UserDataKind::ByObj);
                return ConversionKind::Identity;
            }
        }
        break;
    }
    case IL2CPP_TYPE_OBJECT:
    case IL2CPP_TYPE_CLASS:
    handle_reference_type:
    {
        if (luaType == LUA_TUSERDATA)
        {
            if (paramMeta->typeKlass == MetadataUtil::GetXLuaUserDataClass() || paramMeta->typeKlass == MetadataUtil::GetXLuaBaseClass())
            {
                return ConversionKind::Identity;
            }
            UserDataInfo userDataInfo{};
            if (InstanceTarget::TryGetUserDataInfo(L, index, userDataInfo))
            {
                if (paramMeta->typeKlass == userDataInfo.klass)
                {
                    if (userDataInfo.kind == UserDataKind::ByVal)
                    {
                        return ConversionKind::ImplicitBoxing;
                    }
                    if (userDataInfo.kind == UserDataKind::ByObj)
                    {
                        return ConversionKind::Identity;
                    }
                }
                else if (userDataInfo.klass != nullptr && il2cpp::vm::Class::IsAssignableFrom(paramMeta->typeKlass, userDataInfo.klass))
                {
                    if (userDataInfo.kind == UserDataKind::ByVal)
                    {
                        return ConversionKind::ImplicitBoxing;
                    }
                    if (userDataInfo.kind == UserDataKind::ByObj)
                    {
                        return ConversionKind::ImplicitReference;
                    }
                }
            }
        }
        else if (luaType == LUA_TNIL)
        {
            return ConversionKind::NullLiteral;
        }
        else if (luaType == LUA_TFUNCTION)
        {
            if (paramMeta->typeKlass == MetadataUtil::GetXLuaFunctionClass() || paramMeta->typeKlass == MetadataUtil::GetXLuaBaseClass())
            {
                return ConversionKind::Identity;
            }
            // Lua function → any Delegate (Action / Action<T> both applicable → Ambiguous).
            if (MetadataUtil::IsDelegateClass(paramMeta->typeKlass))
            {
                return ConversionKind::ImplicitReference;
            }
            if (paramMeta->typeKlass == il2cpp_defaults.object_class)
            {
                return ConversionKind::ImplicitBoxing;
            }
        }
        else if (luaType == LUA_TTABLE)
        {
            if (paramMeta->typeKlass == MetadataUtil::GetXLuaTableClass() || paramMeta->typeKlass == MetadataUtil::GetXLuaBaseClass())
            {
                return ConversionKind::Identity;
            }
            if (paramMeta->typeKlass == il2cpp_defaults.object_class)
            {
                return ConversionKind::ImplicitBoxing;
            }
            if (il2cpp::vm::Class::IsInterface(paramMeta->typeKlass))
            {
                if (MetadataUtil::CanCastLuaTableToInterface(paramMeta->typeKlass))
                    return ConversionKind::ImplicitReference;
                return ConversionKind::NotConvertible;
            }
            if (!il2cpp::vm::Class::IsAbstract(paramMeta->typeKlass) &&
                !MetadataUtil::IsValueTypeClass(paramMeta->typeKlass))
            {
                const MethodInfo* defaultCtor = MetadataUtil::FindMethod(paramMeta->typeKlass, ".ctor", 0, false);
                if (defaultCtor != nullptr && MetadataUtil::IsPublicMethod(defaultCtor))
                {
                    return ConversionKind::ImplicitReference;
                }
            }
        }
        // Spec §3.3: primitive / string → object (ImplicitBoxing). Not to arbitrary class/interface.
        if (paramMeta->typeKlass == il2cpp_defaults.object_class)
        {
            if (luaType == LUA_TNUMBER || luaType == LUA_TBOOLEAN || luaType == LUA_TSTRING)
                return ConversionKind::ImplicitBoxing;
        }
        break;
    }
    case IL2CPP_TYPE_ARRAY:
    case IL2CPP_TYPE_SZARRAY:
    {
        if (luaType == LUA_TUSERDATA)
        {
            UserDataInfo userDataInfo{};
            if (InstanceTarget::TryGetUserDataInfo(L, index, userDataInfo))
            {
                if (paramMeta->typeKlass == userDataInfo.klass)
                {
                    return ConversionKind::Identity;
                }
                else if (userDataInfo.klass != nullptr && il2cpp::vm::Class::IsAssignableFrom(paramMeta->typeKlass, userDataInfo.klass))
                {
                    return ConversionKind::ImplicitReference;
                }
            }
        }
        else if (luaType == LUA_TTABLE)
        {
            return ConversionKind::ImplicitArray;
        }
        else if (luaType == LUA_TSTRING && paramMeta->typeKlass == MetadataUtil::GetByteArrayClass())
        {
            return ConversionKind::ImplicitReference;
        }
        else if (luaType == LUA_TNIL)
        {
            return ConversionKind::NullLiteral;
        }
        break;
    }
    case IL2CPP_TYPE_VALUETYPE:
    handle_value_type:
    {
        Il2CppClass* klass = paramMeta->typeKlass;
        if (klass->enumtype)
        {
            if (luaType == LUA_TNUMBER)
            {
                return ConversionKind::ImplicitEnum;
            }
            if (luaType == LUA_TUSERDATA)
            {
                UserDataInfo userDataInfo{};
                if (InstanceTarget::TryGetUserDataInfo(L, index, userDataInfo) && userDataInfo.klass == klass)
                    return ConversionKind::Identity;
            }
            break;
        }
        else if (MetadataUtil::IsSystemDecimalClass(klass))
        {
            if (luaType == LUA_TNUMBER)
            {
                double dv = static_cast<double>(lua_tonumber(L, index));
                return std::isfinite(dv) ? ConversionKind::ImplicitNumeric : ConversionKind::NotConvertible;
            }
            if (luaType == LUA_TUSERDATA)
            {
                UserDataInfo userDataInfo{};
                if (InstanceTarget::TryGetUserDataInfo(L, index, userDataInfo) && userDataInfo.klass == klass)
                    return ConversionKind::Identity;
                if (PrimitiveMarshal::CanConvertBoxedNumberToDecimal(L, index))
                    return ConversionKind::ImplicitNumeric;
            }
            break;
        }
        else if (klass->nullabletype)
        {
            if (luaType == LUA_TNIL)
            {
                return ConversionKind::NullLiteral;
            }
            // Match against Nullable<T> userdata or underlying T (temporary / ByVal T).
            if (luaType == LUA_TUSERDATA)
            {
                UserDataInfo userDataInfo{};
                if (InstanceTarget::TryGetUserDataInfo(L, index, userDataInfo) && userDataInfo.klass == klass)
                {
                    if (userDataInfo.kind == UserDataKind::ByVal)
                        return ConversionKind::Identity;
                    if (userDataInfo.kind == UserDataKind::ByObj)
                        return ConversionKind::ImplicitBoxing;
                }
            }
            MarshalMetaInfo underlyingMeta = {};
            underlyingMeta.type = &klass->element_class->byval_arg;
            underlyingMeta.typeKlass = klass->element_class;
            underlyingMeta.marshalType = LuaMarshalType::Default;
            underlyingMeta.stackSlots = 1;
            return GetConversionKind(L, index, &underlyingMeta);
        }
        if (luaType == LUA_TTABLE && !klass->enumtype && !klass->nullabletype &&
            !MetadataUtil::IsIntPtrClass(klass) && !MetadataUtil::IsUIntPtrClass(klass))
        {
            return ConversionKind::ImplicitReference;
        }
        if (luaType == LUA_TUSERDATA)
        {
            UserDataInfo userDataInfo{};
            if (InstanceTarget::TryGetUserDataInfo(L, index, userDataInfo) && paramMeta->typeKlass == userDataInfo.klass)
            {
                if (userDataInfo.kind == UserDataKind::ByVal)
                {
                    return ConversionKind::Identity;
                }
                if (userDataInfo.kind == UserDataKind::ByObj)
                {
                    return ConversionKind::ImplicitBoxing;
                }
            }
        }
        break;
    }
    case IL2CPP_TYPE_GENERICINST:
    {
        if (il2cpp::vm::Class::IsValuetype(paramMeta->typeKlass))
        {
            goto handle_value_type;
        }
        else
        {
            goto handle_reference_type;
        }
        break;
    }
    case IL2CPP_TYPE_TYPEDBYREF:
    {
        return ConversionKind::NotConvertible;
    }
    default:
    {
        LuaException::ThrowFormat("zlua: unsupported type: %d", paramType->type);
    }
    }

    return ConversionKind::NotConvertible;
}

struct ConversionScore
{
    ConversionKind kind;
    int score;
    int tieBreaker;
};

static ConversionKind GetCompositeConversionKind(lua_State* L, int32_t slot, const MarshalMetaInfo* paramMeta)
{
    if (paramMeta->marshalType == LuaMarshalType::Table)
    {
        const int luaType = lua_type(L, slot);
        if (paramMeta->typeKlass != nullptr && paramMeta->typeKlass->nullabletype && luaType == LUA_TNIL)
            return ConversionKind::NullLiteral;
        if (luaType == LUA_TTABLE)
            return ConversionKind::Identity;
        return ConversionKind::NotConvertible;
    }

    if (paramMeta->marshalType == LuaMarshalType::UnpackedValues)
    {
        ConversionKind worst = ConversionKind::Identity;
        for (uint16_t k = 0; k < paramMeta->memberCount; ++k)
        {
            ConversionKind kind = GetConversionKind(L, slot + static_cast<int32_t>(k), paramMeta->members[k].memberMeta);
            if (kind == ConversionKind::NotConvertible)
                return ConversionKind::NotConvertible;
            if (kind > worst)
                worst = kind;
        }
        return worst;
    }

    return GetConversionKind(L, slot, paramMeta);
}

static MarshalMetaInfo MakeElementMeta(const MarshalMetaInfo* arrayMeta)
{
    MarshalMetaInfo elem = {};
    IL2CPP_ASSERT(arrayMeta != nullptr && arrayMeta->typeKlass != nullptr && arrayMeta->typeKlass->element_class != nullptr);
    Il2CppClass* elementKlass = arrayMeta->typeKlass->element_class;
    elem.type = &elementKlass->byval_arg;
    elem.typeKlass = elementKlass;
    elem.marshalType = LuaMarshalType::Default;
    elem.stackSlots = 1;
    return elem;
}

static ConversionScore ComputeMethodConversionScore(lua_State* L, int32_t argStart, int32_t argCount, const MethodMarshalCtx* method,
                                                    int* outOptionalUsed, int* outParamsExpanded, int* outParamsKind)
{
    ConversionScore bestConversionScore = {ConversionKind::Identity, 0, 0};
    int optionalUsed = 0;
    int paramsExpanded = 0;
    int outCount = 0;
    *outParamsKind = HasParamsArray(method) ? 1 : 0;
    int32_t slot = argStart;
    int32_t slotsLeft = argCount;
    const uint8_t paramStart = method->isExtension ? 1 : 0;
    for (uint8_t j = paramStart; j < method->method->parameters_count; j++)
    {
        const MarshalMetaInfo* paramMeta = method->paramsMeta[j];

        if (method->paramsParamIndex >= 0 && static_cast<int32_t>(j) == method->paramsParamIndex)
        {
            if (slotsLeft == 0)
            {
                optionalUsed++;
                continue;
            }

            // Whole-array pass-through: matching szarray userdata only (not table / nil).
            if (slotsLeft == 1 && ArrayMarshal::LooksLikeArrayUserData(L, slot, paramMeta->typeKlass))
            {
                ConversionKind conversionKind = GetConversionKind(L, slot, paramMeta);
                if (conversionKind == ConversionKind::NotConvertible)
                {
                    bestConversionScore.kind = ConversionKind::NotConvertible;
                    bestConversionScore.score = 0;
                    bestConversionScore.tieBreaker = 0;
                    *outOptionalUsed = 0;
                    *outParamsExpanded = 0;
                    return bestConversionScore;
                }
                if (conversionKind > bestConversionScore.kind)
                    bestConversionScore.kind = conversionKind;
                bestConversionScore.score += static_cast<int>(conversionKind);
                slot += 1;
                slotsLeft = 0;
                continue;
            }

            // Expand: each remaining slot matches element type T.
            MarshalMetaInfo elemMeta = MakeElementMeta(paramMeta);
            for (int32_t k = 0; k < slotsLeft; ++k)
            {
                ConversionKind conversionKind = GetConversionKind(L, slot + k, &elemMeta);
                if (conversionKind == ConversionKind::NotConvertible)
                {
                    bestConversionScore.kind = ConversionKind::NotConvertible;
                    bestConversionScore.score = 0;
                    bestConversionScore.tieBreaker = 0;
                    *outOptionalUsed = 0;
                    *outParamsExpanded = 0;
                    return bestConversionScore;
                }
                if (conversionKind > bestConversionScore.kind)
                    bestConversionScore.kind = conversionKind;
                bestConversionScore.score += static_cast<int>(conversionKind);
                bestConversionScore.tieBreaker += GetIntegerTieBreaker(L, slot + k, elemMeta.type);
            }
            slot += slotsLeft;
            slotsLeft = 0;
            paramsExpanded = 1;
            continue;
        }

        // out: 0 Lua slots (spec 03-BYREF §5 / 04-METHOD-OVERLOAD §3.3).
        if (MetadataUtil::IsOutParameter(method->method, j) || paramMeta->stackSlots == 0)
        {
            if (MetadataUtil::IsOutParameter(method->method, j))
                outCount++;
            continue;
        }

        const int need = paramMeta->stackSlots > 0 ? paramMeta->stackSlots : 1;
        if (slotsLeft >= need)
        {
            ConversionKind conversionKind = GetCompositeConversionKind(L, slot, paramMeta);
            if (conversionKind == ConversionKind::NotConvertible)
            {
                bestConversionScore.kind = ConversionKind::NotConvertible;
                bestConversionScore.score = 0;
                bestConversionScore.tieBreaker = 0;
                *outOptionalUsed = 0;
                *outParamsExpanded = 0;
                return bestConversionScore;
            }
            if (conversionKind > bestConversionScore.kind)
            {
                bestConversionScore.kind = conversionKind;
            }
            bestConversionScore.score += static_cast<int>(conversionKind);
            if (paramMeta->marshalType == LuaMarshalType::Default)
            {
                const Il2CppType* pt = paramMeta->type;
                if (pt->byref && paramMeta->typeKlass != nullptr)
                {
                    bestConversionScore.tieBreaker += GetIntegerTieBreaker(L, slot, &paramMeta->typeKlass->byval_arg);
                    if (lua_type(L, slot) != LUA_TLIGHTUSERDATA)
                        bestConversionScore.tieBreaker += 8;
                }
                else
                {
                    bestConversionScore.tieBreaker += GetIntegerTieBreaker(L, slot, pt);
                }
            }
            slot += need;
            slotsLeft -= need;
            continue;
        }

        if (ParamHasCachedDefault(method, j))
        {
            optionalUsed++;
            continue;
        }

        bestConversionScore.kind = ConversionKind::NotConvertible;
        bestConversionScore.score = 0;
        bestConversionScore.tieBreaker = 0;
        *outOptionalUsed = 0;
        *outParamsExpanded = 0;
        return bestConversionScore;
    }

    if (slotsLeft > 0)
    {
        if (outCount > 0 && slotsLeft <= outCount)
        {
            // Trailing xLua `out` placeholder arguments: allowed only when no exact overload matches.
            if (ConversionKind::ImplicitArray > bestConversionScore.kind)
                bestConversionScore.kind = ConversionKind::ImplicitArray;
            bestConversionScore.score += slotsLeft * static_cast<int>(ConversionKind::ImplicitArray);
            optionalUsed += slotsLeft;
        }
        else
        {
            bestConversionScore.kind = ConversionKind::NotConvertible;
            bestConversionScore.score = 0;
            bestConversionScore.tieBreaker = 0;
            *outOptionalUsed = 0;
            *outParamsExpanded = 0;
            return bestConversionScore;
        }
    }

    *outOptionalUsed = optionalUsed;
    *outParamsExpanded = paramsExpanded;
    return bestConversionScore;
}

static Il2CppClass* GetExtensionReceiverClass(const MethodMarshalCtx* m)
{
    if (m == nullptr || !m->isExtension || m->method == nullptr || m->method->parameters_count == 0 || m->paramsMeta == nullptr)
        return nullptr;
    const MarshalMetaInfo* recvMeta = m->paramsMeta[0];
    if (recvMeta == nullptr)
        return nullptr;
    if (recvMeta->typeKlass != nullptr)
        return recvMeta->typeKlass;
    if (recvMeta->type != nullptr)
        return il2cpp::vm::Class::FromIl2CppType(recvMeta->type);
    return nullptr;
}

// A tied candidate must be strictly more specific at one supplied userdata slot
// and no worse at any other. Omitted defaults and out parameters have no input slot.
static bool HasMoreSpecificArguments(lua_State* L, const std::vector<Il2CppClass*>& first, const std::vector<Il2CppClass*>& second)
{
    bool moreSpecific = false;
    for (size_t slot = 1; slot < first.size(); ++slot)
    {
        Il2CppClass* a = first[slot];
        Il2CppClass* b = second[slot];
        if (a == b)
            continue;
        if (a == nullptr || b == nullptr || il2cpp::vm::Class::IsValuetype(a) || il2cpp::vm::Class::IsValuetype(b)
            || lua_type(L, static_cast<int>(slot)) != LUA_TUSERDATA
            || !il2cpp::vm::Class::IsAssignableFrom(b, a) || il2cpp::vm::Class::IsAssignableFrom(a, b))
            return false;
        moreSpecific = true;
    }
    return moreSpecific;
}

// Project an already applicable method onto the supplied slots without re-running
// conversions (unwrapping an xLua RawObject, for example, calls a managed getter).
static void GetMatchedArgumentTypes(lua_State* L, const MethodMarshalCtx* ctx, int32_t argStart, std::vector<Il2CppClass*>& slots)
{
    if (ctx->isExtension && argStart > 1)
        slots[1] = GetExtensionReceiverClass(ctx);
    int32_t slot = argStart;
    const int32_t end = static_cast<int32_t>(slots.size());
    for (uint8_t j = ctx->isExtension ? 1 : 0; j < ctx->method->parameters_count && slot < end; ++j)
    {
        const MarshalMetaInfo* param = ctx->paramsMeta[j];
        if (j == ctx->paramsParamIndex)
        {
            Il2CppClass* array = param->typeKlass;
            const bool wholeArray = end - slot == 1 && ArrayMarshal::LooksLikeArrayUserData(L, slot, array);
            std::fill(slots.begin() + slot, slots.end(), wholeArray ? array : array->element_class);
            break;
        }
        if (MetadataUtil::IsOutParameter(ctx->method, j) || param->stackSlots == 0 || param->stackSlots > end - slot)
            continue;
        slots[slot] = param->typeKlass;
        slot += param->stackSlots;
    }
}

static const MethodMarshalCtx* TryPickMostSpecificArguments(lua_State* L, const MethodMarshalCtx* const* tied, size_t count, int32_t argStart, int32_t argCount)
{
    const int32_t end = argStart + argCount;
    int32_t slot = tied[0]->isExtension && argStart > 1 ? 1 : argStart;
    while (slot < end && lua_type(L, slot) != LUA_TUSERDATA)
        ++slot;
    if (slot == end)
        return nullptr;

    std::vector<std::vector<Il2CppClass*>> signatures(count);
    for (size_t i = 0; i < count; ++i)
    {
        auto& slots = signatures[i];
        slots.resize(end, nullptr);
        GetMatchedArgumentTypes(L, tied[i], argStart, slots);
    }
    for (size_t i = 0; i < count; ++i)
    {
        bool dominates = true;
        for (size_t j = 0; j < count; ++j)
        {
            if (i != j && !HasMoreSpecificArguments(L, signatures[i], signatures[j]))
            {
                dominates = false;
                break;
            }
        }
        if (dominates)
            return tied[i];
    }
    return nullptr;
}

static MethodOverloadResolutionResult FindBestMatchMethod(lua_State* L, const MethodMarshalCtx* const* methods, size_t methodCount, int32_t argStart,
                                                          int32_t argCount)
{
    const MethodMarshalCtx* bestMethod = nullptr;
    ConversionScore bestConversionScore = {ConversionKind::NotConvertible, 0, 0};
    int bestOptionalUsed = INT_MAX;
    int bestParamsExpanded = INT_MAX;
    int bestParamsKind = INT_MAX;
    int bestIsExtension = INT_MAX;
    int bestConversionCount = 0;
    constexpr size_t kInlineTiedCap = 8;
    const MethodMarshalCtx* inlineTied[kInlineTiedCap];
    std::vector<const MethodMarshalCtx*> overflowTied;

    for (size_t i = 0; i < methodCount; i++)
    {
        const MethodMarshalCtx* method = methods[i];
        if (argCount < GetMinLuaArity(method) || argCount > GetMaxLuaArity(method))
        {
            continue;
        }
        int optionalUsed = 0;
        int paramsExpanded = 0;
        int paramsKind = 0;
        ConversionScore conversionScore =
            ComputeMethodConversionScore(L, argStart, argCount, method, &optionalUsed, &paramsExpanded, &paramsKind);
        if (conversionScore.kind == ConversionKind::NotConvertible)
        {
            continue;
        }

        const int isExtension = method->isExtension ? 1 : 0;
        if (method->isExtension && argStart > 1 && method->method->parameters_count > 0)
        {
            const MarshalMetaInfo* recvMeta = method->paramsMeta[0];
            if (recvMeta != nullptr)
            {
                ConversionKind receiverKind;
                if (recvMeta->type != nullptr && recvMeta->type->byref && recvMeta->typeKlass != nullptr)
                {
                    MarshalMetaInfo byValRecv = *recvMeta;
                    byValRecv.type = &recvMeta->typeKlass->byval_arg;
                    receiverKind = GetConversionKind(L, 1, &byValRecv);
                }
                else
                {
                    receiverKind = GetConversionKind(L, 1, recvMeta);
                }
                if (receiverKind == ConversionKind::NotConvertible)
                    continue;
                // Score self in the same conversion tiers as an explicit static argument.
                if (receiverKind > conversionScore.kind)
                    conversionScore.kind = receiverKind;
                conversionScore.score += static_cast<int>(receiverKind) - static_cast<int>(ConversionKind::Identity);
            }
        }

        const bool sameKindScore = conversionScore.kind == bestConversionScore.kind && conversionScore.score == bestConversionScore.score;
        const bool sameConversion = sameKindScore && conversionScore.tieBreaker == bestConversionScore.tieBreaker;
        const bool betterKind = conversionScore.kind < bestConversionScore.kind;
        const bool betterScore = conversionScore.kind == bestConversionScore.kind && conversionScore.score < bestConversionScore.score;
        const bool betterTie = sameKindScore && conversionScore.tieBreaker < bestConversionScore.tieBreaker;
        const bool betterOptional = sameConversion && optionalUsed < bestOptionalUsed;
        const bool betterParamsExpanded = sameConversion && optionalUsed == bestOptionalUsed && paramsExpanded < bestParamsExpanded;
        const bool betterParamsKind = sameConversion && optionalUsed == bestOptionalUsed && paramsExpanded == bestParamsExpanded
                                      && paramsKind < bestParamsKind;
        const bool sameParamsTier = sameConversion && optionalUsed == bestOptionalUsed && paramsExpanded == bestParamsExpanded
                                    && paramsKind == bestParamsKind;
        const bool betterIsExtension = sameParamsTier && isExtension < bestIsExtension;

        if (bestMethod == nullptr || betterKind || betterScore || betterTie || betterOptional || betterParamsExpanded || betterParamsKind
            || betterIsExtension)
        {
            bestConversionScore = conversionScore;
            bestOptionalUsed = optionalUsed;
            bestParamsExpanded = paramsExpanded;
            bestParamsKind = paramsKind;
            bestIsExtension = isExtension;
            bestMethod = method;
            bestConversionCount = 1;
            inlineTied[0] = method;
            if (!overflowTied.empty())
                overflowTied.clear();
        }
        else if (sameParamsTier && isExtension == bestIsExtension)
        {
            // When two params overloads tie with 0 varargs passed, prefer the first declared overload (xLua compat).
            if (paramsKind != 0 && paramsExpanded == 0 && optionalUsed > 0)
            {
                continue;
            }
            if (!overflowTied.empty())
            {
                overflowTied.push_back(method);
            }
            else if (static_cast<size_t>(bestConversionCount) < kInlineTiedCap)
            {
                inlineTied[bestConversionCount] = method;
            }
            else
            {
                overflowTied.assign(inlineTied, inlineTied + bestConversionCount);
                overflowTied.push_back(method);
            }
            bestConversionCount++;
        }
    }
    if (bestMethod != nullptr)
    {
        if (bestConversionCount > 1)
        {
            const MethodMarshalCtx* const* tiedPtr = overflowTied.empty() ? inlineTied : overflowTied.data();
            const size_t tiedCount = overflowTied.empty() ? static_cast<size_t>(bestConversionCount) : overflowTied.size();
            const MethodMarshalCtx* specificWinner = TryPickMostSpecificArguments(L, tiedPtr, tiedCount, argStart, argCount);
            if (specificWinner != nullptr)
            {
                return MethodOverloadResolutionResult{specificWinner, MethodOverloadResolutionKind::BestMatch};
            }
        }
        return MethodOverloadResolutionResult{
            bestMethod,
            bestConversionCount == 1 ? MethodOverloadResolutionKind::BestMatch : MethodOverloadResolutionKind::Ambiguous};
    }
    return MethodOverloadResolutionResult{nullptr, MethodOverloadResolutionKind::None};
}

MethodOverloadResolutionResult MethodOverloadResolver::ResolveCandidates(lua_State* L, const MethodMarshalCtx* const* methods, size_t methodCount, int32_t argStart, int32_t argCount)
{
    if (methods == nullptr || methodCount == 0)
        return MethodOverloadResolutionResult{nullptr, MethodOverloadResolutionKind::None};
    return FindBestMatchMethod(L, methods, methodCount, argStart, argCount);
}

bool MethodOverloadResolver::IsApplicable(lua_State* L, const MethodMarshalCtx* method, int32_t argStart, int32_t argCount)
{
    if (method == nullptr)
        return false;
    const MethodMarshalCtx* methods[1] = { method };
    MethodOverloadResolutionResult result = FindBestMatchMethod(L, methods, 1, argStart, argCount);
    return result.kind == MethodOverloadResolutionKind::BestMatch;
}

MethodOverloadResolutionResult MethodOverloadResolver::Resolve(lua_State* L, const MethodGroups* groups, int32_t argStart, int32_t argCount)
{
    if (argCount <= kMaxSmallArgCount)
    {
        const MethodGroup* group = groups->smallArgCountMethodGroups[argCount];
        if (group == nullptr)
        {
            return MethodOverloadResolutionResult{nullptr, MethodOverloadResolutionKind::None};
        }
        if (group->methodCount == 1)
        {
            return MethodOverloadResolutionResult{group->methods[0], MethodOverloadResolutionKind::BestMatch};
        }
        if (argCount == 1)
        {
            const int lt = lua_type(L, argStart);
            if (lt == LUA_TNUMBER && group->fastNumMethod != nullptr)
                return MethodOverloadResolutionResult{group->fastNumMethod, MethodOverloadResolutionKind::BestMatch};
            if (lt == LUA_TSTRING && group->fastStrMethod != nullptr)
                return MethodOverloadResolutionResult{group->fastStrMethod, MethodOverloadResolutionKind::BestMatch};
            if (lt == LUA_TBOOLEAN && group->fastBoolMethod != nullptr)
                return MethodOverloadResolutionResult{group->fastBoolMethod, MethodOverloadResolutionKind::BestMatch};
        }
        return FindBestMatchMethod(L, group->methods, group->methodCount, argStart, argCount);
    }

    if (groups->largeArgCountMethodCount == 1)
    {
        const MethodMarshalCtx* method = groups->largeArgCountMethods[0];
        if (argCount < GetMinLuaArity(method) || argCount > GetMaxLuaArity(method))
        {
            return MethodOverloadResolutionResult{nullptr, MethodOverloadResolutionKind::None};
        }
        return MethodOverloadResolutionResult{method, MethodOverloadResolutionKind::BestMatch};
    }

    return FindBestMatchMethod(L, groups->largeArgCountMethods, groups->largeArgCountMethodCount, argStart, argCount);
}

} // namespace zlua
