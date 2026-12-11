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

#include <climits>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "MetaBinding.h"
#include "InstanceTarget.h"
#include "TypeRegistry.h"
#include "TypeRegistryCommon.h"
#if ZLUA_FAST_METATABLE
#include "FastMetatable.h"
#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE
#include "lua/zlua_ic.h"
#endif
#endif

#include "../LuaConsts.h"
#include "../lvm/LuaEnv.h"
#include "../utils/MetadataUtil.h"
#include "../utils/LuaUtil.h"
#include "../utils/LuaStackGuard.h"
#include "../utils/LuaException.h"
#include "../utils/LuaMetadataAlloc.h"
#include "../utils/CsStringHash.h"
#include "../bridge/PropertyBridge.h"
#include "../bridge/MethodBridge.h"
#include "../marshal/ObjectMarshal.h"
#include "../marshal/DelegateMarshal.h"
#include "../marshal/StructMarshal.h"
#include "../marshal/MarshalMeta.h"
#include "../marshal/MarshalDefs.h"
#include "../marshal/MethodOverloadResolver.h"
#include "AliasXmlTable.h"
#include "ExtensionXmlTable.h"

#include "metadata/Il2CppTypeCompare.h"
#include "vm/Class.h"
#include "vm/Field.h"
#include "vm/MetadataCache.h"
#include "vm/GenericClass.h"
#include "vm/Runtime.h"
#include "vm/Method.h"
#include "vm/Type.h"
#include "vm/Object.h"
#include "vm/Parameter.h"
#include "vm-utils/BlobReader.h"
#include "gc/GarbageCollector.h"
#include "il2cpp-tabledefs.h"
#include "metadata/GenericMetadata.h"
#include "metadata/GenericMethod.h"

