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

#include "MethodBridge.h"

#include "../generated/MethodBridgeStub.h"
#include "../marshal/ArrayMarshal.h"
#include "../marshal/MarshalAsXmlTable.h"
#include "../marshal/OpaqueValueMarshal.h"
#include "../marshal/StructMarshal.h"
#include "../marshal/TypedMarshal.h"
#include "../utils/CsStringHash.h"
#include "../utils/MetadataUtil.h"

#include <cstring>
#include "vm/Exception.h"

#include <unordered_map>

#include "vm/Reflection.h"
#include "vm/MetadataCache.h"
#include "vm/GlobalMetadata.h"
#include "vm/Method.h"
#include "vm/Object.h"

namespace zlua
{

static std::unordered_map<const char*, FnLua2CsInvoker, CsStringHash, CsStringEqual> s_name2Invokers;

NORETURN IL2CPP_NO_INLINE void MethodBridge::ThrowArityMismatch(const MethodMarshalCtx* ctx, int available)
{
    const int32_t minArity = ctx->minLuaArity;
    if (!HasParamsArray(ctx) && minArity == ctx->luaArity)
        LuaException::ThrowFormat("zlua: argument mismatch: expected %d argument(s), got %d", minArity, available);
    if (HasParamsArray(ctx))
        LuaException::ThrowFormat("zlua: argument mismatch: expected at least %d argument(s), got %d", minArity, available);
    LuaException::ThrowFormat("zlua: argument mismatch: expected %d..%d argument(s), got %d", minArity, ctx->luaArity, available);
}

void MethodBridge::Initialize()
{
    for (size_t i = 0;; i++)
    {
        const MethodBridgeEntry& entry = methodbridge::g_methodBridges[i];
        if (entry.stubName == nullptr)
        {
            break;
        }
        if (!s_name2Invokers.emplace(entry.stubName, entry.lua2CsInvoker).second)
        {
            il2cpp::vm::Exception::Raise(il2cpp::vm::Exception::GetInvalidOperationException("Duplicate zlua bridge key"));
        }
    }
}

static void FillDefaultParam(const MethodMarshalCtx* ctx, uint8_t paramIndex, void** outParam, void* allocaStorage, void** passByValueTemp)
{
    IL2CPP_ASSERT(ParamHasCachedDefault(ctx, paramIndex));
    const MethodDefaultArgs* defaults = ctx->defaults;
    const uint8_t slot = DefaultSlotIndex(defaults, paramIndex);
    const MarshalMetaInfo* paramMeta = ctx->paramsMeta[paramIndex];
    if (paramMeta->passByValue)
    {
        IL2CPP_ASSERT(defaults->defaultObjectSlots != nullptr);
        *passByValueTemp = defaults->defaultObjectSlots[slot];
        *outParam = *passByValueTemp;
        return;
    }
    if (paramMeta->type->byref && paramMeta->typeKlass != nullptr &&
        MetadataUtil::IsReferenceType(&paramMeta->typeKlass->byval_arg))
    {
        IL2CPP_ASSERT(defaults->defaultObjectSlots != nullptr);
        *reinterpret_cast<Il2CppObject**>(allocaStorage) = defaults->defaultObjectSlots[slot];
        *outParam = allocaStorage;
        return;
    }

    IL2CPP_ASSERT(defaults->defaultValueSlots != nullptr && defaults->defaultValueSlots[slot] != nullptr);
    std::memcpy(allocaStorage, defaults->defaultValueSlots[slot], static_cast<size_t>(paramMeta->size));
    *outParam = allocaStorage;
}

static void PushLuaMethodResultSlot(lua_State* L, void* storage, const MarshalMetaInfo* meta)
{
    if (ZLUA_UNLIKELY(meta->type->byref))
    {
        void* referredAddr = *(void**)storage;
        if (referredAddr == nullptr)
        {
            lua_pushnil(L);
            return;
        }
        Il2CppType bare = *meta->type;
        bare.byref = false;
        TypedMarshal::PushByType(L, referredAddr, &bare);
        return;
    }
    if (ZLUA_UNLIKELY(meta->marshalType == LuaMarshalType::OpaqueValue))
    {
        // Opaque handles reference stack buffers that die upon returning to Lua.
        TypedMarshal::PushByType(L, storage, meta->type);
        return;
    }
    meta->cs2luaWriter(L, storage, meta);
}

static void PushLuaOutParamSlot(lua_State* L, void* storage, const MarshalMetaInfo* meta)
{
    if (ZLUA_UNLIKELY(meta->marshalType == LuaMarshalType::OpaqueValue))
    {
        Il2CppType bare = *meta->type;
        bare.byref = false;
        TypedMarshal::PushByType(L, storage, &bare);
        return;
    }
    meta->cs2luaWriter(L, storage, meta);
}

template <bool containsOutParam>
int MethodBridge::DefaultInvokeLuaMethod(lua_State* L, void* target, int argStart, const MethodInfo* method, const MethodMarshalCtx* ctx)
{
    const uint8_t paramCount = method->parameters_count;
    void** params = (void**)alloca(paramCount * sizeof(void*));
    const bool useFastPureOut = containsOutParam && !ctx->hasRefParam && paramCount <= 64;
    int* refSlots = nullptr;
    bool* isOpaqueRef = nullptr;
    if (containsOutParam && !useFastPureOut && paramCount > 0)
    {
        refSlots = (int*)alloca(paramCount * sizeof(int));
        isOpaqueRef = (bool*)alloca(paramCount * sizeof(bool));
        std::memset(refSlots, 0, paramCount * sizeof(int));
        std::memset(isOpaqueRef, 0, paramCount * sizeof(bool));
    }
    const int top = lua_gettop(L);
    int slot = argStart;

    for (uint8_t i = 0; i < paramCount; i++)
    {
        const MarshalMetaInfo* paramMeta = ctx->paramsMeta[i];

        if (containsOutParam && paramMeta->type->byref)
        {
            const bool isOut = (i < 64) ? ((ctx->outParamMask & (1ULL << i)) != 0) : MetadataUtil::IsOutParameter(method, i);
            // out A: no Lua slot; alloca default(A), pass address (spec 03-BYREF §5).
            if (isOut)
            {
                IL2CPP_ASSERT(paramMeta->stackSlots == 0);
                IL2CPP_ASSERT(!paramMeta->passByValue);
                void* outStorage = alloca(static_cast<size_t>(paramMeta->size));
                std::memset(outStorage, 0, static_cast<size_t>(paramMeta->size));
                params[i] = outStorage;
                continue;
            }

            // ref / in A:
            // Preserve explicit OpaqueValue handles (lightuserdata), otherwise pop element value
            // into element storage and return updated `ref` values after Invoke.
            const int available = top >= slot ? top - slot + 1 : 0;
            if (paramMeta->marshalType == LuaMarshalType::OpaqueValue ||
                (available >= 1 && lua_type(L, slot) == LUA_TLIGHTUSERDATA &&
                 (paramMeta->typeKlass == nullptr || !MetadataUtil::IsPointerType(&paramMeta->typeKlass->byval_arg))))
            {
                void* opaqueAddr = nullptr;
                OpaqueValueMarshal::Pop(L, slot, &opaqueAddr, paramMeta->type);
                params[i] = opaqueAddr;
                isOpaqueRef[i] = true;
                slot += 1;
                continue;
            }

            void* refStorage = alloca(static_cast<size_t>(paramMeta->size));
            std::memset(refStorage, 0, static_cast<size_t>(paramMeta->size));
            const int need = paramMeta->stackSlots > 0 ? paramMeta->stackSlots : 1;
            if (available >= need)
            {
                paramMeta->lua2csWriter(L, slot, refStorage, false, paramMeta);
                refSlots[i] = slot;
                params[i] = refStorage;
                slot += need;
            }
            else
            {
                void* tempStorage = nullptr;
                FillDefaultParam(ctx, i, &params[i], refStorage, &tempStorage);
            }
            continue;
        }

        IL2CPP_ASSERT(!paramMeta->passByValue || paramMeta->size == sizeof(void*));
        void* tempStorage = nullptr;
        void* storage = paramMeta->passByValue ? &tempStorage : alloca(paramMeta->size);

        if (ctx->paramsParamIndex >= 0 && static_cast<int32_t>(i) == ctx->paramsParamIndex)
        {
            // params T[]: expand remaining slots, or pass through matching szarray userdata.
            IL2CPP_ASSERT(paramMeta->passByValue);
            IL2CPP_ASSERT(paramMeta->typeKlass != nullptr && paramMeta->typeKlass->rank == 1);
            const int available = top >= slot ? top - slot + 1 : 0;
            Il2CppArray* packed = nullptr;
            if (available == 0)
            {
                packed = ArrayMarshal::PopParamsExpand(L, slot, 0, paramMeta->typeKlass);
            }
            else if (available == 1 && ArrayMarshal::LooksLikeArrayUserData(L, slot, paramMeta->typeKlass))
            {
                packed = ArrayMarshal::PopFromArrayObject(L, slot, paramMeta->typeKlass);
                slot += 1;
            }
            else
            {
                packed = ArrayMarshal::PopParamsExpand(L, slot, available, paramMeta->typeKlass);
                slot += available;
            }
            params[i] = packed;
            continue;
        }

        const int need = paramMeta->stackSlots > 0 ? paramMeta->stackSlots : 1;
        const int available = top >= slot ? top - slot + 1 : 0;
        if (available >= need)
        {
            paramMeta->lua2csWriter(L, slot, storage, false, paramMeta);
            params[i] = paramMeta->passByValue ? tempStorage : storage;
            slot += need;
        }
        else
        {
            FillDefaultParam(ctx, i, &params[i], storage, &tempStorage);
        }
    }

    // HybridCLR: an interpreted method's methodPointer/invoker_method are filled in
    // lazily. libil2cpp does the same before its own invoker_method calls (see
    // vm::Runtime::InvokeWithThrow). No-op without HybridCLR, and for AOT methods.
    ZLuaEnsureInvokable(method);

    if (containsOutParam)
    {
        if (ZLUA_LIKELY(useFastPureOut))
        {
            const int totalPushSlots = static_cast<int>(ctx->outPushTotalSlots);
            int pushed = 0;
            if (ctx->retMeta != nullptr)
            {
                void* ret = alloca(ctx->retMeta->size);
                method->invoker_method(method->methodPointer, method, target, params, ret);
                if (totalPushSlots > 4 && ZLUA_UNLIKELY(!lua_checkstack(L, totalPushSlots + 2)))
                    LuaException::Throw("zlua: Lua stack overflow for return/out values");
                PushLuaMethodResultSlot(L, ret, ctx->retMeta);
                pushed += ctx->retMeta->stackSlots > 0 ? ctx->retMeta->stackSlots : 1;
            }
            else
            {
                method->invoker_method(method->methodPointer, method, target, params, nullptr);
                if (totalPushSlots > 4 && ZLUA_UNLIKELY(!lua_checkstack(L, totalPushSlots + 2)))
                    LuaException::Throw("zlua: Lua stack overflow for out values");
            }

            uint64_t mask = ctx->byRefOutParamMask;
            for (uint8_t i = 0; mask != 0 && i < paramCount; i++, mask >>= 1)
            {
                if ((mask & 1ULL) == 0)
                    continue;
                const MarshalMetaInfo* paramMeta = ctx->paramsMeta[i];
                PushLuaOutParamSlot(L, params[i], paramMeta);
                pushed += OutPushSlotCount(paramMeta);
            }
            return pushed;
        }

        int totalPushSlots = 0;
        if (ctx->retMeta != nullptr)
            totalPushSlots += ctx->retMeta->stackSlots > 0 ? ctx->retMeta->stackSlots : 1;
        for (uint8_t i = 0; i < paramCount; i++)
        {
            if (isOpaqueRef[i] || (ctx->isExtension && i == 0))
                continue;
            const bool isOutPush = (i < 64) ? ((ctx->byRefOutParamMask & (1ULL << i)) != 0) : MetadataUtil::IsByRefOutputParameter(method, i);
            if (isOutPush)
                totalPushSlots += OutPushSlotCount(ctx->paramsMeta[i]);
        }

        int pushed = 0;
        if (ctx->retMeta != nullptr)
        {
            void* ret = alloca(ctx->retMeta->size);
            method->invoker_method(method->methodPointer, method, target, params, ret);
            if (totalPushSlots > 0 && ZLUA_UNLIKELY(!lua_checkstack(L, totalPushSlots + 2)))
                LuaException::Throw("zlua: Lua stack overflow for return/out values");
            PushLuaMethodResultSlot(L, ret, ctx->retMeta);
            pushed += ctx->retMeta->stackSlots > 0 ? ctx->retMeta->stackSlots : 1;
        }
        else
        {
            method->invoker_method(method->methodPointer, method, target, params, nullptr);
            if (totalPushSlots > 0 && ZLUA_UNLIKELY(!lua_checkstack(L, totalPushSlots + 2)))
                LuaException::Throw("zlua: Lua stack overflow for out values");
        }

        // Write back updated ByVal/boxed struct values for `ref` struct arguments (including `this ref` extensions).
        for (uint8_t i = 0; i < paramCount; i++)
        {
            if (refSlots[i] > 0 && !isOpaqueRef[i])
            {
                const bool shouldWriteBack = (i < 64 && (ctx->byRefOutParamMask & (1ULL << i)) != 0) ||
                                             MetadataUtil::IsByRefOutputParameter(method, i);
                if (shouldWriteBack)
                {
                    const MarshalMetaInfo* paramMeta = ctx->paramsMeta[i];
                    if (paramMeta->typeKlass != nullptr && MetadataUtil::IsValueTypeClass(paramMeta->typeKlass) &&
                        !paramMeta->typeKlass->enumtype && !paramMeta->typeKlass->nullabletype &&
                        !MetadataUtil::IsSystemDecimalClass(paramMeta->typeKlass))
                    {
                        StructMarshal::TryWriteBackByVal(L, refSlots[i], paramMeta->typeKlass, params[i]);
                    }
                }
            }
        }

        // Push outs and refs (excluding `in` and OpaqueValue) in declaration order after return.
        for (uint8_t i = 0; i < paramCount; i++)
        {
            if (isOpaqueRef[i] || (ctx->isExtension && i == 0))
                continue;
            const bool isOutPush = (i < 64) ? ((ctx->byRefOutParamMask & (1ULL << i)) != 0) : MetadataUtil::IsByRefOutputParameter(method, i);
            if (!isOutPush)
                continue;
            const MarshalMetaInfo* paramMeta = ctx->paramsMeta[i];
            PushLuaOutParamSlot(L, params[i], paramMeta);
            pushed += OutPushSlotCount(paramMeta);
        }

        return pushed;
    }
    else
    {
        if (ctx->retMeta != nullptr)
        {
            void* ret = alloca(ctx->retMeta->size);
            method->invoker_method(method->methodPointer, method, target, params, ret);
            const int retSlots = ctx->retMeta->stackSlots > 0 ? ctx->retMeta->stackSlots : 1;
            if (retSlots > 1 && ZLUA_UNLIKELY(!lua_checkstack(L, retSlots + 2)))
                LuaException::Throw("zlua: Lua stack overflow for return values");
            PushLuaMethodResultSlot(L, ret, ctx->retMeta);
            return retSlots;
        }

        method->invoker_method(method->methodPointer, method, target, params, nullptr);
        return 0;
    }
}

template int MethodBridge::DefaultInvokeLuaMethod<false>(lua_State*, void*, int, const MethodInfo*, const MethodMarshalCtx*);
template int MethodBridge::DefaultInvokeLuaMethod<true>(lua_State*, void*, int, const MethodInfo*, const MethodMarshalCtx*);

FnLua2CsInvoker MethodBridge::SelectDefaultInvoker(const MethodInfo* method)
{
    for (uint8_t i = 0; i < method->parameters_count; i++)
    {
        if (method->parameters[i]->byref)
            return &DefaultInvokeLuaMethod<true>;
    }
    return &DefaultInvokeLuaMethod<false>;
}

static std::string s_methodNameCache;

/// we only need to check LuaMarshalAsAttribute on the method parameters and return type,
/// not on the method itself or the method's declaring type. because we have considered the
//  LuaMarshalAsAttribute on the method itself and the method's declaring type in generating
//  the method bridge code.
static bool HasXmlNonDefaultMarshalForSlot(const MethodInfo* method, int argIndex, const Il2CppType* slotType)
{
    LuaMarshalAsResolvedData xmlData;
    if (MarshalAsXmlTable::TryGetForMethodSlot(method, argIndex, xmlData) && xmlData.marshalType != LuaMarshalType::Default)
    {
        return true;
    }
    if (slotType != nullptr && !slotType->byref && slotType->type != IL2CPP_TYPE_VOID)
    {
        Il2CppClass* klass = il2cpp::vm::Class::FromIl2CppType(slotType, false);
        if (klass != nullptr && MarshalAsXmlTable::TryGetForType(klass, xmlData) && xmlData.marshalType != LuaMarshalType::Default)
        {
            return true;
        }
    }
    return false;
}

static bool DoesAnyParameterOrReturnTypeHaveNotDefaultMarshal(const MethodInfo* method)
{
    const Il2CppImage* image = method->klass->image;
    for (uint8_t i = 0; i < method->parameters_count; i++)
    {
        uint32_t token = MetadataUtil::GetParameterToken(method, i);
        if (token != 0 && MetadataUtil::HasParameterMarshalAsAttribute(image, token))
        {
            return true;
        }
        if (HasXmlNonDefaultMarshalForSlot(method, i, method->parameters[i]))
        {
            return true;
        }
    }
    uint32_t returnToken = MetadataUtil::GetParameterToken(method, -1);
    if (returnToken != 0 && MetadataUtil::HasParameterMarshalAsAttribute(image, returnToken))
    {
        return true;
    }
    if (HasXmlNonDefaultMarshalForSlot(method, -1, method->return_type))
    {
        return true;
    }
    return false;
}

FnLua2CsInvoker MethodBridge::ResolveMethodInvoker(const MethodInfo* method)
{
    // HybridCLR: hot-update methods run on the interpreter and have no AOT entry
    // point, so a specialized stub -- which casts methodPointer to the method's
    // concrete native signature and calls it directly -- would be an ABI mismatch.
    // Force the generic invoker_method path. Checked before the methodPointer tests
    // below because at this point an interpreted method's pointer may still be an
    // unresolved stub; this call also initializes it.
    if (!ZLuaCanDirectCallMethodPointer(method) ||
        (method->return_type != nullptr && method->return_type->byref) ||
        DoesAnyParameterOrReturnTypeHaveNotDefaultMarshal(method))
    {
        return SelectDefaultInvoker(method);
    }
    if (method->return_type != nullptr && method->return_type->type == IL2CPP_TYPE_VALUETYPE &&
        MetadataUtil::IsSystemDecimalClass(il2cpp::vm::Class::FromIl2CppType(method->return_type, false)))
    {
        return SelectDefaultInvoker(method);
    }
    for (uint8_t i = 0; i < method->parameters_count; i++)
    {
        if (method->parameters[i]->byref)
            return SelectDefaultInvoker(method);
        if (method->parameters[i]->type == IL2CPP_TYPE_VALUETYPE &&
            MetadataUtil::IsSystemDecimalClass(il2cpp::vm::Class::FromIl2CppType(method->parameters[i], false)))
            return SelectDefaultInvoker(method);
    }
    s_methodNameCache.clear();
    MetadataUtil::CreateStubName(method, s_methodNameCache);
    auto it = s_name2Invokers.find(s_methodNameCache.c_str());
    if (it != s_name2Invokers.end())
    {
        return it->second;
    }
    return SelectDefaultInvoker(method);
}

} // namespace zlua
