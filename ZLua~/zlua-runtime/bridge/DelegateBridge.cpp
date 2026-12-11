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

#include "DelegateBridge.h"

#include "../marshal/MarshalDefs.h"
#include "../marshal/PrimitiveMarshal.h"
#include "../lvm/LuaEnv.h"
#include "../mt/MetaBinding.h"
#include "../utils/LuaUtil.h"
#include "../utils/LuaStackGuard.h"
#include "../utils/CsStringHash.h"
#include "../utils/MetadataUtil.h"
#include "../utils/LuaException.h"

#include "../generated/DelegateBridgeStub.h"

#include "gc/GarbageCollector.h"
#include "gc/WriteBarrier.h"
#include "metadata/Il2CppTypeCompare.h"
#include "vm/Runtime.h"

#include "vm/Exception.h"

#include <cstring>
#include <unordered_map>

namespace zlua
{
std::unordered_map<const char*, Il2CppMethodPointer, CsStringHash, CsStringEqual> s_nameToMethodPointer;
std::unordered_map<const MethodInfo*, const MethodMarshalCtx*> s_methodToMarshalCtx;
std::unordered_map<const Il2CppClass*, const MethodMarshalCtx*> s_delegateKlassToInvokeCtx;

void DelegateBridge::Initialize()
{
    for (size_t i = 0;; i++)
    {
        const DelegateBridgeEntry* entry = &delegatebridge::g_delegateBridges[i];
        if (entry->stubName == nullptr)
            break;
        if (!s_nameToMethodPointer.emplace(entry->stubName, entry->methodPointer).second)
        {
            il2cpp::vm::Exception::Raise(il2cpp::vm::Exception::GetInvalidOperationException("Duplicate zlua bridge key"));
        }
    }
}

static std::string s_tempStubName;

Il2CppMethodPointer DelegateBridge::Resolve(Il2CppClass* delegateClass)
{
    if (delegateClass == nullptr)
        LuaException::Throw("zlua: null delegate class");
    const MethodInfo* invokeMethod = il2cpp::vm::Runtime::GetDelegateInvoke(delegateClass);
    if (invokeMethod == nullptr)
        LuaException::ThrowFormat("zlua: delegate type %s has no Invoke method", MetadataUtil::GetTypeFullName(delegateClass));
    MetadataUtil::CreateDelegateInvokeSignature(invokeMethod, s_tempStubName);
    auto it = s_nameToMethodPointer.find(s_tempStubName.c_str());
    if (it != s_nameToMethodPointer.end())
        return it->second;
#if ZLUA_ENABLE_HYBRIDCLR
    // Delegate invoke thunks are generated at build time from the AOT assembly set,
    // so a delegate *type* first declared in a hot-update assembly has none, and
    // there is no generic fallback for an invoke thunk. Declare the delegate type in
    // an AOT assembly and the hot-update code can still assign methods to it.
    LuaException::ThrowFormat("Delegate bridge not found for %s. If this delegate type is declared in a "
                              "hot-update assembly, move its declaration to an AOT assembly: invoke thunks "
                              "are generated at build time and cannot be created for hot-update types.",
                              MetadataUtil::GetTypeFullName(delegateClass));
#else
    LuaException::ThrowFormat("Delegate bridge not found for %s", MetadataUtil::GetTypeFullName(delegateClass));
#endif
    return nullptr;
}

const MethodMarshalCtx* DelegateBridge::GetOrCreateMethodMarshalCtx(lua_State* L, const MethodInfo* method)
{
    auto it = s_methodToMarshalCtx.find(method);
    if (it != s_methodToMarshalCtx.end())
        return it->second;

    const MethodMarshalCtx* ctx = MetaBinding::CreateMethodMarshalCtx(L, method, false, false, /*forLuaCallback*/ true);
    s_methodToMarshalCtx.insert({method, ctx});
    return ctx;
}

const MethodMarshalCtx* DelegateBridge::GetOrCreateInvokeMarshalCtx(lua_State* L, Il2CppClass* delegateClass)
{
    auto it = s_delegateKlassToInvokeCtx.find(delegateClass);
    if (it != s_delegateKlassToInvokeCtx.end())
        return it->second;

    if (delegateClass == nullptr)
        LuaException::Throw("zlua: null delegate class");
    const MethodInfo* invokeMethod = il2cpp::vm::Runtime::GetDelegateInvoke(delegateClass);
    if (invokeMethod == nullptr)
        LuaException::ThrowFormat("zlua: delegate type %s has no Invoke method", MetadataUtil::GetTypeFullName(delegateClass));
    const MethodMarshalCtx* ctx = MetaBinding::CreateMethodMarshalCtx(L, invokeMethod, false);
    s_delegateKlassToInvokeCtx.insert({delegateClass, ctx});
    return ctx;
}

void DelegateBridge::PopDelegateReturn(lua_State* L, int slot, void* outAddr, const MarshalMetaInfo* retMeta, bool nilIsDefault)
{
    IL2CPP_ASSERT(outAddr != nullptr && retMeta != nullptr);
    if (ZLUA_UNLIKELY(nilIsDefault && retMeta->stackSlots <= 1 && lua_isnoneornil(L, slot)))
    {
        std::memset(outAddr, 0, static_cast<size_t>(retMeta->size));
        return;
    }
    retMeta->lua2csWriter(L, slot, outAddr, false, retMeta);
}

void DelegateBridge::PopDelegateByRefOut(lua_State* L, int slot, void* outAddr, const MarshalMetaInfo* paramMeta)
{
    IL2CPP_ASSERT(outAddr != nullptr && paramMeta != nullptr);
    if (OutPushSlotCount(paramMeta) <= 1 && lua_isnoneornil(L, slot))
    {
        if (paramMeta->typeKlass != nullptr && MetadataUtil::IsReferenceType(&paramMeta->typeKlass->byval_arg))
        {
            il2cpp::gc::WriteBarrier::GenericStoreNull(reinterpret_cast<Il2CppObject**>(outAddr));
        }
        else
        {
            std::memset(outAddr, 0, static_cast<size_t>(paramMeta->size));
            if (paramMeta->needsWriteBarrier)
                il2cpp::gc::GarbageCollector::SetWriteBarrier(reinterpret_cast<void**>(outAddr), static_cast<size_t>(paramMeta->size));
        }
        return;
    }
    paramMeta->lua2csWriter(L, slot, outAddr, paramMeta->needsWriteBarrier, paramMeta);
}
} // namespace zlua