namespace zlua
{
using MethodGroupMap = std::unordered_map<const char*, std::vector<const MethodInfo*>, CsStringHash, CsStringEqual>;

static std::unordered_map<Il2CppClass*, TypeBinding*> s_bindings;
static std::unordered_set<Il2CppClass*> s_privateAccessibleClasses;

static std::unordered_set<const char*, CsStringHash, CsStringEqual> s_methodAliasKeys;

static int InvokeEventAccessor(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const EventMarshalCtx* ctx = (const EventMarshalCtx*)lua_touserdata(L, lua_upvalueindex(1));
    IL2CPP_ASSERT(ctx != nullptr);

    int opIdx = 2;
    int fnIdx = 3;
    if (ctx->isStatic)
    {
        if (lua_type(L, 1) == LUA_TSTRING)
        {
            opIdx = 1;
            fnIdx = 2;
        }
    }

    const char* op = lua_tostring(L, opIdx);
    const MethodInfo* accessor = nullptr;
    if (ZLUA_LIKELY(op != nullptr && op[1] == '\0'))
    {
        if (op[0] == '+')
            accessor = ctx->addMethod;
        else if (op[0] == '-')
            accessor = ctx->removeMethod;
    }
    if (ZLUA_UNLIKELY(accessor == nullptr))
    {
        if (op == nullptr || (std::strcmp(op, "+") != 0 && std::strcmp(op, "-") != 0))
            LuaException::ThrowFormat("zlua: event operation must be '+' or '-', got '%s'", op != nullptr ? op : "<non-string>");
        LuaException::ThrowFormat("zlua: event does not support '%s'", op);
    }

    Il2CppDelegate* handler = DelegateMarshal::Pop(L, fnIdx, ctx->handlerKlass);
    void* target = nullptr;
    if (ctx->isStatic)
    {
        if (ZLUA_UNLIKELY(!accessor->klass->cctor_finished_or_no_cctor))
            il2cpp::vm::Runtime::ClassInit(accessor->klass);
    }
    else if (ctx->isByVal)
    {
        target = InstanceTarget::ResolveByValMethodTargetChecked(L, 1, accessor->klass);
    }
    else
    {
        Il2CppObject* obj = ObjectMarshal::PopByObjThis(L, 1);
        if (ZLUA_UNLIKELY(obj->klass != accessor->klass && !il2cpp::vm::Class::IsAssignableFrom(accessor->klass, obj->klass)))
            LuaException::ThrowFormat("zlua: invalid 'this' target for event accessor %s", accessor->name);
        if ((accessor->flags & METHOD_ATTRIBUTE_VIRTUAL) != 0)
            accessor = il2cpp::vm::Object::GetVirtualMethod(obj, accessor);
        target = MetadataUtil::IsValueTypeClass(accessor->klass) ? ZLuaObjectUnbox(obj) : static_cast<void*>(obj);
    }

    // Fast direct native call for standard AOT event add_/remove_ accessors (avoids vm::Runtime::Invoke overhead).
    if (ZLUA_LIKELY(ZLuaCanDirectCallMethodPointer(accessor)))
    {
        if (ctx->isStatic)
        {
            typedef void (*FnStaticEvent)(Il2CppDelegate*, const MethodInfo*);
            reinterpret_cast<FnStaticEvent>(accessor->methodPointer)(handler, accessor);
        }
        else
        {
            typedef void (*FnInstanceEvent)(void*, Il2CppDelegate*, const MethodInfo*);
            reinterpret_cast<FnInstanceEvent>(accessor->methodPointer)(target, handler, accessor);
        }
        return 0;
    }

    ZLuaEnsureInvokable(accessor);
    void* params[1] = { handler };
    Il2CppException* exc = nullptr;
    il2cpp::vm::Runtime::Invoke(accessor, target, params, &exc);
    if (exc != nullptr)
        LuaException::Throw(exc);
    return 0;
    ZLUA_TRY_END(L)
}

static int CreateEventClosureRef(lua_State* L, const EventInfo* ev, Il2CppClass* ownerKlass, bool isStatic, bool isByVal)
{
    Il2CppClass* handlerKlass = nullptr;
    if (ev->eventType != nullptr)
        handlerKlass = il2cpp::vm::Class::FromIl2CppType(ev->eventType, false);
    if (handlerKlass == nullptr && ev->add != nullptr && ev->add->parameters_count >= 1)
        handlerKlass = il2cpp::vm::Class::FromIl2CppType(ev->add->parameters[0], false);
    if (handlerKlass == nullptr && ev->remove != nullptr && ev->remove->parameters_count >= 1)
        handlerKlass = il2cpp::vm::Class::FromIl2CppType(ev->remove->parameters[0], false);
    if (handlerKlass == nullptr)
        return LUA_NOREF;

    EventMarshalCtx* ctx = LuaMetadataAlloc::MallocAnyZeroed<EventMarshalCtx>();
    ctx->addMethod = ev->add;
    ctx->removeMethod = ev->remove;
    ctx->handlerKlass = handlerKlass;
    ctx->resolveThis = isStatic ? nullptr : InstanceTarget::GetResolveMethodThisFunc(ownerKlass, false, isByVal);
    ctx->isStatic = isStatic;
    ctx->isByVal = isByVal;

    lua_pushlightuserdata(L, ctx);
#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE && defined(ZLUA_FASTMT_V3)
    lua_pushcclosure(L, zlua_fast_call_event, 1);
#else
    lua_pushcclosure(L, InvokeEventAccessor, 1);
#endif
    return LuaUtil::ToLuaRef(L);
}

#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE && defined(ZLUA_FASTMT_V3)
extern "C" LUA_API int zlua_fast_call_event(lua_State* L)
{
    return InvokeEventAccessor(L);
}
#endif

static void RegisterEvents(lua_State* L, Il2CppClass* klass, bool isByVal, bool includeNonPublic, NameMetaMap& byobjMap, NameMetaMap* byvalMap, NameMetaMap& staticMap)
{
    void* eventIter = nullptr;
    while (const EventInfo* ev = il2cpp::vm::Class::GetEvents(klass, &eventIter))
    {
        if (ev->name == nullptr)
            continue;
        bool isPub = (ev->add != nullptr && MetadataUtil::IsPublicMethod(ev->add)) ||
                     (ev->remove != nullptr && MetadataUtil::IsPublicMethod(ev->remove));
        if (!includeNonPublic && !isPub)
            continue;

        const bool isStatic = MetadataUtil::IsStaticEvent(ev);
        if (isStatic)
        {
            if (staticMap.find(ev->name) != staticMap.end())
                continue;
            int ref = CreateEventClosureRef(L, ev, klass, true, false);
            if (ref != LUA_NOREF)
            {
                MetaInfo info = {};
                info.kind = MetaKind::Method;
                info.closureRef = ref;
                staticMap[ev->name] = info;
            }
        }
        else
        {
            if (byobjMap.find(ev->name) == byobjMap.end())
            {
                int ref = CreateEventClosureRef(L, ev, klass, false, false);
                if (ref != LUA_NOREF)
                {
                    MetaInfo info = {};
                    info.kind = MetaKind::Method;
                    info.closureRef = ref;
                    byobjMap[ev->name] = info;
                }
            }
            if (isByVal && byvalMap != nullptr && byvalMap->find(ev->name) == byvalMap->end())
            {
                int ref = CreateEventClosureRef(L, ev, klass, false, true);
                if (ref != LUA_NOREF)
                {
                    MetaInfo info = {};
                    info.kind = MetaKind::Method;
                    info.closureRef = ref;
                    (*byvalMap)[ev->name] = info;
                }
            }
        }
    }
}

/// Method-scoped marshal payload shared across byObj/byVal (and duplicate CreateMethodMarshalCtx calls).
struct MethodMarshalShared
{
    const MarshalMetaInfo** paramsMeta;
    const MarshalMetaInfo* retMeta;
    const MethodDefaultArgs* defaults;
    FnLua2CsInvoker lua2CsInvoker;
    int32_t luaArity;
    int32_t paramsParamIndex; // -1 if none
    uint8_t outParamCount;
    uint64_t outParamMask;
    uint64_t byRefOutParamMask;
    uint16_t outPushTotalSlots;
    bool hasRefParam;
    bool isExtension;
    bool allDefaultMarshal;
    MethodMarshalCtx* byObjCtx;
    MethodMarshalCtx* byValCtx;
};

/// Process-lifetime cache (MethodInfo* → shared marshal layout). Not cleared in ShutdownState:
/// entries point into LuaMetadataAlloc and are reused across Reset; see ShutdownState comment.
static std::unordered_map<const MethodInfo*, MethodMarshalShared*> s_methodMarshalShared;
static std::unordered_map<const MethodInfo*, MethodMarshalShared*> s_extMethodMarshalShared;
static std::unordered_map<const MethodInfo*, MethodMarshalShared*> s_luaCallbackMarshalShared;

static const char* CopyRuntimeAliasKey(const std::string& key)
{
    auto it = s_methodAliasKeys.find(key.c_str());
    if (it != s_methodAliasKeys.end())
        return *it;
    const char* newKey = zlua_strdup(key.c_str());
    s_methodAliasKeys.insert(newKey);
    return newKey;
}

static int CreateMethodDispatchClosureRef(lua_State* L, TypeBinding* binding, MethodGroups* groups, lua_CFunction dispatchFunc)
{
    lua_pushnumber(L, (lua_Number)(int)ClosureKind::Indirect);
    lua_pushlightuserdata(L, binding);
    lua_pushlightuserdata(L, groups);
    lua_pushcclosure(L, dispatchFunc, 3);
    return LuaUtil::ToLuaRef(L);
}

constexpr int kUpvalueIndexClosureKind = 1;
constexpr int kUpvalueIndexBinding = 2;
constexpr int kUpvalueIndexGroupsOrCtx = 3;

static bool ShouldSkipStaticColonSelf(lua_State* L, Il2CppClass* ownerKlass, const MethodMarshalCtx* singleCtx)
{
    const int top = lua_gettop(L);
    if (top < 1 || !lua_istable(L, 1))
        return false;
    Il2CppClass* tblKlass = TypeRegistry::TryGetClassFromTypeTable(L, 1);
    if (tblKlass == nullptr)
        return false;
    if (ownerKlass != nullptr && !il2cpp::vm::Class::IsAssignableFrom(ownerKlass, tblKlass))
        return false;
    if (singleCtx != nullptr)
    {
        const int32_t minArity = GetMinLuaArity(singleCtx);
        const int32_t maxArity = GetMaxLuaArity(singleCtx);
        if (top >= minArity && top <= maxArity)
        {
            for (uint8_t i = 0; i < singleCtx->method->parameters_count; ++i)
            {
                if (MetadataUtil::IsOutParameter(singleCtx->method, i))
                    continue;
                Il2CppClass* p0 = singleCtx->paramsMeta[i]->typeKlass;
                if (singleCtx->paramsParamIndex == static_cast<int8_t>(i) && p0 != nullptr && p0->element_class != nullptr)
                    p0 = p0->element_class;
                if (p0 == il2cpp_defaults.object_class || p0 == MetadataUtil::GetXLuaTableClass() || p0 == MetadataUtil::GetXLuaBaseClass())
                    return false;
                break;
            }
        }
    }
    return true;
}

static int InvokeStaticMethodDirect(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const MethodMarshalCtx* ctx = (const MethodMarshalCtx*)lua_touserdata(L, lua_upvalueindex(kUpvalueIndexGroupsOrCtx));
    if (ZLUA_UNLIKELY(lua_gettop(L) >= 1 && lua_istable(L, 1) && ShouldSkipStaticColonSelf(L, ctx->method->klass, ctx)))
        return MethodBridge::InvokeLua2CsStaticAt(L, 2, ctx);
    return MethodBridge::InvokeLua2CsStaticFast(L, ctx);
    ZLUA_TRY_END(L);
}

static int InvokeInstanceMethodDirect(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const MethodMarshalCtx* ctx = (const MethodMarshalCtx*)lua_touserdata(L, lua_upvalueindex(kUpvalueIndexGroupsOrCtx));
    void* target = InstanceTarget::ResolveMethodTargetChecked(L, 1, ctx);
    return MethodBridge::InvokeLua2Cs(L, target, 2, ctx);
    ZLUA_TRY_END(L);
}

/// Extension static-as-instance: validate arity as instance (after self), invoke as static with argStart=1.
static int InvokeExtensionMethodCore(lua_State* L, const MethodMarshalCtx* ctx)
{
    const int top = lua_gettop(L);
    const int available = top >= 2 ? (top - 2 + 1) : 0;
    const int32_t minArity = GetMinLuaArity(ctx);
    const int32_t maxArity = GetMaxLuaArity(ctx);
    if (available < minArity || available > maxArity)
    {
        if (!HasParamsArray(ctx) && minArity == ctx->luaArity)
            LuaException::ThrowFormat("zlua: argument mismatch: expected %d argument(s), got %d", minArity, available);
        if (HasParamsArray(ctx))
            LuaException::ThrowFormat("zlua: argument mismatch: expected at least %d argument(s), got %d", minArity, available);
        LuaException::ThrowFormat("zlua: argument mismatch: expected %d..%d argument(s), got %d", minArity, ctx->luaArity, available);
    }
    const MethodInfo* method = MetadataUtil::ResolveInvokeMethod(ctx->method, nullptr, /*sealed*/ true);
    return ctx->lua2CsInvoker(L, nullptr, /*argStart*/ 1, method, ctx);
}

static int InvokeExtensionMethodDirect(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const MethodMarshalCtx* ctx = (const MethodMarshalCtx*)lua_touserdata(L, lua_upvalueindex(kUpvalueIndexGroupsOrCtx));
    return InvokeExtensionMethodCore(L, ctx);
    ZLUA_TRY_END(L);
}

static bool TryMaterializeDefaultParam(const MethodInfo* method, int paramIndex, const MarshalMetaInfo* meta, void** outValueSlot, Il2CppObject** outObjectSlot)
{
    *outValueSlot = nullptr;
    *outObjectSlot = nullptr;
    if ((method->parameters[paramIndex]->attrs & PARAM_ATTRIBUTE_HAS_DEFAULT) == 0)
        return false;

    bool isExplicitNull = false;
    Il2CppClass* klass = meta->typeKlass;
    if (klass != nullptr && klass->nullabletype && klass->element_class->enumtype)
    {
        // IL2CPP's boxed-default helper reads Nullable<Enum> as VALUETYPE.
        // The constant in metadata is encoded as the enum's underlying integer.
        const Il2CppType* defaultType = nullptr;
        const char* data = il2cpp::vm::Method::GetParameterDefaultValue(method, paramIndex, &defaultType, &isExplicitNull);
        if (data == nullptr && !isExplicitNull)
            return false;

        void* buf = LuaMetadataAlloc::MallocZeroed(static_cast<size_t>(meta->size));
        if (data != nullptr && !isExplicitNull)
        {
            il2cpp::vm::Class::Init(klass->element_class);
            const Il2CppType* baseType = il2cpp::vm::Class::GetEnumBaseType(klass->element_class);
            if (baseType == nullptr || !il2cpp::utils::BlobReader::GetConstantValueFromBlob(
                                           method->klass->image, baseType->type, data, MetadataUtil::GetNullableValue(buf, klass)))
                return false;
            MetadataUtil::NullableSetHasValue(buf, klass);
        }
        *outValueSlot = buf;
        return true;
    }

    Il2CppObject* obj = il2cpp::vm::Parameter::GetDefaultParameterValueObject(method, paramIndex, &isExplicitNull);
    if (obj == nullptr && !isExplicitNull)
        return false;

    const bool isRefDefault = meta->passByValue ||
                              (meta->type->byref && meta->typeKlass != nullptr &&
                               MetadataUtil::IsReferenceType(&meta->typeKlass->byval_arg));
    if (isRefDefault)
    {
        *outObjectSlot = obj;
        return true;
    }

    void* buf = LuaMetadataAlloc::MallocZeroed(static_cast<size_t>(meta->size));
    if (obj != nullptr)
    {
        void* unboxed = ZLuaObjectUnbox(obj);
        if (meta->typeKlass != nullptr && meta->typeKlass->nullabletype)
        {
            Il2CppClass* elemKlass = meta->typeKlass->castClass;
            il2cpp::vm::Class::Init(elemKlass);
            const int32_t elemSize = MetadataUtil::GetInstanceSizeWithoutHeader(elemKlass);
            std::memcpy(MetadataUtil::GetNullableValue(buf, meta->typeKlass), unboxed, static_cast<size_t>(elemSize));
            MetadataUtil::NullableSetHasValue(buf, meta->typeKlass);
        }
        else
        {
            std::memcpy(buf, unboxed, static_cast<size_t>(meta->size));
        }
    }
    *outValueSlot = buf;
    return true;
}

static int DetectAllFloatStructCount(Il2CppClass* klass)
{
    if (klass == nullptr || klass->enumtype || klass->nullabletype || klass->has_references)
        return 0;
    if (!MetadataUtil::IsValueTypeClass(klass))
        return 0;
    if ((klass->flags & TYPE_ATTRIBUTE_LAYOUT_MASK) == TYPE_ATTRIBUTE_EXPLICIT_LAYOUT)
        return 0;
    il2cpp::vm::Class::Init(klass);
    if (klass->minimumAlignment != 4 || (klass->packingSize != 0 && klass->packingSize < 4))
        return 0;
    const int32_t payloadSize = MetadataUtil::GetInstanceSizeWithoutHeader(klass);
    if (payloadSize != 8 && payloadSize != 12 && payloadSize != 16)
        return 0;
    const int expectedCount = payloadSize / 4;
    MetadataUtil::EnsureFields(klass);
    int found = 0;
    for (uint16_t i = 0; i < klass->field_count; ++i)
    {
        FieldInfo* f = klass->fields + i;
        if (!il2cpp::vm::Field::IsInstance(f))
            continue;
        if (f->type == nullptr || f->type->type != IL2CPP_TYPE_R4)
            return 0;
        const int32_t relOffset = f->offset - static_cast<int32_t>(sizeof(Il2CppObject));
        if (relOffset != found * 4)
            return 0;
        ++found;
    }
    return found == expectedCount ? expectedCount : 0;
}

static bool IsDefaultNonByRefParam(const MethodInfo* method, const MarshalMetaInfo* pm, int idx)
{
    return pm != nullptr && pm->marshalType == LuaMarshalType::Default && pm->stackSlots == 1 &&
           pm->type != nullptr && !pm->type->byref && !MetadataUtil::IsOutParameter(method, idx);
}

static void PopulateFastCallSig(MethodMarshalCtx* ctx, bool isStatic, bool isByVal)
{
    ctx->fastSig = FastCallSig::None;
    ctx->fastFn = nullptr;
    if (ctx->isExtension || ctx->defaults != nullptr || ctx->paramsParamIndex >= 0 || isByVal)
        return;
    const MethodInfo* m = ctx->method;
    if (!ZLuaCanDirectCallMethodPointer(m))
        return;
    if (!isStatic && ctx->resolveThis != InstanceTarget::ResolveByObjReferenceMethodTarget)
        return;
    if (ctx->retMeta != nullptr && (ctx->retMeta->marshalType != LuaMarshalType::Default || ctx->retMeta->type == nullptr || ctx->retMeta->type->byref))
        return;

    const int pc = m->parameters_count;
    if (pc > 2)
        return;
    for (int i = 0; i < pc; ++i)
    {
        if (!IsDefaultNonByRefParam(m, ctx->paramsMeta[i], i))
            return;
    }

    const Il2CppTypeEnum rt = (ctx->retMeta == nullptr) ? IL2CPP_TYPE_VOID : ctx->retMeta->type->type;
    Il2CppClass* rk = (ctx->retMeta == nullptr) ? nullptr : ctx->retMeta->typeKlass;
    const int retFCount = (rt == IL2CPP_TYPE_VALUETYPE || rt == IL2CPP_TYPE_GENERICINST) ? DetectAllFloatStructCount(rk) : 0;

    if (isStatic)
    {
        if (pc == 0 && rt == IL2CPP_TYPE_VOID)
        {
            ctx->fastSig = FastCallSig::Static_Void_RetVoid;
            ctx->fastFn = m->methodPointer;
            return;
        }
        if (pc == 1 && ctx->paramsMeta[0]->type->type == IL2CPP_TYPE_I4 && rt == IL2CPP_TYPE_I4)
        {
            ctx->fastSig = FastCallSig::Static_I4_RetI4;
            ctx->fastFn = m->methodPointer;
            return;
        }
        if (pc == 2)
        {
            const Il2CppTypeEnum t0 = ctx->paramsMeta[0]->type->type;
            const Il2CppTypeEnum t1 = ctx->paramsMeta[1]->type->type;
            if (t0 == IL2CPP_TYPE_I4 && t1 == IL2CPP_TYPE_I4 && rt == IL2CPP_TYPE_I4)
            {
                ctx->fastSig = FastCallSig::Static_I4_I4_RetI4;
                ctx->fastFn = m->methodPointer;
                return;
            }
            if (t0 == IL2CPP_TYPE_R4 && t1 == IL2CPP_TYPE_R4 && rt == IL2CPP_TYPE_R4)
            {
                ctx->fastSig = FastCallSig::Static_F4_F4_RetF4;
                ctx->fastFn = m->methodPointer;
                return;
            }
            if (t0 == IL2CPP_TYPE_R8 && t1 == IL2CPP_TYPE_R8 && rt == IL2CPP_TYPE_R8)
            {
                ctx->fastSig = FastCallSig::Static_F8_F8_RetF8;
                ctx->fastFn = m->methodPointer;
                return;
            }
            if (retFCount != 0 && (t0 == IL2CPP_TYPE_VALUETYPE || t0 == IL2CPP_TYPE_GENERICINST) &&
                (t1 == IL2CPP_TYPE_VALUETYPE || t1 == IL2CPP_TYPE_GENERICINST))
            {
                Il2CppClass* k0 = ctx->paramsMeta[0]->typeKlass;
                Il2CppClass* k1 = ctx->paramsMeta[1]->typeKlass;
                if (DetectAllFloatStructCount(k0) == retFCount && DetectAllFloatStructCount(k1) == retFCount)
                {
                    ctx->fastArg0Klass = k0;
                    ctx->fastArg1Klass = k1;
                    ctx->fastRetKlass = rk;
                    ctx->fastRetSize = static_cast<uint16_t>(retFCount * 4);
                    ctx->fastSig = (retFCount == 2) ? FastCallSig::Static_F2_F2_RetF2
                                                    : ((retFCount == 3) ? FastCallSig::Static_F3_F3_RetF3 : FastCallSig::Static_F4S_F4S_RetF4S);
                    ctx->fastFn = m->methodPointer;
                    return;
                }
            }
        }
        return;
    }

    // Instance RefObj methods
    if (pc == 0)
    {
        if (rt == IL2CPP_TYPE_VOID)
        {
            ctx->fastSig = FastCallSig::InstRef_Void_RetVoid;
            ctx->fastFn = m->methodPointer;
            return;
        }
        if (rt == IL2CPP_TYPE_I4)
        {
            ctx->fastSig = FastCallSig::InstRef_Void_RetI4;
            ctx->fastFn = m->methodPointer;
            return;
        }
        return;
    }
    if (pc == 1)
    {
        const Il2CppTypeEnum t0 = ctx->paramsMeta[0]->type->type;
        Il2CppClass* k0 = ctx->paramsMeta[0]->typeKlass;
        if (t0 == IL2CPP_TYPE_I4 && rt == IL2CPP_TYPE_VOID)
        {
            ctx->fastSig = FastCallSig::InstRef_I4_RetVoid;
            ctx->fastFn = m->methodPointer;
            return;
        }
        if (t0 == IL2CPP_TYPE_I4 && rt == IL2CPP_TYPE_I4)
        {
            ctx->fastSig = FastCallSig::InstRef_I4_RetI4;
            ctx->fastFn = m->methodPointer;
            return;
        }
        if (t0 == IL2CPP_TYPE_STRING && rt == IL2CPP_TYPE_I4)
        {
            ctx->fastSig = FastCallSig::InstRef_Str_RetI4;
            ctx->fastFn = m->methodPointer;
            return;
        }
        if (t0 == IL2CPP_TYPE_CLASS && k0 != nullptr && !MetadataUtil::IsDelegateClass(k0) &&
            k0 != MetadataUtil::GetXLuaBaseClass() && k0 != MetadataUtil::GetXLuaUserDataClass() &&
            k0 != MetadataUtil::GetXLuaTableClass() && k0 != MetadataUtil::GetXLuaFunctionClass())
        {
            if (rt == IL2CPP_TYPE_I4)
            {
                ctx->fastArg0Klass = k0;
                ctx->fastSig = FastCallSig::InstRef_Obj_RetI4;
                ctx->fastFn = m->methodPointer;
                return;
            }
            if (rt == IL2CPP_TYPE_VOID)
            {
                ctx->fastArg0Klass = k0;
                ctx->fastSig = FastCallSig::InstRef_Obj_RetVoid;
                ctx->fastFn = m->methodPointer;
                return;
            }
        }
        if (retFCount != 0 && (t0 == IL2CPP_TYPE_VALUETYPE || t0 == IL2CPP_TYPE_GENERICINST) && DetectAllFloatStructCount(k0) == retFCount)
        {
            ctx->fastArg0Klass = k0;
            ctx->fastRetKlass = rk;
            ctx->fastRetSize = static_cast<uint16_t>(retFCount * 4);
            ctx->fastSig = (retFCount == 2) ? FastCallSig::InstRef_F2_RetF2
                                            : ((retFCount == 3) ? FastCallSig::InstRef_F3_RetF3 : FastCallSig::InstRef_F4S_RetF4S);
            ctx->fastFn = m->methodPointer;
            return;
        }
        return;
    }
    if (pc == 2)
    {
        const Il2CppTypeEnum t0 = ctx->paramsMeta[0]->type->type;
        const Il2CppTypeEnum t1 = ctx->paramsMeta[1]->type->type;
        if (t0 == IL2CPP_TYPE_I4 && t1 == IL2CPP_TYPE_I4)
        {
            if (rt == IL2CPP_TYPE_I4)
            {
                ctx->fastSig = FastCallSig::InstRef_I4_I4_RetI4;
                ctx->fastFn = m->methodPointer;
                return;
            }
            if (rt == IL2CPP_TYPE_VOID)
            {
                ctx->fastSig = FastCallSig::InstRef_I4_I4_RetVoid;
                ctx->fastFn = m->methodPointer;
                return;
            }
        }
        if (t0 == IL2CPP_TYPE_STRING && t1 == IL2CPP_TYPE_I4 && rt == IL2CPP_TYPE_VOID)
        {
            ctx->fastSig = FastCallSig::InstRef_Str_I4_RetVoid;
            ctx->fastFn = m->methodPointer;
            return;
        }
    }
}

MethodMarshalCtx* MetaBinding::CreateMethodMarshalCtx(lua_State* L, const MethodInfo* method, bool isByVal, bool asExtension, bool forLuaCallback)
{
    // paramsMeta / retMeta / defaults / luaArity / invoker are shared per (MethodInfo*, asExtension).
    // Extension methods bound on their declaring static class have asExtension=false (receive all params including param 0),
    // while extension methods attached to target types' instance maps have asExtension=true (param 0 is `this`).
    const bool isExtensionMode = asExtension && MetadataUtil::IsExtensionMethod(method);
    auto& methodMap = isExtensionMode ? s_extMethodMarshalShared : s_methodMarshalShared;
    auto& sharedMap = forLuaCallback ? s_luaCallbackMarshalShared : methodMap;
    MethodMarshalShared* shared = nullptr;
    auto sharedIt = sharedMap.find(method);
    if (sharedIt != sharedMap.end())
    {
        shared = sharedIt->second;
    }
    else
    {
        shared = LuaMetadataAlloc::MallocAnyZeroed<MethodMarshalShared>();
        shared->isExtension = isExtensionMode;
        shared->lua2CsInvoker = MethodBridge::ResolveMethodInvoker(method);
        shared->defaults = nullptr;
        shared->retMeta = nullptr;
        shared->paramsMeta = nullptr;
        shared->luaArity = 0;
        shared->paramsParamIndex = -1;

        int32_t luaArity = 0;
        uint8_t outParamCount = 0;
        uint64_t outParamMask = 0;
        uint64_t byRefOutParamMask = 0;
        bool hasRefParam = false;
        if (method->parameters_count > 0)
        {
            shared->paramsMeta = LuaMetadataAlloc::CallocArray<const MarshalMetaInfo*>(method->parameters_count);
            for (int i = 0; i < method->parameters_count; i++)
            {
                const MarshalMetaInfo* meta = MarshalMeta::Create(L, method, i, forLuaCallback);
                shared->paramsMeta[i] = meta;
                // Extension: luaArity excludes CLR param 0 (this) — matches IMT argStart=2.
                // out: stackSlots == 0 (spec 03-BYREF §5 / 04-METHOD-OVERLOAD §3.3).
                const bool isOut = MetadataUtil::IsOutParameter(method, static_cast<uint8_t>(i));
                if (meta->type->byref)
                {
                    if (isOut)
                    {
                        if (i < 64)
                            outParamMask |= (1ULL << i);
                    }
                    else
                    {
                        hasRefParam = true;
                    }
                    if (!(shared->isExtension && i == 0) &&
                        (isOut || meta->marshalType != LuaMarshalType::OpaqueValue) &&
                        MetadataUtil::IsByRefOutputParameter(method, static_cast<uint8_t>(i)))
                    {
                        if (i < 64)
                            byRefOutParamMask |= (1ULL << i);
                    }
                }
                if (!shared->isExtension || i >= 1)
                {
                    luaArity += meta->stackSlots;
                    if (isOut)
                        outParamCount++;
                }
            }

            // params is always the last CLR parameter (C# rule). Attribute check once at Bind.
            const int lastParam = method->parameters_count - 1;
            if (MetadataUtil::MethodParameterHasParamArrayAttribute(method, lastParam))
                shared->paramsParamIndex = lastParam;
        }
        shared->luaArity = luaArity;
        shared->outParamCount = outParamCount;
        shared->outParamMask = outParamMask;
        shared->byRefOutParamMask = byRefOutParamMask;
        shared->hasRefParam = hasRefParam;

        // params expand cannot use specialized stubs (they assume a single array slot).
        if (shared->paramsParamIndex >= 0)
            shared->lua2CsInvoker = MethodBridge::SelectDefaultInvoker(method);

        // Trailing C# defaults → dense MethodDefaultArgs (Il2Cpp perf: no blob parse on call).
        // params T[] is always omitable (empty array); continue scanning defaults before it.
        if (method->parameters_count > 0)
        {
            const int paramStart = shared->isExtension ? 1 : 0;
            bool trailingHasDefault = false;
            for (int i = method->parameters_count - 1; i >= paramStart; --i)
            {
                if (MetadataUtil::MethodParameterHasParamArrayAttribute(method, i))
                    continue;
                if ((method->parameters[i]->attrs & PARAM_ATTRIBUTE_HAS_DEFAULT) == 0)
                    break;
                bool isExplicitNull = false;
                const Il2CppType* defaultType = nullptr;
                const char* data = il2cpp::vm::Method::GetParameterDefaultValue(method, i, &defaultType, &isExplicitNull);
                if (data == nullptr && !isExplicitNull)
                    break;
                trailingHasDefault = true;
                break;
            }

            if (trailingHasDefault)
            {
                void** tempValues = (void**)alloca(method->parameters_count * sizeof(void*));
                Il2CppObject** tempObjects = (Il2CppObject**)alloca(method->parameters_count * sizeof(Il2CppObject*));
                std::memset(tempValues, 0, method->parameters_count * sizeof(void*));
                std::memset(tempObjects, 0, method->parameters_count * sizeof(Il2CppObject*));

                int omitSlots = 0;
                int firstDefault = -1;
                bool anyObjectDefault = false;
                for (int i = method->parameters_count - 1; i >= paramStart; --i)
                {
                    if (MetadataUtil::MethodParameterHasParamArrayAttribute(method, i))
                    {
                        omitSlots += shared->paramsMeta[i]->stackSlots;
                        continue;
                    }

                    void* valueSlot = nullptr;
                    Il2CppObject* objectSlot = nullptr;
                    if (!TryMaterializeDefaultParam(method, i, shared->paramsMeta[i], &valueSlot, &objectSlot))
                        break;

                    firstDefault = i;
                    tempValues[i] = valueSlot;
                    tempObjects[i] = objectSlot;
                    const MarshalMetaInfo* pm = shared->paramsMeta[i];
                    if (pm->passByValue ||
                        (pm->type->byref && pm->typeKlass != nullptr &&
                         MetadataUtil::IsReferenceType(&pm->typeKlass->byval_arg)))
                        anyObjectDefault = true;
                    omitSlots += pm->stackSlots;
                }

                if (firstDefault >= 0)
                {
                    const uint8_t defaultCount = static_cast<uint8_t>(method->parameters_count - firstDefault);
                    void** valueSlots = LuaMetadataAlloc::CallocArray<void*>(defaultCount);
                    Il2CppObject** objectSlots = nullptr;
                    if (anyObjectDefault)
                        objectSlots = (Il2CppObject**)il2cpp::gc::GarbageCollector::AllocateFixed(defaultCount * sizeof(Il2CppObject*), nullptr);

                    for (uint8_t di = 0; di < defaultCount; ++di)
                    {
                        const int paramIndex = firstDefault + di;
                        valueSlots[di] = tempValues[paramIndex];
                        if (objectSlots != nullptr)
                            il2cpp::gc::WriteBarrier::GenericStore(&objectSlots[di], tempObjects[paramIndex]);
                    }

                    MethodDefaultArgs* defaults = LuaMetadataAlloc::MallocAnyZeroed<MethodDefaultArgs>();
                    defaults->minLuaArity = luaArity - omitSlots;
                    if (defaults->minLuaArity < 0)
                        defaults->minLuaArity = 0;
                    defaults->firstDefaultParamIndex = static_cast<uint8_t>(firstDefault);
                    defaults->defaultParamCount = defaultCount;
                    defaults->defaultValueSlots = valueSlots;
                    defaults->defaultObjectSlots = objectSlots;
                    shared->defaults = defaults;
                    shared->lua2CsInvoker = MethodBridge::SelectDefaultInvoker(method);
                }
            }
        }

        if (!MetadataUtil::IsVoidType(method->return_type))
            shared->retMeta = MarshalMeta::Create(L, method, -1, forLuaCallback);

        int outPushTotal = (shared->retMeta != nullptr) ? (shared->retMeta->stackSlots > 0 ? shared->retMeta->stackSlots : 1) : 0;
        for (int i = 0; i < method->parameters_count && i < 64; i++)
        {
            if ((shared->byRefOutParamMask & (1ULL << i)) != 0)
                outPushTotal += OutPushSlotCount(shared->paramsMeta[i]);
        }
        shared->outPushTotalSlots = static_cast<uint16_t>(outPushTotal);

        bool needsStackCursor = false;
        bool allDefault = true;
        for (int i = 0; i < method->parameters_count; i++)
        {
            const MarshalMetaInfo* meta = shared->paramsMeta[i];
            if (meta->marshalType != LuaMarshalType::Default || meta->stackSlots != 1 || meta->type->byref)
                allDefault = false;
            if (meta->marshalType == LuaMarshalType::Table || meta->marshalType == LuaMarshalType::UnpackedValues || meta->stackSlots != 1 || meta->type->byref)
            {
                needsStackCursor = true;
            }
        }
        if (shared->retMeta != nullptr)
        {
            if (shared->retMeta->marshalType != LuaMarshalType::Default || shared->retMeta->stackSlots != 1)
                allDefault = false;
            if (shared->retMeta->marshalType == LuaMarshalType::Table || shared->retMeta->marshalType == LuaMarshalType::UnpackedValues || shared->retMeta->stackSlots != 1)
                needsStackCursor = true;
        }
        shared->allDefaultMarshal = allDefault;
        if (needsStackCursor)
            shared->lua2CsInvoker = MethodBridge::SelectDefaultInvoker(method);

        sharedMap.insert({method, shared});
    }

    MethodMarshalCtx*& cachedCtx = isByVal ? shared->byValCtx : shared->byObjCtx;
    if (cachedCtx != nullptr)
        return cachedCtx;

    const bool isStatic = MetadataUtil::IsStaticMethod(method);
    FnResolveMethodThis resolveThis = shared->isExtension ? nullptr : InstanceTarget::GetResolveMethodThisFunc(method->klass, isStatic, isByVal);
    MethodMarshalCtx* ctx = LuaMetadataAlloc::MallocAnyZeroed<MethodMarshalCtx>();
    ctx->method = method;
    ctx->resolveThis = resolveThis;
    ctx->lua2CsInvoker = shared->lua2CsInvoker;
    ctx->paramsMeta = shared->paramsMeta;
    ctx->retMeta = shared->retMeta;
    ctx->luaArity = shared->luaArity;
    ctx->outParamCount = shared->outParamCount;
    ctx->outParamMask = shared->outParamMask;
    ctx->byRefOutParamMask = shared->byRefOutParamMask;
    ctx->outPushTotalSlots = shared->outPushTotalSlots;
    ctx->hasRefParam = shared->hasRefParam;
    ctx->defaults = shared->defaults;
    ctx->paramsParamIndex = shared->paramsParamIndex;
    if (shared->defaults != nullptr)
    {
        ctx->minLuaArity = shared->defaults->minLuaArity;
    }
    else if (shared->paramsParamIndex >= 0)
    {
        const MarshalMetaInfo* pmeta = shared->paramsMeta[shared->paramsParamIndex];
        const int slots = pmeta->stackSlots > 0 ? pmeta->stackSlots : 1;
        const int32_t m = shared->luaArity - slots;
        ctx->minLuaArity = m < 0 ? 0 : m;
    }
    else
    {
        ctx->minLuaArity = shared->luaArity;
    }
    ctx->byVal = isByVal;
    ctx->sealed = shared->isExtension ? true : MetadataUtil::IsMethodSealed(method, isByVal);
    ctx->isExtension = shared->isExtension;
    ctx->allDefaultMarshal = shared->allDefaultMarshal;
    PopulateFastCallSig(ctx, isStatic, isByVal);
    cachedCtx = ctx;
    return ctx;
}

struct GtapMethodCtx
{
    const TypeBinding* binding;
    bool isStatic;
    bool isByVal;
    const MethodMarshalCtx* fallbackMethod;
    const MethodGroups* fallbackGroups;
    size_t openCount;
    const MethodInfo** openMethods;
};

static bool TryPeekSystemTypeUserData(lua_State* L, int index, Il2CppClass** outKlass)
{
    ZLuaObjectUserData* ud = ObjectRegistry::TryGetUserData(L, index);
    if (ud == nullptr || ud->obj == nullptr)
        return false;
    if (il2cpp::vm::Object::IsInst(ud->obj, il2cpp_defaults.systemtype_class) == nullptr)
        return false;
    *outKlass = il2cpp::vm::Class::FromSystemType(reinterpret_cast<Il2CppReflectionType*>(ud->obj));
    return *outKlass != nullptr;
}

static bool TryReadSystemTypePrefix(lua_State* L, int argStart, int count, std::vector<const Il2CppType*>& typeArgs)
{
    typeArgs.clear();
    const int top = lua_gettop(L);
    if (argStart + count - 1 > top)
        return false;
    typeArgs.reserve((size_t)count);
    for (int i = 0; i < count; ++i)
    {
        Il2CppClass* klass = nullptr;
        if (!TryPeekSystemTypeUserData(L, argStart + i, &klass))
        {
            typeArgs.clear();
            return false;
        }
        typeArgs.push_back(&klass->byval_arg);
    }
    return true;
}

static const MethodMarshalCtx* FindBestMethod(lua_State* L, const TypeBinding* binding, const MethodGroups* groups, int argStart);
static int InternClosedMethod(lua_State* L, const MethodInfo* method, const TypeBinding* binding, bool isStatic, bool isByVal);

static int InvokeResolvedGtapMethod(lua_State* L, const MethodMarshalCtx* ctx, bool isStatic)
{
    if (ctx->isExtension)
        return InvokeExtensionMethodCore(L, ctx);
    void* target = isStatic ? nullptr : InstanceTarget::ResolveMethodTargetChecked(L, 1, ctx);
    if (isStatic && ZLUA_UNLIKELY(!ctx->method->klass->cctor_finished_or_no_cctor))
        il2cpp::vm::Runtime::ClassInit(ctx->method->klass);
    return MethodBridge::InvokeLua2Cs(L, target, isStatic ? 1 : 2, ctx);
}

static const MethodMarshalCtx* ResolveGtapMethod(lua_State* L, const MethodInfo* const* openMethods, size_t openCount, bool isStatic, bool isByVal, int argStart, int* prefixCount)
{
    *prefixCount = 0;
    if (openMethods == nullptr || openCount == 0)
        return nullptr;

    const int top = lua_gettop(L);

    struct PrefixBucket
    {
        int prefix;
        std::vector<const MethodMarshalCtx*> methods;
    };
    std::vector<PrefixBucket> buckets;

    for (size_t i = 0; i < openCount; ++i)
    {
        const MethodInfo* open = openMethods[i];
        if (open == nullptr)
            continue;
        const int n = MetadataUtil::GetMethodGenericParameterCount(open);
        if (n < 1)
            continue;

        std::vector<const Il2CppType*> typeArgs;
        if (!TryReadSystemTypePrefix(L, argStart, n, typeArgs))
            continue;
        if (!MetadataUtil::MethodGenericTypeArgsSatisfyConstraints(open, typeArgs.data(), (uint32_t)typeArgs.size()))
            continue;

        const MethodInfo* closedDef = open;
        const Il2CppGenericInst* methodInst = il2cpp::vm::MetadataCache::GetGenericInst(typeArgs.data(), (uint32_t)typeArgs.size());
        const MethodInfo* closed = nullptr;
        if (closedDef->is_inflated)
        {
            closed = il2cpp::metadata::GenericMethod::GetMethod(closedDef->genericMethod->methodDefinition, closedDef->genericMethod->context.class_inst, methodInst);
        }
        else
        {
            closed = il2cpp::metadata::GenericMethod::GetMethod(closedDef, nullptr, methodInst);
        }
        if (closed == nullptr)
            continue;

        const int valueArgStart = argStart + n;
        int valueArgCount = top - valueArgStart + 1;
        if (valueArgCount < 0)
            valueArgCount = 0;

        MethodMarshalCtx* closedCtx = MetaBinding::CreateMethodMarshalCtx(L, closed, isByVal, !isStatic && MetadataUtil::IsExtensionMethod(closed));
        const int minArity = GetMinLuaArity(closedCtx);
        const int maxArity = GetMaxLuaArity(closedCtx);
        if (valueArgCount < minArity || valueArgCount > maxArity)
            continue;

        PrefixBucket* bucket = nullptr;
        for (auto& b : buckets)
        {
            if (b.prefix == n)
            {
                bucket = &b;
                break;
            }
        }
        if (bucket == nullptr)
        {
            buckets.push_back(PrefixBucket{n, {}});
            bucket = &buckets.back();
        }
        bucket->methods.push_back(closedCtx);
    }

    if (buckets.empty())
        return nullptr;

    std::vector<std::pair<const MethodMarshalCtx*, int>> resolvedMatches;
    for (const auto& bucket : buckets)
    {
        const int valueArgStart = argStart + bucket.prefix;
        int valueArgCount = top - valueArgStart + 1;
        if (valueArgCount < 0)
            valueArgCount = 0;

        MethodOverloadResolutionResult res = MethodOverloadResolver::ResolveCandidates(
            L, bucket.methods.data(), bucket.methods.size(), valueArgStart, valueArgCount);
        if (res.kind == MethodOverloadResolutionKind::BestMatch && res.method != nullptr)
        {
            resolvedMatches.emplace_back(res.method, bucket.prefix);
        }
        else if (res.kind == MethodOverloadResolutionKind::Ambiguous)
        {
            std::string sigs;
            for (size_t k = 0; k < bucket.methods.size(); ++k)
            {
                if (k > 0) sigs += ", ";
                sigs += bucket.methods[k]->method->name;
                sigs += MetadataUtil::FormatParameterSignature(bucket.methods[k]->method);
            }
            LuaException::ThrowFormat("zlua: ambiguous generic method overload for %s: [%s]",
                openMethods[0] != nullptr ? openMethods[0]->name : "method", sigs.c_str());
        }
    }

    if (resolvedMatches.empty())
        return nullptr;
    if (resolvedMatches.size() > 1)
    {
        std::string sigs;
        for (size_t k = 0; k < resolvedMatches.size(); ++k)
        {
            if (k > 0) sigs += ", ";
            sigs += resolvedMatches[k].first->method->name;
            sigs += MetadataUtil::FormatParameterSignature(resolvedMatches[k].first->method);
        }
        LuaException::ThrowFormat("zlua: ambiguous generic method overload for %s: [%s]",
            openMethods[0] != nullptr ? openMethods[0]->name : "method", sigs.c_str());
    }

    *prefixCount = resolvedMatches[0].second;
    return resolvedMatches[0].first;
}

static bool TryInvokeGtap(lua_State* L, const MethodInfo* const* openMethods, size_t openCount, const TypeBinding* binding, bool isStatic, bool isByVal, int argStart, int* outNrets)
{
    int prefixCount = 0;
    const MethodMarshalCtx* ctx = ResolveGtapMethod(L, openMethods, openCount, isStatic, isByVal, argStart, &prefixCount);
    if (ctx == nullptr)
        return false;

    // Preserve the shared inflate/GTAP closure intern, but dispatch through its
    // native context. Matching's temporary vectors have already been destroyed.
    InternClosedMethod(L, ctx->method, binding, isStatic, isByVal);
    if (isStatic && argStart > 1)
    {
        for (int i = 1; i < argStart; ++i)
            lua_remove(L, 1);
    }
    const int removePos = isStatic ? 1 : 2;
    for (int i = 0; i < prefixCount; ++i)
        lua_remove(L, removePos);
    *outNrets = InvokeResolvedGtapMethod(L, ctx, isStatic);
    return true;
}

static bool StaticMethodFirstParamAcceptsTypeTable(const MethodMarshalCtx* ctx)
{
    if (ctx == nullptr || ctx->method == nullptr)
        return false;
    for (uint8_t i = 0; i < ctx->method->parameters_count; ++i)
    {
        if (MetadataUtil::IsOutParameter(ctx->method, i))
            continue;
        Il2CppClass* p0 = ctx->paramsMeta[i]->typeKlass;
        if (ctx->paramsParamIndex == static_cast<int8_t>(i) && p0 != nullptr && p0->element_class != nullptr)
            p0 = p0->element_class;
        return p0 == il2cpp_defaults.object_class || p0 == MetadataUtil::GetXLuaTableClass() || p0 == MetadataUtil::GetXLuaBaseClass();
    }
    return false;
}

static bool TryResolveStaticColonOverload(lua_State* L, const TypeBinding* binding, const MethodGroups* groups, int top, const MethodMarshalCtx** outCtx)
{
    *outCtx = nullptr;
    if (top < 1 || !lua_istable(L, 1))
        return false;
    Il2CppClass* tblKlass = TypeRegistry::TryGetClassFromTypeTable(L, 1);
    if (tblKlass == nullptr || (binding != nullptr && binding->klass != nullptr && !il2cpp::vm::Class::IsAssignableFrom(binding->klass, tblKlass)))
        return false;

    // Prefer a genuine dot-call overload whose first parameter accepts Type/object/LuaTable and is applicable.
    MethodOverloadResolutionResult dotRes = MethodOverloadResolver::Resolve(L, groups, 1, top);
    if (dotRes.kind == MethodOverloadResolutionKind::BestMatch &&
        StaticMethodFirstParamAcceptsTypeTable(dotRes.method) &&
        MethodOverloadResolver::IsApplicable(L, dotRes.method, 1, top))
    {
        return false;
    }

    MethodOverloadResolutionResult colonRes = MethodOverloadResolver::Resolve(L, groups, 2, top - 1);
    if (colonRes.kind == MethodOverloadResolutionKind::BestMatch &&
        MethodOverloadResolver::IsApplicable(L, colonRes.method, 2, top - 1))
    {
        *outCtx = colonRes.method;
        return true;
    }
    if (colonRes.kind == MethodOverloadResolutionKind::Ambiguous)
    {
        std::string typeName = MetadataUtil::GetSignatureTypeName(binding->klass);
        LuaException::ThrowFormat("zlua: ambiguous method found: %s.%s", typeName.c_str(), colonRes.method->method->name);
    }
    return false;
}

static int InvokeGtapThenFallback(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const TypeBinding* binding = (const TypeBinding*)lua_touserdata(L, lua_upvalueindex(kUpvalueIndexBinding));
    const GtapMethodCtx* gtap = (const GtapMethodCtx*)lua_touserdata(L, lua_upvalueindex(kUpvalueIndexGroupsOrCtx));
    IL2CPP_ASSERT(gtap != nullptr);

    int nrets = 0;
    const int baseArgStart = gtap->isStatic ? 1 : 2;
    if (TryInvokeGtap(L, gtap->openMethods, gtap->openCount, binding, gtap->isStatic, gtap->isByVal, baseArgStart, &nrets))
        return nrets;

    if (gtap->isStatic && ShouldSkipStaticColonSelf(L, binding != nullptr ? binding->klass : nullptr, nullptr))
    {
        if (TryInvokeGtap(L, gtap->openMethods, gtap->openCount, binding, gtap->isStatic, gtap->isByVal, 2, &nrets))
            return nrets;
    }

    if (gtap->fallbackGroups != nullptr)
    {
        if (gtap->isStatic)
        {
            const MethodMarshalCtx* colonCtx = nullptr;
            if (TryResolveStaticColonOverload(L, binding, gtap->fallbackGroups, lua_gettop(L), &colonCtx))
                return MethodBridge::InvokeLua2CsChecked(L, nullptr, 2, colonCtx);
        }
        const MethodMarshalCtx* fallback = FindBestMethod(L, binding, gtap->fallbackGroups, baseArgStart);
        if (fallback != nullptr)
            return InvokeResolvedGtapMethod(L, fallback, gtap->isStatic);
    }
    else if (gtap->fallbackMethod != nullptr)
    {
        if (gtap->isStatic && ShouldSkipStaticColonSelf(L, binding != nullptr ? binding->klass : gtap->fallbackMethod->method->klass, gtap->fallbackMethod))
            return MethodBridge::InvokeLua2CsStaticAt(L, 2, gtap->fallbackMethod);
        return InvokeResolvedGtapMethod(L, gtap->fallbackMethod, gtap->isStatic);
    }

    const char* methodName = (gtap->openCount > 0 && gtap->openMethods[0] != nullptr) ? gtap->openMethods[0]->name : "?";
    LuaException::ThrowFormat("zlua: cannot invoke open generic method %s without System.Type GTAP prefix "
                              "(use zlua.inflate, or pass zlua.typeof(...) prefixes)",
                              methodName);
    return 0;
    ZLUA_TRY_END(L)
}

static int InvokeMethodDirectGeneric(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const TypeBinding* binding = (const TypeBinding*)lua_touserdata(L, lua_upvalueindex(kUpvalueIndexBinding));
    const MethodMarshalCtx* ctx = (const MethodMarshalCtx*)lua_touserdata(L, lua_upvalueindex(kUpvalueIndexGroupsOrCtx));
    IL2CPP_ASSERT(ctx != nullptr && ctx->method != nullptr);

    const MethodInfo* openMethods[1] = {ctx->method};
    const bool isStatic = !ctx->isExtension && MetadataUtil::IsStaticMethod(ctx->method);
    const int baseArgStart = isStatic ? 1 : 2;
    int nrets = 0;
    if (TryInvokeGtap(L, openMethods, 1, binding, isStatic, ctx->byVal, baseArgStart, &nrets))
        return nrets;

    if (isStatic && ShouldSkipStaticColonSelf(L, binding != nullptr ? binding->klass : ctx->method->klass, nullptr))
    {
        if (TryInvokeGtap(L, openMethods, 1, binding, isStatic, ctx->byVal, 2, &nrets))
            return nrets;
    }

    LuaException::ThrowFormat("zlua: cannot invoke open generic method %s without System.Type GTAP prefix "
                              "(use zlua.inflate, or pass zlua.typeof(...) prefixes)",
                              ctx->method->name);
    return 0;
    ZLUA_TRY_END(L)
}

static int CreateGtapWrapperClosureRef(lua_State* L, const TypeBinding* binding, const std::vector<const MethodInfo*>& openMethods, int fallbackClosureRef, bool isStatic,
                                       bool isByVal)
{
    IL2CPP_ASSERT(!openMethods.empty());
    GtapMethodCtx* gtap = LuaMetadataAlloc::MallocAnyZeroed<GtapMethodCtx>();
    gtap->binding = binding;
    gtap->isStatic = isStatic;
    gtap->isByVal = isByVal;
    if (fallbackClosureRef != LUA_NOREF)
    {
        // Extract the existing non-generic dispatch metadata once at binding.
        LuaUtil::PushRef(L, fallbackClosureRef);
        lua_getupvalue(L, -1, kUpvalueIndexClosureKind);
        const ClosureKind kind = static_cast<ClosureKind>(static_cast<int>(lua_tonumber(L, -1)));
        lua_pop(L, 1);
        lua_getupvalue(L, -1, kUpvalueIndexGroupsOrCtx);
        if (kind == ClosureKind::Direct)
        {
            gtap->fallbackMethod = static_cast<const MethodMarshalCtx*>(lua_touserdata(L, -1));
        }
        else if (kind == ClosureKind::Indirect)
        {
            gtap->fallbackGroups = static_cast<const MethodGroups*>(lua_touserdata(L, -1));
        }
        else if (kind == ClosureKind::Gtap)
        {
            const GtapMethodCtx* prevGtap = static_cast<const GtapMethodCtx*>(lua_touserdata(L, -1));
            if (prevGtap != nullptr)
            {
                gtap->fallbackMethod = prevGtap->fallbackMethod;
                gtap->fallbackGroups = prevGtap->fallbackGroups;
            }
        }
        lua_pop(L, 2);
    }
    gtap->openCount = openMethods.size();
    gtap->openMethods = LuaMetadataAlloc::CallocArray<const MethodInfo*>(openMethods.size());
    for (size_t i = 0; i < openMethods.size(); ++i)
        gtap->openMethods[i] = openMethods[i];

    lua_pushnumber(L, (lua_Number)(int)ClosureKind::Gtap);
    lua_pushlightuserdata(L, (void*)binding);
    lua_pushlightuserdata(L, gtap);
    lua_pushcclosure(L, InvokeGtapThenFallback, 3);
    return LuaUtil::ToLuaRef(L);
}

int MetaBinding::InternClosedGenericMethod(lua_State* L, const MethodInfo* openMethod, const TypeBinding* binding, bool isStatic, bool isByVal, const Il2CppType* const* typeArgs,
                                           uint32_t typeArgCount)
{
    IL2CPP_ASSERT(openMethod != nullptr && binding != nullptr && typeArgs != nullptr && typeArgCount > 0);

    const MethodInfo* method = openMethod;
    const Il2CppGenericInst* methodInst = il2cpp::vm::MetadataCache::GetGenericInst(typeArgs, typeArgCount);
    if (method->is_inflated)
    {
        method = il2cpp::metadata::GenericMethod::GetMethod(method->genericMethod->methodDefinition, method->genericMethod->context.class_inst, methodInst);
    }
    else
    {
        method = il2cpp::metadata::GenericMethod::GetMethod(method, nullptr, methodInst);
    }
    if (method == nullptr)
        LuaException::Throw("zlua.inflate MakeGenericMethod failed: could not construct closed method");

    return InternClosedMethod(L, method, binding, isStatic, isByVal);
}

static int InternClosedMethod(lua_State* L, const MethodInfo* method, const TypeBinding* binding, bool isStatic, bool isByVal)
{
    // Intern key includes isStatic/isByVal via separate NameMetaMaps (static / byobj / byval).
    std::string methodSignature = MetadataUtil::CreateMethodNameWithParametersAndGenericArguments(method);
    NameMetaMap& nmm = isStatic ? binding->staticMap : (isByVal ? binding->byvalInstanceMap : binding->byobjInstanceMap);
    auto it = nmm.find(methodSignature.c_str());
    if (it != nmm.end())
        return it->second.closureRef;

    int closureRef = MetaBinding::CreateDirectMethodClosureRef(L, method, binding, isStatic, isByVal);
    MetaInfo newMeta = {};
    newMeta.kind = MetaKind::Method;
    newMeta.closureRef = closureRef;
    const char* key = CopyRuntimeAliasKey(methodSignature);
    nmm.insert({key, newMeta});
    return closureRef;
}

/// §3.7 key without method-generic angle brackets (align with Mono / inflate open keys).
static std::string BuildMethodSignatureKey(const MethodInfo* method, bool stripExtensionThis = true)
{
    std::string name = method->name;
    name += '(';
    const int paramStart = (stripExtensionThis && MetadataUtil::IsExtensionMethod(method)) ? 1 : 0;
    bool first = true;
    for (int i = paramStart; i < method->parameters_count; i++)
    {
        if (!first)
            name += ',';
        first = false;
        MetadataUtil::AppendLuaFullName(method->parameters[i], name);
    }
    name += ')';
    return name;
}

static bool ShouldSkipSignatureResolve(const MethodInfo* method)
{
    if (method == nullptr)
        return true;
    if (MetadataUtil::IsCtorOrCCtor(method))
        return true;
    const char* n = method->name;
    if (std::strncmp(n, "get_", 4) == 0 || std::strncmp(n, "set_", 4) == 0)
        return true;
    return false;
}

static const MethodInfo* FindDeclaredMethodBySignatureKey(Il2CppClass* klass, const char* signatureKey, bool isStatic)
{
    MetadataUtil::EnsureMethods(klass);
    for (uint16_t i = 0; i < klass->method_count; ++i)
    {
        const MethodInfo* method = klass->methods[i];
        if (!MetadataUtil::IsPublicMethod(method))
            continue;
        if (ShouldSkipSignatureResolve(method))
            continue;
        if (MetadataUtil::IsStaticMethod(method) != isStatic)
            continue;
        if (BuildMethodSignatureKey(method, !isStatic) == signatureKey)
            return method;
    }
    return nullptr;
}

static const MethodInfo* FindMethodBySignatureKey(Il2CppClass* ownerKlass, const char* signatureKey, bool isStatic)
{
    IL2CPP_ASSERT(ownerKlass != nullptr && signatureKey != nullptr);
    for (Il2CppClass* walk = ownerKlass; walk != nullptr; walk = walk->parent)
    {
        if (walk == il2cpp_defaults.object_class || walk == il2cpp_defaults.value_type_class || walk == il2cpp_defaults.enum_class)
            break;

        const MethodInfo* found = FindDeclaredMethodBySignatureKey(walk, signatureKey, isStatic);
        if (found != nullptr)
            return found;
    }

    if (!isStatic && il2cpp::vm::Class::IsInterface(ownerKlass))
    {
        // Walk inherited interfaces (e.g. IList<T> -> IEnumerable<T> -> IEnumerable) and prefer the most-derived declaring interface.
        std::vector<Il2CppClass*> queue;
        std::unordered_set<Il2CppClass*> visited;
        visited.insert(ownerKlass);
        queue.push_back(ownerKlass);

        const MethodInfo* bestMethod = nullptr;
        for (size_t qi = 0; qi < queue.size(); ++qi)
        {
            Il2CppClass* cur = queue[qi];
            void* iter = nullptr;
            while (Il2CppClass* iface = il2cpp::vm::Class::GetInterfaces(cur, &iter))
            {
                if (!visited.insert(iface).second)
                    continue;
                queue.push_back(iface);
                const MethodInfo* cand = FindDeclaredMethodBySignatureKey(iface, signatureKey, false);
                if (cand != nullptr)
                {
                    if (bestMethod == nullptr ||
                        (il2cpp::vm::Class::IsAssignableFrom(bestMethod->klass, cand->klass) &&
                         !il2cpp::vm::Class::IsAssignableFrom(cand->klass, bestMethod->klass)))
                    {
                        bestMethod = cand;
                    }
                }
            }
        }
        return bestMethod;
    }
    return nullptr;
}

int MetaBinding::TryResolveSignatureMethodAndPush(lua_State* L, TypeBinding* binding, const char* signatureKey, bool isStatic, bool isByVal)
{
    IL2CPP_ASSERT(binding != nullptr);
    if (signatureKey == nullptr || signatureKey[0] == '\0' || std::strchr(signatureKey, '(') == nullptr)
        return 0;

    NameMetaMap& map = isStatic ? binding->staticMap : (isByVal ? binding->byvalInstanceMap : binding->byobjInstanceMap);
    auto it = map.find(signatureKey);
    if (it != map.end() && it->second.kind == MetaKind::Method)
    {
        return LuaUtil::PushRef(L, it->second.closureRef);
    }

    const MethodInfo* method = FindMethodBySignatureKey(binding->klass, signatureKey, isStatic);
    if (method == nullptr)
        return 0;

    const int closureRef = CreateDirectMethodClosureRef(L, method, binding, isStatic, isByVal);
    MetaInfo newMeta = {};
    newMeta.kind = MetaKind::Method;
    newMeta.closureRef = closureRef;
    map[CopyRuntimeAliasKey(std::string(signatureKey))] = newMeta;

#if ZLUA_FAST_METATABLE
    LuaUtil::PushRef(L, closureRef);
    const int closureStackIndex = lua_gettop(L);
    FastMetatable::RawSetMethodOnIndexTable(L, binding->klass, isStatic, isByVal, signatureKey, closureStackIndex);
    // leave closure on stack for caller
#else
    return LuaUtil::PushRef(L, closureRef);
#endif
    return 1;
}

int MetaBinding::CreateDirectMethodClosureRef(lua_State* L, const MethodInfo* method, const TypeBinding* binding, bool isStatic, bool isByVal)
{
    MethodMarshalCtx* ctx = CreateMethodMarshalCtx(L, method, isByVal, !isStatic && MetadataUtil::IsExtensionMethod(method));
    lua_pushnumber(L, (lua_Number)(int)(method->is_generic ? ClosureKind::DirectGeneric : ClosureKind::Direct));
    lua_pushlightuserdata(L, (void*)binding);
    lua_pushlightuserdata(L, ctx);
    lua_CFunction dispatchFunc;
    if (method->is_generic)
        dispatchFunc = InvokeMethodDirectGeneric;
    else if (ctx->isExtension)
        dispatchFunc = InvokeExtensionMethodDirect;
    else if (isStatic)
#if ZLUA_FAST_METATABLE && defined(ZLUA_FASTMT_V3)
        dispatchFunc = zlua_fast_call_static;
#else
        dispatchFunc = InvokeStaticMethodDirect;
#endif
    else
#if ZLUA_FAST_METATABLE && defined(ZLUA_FASTMT_V3)
        dispatchFunc = zlua_fast_call_instance;
#else
        dispatchFunc = InvokeInstanceMethodDirect;
#endif
    lua_pushcclosure(L, dispatchFunc, 3);
    return LuaUtil::ToLuaRef(L);
}

bool MetaBinding::IsDirectMethodClosure(lua_State* L, int closureStackIndex)
{
    lua_getupvalue(L, closureStackIndex, kUpvalueIndexClosureKind);
    ClosureKind kind = (ClosureKind)(int)lua_tonumber(L, -1);
    lua_pop(L, 1);
    return kind == ClosureKind::Direct || kind == ClosureKind::DirectGeneric;
}

const MethodMarshalCtx* MetaBinding::GetMethodMarshalCtxFromClosure(lua_State* L, int closureStackIndex)
{
    lua_getupvalue(L, closureStackIndex, kUpvalueIndexGroupsOrCtx);
    MethodMarshalCtx* ctx = (MethodMarshalCtx*)lua_touserdata(L, -1);
    lua_pop(L, 1);
    return ctx;
}

const TypeBinding* MetaBinding::GetTypeBindingFromClosure(lua_State* L, int closureStackIndex)
{
    lua_getupvalue(L, closureStackIndex, kUpvalueIndexBinding);
    TypeBinding* binding = (TypeBinding*)lua_touserdata(L, -1);
    lua_pop(L, 1);
    return binding;
}

static const char* PeekAnyMethodName(const MethodGroups* groups)
{
    for (size_t i = 0; i <= kMaxSmallArgCount; ++i)
    {
        const MethodGroup* group = groups->smallArgCountMethodGroups[i];
        if (group != nullptr && group->methodCount > 0 && group->methods[0] != nullptr && group->methods[0]->method != nullptr)
            return group->methods[0]->method->name;
    }
    if (groups->largeArgCountMethodCount > 0 && groups->largeArgCountMethods[0] != nullptr && groups->largeArgCountMethods[0]->method != nullptr)
        return groups->largeArgCountMethods[0]->method->name;
    return nullptr;
}

static const MethodMarshalCtx* FindBestMethod(lua_State* L, const TypeBinding* binding, const MethodGroups* groups, int argStart)
{
    MethodOverloadResolutionResult result = MethodOverloadResolver::Resolve(L, groups, argStart, lua_gettop(L) - argStart + 1);
    if (result.kind == MethodOverloadResolutionKind::None)
    {
        std::string typeName = MetadataUtil::GetSignatureTypeName(binding->klass);
        const char* methodName = PeekAnyMethodName(groups);
        if (methodName != nullptr)
            LuaException::ThrowFormat("zlua: no matching overload of %s.%s", typeName.c_str(), methodName);
        LuaException::ThrowFormat("zlua: no matching overload for type: %s", typeName.c_str());
    }
    if (result.kind == MethodOverloadResolutionKind::Ambiguous)
    {
        IL2CPP_ASSERT(result.method != nullptr && result.method->method != nullptr);
        std::string typeName = MetadataUtil::GetSignatureTypeName(binding->klass);
        LuaException::ThrowFormat("zlua: ambiguous method found: %s.%s", typeName.c_str(), result.method->method->name);
    }
    const MethodMarshalCtx* ctx = result.method;
    IL2CPP_ASSERT(ctx != nullptr);
    return ctx;
}

static int InvokeStaticMethodDispatch(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const TypeBinding* binding = (const TypeBinding*)lua_touserdata(L, lua_upvalueindex(kUpvalueIndexBinding));
    const MethodGroups* groups = (const MethodGroups*)lua_touserdata(L, lua_upvalueindex(kUpvalueIndexGroupsOrCtx));
    const int top = lua_gettop(L);
    const MethodMarshalCtx* colonCtx = nullptr;
    if (ZLUA_UNLIKELY(TryResolveStaticColonOverload(L, binding, groups, top, &colonCtx)))
        return MethodBridge::InvokeLua2CsChecked(L, nullptr, 2, colonCtx);
    const int argStart = 1;
    const MethodMarshalCtx* ctx = FindBestMethod(L, binding, groups, argStart);

    return MethodBridge::InvokeLua2CsChecked(L, nullptr, argStart, ctx);
    ZLUA_TRY_END(L);
}

static int InvokeInstanceMethodDispatch(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const TypeBinding* binding = (const TypeBinding*)lua_touserdata(L, lua_upvalueindex(kUpvalueIndexBinding));
    const MethodGroups* groups = (const MethodGroups*)lua_touserdata(L, lua_upvalueindex(kUpvalueIndexGroupsOrCtx));
    const int argStart = 2;
    const MethodMarshalCtx* ctx = FindBestMethod(L, binding, groups, argStart);

    if (ctx->isExtension)
        return InvokeExtensionMethodCore(L, ctx);

    void* target = InstanceTarget::ResolveMethodTargetChecked(L, 1, ctx);
    return MethodBridge::InvokeLua2CsChecked(L, target, argStart, ctx);
    ZLUA_TRY_END(L);
}

static void CollectBindableMethods(Il2CppClass* klass, bool includeNonPublic, std::vector<const MethodInfo*>& ctorMethods, std::vector<const MethodInfo*>& staticMethods,
                                   std::vector<const MethodInfo*>& instanceMethods, std::unordered_set<uint32_t>& virtualSlotsSeen)
{
    MetadataUtil::EnsureMethods(klass);
    for (uint16_t i = 0; i < klass->method_count; ++i)
    {
        const MethodInfo* method = klass->methods[i];
        if (!includeNonPublic && !MetadataUtil::IsPublicMethod(method))
            continue;
        if (MetadataUtil::IsCCtor(method))
        {
            continue;
        }
        if (MetadataUtil::IsCtor(method))
        {
            ctorMethods.push_back(method);
            continue;
        }
        if (MetadataUtil::IsStaticMethod(method))
        {
            staticMethods.push_back(method);
        }
        else
        {
            if (method->slot != kInvalidIl2CppMethodSlot)
            {
                if (virtualSlotsSeen.find(method->slot) != virtualSlotsSeen.end())
                    continue;
                instanceMethods.push_back(method);
                virtualSlotsSeen.insert(method->slot);
            }
            else
            {
                instanceMethods.push_back(method);
            }
        }
    }
}

static bool IsPublicField(const FieldInfo* field)
{
    return (il2cpp::vm::Field::GetFlags(const_cast<FieldInfo*>(field)) & FIELD_ATTRIBUTE_FIELD_ACCESS_MASK) == FIELD_ATTRIBUTE_PUBLIC;
}

static void SetupFieldAddressOrInstanceOffset(FieldMarshalCtx& ctx, const FieldInfo* field, bool isStatic)
{
    if (isStatic)
    {
        il2cpp::vm::Class::Init(field->parent);
        ctx.staticAddress = field->parent->static_fields != nullptr
                                ? ((uint8_t*)field->parent->static_fields + field->offset)
                                : nullptr;
    }
    else
    {
        ctx.instanceOffsetIncludingHeader = field->offset;
    }
}

static void RegisterFields(lua_State* L, Il2CppClass* klass, bool includeNonPublic, NameMetaMap& instanceMap, NameMetaMap& staticMap)
{
    MetadataUtil::EnsureFields(klass);
    for (uint16_t i = 0; i < klass->field_count; ++i)
    {
        FieldInfo* field = klass->fields + i;
        if (!includeNonPublic && !IsPublicField(field))
            continue;
        const bool isStatic = !il2cpp::vm::Field::IsInstance(field);
        NameMetaMap& map = isStatic ? staticMap : instanceMap;
        if (isStatic && !il2cpp::vm::Field::IsNormalStatic(field))
            continue;
        if (map.find(field->name) != map.end())
            continue;

        MetaInfo info = {};
        info.kind = MetaKind::Field;
        FieldMarshalCtx* ctx = LuaMetadataAlloc::MallocAnyZeroed<FieldMarshalCtx>();
        ctx->field = field;
        ctx->isReadOnly = (il2cpp::vm::Field::GetFlags(field) & FIELD_ATTRIBUTE_INIT_ONLY) != 0;
        ctx->meta = MarshalMeta::Create(L, field);
        SetupFieldAddressOrInstanceOffset(*ctx, field, isStatic);
        info.field = ctx;
        map[field->name] = info;
    }
}

static void RegisterProperties(lua_State* L, Il2CppClass* klass, bool includeNonPublic, NameMetaMap& instanceMap, NameMetaMap& staticMap)
{
    // Tuanjie: klass->properties is PropertyInfo**; use GetProperties (SetupProperties + walk).
    void* propertyIter = nullptr;
    while (const PropertyInfo* property = il2cpp::vm::Class::GetProperties(klass, &propertyIter))
    {
        if ((!includeNonPublic && !MetadataUtil::IsPublicProperty(property)) || !MetadataUtil::IsZeroParameterProperty(property))
            continue;

        const bool isStatic = MetadataUtil::IsStaticProperty(property);
        NameMetaMap& map = isStatic ? staticMap : instanceMap;
        auto existing = map.find(property->name);
        if (existing != map.end())
        {
            if (includeNonPublic && existing->second.kind == MetaKind::Property &&
                existing->second.property != nullptr && existing->second.property->property == property)
            {
                PropertyMarshalCtx* pmCtx = existing->second.property;
                PropertyAccessor accessor = PropertyBridge::ResolvePropertyAccessor(property, isStatic, pmCtx->meta);
                if (pmCtx->getter == nullptr && property->get != nullptr)
                {
                    pmCtx->getter = accessor.getter;
                    pmCtx->getterSealed = MetadataUtil::IsMethodSealed(property->get, /*byVal*/ false);
                }
                if (pmCtx->setter == nullptr && property->set != nullptr)
                {
                    pmCtx->setter = accessor.setter;
                    pmCtx->setterSealed = MetadataUtil::IsMethodSealed(property->set, /*byVal*/ false);
                }
            }
            continue;
        }

        MetaInfo info = {};
        info.kind = MetaKind::Property;

        PropertyMarshalCtx* pmCtx = LuaMetadataAlloc::MallocAnyZeroed<PropertyMarshalCtx>();
        pmCtx->property = property;
        const Il2CppType* type = MetadataUtil::GetPropertyReturnType(property);
        pmCtx->valueTypeKlass = il2cpp::vm::Class::FromIl2CppType(type, true);
        pmCtx->meta = MarshalMeta::Create(L, property);

        PropertyAccessor accessor = PropertyBridge::ResolvePropertyAccessor(property, isStatic, pmCtx->meta);

        if (property->get != nullptr && (includeNonPublic || MetadataUtil::IsPublicMethod(property->get)))
        {
            pmCtx->getter = accessor.getter;
            pmCtx->getterSealed = MetadataUtil::IsMethodSealed(property->get, /*byVal*/ false);
        }
        else
        {
            pmCtx->getter = nullptr;
            pmCtx->getterSealed = true;
        }
        if (property->set != nullptr && (includeNonPublic || MetadataUtil::IsPublicMethod(property->set)))
        {
            pmCtx->setter = accessor.setter;
            pmCtx->setterSealed = MetadataUtil::IsMethodSealed(property->set, /*byVal*/ false);
        }
        else
        {
            pmCtx->setter = nullptr;
            pmCtx->setterSealed = true;
        }
        info.property = pmCtx;
        map[property->name] = info;
    }
}

static MethodGroups* CreateMethodGroups(lua_State* L, const std::vector<const MethodInfo*>& methods, bool isStatic, bool isByVal)
{
    IL2CPP_ASSERT(methods.size() > 1);

    std::vector<const MethodMarshalCtx*> methodGroups[kMaxSmallArgCount + 1];
    std::vector<const MethodMarshalCtx*> largeArgCountMethods;

    for (const MethodInfo* method : methods)
    {
        const MethodMarshalCtx* ctx = MetaBinding::CreateMethodMarshalCtx(L, method, isByVal, !isStatic && MetadataUtil::IsExtensionMethod(method));
        const bool hasParams = HasParamsArray(ctx);
        // params: register into all small buckets + large (unbounded expand).
        // outParamCount: also register into buckets up to luaArity + outParamCount for trailing xLua out placeholders.
        const int32_t fullArity = ctx->luaArity + static_cast<int32_t>(ctx->outParamCount);
        const int32_t maxArity = hasParams ? static_cast<int32_t>(kMaxSmallArgCount) : fullArity;
        for (int32_t arity = GetMinLuaArity(ctx); arity <= maxArity; ++arity)
        {
            if (arity <= static_cast<int32_t>(kMaxSmallArgCount))
                methodGroups[arity].push_back(ctx);
        }
        if (hasParams || fullArity > static_cast<int32_t>(kMaxSmallArgCount))
            largeArgCountMethods.push_back(ctx);
    }

    size_t methodGroupCount = 0;
    size_t totalPtrCount = largeArgCountMethods.size();
    for (size_t i = 0; i <= kMaxSmallArgCount; i++)
    {
        if (!methodGroups[i].empty())
        {
            methodGroupCount++;
            totalPtrCount += methodGroups[i].size();
        }
    }

    // Single allocation: MethodGroups header + MethodGroup structs + all MethodMarshalCtx* arrays.
    const size_t blockSize = sizeof(MethodGroups) + methodGroupCount * sizeof(MethodGroup) + totalPtrCount * sizeof(const MethodMarshalCtx*);
    uint8_t* block = static_cast<uint8_t*>(LuaMetadataAlloc::MallocZeroed(blockSize));
    MethodGroups* groups = reinterpret_cast<MethodGroups*>(block);
    uint8_t* cursor = block + sizeof(MethodGroups);

    for (size_t i = 0; i <= kMaxSmallArgCount; i++)
    {
        std::vector<const MethodMarshalCtx*>& group = methodGroups[i];
        if (group.empty())
        {
            groups->smallArgCountMethodGroups[i] = nullptr;
            continue;
        }

        MethodGroup* mg = reinterpret_cast<MethodGroup*>(cursor);
        cursor += sizeof(MethodGroup);
        const MethodMarshalCtx** methodsArr = reinterpret_cast<const MethodMarshalCtx**>(cursor);
        cursor += group.size() * sizeof(const MethodMarshalCtx*);
        for (size_t j = 0; j < group.size(); j++)
            methodsArr[j] = group[j];
        mg->methods = methodsArr;
        mg->methodCount = group.size();
        mg->fastNumMethod = nullptr;
        mg->fastStrMethod = nullptr;
        mg->fastBoolMethod = nullptr;

        // Populate O(1) 1-arg fast dispatch when strictly unambiguous across the entire bucket.
        if (i == 1 && group.size() > 1)
        {
            const MethodMarshalCtx* numCand = nullptr;
            const MethodMarshalCtx* strCand = nullptr;
            const MethodMarshalCtx* boolCand = nullptr;
            int numCount = 0;
            int strCount = 0;
            int boolCount = 0;
            bool blockedAll = false;

            for (size_t j = 0; j < group.size(); ++j)
            {
                const MethodMarshalCtx* c = group[j];
                if (c->isExtension || HasParamsArray(c) || HasOptionalDefaults(c) || c->outParamCount > 0 || c->method->parameters_count != 1 || c->paramsMeta == nullptr)
                {
                    blockedAll = true;
                    break;
                }
                const MarshalMetaInfo* pm = c->paramsMeta[0];
                if (pm == nullptr || pm->marshalType != LuaMarshalType::Default || pm->stackSlots != 1 || pm->type->byref || MetadataUtil::IsOutParameter(c->method, 0))
                {
                    blockedAll = true;
                    break;
                }
                const Il2CppTypeEnum te = pm->type->type;
                if (te == IL2CPP_TYPE_OBJECT)
                {
                    // System.Object accepts numbers, strings, and booleans; disallow fast shortcuts.
                    blockedAll = true;
                    break;
                }
                if (te == IL2CPP_TYPE_BOOLEAN)
                {
                    boolCand = c;
                    ++boolCount;
                }
                else if (te == IL2CPP_TYPE_STRING)
                {
                    strCand = c;
                    ++strCount;
                }
                else if (te == IL2CPP_TYPE_CHAR || te == IL2CPP_TYPE_I1 || te == IL2CPP_TYPE_U1 || te == IL2CPP_TYPE_I2 || te == IL2CPP_TYPE_U2 ||
                         te == IL2CPP_TYPE_I4 || te == IL2CPP_TYPE_U4 || te == IL2CPP_TYPE_I8 || te == IL2CPP_TYPE_U8 || te == IL2CPP_TYPE_R4 ||
                         te == IL2CPP_TYPE_R8 || te == IL2CPP_TYPE_I || te == IL2CPP_TYPE_U)
                {
                    numCand = c;
                    ++numCount;
                }
                else if (te == IL2CPP_TYPE_SZARRAY && pm->typeKlass == MetadataUtil::GetByteArrayClass())
                {
                    strCand = c;
                    ++strCount;
                }
                else if (pm->typeKlass != nullptr && (pm->typeKlass->enumtype || MetadataUtil::IsSystemDecimalClass(pm->typeKlass)))
                {
                    numCand = c;
                    ++numCount;
                }
                else if (pm->typeKlass != nullptr && pm->typeKlass->nullabletype)
                {
                    // Nullable<T> may accept numbers/booleans/etc. -> be conservative.
                    blockedAll = true;
                    break;
                }
                else if (pm->typeKlass == MetadataUtil::GetXLuaBaseClass())
                {
                    blockedAll = true;
                    break;
                }
                else if (te == IL2CPP_TYPE_CLASS || te == IL2CPP_TYPE_GENERICINST || te == IL2CPP_TYPE_VALUETYPE)
                {
                    // Could be IConvertible/IComparable/ValueType interface accepting boxed primitives.
                    if (pm->typeKlass != nullptr && (il2cpp::vm::Class::IsInterface(pm->typeKlass) || pm->typeKlass == il2cpp_defaults.enum_class ||
                                                     pm->typeKlass == il2cpp_defaults.value_type_class))
                    {
                        blockedAll = true;
                        break;
                    }
                }
            }

            if (!blockedAll)
            {
                if (numCount == 1)
                    mg->fastNumMethod = numCand;
                if (strCount == 1)
                    mg->fastStrMethod = strCand;
                if (boolCount == 1)
                    mg->fastBoolMethod = boolCand;
            }
        }

        groups->smallArgCountMethodGroups[i] = mg;
    }

    if (!largeArgCountMethods.empty())
    {
        const MethodMarshalCtx** methodsArr = reinterpret_cast<const MethodMarshalCtx**>(cursor);
        cursor += largeArgCountMethods.size() * sizeof(const MethodMarshalCtx*);
        for (size_t j = 0; j < largeArgCountMethods.size(); j++)
            methodsArr[j] = largeArgCountMethods[j];
        groups->largeArgCountMethods = methodsArr;
        groups->largeArgCountMethodCount = largeArgCountMethods.size();
    }

    IL2CPP_ASSERT(static_cast<size_t>(cursor - block) == blockSize);
    return groups;
}

static void SetupCtorMethod(lua_State* L, TypeBinding* binding, const std::vector<const MethodInfo*>& ctorMethods, bool isByVal)
{
    binding->fastStructCtorSig = 0;
    binding->fastStructPayloadSize = 0;
    binding->fastStructCtorMethod = nullptr;
    binding->fastStructCtorFn = nullptr;
    switch (ctorMethods.size())
    {
    case 0:
        binding->uniqueCtorMethod = nullptr;
        binding->ctorGroups = nullptr;
        break;
    case 1:
        binding->uniqueCtorMethod = MetaBinding::CreateMethodMarshalCtx(L, ctorMethods[0], isByVal);
        binding->ctorGroups = nullptr;
        break;
    default:
        binding->uniqueCtorMethod = nullptr;
        binding->ctorGroups = CreateMethodGroups(L, ctorMethods, /*isStatic*/ false, isByVal);
        break;
    }

    if (isByVal && binding->klass != nullptr && !binding->klass->has_references && !ctorMethods.empty())
    {
        const int32_t payloadSize = MetadataUtil::GetInstanceSizeWithoutHeader(binding->klass);
        if (payloadSize > 0 && payloadSize <= 64)
        {
            // Find unique all-float 3-arg (or 2-arg / 4-arg) AOT constructor for direct VM struct creation.
            // Use the built MethodMarshalCtx/MethodGroups so optional default params and params arrays
            // that can match the same Lua arity are never bypassed.
            const int targetArities[] = { 3, 2, 4 };
            for (int ti = 0; ti < 3; ++ti)
            {
                const int arity = targetArities[ti];
                const MethodMarshalCtx* cand = nullptr;
                if (binding->uniqueCtorMethod != nullptr)
                {
                    const MethodMarshalCtx* u = binding->uniqueCtorMethod;
                    const bool canAccept = arity >= GetMinLuaArity(u) && (HasParamsArray(u) || arity <= u->luaArity);
                    if (canAccept)
                        cand = u;
                }
                else if (binding->ctorGroups != nullptr && static_cast<size_t>(arity) <= kMaxSmallArgCount)
                {
                    const MethodGroup* mg = binding->ctorGroups->smallArgCountMethodGroups[arity];
                    if (mg != nullptr && mg->methodCount == 1)
                        cand = mg->methods[0];
                }
                if (cand == nullptr || cand->method == nullptr || HasParamsArray(cand) ||
                    cand->luaArity != arity || cand->method->parameters_count != arity)
                {
                    continue;
                }
                const MethodInfo* cm = cand->method;
                bool allFloat = true;
                for (int p = 0; p < arity; ++p)
                {
                    if (cm->parameters[p]->type != IL2CPP_TYPE_R4 || cm->parameters[p]->byref)
                    {
                        allFloat = false;
                        break;
                    }
                }
                if (allFloat && ZLuaCanDirectCallMethodPointer(cm))
                {
                    binding->fastStructCtorSig = static_cast<uint8_t>(arity);
                    binding->fastStructPayloadSize = static_cast<uint16_t>(payloadSize);
                    binding->fastStructCtorMethod = cm;
                    binding->fastStructCtorFn = cm->methodPointer;
                    break;
                }
            }
        }
    }
}

static int GetInheritanceDistance(Il2CppClass* derivedKlass, Il2CppClass* declaringKlass)
{
    if (derivedKlass == nullptr || declaringKlass == nullptr)
        return INT_MAX;
    int dist = 0;
    for (Il2CppClass* walk = derivedKlass; walk != nullptr; walk = walk->parent, ++dist)
    {
        if (walk == declaringKlass)
            return dist;
    }
    return INT_MAX;
}

static bool ExistingMemberHidesMethodGroup(Il2CppClass* targetKlass, const NameMetaMap& map, const char* name,
                                           const std::vector<const MethodInfo*>& overloads, bool isStatic)
{
    auto it = map.find(name);
    if (it == map.end())
        return false;
    Il2CppClass* existingOwner = nullptr;
    if (it->second.kind == MetaKind::Field && it->second.field != nullptr && it->second.field->field != nullptr)
        existingOwner = it->second.field->field->parent;
    else if (it->second.kind == MetaKind::Property && it->second.property != nullptr && it->second.property->property != nullptr)
        existingOwner = it->second.property->property->parent;
    else
        return false;

    const int existingDist = GetInheritanceDistance(targetKlass, existingOwner);
    int minMethodDist = INT_MAX;
    for (const MethodInfo* m : overloads)
    {
        if (m == nullptr)
            continue;
        if (!isStatic && MetadataUtil::IsExtensionMethod(m))
            continue;
        int d = GetInheritanceDistance(targetKlass, m->klass);
        if (d < minMethodDist)
            minMethodDist = d;
    }
    return existingDist < minMethodDist;
}

static void RegisterMethodGroup(lua_State* L, TypeBinding* binding, const char* name, const std::vector<const MethodInfo*>& overloads, bool isStatic, bool isByVal,
                                NameMetaMap& map)
{
    IL2CPP_ASSERT(overloads.size() > 0 && name != nullptr);
    if (ExistingMemberHidesMethodGroup(binding->klass, map, name, overloads, isStatic))
        return;
    if (overloads.size() == 1)
    {
        MetaInfo info = {};
        info.kind = MetaKind::Method;
        int closureRef = MetaBinding::CreateDirectMethodClosureRef(L, overloads[0], binding, isStatic, isByVal);
        info.closureRef = closureRef;
        map[name] = info;
    }
    else
    {
        MetaInfo info = {};
        info.kind = MetaKind::Method;
        MethodGroups* groups = CreateMethodGroups(L, overloads, isStatic, isByVal);
#if ZLUA_FAST_METATABLE && defined(ZLUA_FASTMT_V3)
        info.closureRef = CreateMethodDispatchClosureRef(L, binding, groups, isStatic ? InvokeStaticMethodDispatch : zlua_fast_call_overload);
#else
        info.closureRef = CreateMethodDispatchClosureRef(L, binding, groups, isStatic ? InvokeStaticMethodDispatch : InvokeInstanceMethodDispatch);
#endif
        map[name] = info;
        // Full-signature keys are lazy (§3.7); do not Bind-pre-register.
    }
}

static void RegisterGenericMethodGroup(lua_State* L, TypeBinding* binding, const char* name, const std::vector<const MethodInfo*>& overloads, bool isStatic, bool isByVal,
                                       NameMetaMap& map)
{
    IL2CPP_ASSERT(overloads.size() > 0 && name != nullptr);
    if (ExistingMemberHidesMethodGroup(binding->klass, map, name, overloads, isStatic))
        return;
    NameMetaMap::iterator existing = map.find(name);
    if (existing != map.end() && existing->second.kind == MetaKind::Method)
    {
        // Non-generic already owns short name (e.g. GetComp(Type)): GTAP first, then fallback (§3.8.2).
        existing->second.closureRef = CreateGtapWrapperClosureRef(L, binding, overloads, existing->second.closureRef, isStatic, isByVal);
    }
    else if (overloads.size() == 1)
    {
        // Single open generic (or derived generic method shadowing a base field/property): DirectGeneric closure.
        MetaInfo info = {};
        info.kind = MetaKind::Method;
        info.closureRef = MetaBinding::CreateDirectMethodClosureRef(L, overloads[0], binding, isStatic, isByVal);
        map[name] = info;
    }
    else
    {
        MetaInfo info = {};
        info.kind = MetaKind::Method;
        info.closureRef = CreateGtapWrapperClosureRef(L, binding, overloads, LUA_NOREF, isStatic, isByVal);
        map[name] = info;
    }
    // Full-signature keys are lazy (§3.7); do not Bind-pre-register.
}

static bool HasSameMethodSignature(const MethodInfo* a, const MethodInfo* b, bool stripExtensionThis)
{
    if (a == nullptr || b == nullptr)
        return false;
    if (a == b)
        return true;
    const bool aExt = MetadataUtil::IsExtensionMethod(a);
    const bool bExt = MetadataUtil::IsExtensionMethod(b);
    if (stripExtensionThis && aExt && bExt)
    {
        // Keep all distinct extension method candidates in the overload group so
        // MethodOverloadResolver can pick the most-specific receiver (e.g. Derived over Base)
        // or report ambiguity when two extension classes declare identical receiver signatures.
        return false;
    }
    if (MetadataUtil::IsStaticMethod(a) != MetadataUtil::IsStaticMethod(b))
    {
        // An instance method and an extension method share the same Lua call group; allow deduping by effective Lua params.
        if (!stripExtensionThis || (!aExt && !bExt))
            return false;
    }
    const bool aGen = il2cpp::vm::Method::IsGeneric(a);
    const bool bGen = il2cpp::vm::Method::IsGeneric(b);
    if (aGen != bGen)
        return false;
    if (aGen && MetadataUtil::GetMethodGenericParameterCount(a) != MetadataUtil::GetMethodGenericParameterCount(b))
        return false;
    const uint8_t aStart = (stripExtensionThis && aExt) ? 1 : 0;
    const uint8_t bStart = (stripExtensionThis && bExt) ? 1 : 0;
    const int aCount = static_cast<int>(a->parameters_count) - static_cast<int>(aStart);
    const int bCount = static_cast<int>(b->parameters_count) - static_cast<int>(bStart);
    if (aCount != bCount)
        return false;
    for (int i = 0; i < aCount; ++i)
    {
        if (!il2cpp::metadata::Il2CppTypeEqualityComparer::AreEqual(a->parameters[aStart + i], b->parameters[bStart + i]))
            return false;
    }
    return true;
}

static void AppendMethodIfNotHidden(std::vector<const MethodInfo*>& list, const MethodInfo* method, bool stripExtensionThis)
{
    for (size_t i = 0; i < list.size(); ++i)
    {
        if (HasSameMethodSignature(list[i], method, stripExtensionThis))
            return;
    }
    list.push_back(method);
}

static void AddToMethodGroup(const std::vector<const MethodInfo*>& methods, MethodGroupMap& methodGroups, MethodGroupMap& genericMethods, bool stripExtensionThis)
{
    std::string alias;
    for (const MethodInfo* method : methods)
    {
        auto& mg = il2cpp::vm::Method::IsGeneric(method) ? genericMethods : methodGroups;

        // Spec: alias (Attribute, else XML) replaces MethodInfo.Name — do not also keep the default name.
        alias.clear();
        if (MetadataUtil::TryReadLuaAlias(method, alias) && !alias.empty())
        {
            AppendMethodIfNotHidden(mg[CopyRuntimeAliasKey(alias)], method, stripExtensionThis);
        }
        else if (AliasXmlTable::TryGetAlias(method, alias) && !alias.empty())
        {
            AppendMethodIfNotHidden(mg[CopyRuntimeAliasKey(alias)], method, stripExtensionThis);
        }
        else
        {
            AppendMethodIfNotHidden(mg[method->name], method, stripExtensionThis);
        }
    }
}

static bool IsOpenGenericMethod(const MethodInfo* method)
{
    if (method->is_generic)
        return true;
    if (il2cpp::metadata::GenericMetadata::ContainsGenericParameters(method))
        return true;
    return false;
}

// Match the generic definition on the receiver, its bases, or its implemented
// interfaces. The inflated parameter is checked against self at invocation.
static bool HasReceiverDefinition(Il2CppClass* klass, Il2CppClass* definition)
{
    for (Il2CppClass* walk = klass; walk != nullptr; walk = walk->parent)
    {
        if (walk->generic_class != nullptr && il2cpp::vm::GenericClass::GetTypeDefinition(walk->generic_class) == definition)
            return true;
        if (il2cpp::vm::Class::IsInterface(definition))
        {
            void* iter = nullptr;
            while (Il2CppClass* iface = il2cpp::vm::Class::GetInterfaces(walk, &iter))
            {
                if (HasReceiverDefinition(iface, definition))
                    return true;
            }
        }
    }
    return false;
}

static bool CanBindExtensionReceiver(const Il2CppType* receiver, Il2CppClass* target)
{
    if (receiver->type == IL2CPP_TYPE_MVAR)
        return true;
    Il2CppClass* receiverClass = il2cpp::vm::Class::FromIl2CppType(receiver);
    if (receiverClass == nullptr)
        return false;
    if (!il2cpp::metadata::GenericMetadata::ContainsGenericParameters(receiver))
        return il2cpp::vm::Class::IsAssignableFrom(receiverClass, target);
    if (receiver->type == IL2CPP_TYPE_SZARRAY || receiver->type == IL2CPP_TYPE_ARRAY)
        return target->rank == receiverClass->rank;
    if (receiverClass->generic_class == nullptr)
        return false;
    return HasReceiverDefinition(target, il2cpp::vm::GenericClass::GetTypeDefinition(receiverClass->generic_class));
}

static void CollectExtensionMethods(Il2CppClass* klass, std::vector<const MethodInfo*>& outMethods)
{
    std::vector<Il2CppClass*> extensionClasses;
    std::unordered_set<Il2CppClass*> seen;

    for (Il2CppClass* walk = klass; walk != nullptr; walk = walk->parent)
    {
        if (walk == il2cpp_defaults.object_class || walk == il2cpp_defaults.value_type_class || walk == il2cpp_defaults.enum_class)
            break;

        std::vector<Il2CppClass*> attrTypes;
        if (MetadataUtil::TryReadLuaExtensionTypes(walk, attrTypes))
        {
            for (size_t i = 0; i < attrTypes.size(); ++i)
            {
                Il2CppClass* ext = attrTypes[i];
                if (ext != nullptr && seen.insert(ext).second)
                    extensionClasses.push_back(ext);
            }
        }

        std::vector<Il2CppClass*> xmlTypes;
        if (ExtensionXmlTable::TryGetExtensionClasses(walk, xmlTypes))
        {
            for (size_t i = 0; i < xmlTypes.size(); ++i)
            {
                Il2CppClass* ext = xmlTypes[i];
                if (ext != nullptr && seen.insert(ext).second)
                    extensionClasses.push_back(ext);
            }
        }
    }

    const std::vector<Il2CppClass*>& xluaExtClasses = MetadataUtil::GetXLuaExtensionClasses();
    for (size_t i = 0; i < xluaExtClasses.size(); ++i)
    {
        Il2CppClass* ext = xluaExtClasses[i];
        if (ext != nullptr && seen.insert(ext).second)
            extensionClasses.push_back(ext);
    }

    for (size_t c = 0; c < extensionClasses.size(); ++c)
    {
        Il2CppClass* extKlass = extensionClasses[c];
        // Method type arguments come from the call. An open declaring type would
        // need a separate set of class type arguments that the binding cannot supply.
        if (extKlass->is_generic || il2cpp::metadata::GenericMetadata::ContainsGenericParameters(extKlass))
            continue;
        MetadataUtil::EnsureMethods(extKlass);
        for (uint16_t i = 0; i < extKlass->method_count; ++i)
        {
            const MethodInfo* method = extKlass->methods[i];
            if (!MetadataUtil::IsPublicMethod(method) || !MetadataUtil::IsStaticMethod(method))
                continue;
            if (MetadataUtil::IsCtorOrCCtor(method))
                continue;
            if (!MetadataUtil::IsExtensionMethod(method))
                continue;
            if (method->parameters_count < 1)
                continue;

            if (!CanBindExtensionReceiver(method->parameters[0], klass))
                continue;

            outMethods.push_back(method);
        }
    }
}

static void BuildBinding(lua_State* L, TypeBinding* binding)
{
    Il2CppClass* klass = binding->klass;
    il2cpp::vm::Class::Init(klass);

    // if the class is generic or contains generic parameters, we don't need to build the binding
    if (klass->is_generic || il2cpp::metadata::GenericMetadata::ContainsGenericParameters(klass))
    {
        return;
    }

    bool isByVal = MetadataUtil::IsValueTypeClass(klass) && !klass->enumtype && !klass->nullabletype;
    bool includeNonPublic = MetaBinding::IsPrivateAccessible(klass);

    std::vector<const MethodInfo*> staticMethods;
    std::vector<const MethodInfo*> instanceMethods;
    std::vector<const MethodInfo*> ctorMethods;
    std::vector<const MethodInfo*> parentCtorMethods;
    std::unordered_set<uint32_t> virtualSlotsSeen;

    // only collect constructor methods from the current class
    CollectBindableMethods(klass, includeNonPublic, ctorMethods, staticMethods, instanceMethods, virtualSlotsSeen);
    for (Il2CppClass* current = klass->parent; current != nullptr; current = current->parent)
    {
        CollectBindableMethods(current, includeNonPublic, parentCtorMethods, staticMethods, instanceMethods, virtualSlotsSeen);
    }

    for (Il2CppClass* current = klass; current != nullptr; current = current->parent)
    {
        RegisterEvents(L, current, isByVal, includeNonPublic, binding->byobjInstanceMap, isByVal ? &binding->byvalInstanceMap : nullptr, binding->staticMap);
        RegisterProperties(L, current, includeNonPublic, binding->byobjInstanceMap, binding->staticMap);
        RegisterFields(L, current, includeNonPublic, binding->byobjInstanceMap, binding->staticMap);
    }
    if (isByVal)
    {
        for (const auto& kv : binding->byobjInstanceMap)
        {
            if (binding->byvalInstanceMap.find(kv.first) == binding->byvalInstanceMap.end())
                binding->byvalInstanceMap[kv.first] = kv.second;
        }
    }

    SetupCtorMethod(L, binding, ctorMethods, isByVal);

    MethodGroupMap staticGroups;
    MethodGroupMap instanceGroups;
    MethodGroupMap instanceGenericMethods;
    MethodGroupMap staticGenericMethods;

    AddToMethodGroup(staticMethods, staticGroups, staticGenericMethods, false);
    AddToMethodGroup(instanceMethods, instanceGroups, instanceGenericMethods, true);

    std::vector<const MethodInfo*> extensionMethods;
    CollectExtensionMethods(klass, extensionMethods);
    AddToMethodGroup(extensionMethods, instanceGroups, instanceGenericMethods, true);

    for (const auto& kv : staticGroups)
    {
        RegisterMethodGroup(L, binding, kv.first, kv.second, true, false, binding->staticMap);
    }

    for (const auto& kv : instanceGroups)
    {
        RegisterMethodGroup(L, binding, kv.first, kv.second, false, false, binding->byobjInstanceMap);
        if (isByVal)
        {
            RegisterMethodGroup(L, binding, kv.first, kv.second, false, true, binding->byvalInstanceMap);
        }
    }

    for (const auto& kv : staticGenericMethods)
    {
        RegisterGenericMethodGroup(L, binding, kv.first, kv.second, true, false, binding->staticMap);
    }
    for (const auto& kv : instanceGenericMethods)
    {
        RegisterGenericMethodGroup(L, binding, kv.first, kv.second, false, false, binding->byobjInstanceMap);
        if (isByVal)
        {
            RegisterGenericMethodGroup(L, binding, kv.first, kv.second, false, true, binding->byvalInstanceMap);
        }
    }
}

TypeBinding* MetaBinding::EnsureBinding(lua_State* L, Il2CppClass* klass)
{
    auto it = s_bindings.find(klass);
    if (it != s_bindings.end())
        return it->second;

    TypeBinding* binding = new TypeBinding();
    binding->klass = klass;
    BuildBinding(L, binding);
    s_bindings[klass] = binding;
    return binding;
}

static std::string BuildOpenMethodSignatureKey(const MethodInfo* method)
{
    return BuildMethodSignatureKey(method);
}

struct OpenGenericMatchState
{
    const char* nameOrSignature;
    bool isSignature;
    int genericArity;
    const MethodInfo* match;
    bool matchStatic;
    bool matchByVal;
    int matchCount;
};

static void ConsiderOpenGenericCandidate(const MethodInfo* method, bool isStatic, bool isByVal, OpenGenericMatchState* st)
{
    if (method == nullptr || !IsOpenGenericMethod(method))
        return;
    if (MetadataUtil::GetMethodGenericParameterCount(method) != st->genericArity)
        return;
    if (st->isSignature)
    {
        if (BuildOpenMethodSignatureKey(method) != st->nameOrSignature)
            return;
    }
    if (st->match == method)
        return;
    st->matchCount++;
    if (st->matchCount == 1)
    {
        st->match = method;
        st->matchStatic = isStatic;
        st->matchByVal = isByVal;
    }
}

static void CollectOpenGenericFromMap(lua_State* L, NameMetaMap& map, bool isStatic, bool isByVal, OpenGenericMatchState* st)
{
    for (NameMetaMap::iterator it = map.begin(); it != map.end(); ++it)
    {
        MetaInfo& info = it->second;
        if (info.kind != MetaKind::Method)
            continue;

        if (!st->isSignature && std::strcmp(it->first, st->nameOrSignature) != 0)
            continue;

        LuaUtil::PushRef(L, info.closureRef);
        lua_getupvalue(L, -1, kUpvalueIndexClosureKind);
        ClosureKind kind = (ClosureKind)(int)lua_tonumber(L, -1);
        lua_pop(L, 1);

        if (kind == ClosureKind::Direct || kind == ClosureKind::DirectGeneric)
        {
            const MethodMarshalCtx* ctx = MetaBinding::GetMethodMarshalCtxFromClosure(L, -1);
            if (ctx != nullptr)
                ConsiderOpenGenericCandidate(ctx->method, isStatic, isByVal, st);
        }
        else if (kind == ClosureKind::Gtap)
        {
            lua_getupvalue(L, -1, kUpvalueIndexGroupsOrCtx);
            const GtapMethodCtx* gtap = (const GtapMethodCtx*)lua_touserdata(L, -1);
            lua_pop(L, 1);
            if (gtap != nullptr)
            {
                for (size_t i = 0; i < gtap->openCount; ++i)
                    ConsiderOpenGenericCandidate(gtap->openMethods[i], isStatic, isByVal, st);
            }
        }
        else if (kind == ClosureKind::Indirect)
        {
            lua_getupvalue(L, -1, kUpvalueIndexGroupsOrCtx);
            const MethodGroups* groups = (const MethodGroups*)lua_touserdata(L, -1);
            lua_pop(L, 1);
            if (groups != nullptr)
            {
                for (size_t i = 0; i <= kMaxSmallArgCount; ++i)
                {
                    const MethodGroup* group = groups->smallArgCountMethodGroups[i];
                    if (group == nullptr)
                        continue;
                    for (size_t j = 0; j < group->methodCount; ++j)
                    {
                        const MethodMarshalCtx* ctx = group->methods[j];
                        if (ctx != nullptr)
                            ConsiderOpenGenericCandidate(ctx->method, isStatic, isByVal, st);
                    }
                }
                for (size_t j = 0; j < groups->largeArgCountMethodCount; ++j)
                {
                    const MethodMarshalCtx* ctx = groups->largeArgCountMethods[j];
                    if (ctx != nullptr)
                        ConsiderOpenGenericCandidate(ctx->method, isStatic, isByVal, st);
                }
            }
        }
        lua_pop(L, 1);
    }
}

bool MetaBinding::TryFindOpenGenericMethod(lua_State* L, Il2CppClass* ownerKlass, const char* nameOrSignature, int genericArity, const MethodInfo** outMethod, bool* outIsStatic,
                                           bool* outIsByVal)
{
    *outMethod = nullptr;
    *outIsStatic = false;
    *outIsByVal = false;
    if (ownerKlass == nullptr || nameOrSignature == nullptr || nameOrSignature[0] == '\0' || genericArity < 1)
        return false;

    TypeBinding* binding = EnsureBinding(L, ownerKlass);
    OpenGenericMatchState st = {};
    st.nameOrSignature = nameOrSignature;
    st.isSignature = std::strchr(nameOrSignature, '(') != nullptr;
    st.genericArity = genericArity;

    const bool preferByVal = MetadataUtil::IsValueTypeClass(ownerKlass) && !ownerKlass->enumtype && !ownerKlass->nullabletype;
    CollectOpenGenericFromMap(L, binding->staticMap, true, false, &st);
    if (preferByVal)
        CollectOpenGenericFromMap(L, binding->byvalInstanceMap, false, true, &st);
    else
        CollectOpenGenericFromMap(L, binding->byobjInstanceMap, false, false, &st);

    if (st.matchCount != 1)
        return false;

    *outMethod = st.match;
    *outIsStatic = st.matchStatic;
    *outIsByVal = st.matchByVal;
    return true;
}

bool MetaBinding::HasIndexer(const TypeBinding* binding)
{
    if (binding == nullptr)
        return false;
    return binding->byobjInstanceMap.find("get_Item") != binding->byobjInstanceMap.end() ||
           binding->byobjInstanceMap.find("set_Item") != binding->byobjInstanceMap.end() ||
           binding->byvalInstanceMap.find("get_Item") != binding->byvalInstanceMap.end() ||
           binding->byvalInstanceMap.find("set_Item") != binding->byvalInstanceMap.end();
}

bool MetaBinding::IsPrivateAccessible(Il2CppClass* klass)
{
    return klass != nullptr && s_privateAccessibleClasses.find(klass) != s_privateAccessibleClasses.end();
}

void MetaBinding::EnablePrivateAccessible(lua_State* L, Il2CppClass* klass)
{
    if (klass == nullptr)
        return;
    il2cpp::vm::Class::Init(klass);
    if (!s_privateAccessibleClasses.insert(klass).second)
        return;

    auto it = s_bindings.find(klass);
    if (it == s_bindings.end())
        return; // Will include non-public when EnsureBinding runs.

    TypeBinding* binding = it->second;
    if (klass->is_generic || il2cpp::metadata::GenericMetadata::ContainsGenericParameters(klass))
        return;

    const bool isByVal = MetadataUtil::IsValueTypeClass(klass) && !klass->enumtype && !klass->nullabletype;

    // Snapshot existing keys so we know which newly discovered non-public members to push to FastMetatable.
    std::unordered_set<const char*, CsStringHash, CsStringEqual> prevStatic;
    std::unordered_set<const char*, CsStringHash, CsStringEqual> prevByObj;
    std::unordered_set<const char*, CsStringHash, CsStringEqual> prevByVal;
    for (const auto& kv : binding->staticMap) prevStatic.insert(kv.first);
    for (const auto& kv : binding->byobjInstanceMap) prevByObj.insert(kv.first);
    for (const auto& kv : binding->byvalInstanceMap) prevByVal.insert(kv.first);

    std::vector<const MethodInfo*> staticMethods;
    std::vector<const MethodInfo*> instanceMethods;
    std::vector<const MethodInfo*> ctorMethods;
    std::vector<const MethodInfo*> parentCtorMethods;
    std::unordered_set<uint32_t> virtualSlotsSeen;

    CollectBindableMethods(klass, true, ctorMethods, staticMethods, instanceMethods, virtualSlotsSeen);
    for (Il2CppClass* current = klass->parent; current != nullptr; current = current->parent)
    {
        CollectBindableMethods(current, true, parentCtorMethods, staticMethods, instanceMethods, virtualSlotsSeen);
    }

    for (Il2CppClass* current = klass; current != nullptr; current = current->parent)
    {
        RegisterEvents(L, current, isByVal, true, binding->byobjInstanceMap, isByVal ? &binding->byvalInstanceMap : nullptr, binding->staticMap);
        RegisterProperties(L, current, true, binding->byobjInstanceMap, binding->staticMap);
        RegisterFields(L, current, true, binding->byobjInstanceMap, binding->staticMap);
    }
    if (isByVal)
    {
        for (const auto& kv : binding->byobjInstanceMap)
        {
            if (binding->byvalInstanceMap.find(kv.first) == binding->byvalInstanceMap.end())
                binding->byvalInstanceMap[kv.first] = kv.second;
        }
    }

    bool hasNonPublicCtor = false;
    for (const MethodInfo* cm : ctorMethods)
    {
        if (!MetadataUtil::IsPublicMethod(cm))
        {
            hasNonPublicCtor = true;
            break;
        }
    }
    if ((binding->uniqueCtorMethod == nullptr && binding->ctorGroups == nullptr && !ctorMethods.empty()) || hasNonPublicCtor)
    {
        SetupCtorMethod(L, binding, ctorMethods, isByVal);
    }

    auto HasAnyNonPublic = [](const std::vector<const MethodInfo*>& list) -> bool {
        for (const MethodInfo* m : list)
        {
            if (!MetadataUtil::IsPublicMethod(m))
                return true;
        }
        return false;
    };

    MethodGroupMap staticGroups;
    MethodGroupMap instanceGroups;
    MethodGroupMap instanceGenericMethods;
    MethodGroupMap staticGenericMethods;
    AddToMethodGroup(staticMethods, staticGroups, staticGenericMethods, false);
    AddToMethodGroup(instanceMethods, instanceGroups, instanceGenericMethods, true);
    std::vector<const MethodInfo*> extensionMethods;
    CollectExtensionMethods(klass, extensionMethods);
    AddToMethodGroup(extensionMethods, instanceGroups, instanceGenericMethods, true);

    std::unordered_set<const char*, CsStringHash, CsStringEqual> updatedStatic;
    std::unordered_set<const char*, CsStringHash, CsStringEqual> updatedByObj;
    std::unordered_set<const char*, CsStringHash, CsStringEqual> updatedByVal;

    auto MergeMethodGroup = [&](const char* name, const std::vector<const MethodInfo*>& overloads, bool isStatic, bool groupByVal,
                                NameMetaMap& map, std::unordered_set<const char*, CsStringHash, CsStringEqual>& updated) {
        auto existing = map.find(name);
        if (existing == map.end())
        {
            RegisterMethodGroup(L, binding, name, overloads, isStatic, groupByVal, map);
            updated.insert(name);
        }
        else if (existing->second.kind == MetaKind::Method && HasAnyNonPublic(overloads))
        {
            luaL_unref(L, LUA_REGISTRYINDEX, existing->second.closureRef);
            RegisterMethodGroup(L, binding, name, overloads, isStatic, groupByVal, map);
            updated.insert(name);
        }
    };

    auto MergeGenericGroup = [&](const char* name, const std::vector<const MethodInfo*>& overloads, bool isStatic, bool groupByVal,
                                 NameMetaMap& map, std::unordered_set<const char*, CsStringHash, CsStringEqual>& updated) {
        auto existing = map.find(name);
        if (existing == map.end() || updated.find(name) != updated.end() || HasAnyNonPublic(overloads))
        {
            const int oldRef = (existing != map.end() && existing->second.kind == MetaKind::Method) ? existing->second.closureRef : LUA_NOREF;
            RegisterGenericMethodGroup(L, binding, name, overloads, isStatic, groupByVal, map);
            if (oldRef != LUA_NOREF)
                luaL_unref(L, LUA_REGISTRYINDEX, oldRef);
            updated.insert(name);
        }
    };

    for (const auto& kv : staticGroups)
    {
        MergeMethodGroup(kv.first, kv.second, true, false, binding->staticMap, updatedStatic);
    }
    for (const auto& kv : instanceGroups)
    {
        MergeMethodGroup(kv.first, kv.second, false, false, binding->byobjInstanceMap, updatedByObj);
        if (isByVal)
            MergeMethodGroup(kv.first, kv.second, false, true, binding->byvalInstanceMap, updatedByVal);
    }
    for (const auto& kv : staticGenericMethods)
    {
        MergeGenericGroup(kv.first, kv.second, true, false, binding->staticMap, updatedStatic);
    }
    for (const auto& kv : instanceGenericMethods)
    {
        MergeGenericGroup(kv.first, kv.second, false, false, binding->byobjInstanceMap, updatedByObj);
        if (isByVal)
            MergeGenericGroup(kv.first, kv.second, false, true, binding->byvalInstanceMap, updatedByVal);
    }

#if ZLUA_FAST_METATABLE
    for (const auto& kv : binding->staticMap)
    {
        if (prevStatic.find(kv.first) == prevStatic.end() || updatedStatic.find(kv.first) != updatedStatic.end() || kv.second.kind == MetaKind::Property)
            FastMetatable::RawSetMemberOnTables(L, binding, true, false, kv.first, kv.second);
    }
    for (const auto& kv : binding->byobjInstanceMap)
    {
        if (prevByObj.find(kv.first) == prevByObj.end() || updatedByObj.find(kv.first) != updatedByObj.end() || kv.second.kind == MetaKind::Property)
            FastMetatable::RawSetMemberOnTables(L, binding, false, false, kv.first, kv.second);
    }
    if (isByVal)
    {
        for (const auto& kv : binding->byvalInstanceMap)
        {
            if (prevByVal.find(kv.first) == prevByVal.end() || updatedByVal.find(kv.first) != updatedByVal.end() || kv.second.kind == MetaKind::Property)
                FastMetatable::RawSetMemberOnTables(L, binding, false, true, kv.first, kv.second);
        }
    }
#if defined(ZLUA_VM)
    zlua_ic_invalidate_all(L);
#endif
#endif
}

void MetaBinding::ShutdownState()
{
    // Method MetaInfo.closureRef values are luaL_ref numbers for the closing lua_State.
    // Drop TypeBindings only so EnsureBinding rebuilds closures against the next state.
    //
    // Do not clear s_methodMarshalShared or free *MarshalCtx: they are process-level,
    // keyed by stable MethodInfo*/metadata, allocated from LuaMetadataAlloc (bump pool with
    // no per-object Free). Reset must keep them (01-HOST-API / 10-LIFETIME: Il2Cpp process
    // Bridge/binding tables survive Reset). Pool chunks are released only when
    // LuaMetadataAlloc::Shutdown runs at process teardown.
    for (auto& kv : s_bindings)
        delete kv.second;
    s_bindings.clear();
    s_privateAccessibleClasses.clear();
    for (const char* key : s_methodAliasKeys)
        std::free(const_cast<char*>(key));
    s_methodAliasKeys.clear();
}

} // namespace zlua

#if ZLUA_FAST_METATABLE && defined(ZLUA_FASTMT_V3)
extern "C" LUA_API int zlua_fast_call_static(lua_State* L)
{
    return zlua::InvokeStaticMethodDirect(L);
}

extern "C" LUA_API int zlua_fast_call_instance(lua_State* L)
{
    return zlua::InvokeInstanceMethodDirect(L);
}

extern "C" LUA_API int zlua_fast_call_overload(lua_State* L)
{
    return zlua::InvokeInstanceMethodDispatch(L);
}
#endif
