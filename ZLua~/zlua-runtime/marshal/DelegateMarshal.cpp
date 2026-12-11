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

#include "DelegateMarshal.h"

#include "../LuaConsts.h"
#include "../bridge/DelegateBridge.h"
#include "../lvm/LuaEnv.h"
#include "../utils/LuaException.h"
#include "../utils/LuaMetadataAlloc.h"
#include "../utils/LuaStackGuard.h"
#include "../utils/LuaUtil.h"
#include "../utils/MetadataUtil.h"
#include "MarshalDefs.h"
#include "ObjectRegistry.h"
#include "OpaqueValueMarshal.h"

#include <cstring>
#include <unordered_map>

#include "vm/Field.h"
#include "vm/Method.h"
#include "vm/Object.h"
#include "vm/Runtime.h"
#include "vm/Type.h"

#if ZLUA_FAST_METATABLE
extern "C"
{
#include "lua/zlua_fastmt.h"
}
#endif

namespace zlua
{
// Per-delegateClass construction recipe (computed once).
struct LuaDelegateCtorCache
{
    const MethodInfo* ctorMethod;
    const MethodInfo* originalInvokeMethod; // real Invoke (marshal)
    const MethodInfo* finalInvokeImpl;      // FGS: invoker-swapped copy; else == invokeMethod
    const MethodMarshalCtx* marshalCtx;
    // Closed-delegate invoke_impl: typed DelegateBridge, or FGS unresolved stub →
    // FullGenericSharingReflectionInvoke.
    Il2CppMethodPointer invokeImpl;
    bool useFgsConstruct;
};

std::unordered_map<const Il2CppClass*, const LuaDelegateCtorCache*> s_luaDelegateCtorByClass;
static int s_delegateCacheRef = LUA_NOREF;

void DelegateMarshal::ShutdownState()
{
    s_delegateCacheRef = LUA_NOREF;
}

static void EnsureDelegateCache(lua_State* L)
{
    if (s_delegateCacheRef != LUA_NOREF)
        return;

    lua_newtable(L);
    lua_newtable(L);
    lua_pushstring(L, "k");
    lua_setfield(L, -2, LuaConsts::MetaMode);
    lua_setmetatable(L, -2);
    s_delegateCacheRef = luaL_ref(L, LUA_REGISTRYINDEX);
}

static const MethodInfo* s_weakRefDirectGetTarget = nullptr;
static Il2CppClass* s_weakRefDirectKlass = nullptr;

static inline Il2CppDelegate* UnwrapWeakRefDelegate(Il2CppObject* weakRefObj)
{
    if (ZLUA_LIKELY(s_weakRefDirectGetTarget != nullptr && weakRefObj->klass == s_weakRefDirectKlass))
    {
        try
        {
            typedef Il2CppObject* (*FnGetTarget)(Il2CppObject*, const MethodInfo*);
            Il2CppObject* target = reinterpret_cast<FnGetTarget>(s_weakRefDirectGetTarget->methodPointer)(weakRefObj, s_weakRefDirectGetTarget);
            return reinterpret_cast<Il2CppDelegate*>(target);
        }
        catch (Il2CppExceptionWrapper&)
        {
            return nullptr;
        }
        catch (...)
        {
            return nullptr;
        }
    }

    const MethodInfo* getTarget = MetadataUtil::GetWeakReferenceGetTarget();
    if (getTarget == nullptr)
        return nullptr;

    if (ZLUA_LIKELY(ZLuaCanDirectCallMethodPointer(getTarget)))
    {
        const MethodInfo* resolved = (getTarget->flags & METHOD_ATTRIBUTE_VIRTUAL) != 0
                                         ? il2cpp::vm::Object::GetVirtualMethod(weakRefObj, getTarget)
                                         : getTarget;
        if (ZLUA_LIKELY(ZLuaCanDirectCallMethodPointer(resolved)))
        {
            s_weakRefDirectKlass = weakRefObj->klass;
            s_weakRefDirectGetTarget = resolved;
            try
            {
                typedef Il2CppObject* (*FnGetTarget)(Il2CppObject*, const MethodInfo*);
                Il2CppObject* target = reinterpret_cast<FnGetTarget>(resolved->methodPointer)(weakRefObj, resolved);
                return reinterpret_cast<Il2CppDelegate*>(target);
            }
            catch (Il2CppExceptionWrapper&)
            {
                return nullptr;
            }
            catch (...)
            {
                return nullptr;
            }
        }
    }

    Il2CppException* exc = nullptr;
    Il2CppObject* target = il2cpp::vm::Runtime::Invoke(getTarget, weakRefObj, nullptr, &exc);
    if (exc != nullptr || target == nullptr)
        return nullptr;

    return reinterpret_cast<Il2CppDelegate*>(target);
}

Il2CppDelegate* DelegateMarshal::TryGetCachedDelegateFromTValue(lua_State* L, const void* funcTv, Il2CppClass* delegateClass)
{
#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE && defined(ZLUA_FASTMT_V3)
    if (ZLUA_UNLIKELY(s_delegateCacheRef == LUA_NOREF || funcTv == nullptr))
        return nullptr;
    void* udMem = zlua_fast_delegate_cache_get_tv(L, s_delegateCacheRef, static_cast<const TValue*>(funcTv), delegateClass);
    if (ZLUA_UNLIKELY(udMem == nullptr))
        return nullptr;
    ZLuaObjectUserData* objUd = static_cast<ZLuaObjectUserData*>(udMem);
    if (ZLUA_UNLIKELY(!objUd->header.IsByObj() || objUd->obj == nullptr))
        return nullptr;
    return UnwrapWeakRefDelegate(objUd->obj);
#else
    (void)L; (void)funcTv; (void)delegateClass;
    return nullptr;
#endif
}

static Il2CppDelegate* TryGetCachedDelegate(lua_State* L, int funcAbsIdx, Il2CppClass* delegateClass)
{
    if (s_delegateCacheRef == LUA_NOREF)
        return nullptr;

    Il2CppObject* weakRefObj = nullptr;
#if ZLUA_FAST_METATABLE && defined(ZLUA_FASTMT_V3)
    void* udMem = zlua_fast_delegate_cache_get(L, s_delegateCacheRef, funcAbsIdx, delegateClass);
    if (udMem == nullptr)
        return nullptr;
    ZLuaObjectUserData* objUd = static_cast<ZLuaObjectUserData*>(udMem);
    if (ZLUA_UNLIKELY(!objUd->header.IsByObj() || objUd->obj == nullptr))
        return nullptr;
    weakRefObj = objUd->obj;
#else
    {
        LuaStackGuard guard(L);
        lua_rawgeti(L, LUA_REGISTRYINDEX, s_delegateCacheRef);
        lua_pushvalue(L, funcAbsIdx);
        lua_rawget(L, -2);
        if (!lua_istable(L, -1))
            return nullptr;

        lua_pushlightuserdata(L, delegateClass);
        lua_rawget(L, -2);
        if (lua_type(L, -1) != LUA_TUSERDATA)
            return nullptr;

        weakRefObj = ObjectRegistry::Pop(L, -1);
        if (weakRefObj == nullptr)
            return nullptr;
    }
#endif

    return UnwrapWeakRefDelegate(weakRefObj);
}

static void StoreCachedDelegate(lua_State* L, int funcAbsIdx, Il2CppClass* delegateClass, Il2CppDelegate* delegate)
{
    Il2CppClass* wrClass = MetadataUtil::GetWeakReferenceClass();
    const MethodInfo* wrCtor = MetadataUtil::GetWeakReferenceCtor();
    if (wrClass == nullptr || wrCtor == nullptr || delegate == nullptr)
        return;

    Il2CppObject* weakRef = il2cpp::vm::Object::New(wrClass);
    void* ctorArgs[1] = { delegate };
    Il2CppException* exc = nullptr;
    il2cpp::vm::Runtime::Invoke(wrCtor, weakRef, ctorArgs, &exc);
    if (exc != nullptr)
        return;

    LuaStackGuard guard(L);
    EnsureDelegateCache(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, s_delegateCacheRef);
    const int cacheIdx = lua_gettop(L);

    lua_pushvalue(L, funcAbsIdx);
    lua_rawget(L, cacheIdx);
    if (!lua_istable(L, -1))
    {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_pushvalue(L, funcAbsIdx);
        lua_pushvalue(L, -2);
        lua_rawset(L, cacheIdx);
    }

    lua_pushlightuserdata(L, delegateClass);
    ObjectRegistry::Push(L, weakRef, wrClass, LUA_NOREF);
    lua_rawset(L, -3);
}

// Like HybridCLR InterpreterInvoke (InvokerMethod with __ret).
// Not InterpreterDelegateInvoke — ZLua lua→delegate never carries a multicast
// list.
// static void LuaDelegateInvoke(Il2CppMethodPointer, const MethodInfo* method, void* __this, void** __args, void* __ret)
// {
//     LuaMethod* luaMethod = reinterpret_cast<LuaMethod*>(__this);
//     Il2CppObject* targetObj = reinterpret_cast<Il2CppObject*>(luaMethod);
//     lua_State* L = LuaEnv::GetState();
//     OpaqueParameterScope opaqueScope;
//     const MethodMarshalCtx* ctx = luaMethod->methodMarshalCtx;
//     LuaStackGuard guard(L);
//     int errfunc = LuaEnv::PushErrorHandler();
//     LuaUtil::PushRef(L, luaMethod->funcRef);

//     const uint8_t paramCount = method->parameters_count;
//     for (uint8_t i = 0; i < paramCount; i++)
//         ctx->paramsMeta[i]->cs2luaWriter(L, __args[i], ctx->paramsMeta[i]);

//     const bool hasRet = method->return_type->type != IL2CPP_TYPE_VOID;
//     LuaUtil::PCall(L, paramCount, hasRet ? 1 : 0, errfunc);
//     if (hasRet)
//         ctx->retMeta->lua2csWriter(L, -1, __ret, false, ctx->retMeta);
// }

bool IsValueType(const Il2CppType* type)
{
    switch (type->type)
    {
    case IL2CPP_TYPE_BOOLEAN:
    case IL2CPP_TYPE_I1:
    case IL2CPP_TYPE_U1:
    case IL2CPP_TYPE_CHAR:
    case IL2CPP_TYPE_I2:
    case IL2CPP_TYPE_U2:
    case IL2CPP_TYPE_I4:
    case IL2CPP_TYPE_U4:
    case IL2CPP_TYPE_R4:
    case IL2CPP_TYPE_I8:
    case IL2CPP_TYPE_U8:
    case IL2CPP_TYPE_R8:
    case IL2CPP_TYPE_I:
    case IL2CPP_TYPE_U:
    case IL2CPP_TYPE_TYPEDBYREF:
    case IL2CPP_TYPE_VALUETYPE:
        return true;
    case IL2CPP_TYPE_GENERICINST:
        return type->data.generic_class->type->type == IL2CPP_TYPE_VALUETYPE;
    default:
        return false;
    }
}

void FullGenericSharingReflectionInvoke(Il2CppMethodPointer, const MethodInfo* method, void* __this, void** __args, void* __ret)
{
    LuaMethod* luaMethod = reinterpret_cast<LuaMethod*>(__this);
    Il2CppObject* targetObj = reinterpret_cast<Il2CppObject*>(luaMethod);
    lua_State* L = LuaEnv::GetStateForInvoke(targetObj);
    OpaqueParameterScope opaqueScope;
    const MethodMarshalCtx* ctx = luaMethod->methodMarshalCtx;
    LuaStackGuard guard(L);
    const uint8_t paramCount = method->parameters_count;
    int totalArgSlots = 0;
    for (uint8_t i = 0; i < paramCount; i++)
    {
        const Il2CppType* paramType = method->parameters[i];
        const MarshalMetaInfo* paramMeta = ctx->paramsMeta[i];
        if (paramType->byref)
        {
            if (paramMeta->marshalType == LuaMarshalType::OpaqueValue)
                totalArgSlots += 1;
            else if (!MetadataUtil::IsOutParameter(ctx->method, i))
                totalArgSlots += paramMeta->stackSlots > 0 ? paramMeta->stackSlots : 1;
        }
        else
        {
            totalArgSlots += paramMeta->stackSlots > 0 ? paramMeta->stackSlots : 1;
        }
    }
    if (ZLUA_UNLIKELY(!lua_checkstack(L, totalArgSlots + 8)))
    {
        LuaException::Throw("zlua: Lua stack overflow in FGS delegate invoke");
    }
    int errfunc = LuaEnv::PushErrorHandler();
    LuaUtil::PushRef(L, luaMethod->funcRef);
    const int funcTop = lua_gettop(L);

    for (uint8_t i = 0; i < paramCount; i++)
    {
        const Il2CppType* paramType = method->parameters[i];
        const MarshalMetaInfo* paramMeta = ctx->paramsMeta[i];
        if (paramType->byref)
        {
            if (paramMeta->marshalType == LuaMarshalType::OpaqueValue)
            {
                OpaqueValueMarshal::Push(L, &__args[i], paramType);
            }
            else if (!MetadataUtil::IsOutParameter(ctx->method, i))
            {
                paramMeta->cs2luaWriter(L, __args[i], paramMeta);
            }
        }
        else if (paramMeta->passByValue)
        {
            paramMeta->cs2luaWriter(L, &__args[i], paramMeta);
        }
        else
        {
            paramMeta->cs2luaWriter(L, __args[i], paramMeta);
        }
    }

    const int nargs = lua_gettop(L) - funcTop;
    const bool hasRet = method->return_type->type != IL2CPP_TYPE_VOID && ctx->retMeta != nullptr;
    const int retSlots = hasRet ? (ctx->retMeta->stackSlots > 0 ? ctx->retMeta->stackSlots : 1) : 0;
    int totalRets = retSlots;
    for (uint8_t i = 0; i < paramCount; i++)
    {
        const MarshalMetaInfo* paramMeta = ctx->paramsMeta[i];
        if (paramMeta->type->byref && paramMeta->marshalType != LuaMarshalType::OpaqueValue &&
            MetadataUtil::IsByRefOutputParameter(ctx->method, i))
        {
            totalRets += OutPushSlotCount(paramMeta);
        }
    }
    if (totalRets > 1 && ZLUA_UNLIKELY(!lua_checkstack(L, totalRets + 2)))
    {
        LuaException::Throw("zlua: Lua stack overflow for FGS delegate return values");
    }
    LuaUtil::PCall(L, nargs, totalRets, errfunc);
    int retCursor = lua_gettop(L) - totalRets + 1;
    if (hasRet)
    {
        DelegateBridge::PopDelegateReturn(L, retCursor, __ret, ctx->retMeta, (luaMethod->flags & 1u) != 0);
        retCursor += retSlots;
    }
    for (uint8_t i = 0; i < paramCount; i++)
    {
        const MarshalMetaInfo* paramMeta = ctx->paramsMeta[i];
        if (paramMeta->type->byref && paramMeta->marshalType != LuaMarshalType::OpaqueValue &&
            MetadataUtil::IsByRefOutputParameter(ctx->method, i))
        {
            DelegateBridge::PopDelegateByRefOut(L, retCursor, __args[i], paramMeta);
            retCursor += OutPushSlotCount(paramMeta);
        }
    }
    (void)retCursor;
}

static const MethodInfo* CreateFgsLuaDelegateInvokeMethod(const MethodInfo* invokeMethod)
{
    // Copy only sizeof(MethodInfo): we replace invoker_method with
    // FullGenericSharingReflectionInvoke, so IL2CPP's FullySharedGenericInvokeRedirect*
    // is never invoked and trailing private FullySharedGenericMethodInfo fields are unused.
    auto* copy = LuaMetadataAlloc::MallocAnyZeroed<MethodInfo>();
    std::memcpy(copy, invokeMethod, sizeof(MethodInfo));
    copy->invoker_method = FullGenericSharingReflectionInvoke;
    copy->has_full_generic_sharing_signature = 0;
    return copy;
}

const LuaDelegateCtorCache* GetOrCreateLuaDelegateCtor(lua_State* L, Il2CppClass* delegateClass)
{
    auto it = s_luaDelegateCtorByClass.find(delegateClass);
    if (it != s_luaDelegateCtorByClass.end())
        return it->second;

    if (delegateClass == nullptr || il2cpp::vm::Class::IsGeneric(delegateClass) || il2cpp::vm::Class::IsAbstract(delegateClass))
    {
        LuaException::ThrowFormat("zlua: cannot create delegate for abstract or open generic type %s",
                                  delegateClass != nullptr ? MetadataUtil::GetTypeFullName(delegateClass) : "<null>");
    }

    const MethodInfo* ctor = il2cpp::vm::Class::GetMethodFromName(delegateClass, ".ctor", 2);
    const MethodInfo* invokeMethod = il2cpp::vm::Runtime::GetDelegateInvoke(delegateClass);
    if (ctor == nullptr || invokeMethod == nullptr)
    {
        LuaException::ThrowFormat("zlua: delegate type %s is missing .ctor or Invoke", MetadataUtil::GetTypeFullName(delegateClass));
    }

    auto* cache = LuaMetadataAlloc::MallocAnyZeroed<LuaDelegateCtorCache>();
    cache->ctorMethod = ctor;
    cache->originalInvokeMethod = invokeMethod;
    cache->marshalCtx = DelegateBridge::GetOrCreateMethodMarshalCtx(L, cache->originalInvokeMethod);
    if (ZLuaHasFullGenericSharingSignature(cache->originalInvokeMethod) &&
        cache->originalInvokeMethod->methodPointer != nullptr &&
        !ZLuaIsAnUnresolvedCallStubWasNotFound(cache->originalInvokeMethod->methodPointer))
    {
        // FGS: typed bridge has the wrong calling convention. Keep the IL2CPP unresolved
        // call stub on a MethodInfo copy whose invoker is FullGenericSharingReflectionInvoke.
        cache->finalInvokeImpl = CreateFgsLuaDelegateInvokeMethod(cache->originalInvokeMethod);
        cache->invokeImpl = cache->finalInvokeImpl->methodPointer;
        cache->useFgsConstruct = true;
    }
    else
    {
        cache->finalInvokeImpl = cache->originalInvokeMethod;
        cache->invokeImpl = DelegateBridge::Resolve(delegateClass);
        cache->useFgsConstruct = false;
    }
    if (cache->invokeImpl == nullptr)
        LuaException::ThrowFormat("zlua: delegate bridge resolve failed, class:%s", MetadataUtil::GetTypeFullName(delegateClass));
    s_luaDelegateCtorByClass.insert({delegateClass, cache});
    return cache;
}

void DelegateMarshal::Push(lua_State* L, Il2CppDelegate* delegate, int metatableRefIndex)
{
    if (delegate == nullptr)
    {
        lua_pushnil(L);
        return;
    }

    bool isMulticastChain = false;
    if (il2cpp_defaults.multicastdelegate_class != nullptr &&
        il2cpp::vm::Class::IsAssignableFrom(il2cpp_defaults.multicastdelegate_class, delegate->object.klass))
    {
        Il2CppMulticastDelegate* md = reinterpret_cast<Il2CppMulticastDelegate*>(delegate);
        if (md->delegates != nullptr && md->delegates->max_length > 1)
            isMulticastChain = true;
    }

    Il2CppObject* target = delegate->target;
    if (!isMulticastChain && target != nullptr && target->klass == MetadataUtil::GetLuaMethodClass())
    {
        LuaMethod* luaMethod = (LuaMethod*)target;
        LuaEnv::GetStateForInvoke(target);
        LuaUtil::PushRef(L, luaMethod->funcRef);
        return;
    }
    Il2CppObject* obj = reinterpret_cast<Il2CppObject*>(delegate);
    ObjectRegistry::Push(L, obj, obj->klass, metatableRefIndex);
}

inline void ConstructDelegate(const MethodInfo* ctor, Il2CppDelegate* delegate, Il2CppObject* target, Il2CppMethodPointer methodPointer, const MethodInfo* method)
{
    // HybridCLR: a hot-update delegate type's ctor is interpreted, so initialize it
    // before using invoker_method. The ConstructClosedDelegate branch below needs no
    // equivalent -- libil2cpp's vm::Type does this itself for interpreted ctors.
    ZLuaEnsureInvokable(ctor);

    void* ctorArgs[2] = {target, (void*)&method};
    ctor->invoker_method(ctor->methodPointer, ctor, delegate, ctorArgs, NULL);
    // il2cpp::gc::WriteBarrier::GenericStore((void**)&delegate->target, target);
    // il2cpp::gc::WriteBarrier::GenericStore((void**)&delegate->invoke_impl_this,
    // target); delegate->method = method; delegate->invoke_impl = methodPointer;
}

Il2CppDelegate* DelegateMarshal::CreateFromFuncRef(lua_State* L, Il2CppClass* delegateClass, int funcRef, bool allowNilValueReturn)
{
    const LuaDelegateCtorCache* ctor = GetOrCreateLuaDelegateCtor(L, delegateClass);

    Il2CppClass* luaMethodClass = MetadataUtil::GetLuaMethodClass();
    LuaMethod* target = reinterpret_cast<LuaMethod*>(il2cpp::vm::Object::New(luaMethodClass));
    // Keep finalizer disarmed until delegate construction succeeds so caller RefGuard
    // can safely unref funcRef on failure without a second unref from ~LuaMethod().
    target->disposed = 1;
    target->domainId = LuaEnv::GetDomainId();
    target->funcRef = funcRef;
    target->methodMarshalCtx = ctor->marshalCtx;
    target->flags = allowNilValueReturn ? 1u : 0u;

    Il2CppDelegate* delegate = reinterpret_cast<Il2CppDelegate*>(il2cpp::vm::Object::New(delegateClass));
    if (ctor->useFgsConstruct)
    {
        ConstructDelegate(ctor->ctorMethod, delegate, reinterpret_cast<Il2CppObject*>(target), ctor->invokeImpl, ctor->finalInvokeImpl);
    }
    else
    {
        il2cpp::vm::Type::ConstructClosedDelegate(delegate, reinterpret_cast<Il2CppObject*>(target), ctor->invokeImpl, ctor->finalInvokeImpl);
    }
    target->disposed = 0;
    return delegate;
}

Il2CppDelegate* DelegateMarshal::Pop(lua_State* L, int delegateIndex, Il2CppClass* delegateClass)
{
    int type = lua_type(L, delegateIndex);
    if (type == LUA_TNIL)
    {
        return nullptr;
    }
    if (type == LUA_TFUNCTION)
    {
        const int absIdx = lua_absindex(L, delegateIndex);
        Il2CppDelegate* cached = TryGetCachedDelegate(L, absIdx, delegateClass);
        if (cached != nullptr)
            return cached;

        int funcRef = LuaUtil::ToLuaRef(L, absIdx);
        struct RefGuard
        {
            lua_State* state;
            int ref;
            ~RefGuard()
            {
                if (ref != LUA_NOREF)
                    luaL_unref(state, LUA_REGISTRYINDEX, ref);
            }
        } refGuard{L, funcRef};
        Il2CppDelegate* created = CreateFromFuncRef(L, delegateClass, funcRef);
        // Ownership of funcRef now belongs to LuaMethod inside 'created'.
        refGuard.ref = LUA_NOREF;
        StoreCachedDelegate(L, absIdx, delegateClass, created);
        return created;
    }
    else if (type == LUA_TUSERDATA)
    {
        Il2CppObject* obj = ObjectRegistry::Pop(L, delegateIndex);
        if (obj == nullptr || (obj->klass != delegateClass && !il2cpp::vm::Class::IsAssignableFrom(delegateClass, obj->klass)))
        {
            LuaException::Throw("zlua: argument mismatch: expected delegate");
        }
        return (Il2CppDelegate*)obj;
    }
    LuaException::Throw("zlua: argument mismatch: expected delegate");
    return nullptr;
}
} // namespace zlua
