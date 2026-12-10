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
// Layout must match GenericMethod.cpp for the active Unity version.
// FullySharedGenericMethodInfo layout.
struct FgsMethodInfoCopy : MethodInfo
{
    Il2CppMethodPointer rawVirtualMethodPointer;
    Il2CppMethodPointer rawDirectMethodPointer;
    InvokerMethod rawInvokerMethod;
};

// Per-delegateClass construction recipe (computed once).
struct LuaDelegateCtorCache
{
    const MethodInfo* ctorMethod;
    const MethodInfo* originalInvokeMethod; // real Invoke (marshal)
    const MethodInfo* finalInvokeImpl;      // FGS: invoker-swapped copy; else == invokeMethod
    const MethodMarshalCtx* marshalCtx;
    // Closed-delegate invoke_impl: typed DelegateBridge, or FGS unresolved stub →
    // LuaDelegateInvoke.
    Il2CppMethodPointer invokeImpl;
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

static Il2CppDelegate* TryGetCachedDelegate(lua_State* L, int funcAbsIdx, Il2CppClass* delegateClass)
{
    if (s_delegateCacheRef == LUA_NOREF)
        return nullptr;

    const MethodInfo* getTarget = MetadataUtil::GetWeakReferenceGetTarget();
    if (getTarget == nullptr)
        return nullptr;

    Il2CppObject* weakRefObj = nullptr;
#if ZLUA_FAST_METATABLE && defined(ZLUA_FASTMT_V3)
    void* udMem = zlua_fast_delegate_cache_get(L, s_delegateCacheRef, funcAbsIdx, delegateClass);
    if (udMem == nullptr)
        return nullptr;
    ZLuaObjectUserData* objUd = static_cast<ZLuaObjectUserData*>(udMem);
    if (ZLUA_UNLIKELY(objUd->header.kind != UserDataKind::ByObj || objUd->obj == nullptr))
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

    if (ZLUA_LIKELY(!ZLuaRequiresGenericInvoke(getTarget) && getTarget->methodPointer != nullptr && !ZLuaIsAnUnresolvedCallStubWasNotFound(getTarget->methodPointer)))
    {
        const MethodInfo* resolved = (getTarget->flags & METHOD_ATTRIBUTE_VIRTUAL) != 0
                                         ? il2cpp::vm::Object::GetVirtualMethod(weakRefObj, getTarget)
                                         : getTarget;
        if (ZLUA_LIKELY(resolved != nullptr && !ZLuaRequiresGenericInvoke(resolved) && resolved->methodPointer != nullptr))
        {
            typedef Il2CppObject* (*FnGetTarget)(Il2CppObject*, const MethodInfo*);
            Il2CppObject* target = reinterpret_cast<FnGetTarget>(resolved->methodPointer)(weakRefObj, resolved);
            return reinterpret_cast<Il2CppDelegate*>(target);
        }
    }

    Il2CppException* exc = nullptr;
    Il2CppObject* target = il2cpp::vm::Runtime::Invoke(getTarget, weakRefObj, nullptr, &exc);
    if (exc != nullptr || target == nullptr)
        return nullptr;

    return reinterpret_cast<Il2CppDelegate*>(target);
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
    int errfunc = LuaEnv::PushErrorHandler();
    LuaUtil::PushRef(L, luaMethod->funcRef);

    IL2CPP_ASSERT(method->is_inflated);
    const Il2CppGenericContext* genericContext = &method->genericMethod->context;
    const uint8_t paramCount = method->parameters_count;
    for (uint8_t i = 0; i < paramCount; i++)
    {
        {
            const Il2CppType* paramType = method->parameters[i];
            bool passByVal = paramType->byref || !IsValueType(paramType);
            if (passByVal)
            {
                ctx->paramsMeta[i]->cs2luaWriter(L, &__args[i], ctx->paramsMeta[i]);
            }
            else
            {
                ctx->paramsMeta[i]->cs2luaWriter(L, __args[i], ctx->paramsMeta[i]);
            }
        }
    }

    const bool hasRet = method->return_type->type != IL2CPP_TYPE_VOID;
    LuaUtil::PCall(L, paramCount, hasRet ? 1 : 0, errfunc);
    if (hasRet)
        ctx->retMeta->lua2csWriter(L, -1, __ret, false, ctx->retMeta);
}

static const MethodInfo* CreateFgsLuaDelegateInvokeMethod(const MethodInfo* invokeMethod)
{
    auto* src = reinterpret_cast<const FgsMethodInfoCopy*>(invokeMethod);
    auto* copy = LuaMetadataAlloc::MallocAnyZeroed<FgsMethodInfoCopy>();
    std::memcpy(copy, src, sizeof(FgsMethodInfoCopy));
    copy->invoker_method = FullGenericSharingReflectionInvoke;
    // copy->flags |= METHOD_ATTRIBUTE_STATIC;
    return copy;
}

const LuaDelegateCtorCache* GetOrCreateLuaDelegateCtor(lua_State* L, Il2CppClass* delegateClass)
{
    auto it = s_luaDelegateCtorByClass.find(delegateClass);
    if (it != s_luaDelegateCtorByClass.end())
        return it->second;

    auto* cache = LuaMetadataAlloc::MallocAnyZeroed<LuaDelegateCtorCache>();
    const MethodInfo* ctor = il2cpp::vm::Class::GetMethodFromName(delegateClass, ".ctor", 2);
    cache->ctorMethod = ctor;
    cache->originalInvokeMethod = il2cpp::vm::Runtime::GetDelegateInvoke(delegateClass);
    cache->marshalCtx = DelegateBridge::GetOrCreateMethodMarshalCtx(L, cache->originalInvokeMethod);
    if (il2cpp::vm::Method::HasFullGenericSharingSignature(cache->originalInvokeMethod))
    {
        // FGS: typed bridge has the wrong calling convention. Keep unresolved stubs
        // on a MethodInfo copy whose invoker is LuaDelegateInvoke; install that
        // stub as invoke_impl.
        cache->finalInvokeImpl = CreateFgsLuaDelegateInvokeMethod(cache->originalInvokeMethod);
    }
    else
    {
        cache->finalInvokeImpl = cache->originalInvokeMethod;
    }
    cache->invokeImpl = DelegateBridge::Resolve(delegateClass);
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

    Il2CppObject* target = delegate->target;
    if (target != nullptr && target->klass == MetadataUtil::GetLuaMethodClass())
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

Il2CppDelegate* DelegateMarshal::CreateFromFuncRef(lua_State* L, Il2CppClass* delegateClass, int funcRef)
{
    const LuaDelegateCtorCache* ctor = GetOrCreateLuaDelegateCtor(L, delegateClass);

    Il2CppClass* luaMethodClass = MetadataUtil::GetLuaMethodClass();
    LuaMethod* target = reinterpret_cast<LuaMethod*>(il2cpp::vm::Object::New(luaMethodClass));
    target->disposed = false;
    target->domainId = LuaEnv::GetDomainId();
    target->funcRef = funcRef;
    target->methodMarshalCtx = ctor->marshalCtx;

    Il2CppDelegate* delegate = reinterpret_cast<Il2CppDelegate*>(il2cpp::vm::Object::New(delegateClass));
    if (il2cpp::vm::Method::HasFullGenericSharingSignature(ctor->originalInvokeMethod))
    {
        ConstructDelegate(ctor->ctorMethod, delegate, reinterpret_cast<Il2CppObject*>(target), ctor->invokeImpl, ctor->finalInvokeImpl);
    }
    else
    {
        il2cpp::vm::Type::ConstructClosedDelegate(delegate, reinterpret_cast<Il2CppObject*>(target), ctor->invokeImpl, ctor->finalInvokeImpl);
    }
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
        Il2CppDelegate* created = CreateFromFuncRef(L, delegateClass, funcRef);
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
