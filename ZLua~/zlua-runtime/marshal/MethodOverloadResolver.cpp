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

#include <climits>
#include <cmath>

namespace zlua
{

static int GetIntegerTieBreaker(const Il2CppType* paramType)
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
                return ConversionKind::Identity;
            double dv = static_cast<double>(lua_tonumber(L, index));
            if (!std::isfinite(dv) || dv < -9223372036854775808.0 || dv >= 9223372036854775808.0)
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
            if (!lua_isinteger(L, index))
            {
                double dv = static_cast<double>(lua_tonumber(L, index));
                if (!std::isfinite(dv))
                    return ConversionKind::NotConvertible;
                if (paramType->type == IL2CPP_TYPE_U8 || paramType->type == IL2CPP_TYPE_U)
                {
                    if (dv < 0.0 || dv >= 18446744073709551616.0)
                        return ConversionKind::NotConvertible;
                }
                else if (dv < -9223372036854775808.0 || dv >= 9223372036854775808.0)
                {
                    return ConversionKind::NotConvertible;
                }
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
            if (!il2cpp::vm::Class::IsAbstract(paramMeta->typeKlass) && !il2cpp::vm::Class::IsInterface(paramMeta->typeKlass) &&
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
                bestConversionScore.tieBreaker += GetIntegerTieBreaker(elemMeta.type);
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
                    bestConversionScore.tieBreaker += GetIntegerTieBreaker(&paramMeta->typeKlass->byval_arg);
                else
                    bestConversionScore.tieBreaker += GetIntegerTieBreaker(pt);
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

static MethodOverloadResolutionResult FindBestMatchMethod(lua_State* L, const MethodMarshalCtx** methods, size_t methodCount, int32_t argStart,
                                                          int32_t argCount)
{
    const MethodMarshalCtx* bestMethod = nullptr;
    ConversionScore bestConversionScore = {ConversionKind::NotConvertible, 0, 0};
    int bestOptionalUsed = INT_MAX;
    int bestParamsExpanded = INT_MAX;
    int bestParamsKind = INT_MAX;
    int bestConversionCount = 0;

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

        const bool sameKindScore = conversionScore.kind == bestConversionScore.kind && conversionScore.score == bestConversionScore.score;
        const bool sameConversion = sameKindScore && conversionScore.tieBreaker == bestConversionScore.tieBreaker;
        const bool betterKind = conversionScore.kind < bestConversionScore.kind;
        const bool betterScore = conversionScore.kind == bestConversionScore.kind && conversionScore.score < bestConversionScore.score;
        const bool betterTie = sameKindScore && conversionScore.tieBreaker < bestConversionScore.tieBreaker;
        const bool betterOptional = sameConversion && optionalUsed < bestOptionalUsed;
        const bool betterParamsExpanded = sameConversion && optionalUsed == bestOptionalUsed && paramsExpanded < bestParamsExpanded;
        const bool betterParamsKind = sameConversion && optionalUsed == bestOptionalUsed && paramsExpanded == bestParamsExpanded
                                      && paramsKind < bestParamsKind;

        if (bestMethod == nullptr || betterKind || betterScore || betterTie || betterOptional || betterParamsExpanded || betterParamsKind)
        {
            bestConversionScore = conversionScore;
            bestOptionalUsed = optionalUsed;
            bestParamsExpanded = paramsExpanded;
            bestParamsKind = paramsKind;
            bestMethod = method;
            bestConversionCount = 1;
        }
        else if (sameConversion && optionalUsed == bestOptionalUsed && paramsExpanded == bestParamsExpanded && paramsKind == bestParamsKind)
        {
            // When two params overloads tie with 0 varargs passed, prefer the first declared overload (xLua compat).
            if (paramsKind != 0 && paramsExpanded == 0 && optionalUsed > 0)
            {
                continue;
            }
            bestConversionCount++;
        }
    }
    if (bestMethod != nullptr)
    {
        return MethodOverloadResolutionResult{
            bestMethod,
            bestConversionCount == 1 ? MethodOverloadResolutionKind::BestMatch : MethodOverloadResolutionKind::Ambiguous};
    }
    return MethodOverloadResolutionResult{nullptr, MethodOverloadResolutionKind::None};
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
