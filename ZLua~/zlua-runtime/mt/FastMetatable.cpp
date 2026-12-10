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

#include "FastMetatable.h"

#if ZLUA_FAST_METATABLE

#include "InstanceTarget.h"
#include "MetaTableCache.h"
#include "TypeRegistry.h"

#include "../LuaConsts.h"
#include "../bridge/PropertyBridge.h"
#include "../marshal/DelegateMarshal.h"
#include "../marshal/StringMarshal.h"
#include "../marshal/StructMarshal.h"
#include "../marshal/StructRegistry.h"
#include "../utils/LuaException.h"
#include "../utils/LuaUtil.h"
#include "../utils/LuaMetadataAlloc.h"
#include "../utils/MetadataUtil.h"

#include "vm/Array.h"
#include "vm/Object.h"
#include "vm/Runtime.h"

extern "C"
{
#include "lua/zlua_fastmt.h"
#if defined(ZLUA_FASTMT_V3)
#include "lua/lstate.h"
#endif
}

namespace zlua
{

static void PopulateDirectFastInfo(FastMemberCtx* ctx, TypeBinding* binding)
{
    ctx->directKind = FastDirectKind::None;
    ctx->directStructMtRef = LUA_NOREF;
    ctx->ownerKlass = (binding != nullptr) ? binding->klass : nullptr;

    if (ctx->info.kind == MetaKind::Field)
    {
        const FieldMarshalCtx* field = ctx->info.field;
        if (field != nullptr && field->field != nullptr && field->field->parent != nullptr)
            ctx->ownerKlass = field->field->parent;
        if (field == nullptr || field->meta == nullptr || field->meta->marshalType != LuaMarshalType::Default)
            return;

        const Il2CppType* ft = field->meta->type;
        if (ft == nullptr || ft->byref)
            return;

        Il2CppTypeEnum te = ft->type;
        Il2CppClass* fklass = field->meta->typeKlass;
        if (fklass != nullptr && fklass->enumtype)
        {
            const Il2CppType* baseType = il2cpp::vm::Class::GetEnumBaseType(fklass);
            if (baseType != nullptr)
                te = baseType->type;
        }

        if (ctx->kind == FastInstanceKind::ReferenceByObj || ctx->kind == FastInstanceKind::StructByObj)
        {
            ctx->directOffset = field->instanceOffsetIncludingHeader;
            switch (te)
            {
            case IL2CPP_TYPE_I4: ctx->directKind = FastDirectKind::RefObjFieldInt32; return;
            case IL2CPP_TYPE_I8: ctx->directKind = FastDirectKind::RefObjFieldInt64; return;
            case IL2CPP_TYPE_R4: ctx->directKind = FastDirectKind::RefObjFieldFloat; return;
            case IL2CPP_TYPE_R8: ctx->directKind = FastDirectKind::RefObjFieldDouble; return;
            case IL2CPP_TYPE_BOOLEAN: ctx->directKind = FastDirectKind::RefObjFieldBool; return;
            case IL2CPP_TYPE_VALUETYPE:
            case IL2CPP_TYPE_GENERICINST:
                if (fklass != nullptr && !fklass->enumtype && !fklass->nullabletype && MetadataUtil::IsValueTypeClass(fklass) && !fklass->has_references)
                {
                    ctx->directStructKlass = fklass;
                    ctx->directStructSize = static_cast<uint32_t>(MetadataUtil::GetInstanceSizeWithoutHeader(fklass));
                    ctx->directKind = FastDirectKind::RefObjFieldBlittableStruct;
                }
                return;
            default:
                return;
            }
        }
        else if (ctx->kind == FastInstanceKind::StructByVal)
        {
            if (binding == nullptr || binding->klass == nullptr || binding->klass->has_references)
                return;
            ctx->directOffset = field->instanceOffsetIncludingHeader - static_cast<int32_t>(sizeof(Il2CppObject));
            switch (te)
            {
            case IL2CPP_TYPE_I4: ctx->directKind = FastDirectKind::ByValFieldInt32; return;
            case IL2CPP_TYPE_I8: ctx->directKind = FastDirectKind::ByValFieldInt64; return;
            case IL2CPP_TYPE_R4: ctx->directKind = FastDirectKind::ByValFieldFloat; return;
            case IL2CPP_TYPE_R8: ctx->directKind = FastDirectKind::ByValFieldDouble; return;
            case IL2CPP_TYPE_BOOLEAN: ctx->directKind = FastDirectKind::ByValFieldBool; return;
            default: return;
            }
        }
        else if (ctx->kind == FastInstanceKind::Static)
        {
            ctx->directStaticAddr = field->staticAddress;
            if (ctx->directStaticAddr == nullptr)
                return;
            switch (te)
            {
            case IL2CPP_TYPE_I4: ctx->directKind = FastDirectKind::StaticFieldInt32; return;
            case IL2CPP_TYPE_I8: ctx->directKind = FastDirectKind::StaticFieldInt64; return;
            case IL2CPP_TYPE_R4: ctx->directKind = FastDirectKind::StaticFieldFloat; return;
            case IL2CPP_TYPE_R8: ctx->directKind = FastDirectKind::StaticFieldDouble; return;
            case IL2CPP_TYPE_BOOLEAN: ctx->directKind = FastDirectKind::StaticFieldBool; return;
            default: return;
            }
        }
    }
    else if (ctx->info.kind == MetaKind::Property)
    {
        const PropertyMarshalCtx* prop = ctx->info.property;
        if (prop != nullptr && prop->property != nullptr && prop->property->parent != nullptr)
            ctx->ownerKlass = prop->property->parent;
        if (prop == nullptr || prop->meta == nullptr || prop->meta->marshalType != LuaMarshalType::Default || prop->property == nullptr)
            return;
        if (ctx->kind != FastInstanceKind::ReferenceByObj && ctx->kind != FastInstanceKind::Static)
            return;

        const Il2CppType* pt = prop->meta->type;
        if (pt == nullptr || pt->byref)
            return;
        Il2CppTypeEnum te = pt->type;
        Il2CppClass* pklass = prop->meta->typeKlass;
        if (pklass != nullptr && pklass->enumtype)
        {
            const Il2CppType* baseType = il2cpp::vm::Class::GetEnumBaseType(pklass);
            if (baseType != nullptr)
                te = baseType->type;
        }

        const MethodInfo* gm = prop->property->get;
        const MethodInfo* sm = prop->property->set;
        if (ZLuaCanDirectCallMethodPointer(gm))
        {
            ctx->directGetterMethod = gm;
            ctx->directGetterFn = gm->methodPointer;
            ctx->directGetSealed = prop->getterSealed;
        }
        if (ZLuaCanDirectCallMethodPointer(sm))
        {
            ctx->directSetterMethod = sm;
            ctx->directSetterFn = sm->methodPointer;
            ctx->directSetSealed = prop->setterSealed;
        }
        if (ctx->directGetterFn == nullptr && ctx->directSetterFn == nullptr)
            return;

        if (ctx->kind == FastInstanceKind::ReferenceByObj)
        {
            switch (te)
            {
            case IL2CPP_TYPE_I4: ctx->directKind = FastDirectKind::RefObjPropInt32; return;
            case IL2CPP_TYPE_I8: ctx->directKind = FastDirectKind::RefObjPropInt64; return;
            case IL2CPP_TYPE_R4: ctx->directKind = FastDirectKind::RefObjPropFloat; return;
            case IL2CPP_TYPE_R8: ctx->directKind = FastDirectKind::RefObjPropDouble; return;
            case IL2CPP_TYPE_BOOLEAN: ctx->directKind = FastDirectKind::RefObjPropBool; return;
            default: return;
            }
        }
        else if (ctx->kind == FastInstanceKind::Static)
        {
            switch (te)
            {
            case IL2CPP_TYPE_I4: ctx->directKind = FastDirectKind::StaticPropInt32; return;
            case IL2CPP_TYPE_I8: ctx->directKind = FastDirectKind::StaticPropInt64; return;
            case IL2CPP_TYPE_R4: ctx->directKind = FastDirectKind::StaticPropFloat; return;
            case IL2CPP_TYPE_R8: ctx->directKind = FastDirectKind::StaticPropDouble; return;
            case IL2CPP_TYPE_BOOLEAN: ctx->directKind = FastDirectKind::StaticPropBool; return;
            default: return;
            }
        }
    }
}

FastMemberCtx* FastMetatable::AllocCtx(TypeBinding* binding, FastInstanceKind kind, const MetaInfo& info)
{
    FastMemberCtx* ctx = LuaMetadataAlloc::MallocAnyZeroed<FastMemberCtx>();
    ctx->kind = kind;
    ctx->info = info;
    PopulateDirectFastInfo(ctx, binding);
    return ctx;
}

static void* ResolveFieldAddress(lua_State* L, int index, const FastMemberCtx* ctx)
{
    const FieldMarshalCtx* field = ctx->info.field;
    switch (ctx->kind)
    {
    case FastInstanceKind::StructByVal:
        return InstanceTarget::ResolveByValFieldAddressChecked(L, index, ctx->ownerKlass, field->instanceOffsetIncludingHeader - (int32_t)sizeof(Il2CppObject));
    case FastInstanceKind::StructByObj:
    case FastInstanceKind::ReferenceByObj:
        return InstanceTarget::ResolveByObjFieldAddressChecked(L, index, ctx->ownerKlass, field->instanceOffsetIncludingHeader);
    case FastInstanceKind::Static:
        if (ctx->ownerKlass != nullptr && !ctx->ownerKlass->cctor_finished_or_no_cctor)
            il2cpp::vm::Runtime::ClassInit(ctx->ownerKlass);
        return field->staticAddress;
    default:
        IL2CPP_ASSERT(false);
        return nullptr;
    }
}

static void* ResolvePropertyTarget(lua_State* L, int index, const FastMemberCtx* ctx)
{
    switch (ctx->kind)
    {
    case FastInstanceKind::Static:
        return nullptr;
    case FastInstanceKind::StructByVal:
        return InstanceTarget::ResolveByValMethodTargetChecked(L, index, ctx->ownerKlass);
    case FastInstanceKind::StructByObj:
        return InstanceTarget::ResolveByObjValueTypeTargetChecked(L, index, ctx->ownerKlass);
    case FastInstanceKind::ReferenceByObj:
        return InstanceTarget::ResolveByObjReferenceTargetChecked(L, index, ctx->ownerKlass);
    default:
        IL2CPP_ASSERT(false);
        return nullptr;
    }
}

#if defined(ZLUA_FASTMT_V2)
static inline Il2CppObject* ExtractValidatedRefObj(void* udata, Il2CppClass* expectedKlass)
{
    if (ZLUA_UNLIKELY(udata == nullptr))
        return nullptr;
    const ZLuaObjectUserData* ud = reinterpret_cast<const ZLuaObjectUserData*>(udata);
    if (ZLUA_UNLIKELY(!ud->header.IsByObj()))
        return nullptr;
    Il2CppObject* o = ud->obj;
    if (ZLUA_UNLIKELY(o == nullptr))
        return nullptr;
    if (ZLUA_UNLIKELY(expectedKlass != nullptr && o->klass != expectedKlass && !il2cpp::vm::Class::IsAssignableFrom(expectedKlass, o->klass)))
        return nullptr;
    return o;
}

static inline uint8_t* ExtractValidatedByValPayload(void* udata, Il2CppClass* expectedKlass)
{
    if (ZLUA_UNLIKELY(udata == nullptr))
        return nullptr;
    ByValUserDataHeader* hdr = reinterpret_cast<ByValUserDataHeader*>(udata);
    if (ZLUA_UNLIKELY(!hdr->header.IsByVal() || hdr->pooled != 0 || (expectedKlass != nullptr && hdr->klass != expectedKlass)))
        return nullptr;
    return hdr->InlinePayload();
}
#endif

} // namespace zlua

#if defined(ZLUA_FASTMT_V2)
#if defined(ZLUA_FASTMT_V3)
extern "C" LUA_API int zlua_fast_direct_get(lua_State* L, const void* rawCtx, void* udata,
                                            lua_Integer* outInt, lua_Number* outNum, int* outBool,
                                            ZLuaFastBlitInfo* outBlit)
#else
extern "C" LUA_API int zlua_fast_direct_get(lua_State* L, const void* rawCtx, void* udata,
                                            lua_Integer* outInt, lua_Number* outNum, int* outBool)
#endif
{
    using namespace zlua;
    const FastMemberCtx* ctx = static_cast<const FastMemberCtx*>(rawCtx);
    switch (ctx->directKind)
    {
    case FastDirectKind::RefObjFieldInt32:
    {
        Il2CppObject* o = ExtractValidatedRefObj(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(o == nullptr))
            return 0;
        *outInt = *reinterpret_cast<const int32_t*>(reinterpret_cast<const uint8_t*>(o) + ctx->directOffset);
        return 1;
    }
    case FastDirectKind::RefObjFieldInt64:
    {
        Il2CppObject* o = ExtractValidatedRefObj(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(o == nullptr))
            return 0;
        *outInt = static_cast<lua_Integer>(*reinterpret_cast<const int64_t*>(reinterpret_cast<const uint8_t*>(o) + ctx->directOffset));
        return 1;
    }
    case FastDirectKind::RefObjFieldFloat:
    {
        Il2CppObject* o = ExtractValidatedRefObj(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(o == nullptr))
            return 0;
        *outNum = static_cast<lua_Number>(*reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(o) + ctx->directOffset));
        return 2;
    }
    case FastDirectKind::RefObjFieldDouble:
    {
        Il2CppObject* o = ExtractValidatedRefObj(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(o == nullptr))
            return 0;
        *outNum = static_cast<lua_Number>(*reinterpret_cast<const double*>(reinterpret_cast<const uint8_t*>(o) + ctx->directOffset));
        return 2;
    }
    case FastDirectKind::RefObjFieldBool:
    {
        Il2CppObject* o = ExtractValidatedRefObj(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(o == nullptr))
            return 0;
        *outBool = (*reinterpret_cast<const bool*>(reinterpret_cast<const uint8_t*>(o) + ctx->directOffset)) ? 1 : 0;
        return 3;
    }
    case FastDirectKind::RefObjFieldBlittableStruct:
    {
        Il2CppObject* o = ExtractValidatedRefObj(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(o == nullptr))
            return 0;
        const int mtRef = ctx->directStructMtRef;
        if (ZLUA_UNLIKELY(mtRef <= 0))
            return 0;
        const void* fieldPtr = reinterpret_cast<const uint8_t*>(o) + ctx->directOffset;
#if defined(ZLUA_FASTMT_V3)
        static_assert(sizeof(ByValUserDataHeader) <= sizeof(outBlit->hdr), "ByValUserDataHeader exceeds ZLuaFastBlitInfo::hdr");
        ByValUserDataHeader* hdr = reinterpret_cast<ByValUserDataHeader*>(outBlit->hdr);
        hdr->header.Init(UserDataKind::ByVal);
        hdr->pooled = 0;
        hdr->klass = ctx->directStructKlass;
        outBlit->hdrSize = sizeof(ByValUserDataHeader);
        outBlit->payload = fieldPtr;
        outBlit->payloadSize = ctx->directStructSize;
        outBlit->mtRef = mtRef;
        return 5;
#else
        StructMarshal::PushBlittableFast(L, fieldPtr, ctx->directStructKlass, ctx->directStructSize, mtRef);
        return 4;
#endif
    }
    case FastDirectKind::ByValFieldInt32:
    {
        const uint8_t* payload = ExtractValidatedByValPayload(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(payload == nullptr))
            return 0;
        *outInt = *reinterpret_cast<const int32_t*>(payload + ctx->directOffset);
        return 1;
    }
    case FastDirectKind::ByValFieldInt64:
    {
        const uint8_t* payload = ExtractValidatedByValPayload(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(payload == nullptr))
            return 0;
        *outInt = static_cast<lua_Integer>(*reinterpret_cast<const int64_t*>(payload + ctx->directOffset));
        return 1;
    }
    case FastDirectKind::ByValFieldFloat:
    {
        const uint8_t* payload = ExtractValidatedByValPayload(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(payload == nullptr))
            return 0;
        *outNum = static_cast<lua_Number>(*reinterpret_cast<const float*>(payload + ctx->directOffset));
        return 2;
    }
    case FastDirectKind::ByValFieldDouble:
    {
        const uint8_t* payload = ExtractValidatedByValPayload(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(payload == nullptr))
            return 0;
        *outNum = static_cast<lua_Number>(*reinterpret_cast<const double*>(payload + ctx->directOffset));
        return 2;
    }
    case FastDirectKind::ByValFieldBool:
    {
        const uint8_t* payload = ExtractValidatedByValPayload(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(payload == nullptr))
            return 0;
        *outBool = (*reinterpret_cast<const bool*>(payload + ctx->directOffset)) ? 1 : 0;
        return 3;
    }
    case FastDirectKind::StaticFieldInt32:
        if (ZLUA_UNLIKELY(ctx->ownerKlass != nullptr && !ctx->ownerKlass->cctor_finished_or_no_cctor))
            return 0;
        *outInt = *reinterpret_cast<const int32_t*>(ctx->directStaticAddr);
        return 1;
    case FastDirectKind::StaticFieldInt64:
        if (ZLUA_UNLIKELY(ctx->ownerKlass != nullptr && !ctx->ownerKlass->cctor_finished_or_no_cctor))
            return 0;
        *outInt = static_cast<lua_Integer>(*reinterpret_cast<const int64_t*>(ctx->directStaticAddr));
        return 1;
    case FastDirectKind::StaticFieldFloat:
        if (ZLUA_UNLIKELY(ctx->ownerKlass != nullptr && !ctx->ownerKlass->cctor_finished_or_no_cctor))
            return 0;
        *outNum = static_cast<lua_Number>(*reinterpret_cast<const float*>(ctx->directStaticAddr));
        return 2;
    case FastDirectKind::StaticFieldDouble:
        if (ZLUA_UNLIKELY(ctx->ownerKlass != nullptr && !ctx->ownerKlass->cctor_finished_or_no_cctor))
            return 0;
        *outNum = static_cast<lua_Number>(*reinterpret_cast<const double*>(ctx->directStaticAddr));
        return 2;
    case FastDirectKind::StaticFieldBool:
        if (ZLUA_UNLIKELY(ctx->ownerKlass != nullptr && !ctx->ownerKlass->cctor_finished_or_no_cctor))
            return 0;
        *outBool = (*reinterpret_cast<const bool*>(ctx->directStaticAddr)) ? 1 : 0;
        return 3;
    case FastDirectKind::RefObjPropInt32:
    case FastDirectKind::RefObjPropInt64:
    case FastDirectKind::RefObjPropFloat:
    case FastDirectKind::RefObjPropDouble:
    case FastDirectKind::RefObjPropBool:
    {
        if (ZLUA_UNLIKELY(ctx->directGetterFn == nullptr))
            return 0;
        Il2CppObject* o = ExtractValidatedRefObj(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(o == nullptr))
            return 0;
        const MethodInfo* m = ctx->directGetterMethod;
        Il2CppMethodPointer fn = ctx->directGetterFn;
        if (!ctx->directGetSealed)
        {
            m = il2cpp::vm::Object::GetVirtualMethod(o, m);
            if (ZLUA_UNLIKELY(!ZLuaCanDirectCallMethodPointer(m) || il2cpp::vm::Class::IsValuetype(m->klass)))
                return 0;
            fn = m->methodPointer;
        }
        Il2CppException* caught = nullptr;
        int retTag = 0;
#if defined(ZLUA_FASTMT_V3)
        ZLuaFastFrame fastFrame;
        zlua_fast_enter_frame(L, &fastFrame);
#endif
        try
        {
            StructPayloadCallScope scope;
            switch (ctx->directKind)
            {
            case FastDirectKind::RefObjPropInt32:
                *outInt = reinterpret_cast<int32_t (*)(void*, const MethodInfo*)>(fn)(o, m);
                retTag = 1;
                break;
            case FastDirectKind::RefObjPropInt64:
                *outInt = static_cast<lua_Integer>(reinterpret_cast<int64_t (*)(void*, const MethodInfo*)>(fn)(o, m));
                retTag = 1;
                break;
            case FastDirectKind::RefObjPropFloat:
                *outNum = static_cast<lua_Number>(reinterpret_cast<float (*)(void*, const MethodInfo*)>(fn)(o, m));
                retTag = 2;
                break;
            case FastDirectKind::RefObjPropDouble:
                *outNum = static_cast<lua_Number>(reinterpret_cast<double (*)(void*, const MethodInfo*)>(fn)(o, m));
                retTag = 2;
                break;
            case FastDirectKind::RefObjPropBool:
                *outBool = reinterpret_cast<bool (*)(void*, const MethodInfo*)>(fn)(o, m) ? 1 : 0;
                retTag = 3;
                break;
            default:
                break;
            }
        }
        catch (Il2CppExceptionWrapper& e)
        {
            caught = e.ex;
        }
        if (ZLUA_UNLIKELY(caught != nullptr))
        {
            LuaException::CallLuaError(L, caught);
            return 0;
        }
#if defined(ZLUA_FASTMT_V3)
        zlua_fast_leave_frame(L, &fastFrame);
#endif
        return retTag;
    }
    case FastDirectKind::StaticPropInt32:
    case FastDirectKind::StaticPropInt64:
    case FastDirectKind::StaticPropFloat:
    case FastDirectKind::StaticPropDouble:
    case FastDirectKind::StaticPropBool:
    {
        if (ZLUA_UNLIKELY(ctx->directGetterFn == nullptr))
            return 0;
        const MethodInfo* m = ctx->directGetterMethod;
        if (ZLUA_UNLIKELY(m == nullptr || !m->klass->cctor_finished_or_no_cctor))
            return 0;
        Il2CppMethodPointer fn = ctx->directGetterFn;
        Il2CppException* caught = nullptr;
        int retTag = 0;
#if defined(ZLUA_FASTMT_V3)
        ZLuaFastFrame fastFrame;
        zlua_fast_enter_frame(L, &fastFrame);
#endif
        try
        {
            StructPayloadCallScope scope;
            switch (ctx->directKind)
            {
            case FastDirectKind::StaticPropInt32:
                *outInt = reinterpret_cast<int32_t (*)(const MethodInfo*)>(fn)(m);
                retTag = 1;
                break;
            case FastDirectKind::StaticPropInt64:
                *outInt = static_cast<lua_Integer>(reinterpret_cast<int64_t (*)(const MethodInfo*)>(fn)(m));
                retTag = 1;
                break;
            case FastDirectKind::StaticPropFloat:
                *outNum = static_cast<lua_Number>(reinterpret_cast<float (*)(const MethodInfo*)>(fn)(m));
                retTag = 2;
                break;
            case FastDirectKind::StaticPropDouble:
                *outNum = static_cast<lua_Number>(reinterpret_cast<double (*)(const MethodInfo*)>(fn)(m));
                retTag = 2;
                break;
            case FastDirectKind::StaticPropBool:
                *outBool = reinterpret_cast<bool (*)(const MethodInfo*)>(fn)(m) ? 1 : 0;
                retTag = 3;
                break;
            default:
                break;
            }
        }
        catch (Il2CppExceptionWrapper& e)
        {
            caught = e.ex;
        }
        if (ZLUA_UNLIKELY(caught != nullptr))
        {
            LuaException::CallLuaError(L, caught);
            return 0;
        }
#if defined(ZLUA_FASTMT_V3)
        zlua_fast_leave_frame(L, &fastFrame);
#endif
        return retTag;
    }
    default:
        return 0;
    }
}

extern "C" LUA_API int zlua_fast_direct_set(lua_State* L, const void* rawCtx, void* udata,
                                            int valTag, lua_Integer intVal, lua_Number numVal, int boolVal)
{
    using namespace zlua;
    const FastMemberCtx* ctx = static_cast<const FastMemberCtx*>(rawCtx);
    switch (ctx->directKind)
    {
    case FastDirectKind::RefObjFieldInt32:
    {
        if (ZLUA_UNLIKELY(ctx->info.field->isReadOnly || valTag != 1 || intVal < INT32_MIN || intVal > INT32_MAX))
            return 0;
        Il2CppObject* o = ExtractValidatedRefObj(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(o == nullptr))
            return 0;
        *reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(o) + ctx->directOffset) = static_cast<int32_t>(intVal);
        return 1;
    }
    case FastDirectKind::RefObjFieldInt64:
    {
        if (ZLUA_UNLIKELY(ctx->info.field->isReadOnly || valTag != 1))
            return 0;
        Il2CppObject* o = ExtractValidatedRefObj(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(o == nullptr))
            return 0;
        *reinterpret_cast<int64_t*>(reinterpret_cast<uint8_t*>(o) + ctx->directOffset) = static_cast<int64_t>(intVal);
        return 1;
    }
    case FastDirectKind::RefObjFieldFloat:
    {
        if (ZLUA_UNLIKELY(ctx->info.field->isReadOnly || (valTag != 1 && valTag != 2)))
            return 0;
        Il2CppObject* o = ExtractValidatedRefObj(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(o == nullptr))
            return 0;
        *reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(o) + ctx->directOffset) = (valTag == 2) ? static_cast<float>(numVal) : static_cast<float>(intVal);
        return 1;
    }
    case FastDirectKind::RefObjFieldDouble:
    {
        if (ZLUA_UNLIKELY(ctx->info.field->isReadOnly || (valTag != 1 && valTag != 2)))
            return 0;
        Il2CppObject* o = ExtractValidatedRefObj(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(o == nullptr))
            return 0;
        *reinterpret_cast<double*>(reinterpret_cast<uint8_t*>(o) + ctx->directOffset) = (valTag == 2) ? static_cast<double>(numVal) : static_cast<double>(intVal);
        return 1;
    }
    case FastDirectKind::RefObjFieldBool:
    {
        if (ZLUA_UNLIKELY(ctx->info.field->isReadOnly || valTag != 3))
            return 0;
        Il2CppObject* o = ExtractValidatedRefObj(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(o == nullptr))
            return 0;
        *reinterpret_cast<bool*>(reinterpret_cast<uint8_t*>(o) + ctx->directOffset) = (boolVal != 0);
        return 1;
    }
    case FastDirectKind::ByValFieldInt32:
    {
        if (ZLUA_UNLIKELY(ctx->info.field->isReadOnly || valTag != 1 || intVal < INT32_MIN || intVal > INT32_MAX))
            return 0;
        uint8_t* payload = ExtractValidatedByValPayload(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(payload == nullptr))
            return 0;
        *reinterpret_cast<int32_t*>(payload + ctx->directOffset) = static_cast<int32_t>(intVal);
        return 1;
    }
    case FastDirectKind::ByValFieldInt64:
    {
        if (ZLUA_UNLIKELY(ctx->info.field->isReadOnly || valTag != 1))
            return 0;
        uint8_t* payload = ExtractValidatedByValPayload(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(payload == nullptr))
            return 0;
        *reinterpret_cast<int64_t*>(payload + ctx->directOffset) = static_cast<int64_t>(intVal);
        return 1;
    }
    case FastDirectKind::ByValFieldFloat:
    {
        if (ZLUA_UNLIKELY(ctx->info.field->isReadOnly || (valTag != 1 && valTag != 2)))
            return 0;
        uint8_t* payload = ExtractValidatedByValPayload(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(payload == nullptr))
            return 0;
        *reinterpret_cast<float*>(payload + ctx->directOffset) = (valTag == 2) ? static_cast<float>(numVal) : static_cast<float>(intVal);
        return 1;
    }
    case FastDirectKind::ByValFieldDouble:
    {
        if (ZLUA_UNLIKELY(ctx->info.field->isReadOnly || (valTag != 1 && valTag != 2)))
            return 0;
        uint8_t* payload = ExtractValidatedByValPayload(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(payload == nullptr))
            return 0;
        *reinterpret_cast<double*>(payload + ctx->directOffset) = (valTag == 2) ? static_cast<double>(numVal) : static_cast<double>(intVal);
        return 1;
    }
    case FastDirectKind::ByValFieldBool:
    {
        if (ZLUA_UNLIKELY(ctx->info.field->isReadOnly || valTag != 3))
            return 0;
        uint8_t* payload = ExtractValidatedByValPayload(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(payload == nullptr))
            return 0;
        *reinterpret_cast<bool*>(payload + ctx->directOffset) = (boolVal != 0);
        return 1;
    }
    case FastDirectKind::StaticFieldInt32:
    {
        if (ZLUA_UNLIKELY(ctx->info.field->isReadOnly || (ctx->ownerKlass != nullptr && !ctx->ownerKlass->cctor_finished_or_no_cctor) || valTag != 1 || intVal < INT32_MIN || intVal > INT32_MAX))
            return 0;
        *reinterpret_cast<int32_t*>(ctx->directStaticAddr) = static_cast<int32_t>(intVal);
        return 1;
    }
    case FastDirectKind::StaticFieldInt64:
    {
        if (ZLUA_UNLIKELY(ctx->info.field->isReadOnly || (ctx->ownerKlass != nullptr && !ctx->ownerKlass->cctor_finished_or_no_cctor) || valTag != 1))
            return 0;
        *reinterpret_cast<int64_t*>(ctx->directStaticAddr) = static_cast<int64_t>(intVal);
        return 1;
    }
    case FastDirectKind::StaticFieldFloat:
    {
        if (ZLUA_UNLIKELY(ctx->info.field->isReadOnly || (ctx->ownerKlass != nullptr && !ctx->ownerKlass->cctor_finished_or_no_cctor) || (valTag != 1 && valTag != 2)))
            return 0;
        *reinterpret_cast<float*>(ctx->directStaticAddr) = (valTag == 2) ? static_cast<float>(numVal) : static_cast<float>(intVal);
        return 1;
    }
    case FastDirectKind::StaticFieldDouble:
    {
        if (ZLUA_UNLIKELY(ctx->info.field->isReadOnly || (ctx->ownerKlass != nullptr && !ctx->ownerKlass->cctor_finished_or_no_cctor) || (valTag != 1 && valTag != 2)))
            return 0;
        *reinterpret_cast<double*>(ctx->directStaticAddr) = (valTag == 2) ? static_cast<double>(numVal) : static_cast<double>(intVal);
        return 1;
    }
    case FastDirectKind::StaticFieldBool:
    {
        if (ZLUA_UNLIKELY(ctx->info.field->isReadOnly || (ctx->ownerKlass != nullptr && !ctx->ownerKlass->cctor_finished_or_no_cctor) || valTag != 3))
            return 0;
        *reinterpret_cast<bool*>(ctx->directStaticAddr) = (boolVal != 0);
        return 1;
    }
    case FastDirectKind::RefObjPropInt32:
    case FastDirectKind::RefObjPropInt64:
    case FastDirectKind::RefObjPropFloat:
    case FastDirectKind::RefObjPropDouble:
    case FastDirectKind::RefObjPropBool:
    {
        if (ZLUA_UNLIKELY(ctx->directSetterFn == nullptr))
            return 0;
        if (ctx->directKind == FastDirectKind::RefObjPropInt32 && (valTag != 1 || intVal < INT32_MIN || intVal > INT32_MAX))
            return 0;
        if (ctx->directKind == FastDirectKind::RefObjPropInt64 && valTag != 1)
            return 0;
        if ((ctx->directKind == FastDirectKind::RefObjPropFloat || ctx->directKind == FastDirectKind::RefObjPropDouble) && valTag != 1 && valTag != 2)
            return 0;
        if (ctx->directKind == FastDirectKind::RefObjPropBool && valTag != 3)
            return 0;

        Il2CppObject* o = ExtractValidatedRefObj(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(o == nullptr))
            return 0;
        const MethodInfo* m = ctx->directSetterMethod;
        Il2CppMethodPointer fn = ctx->directSetterFn;
        if (!ctx->directSetSealed)
        {
            m = il2cpp::vm::Object::GetVirtualMethod(o, m);
            if (ZLUA_UNLIKELY(!ZLuaCanDirectCallMethodPointer(m) || il2cpp::vm::Class::IsValuetype(m->klass)))
                return 0;
            fn = m->methodPointer;
        }
        Il2CppException* caught = nullptr;
        int ok = 0;
#if defined(ZLUA_FASTMT_V3)
        ZLuaFastFrame fastFrame;
        zlua_fast_enter_frame(L, &fastFrame);
#endif
        try
        {
            StructPayloadCallScope scope;
            switch (ctx->directKind)
            {
            case FastDirectKind::RefObjPropInt32:
                reinterpret_cast<void (*)(void*, int32_t, const MethodInfo*)>(fn)(o, static_cast<int32_t>(intVal), m);
                ok = 1;
                break;
            case FastDirectKind::RefObjPropInt64:
                reinterpret_cast<void (*)(void*, int64_t, const MethodInfo*)>(fn)(o, static_cast<int64_t>(intVal), m);
                ok = 1;
                break;
            case FastDirectKind::RefObjPropFloat:
                reinterpret_cast<void (*)(void*, float, const MethodInfo*)>(fn)(o, (valTag == 2) ? static_cast<float>(numVal) : static_cast<float>(intVal), m);
                ok = 1;
                break;
            case FastDirectKind::RefObjPropDouble:
                reinterpret_cast<void (*)(void*, double, const MethodInfo*)>(fn)(o, (valTag == 2) ? static_cast<double>(numVal) : static_cast<double>(intVal), m);
                ok = 1;
                break;
            case FastDirectKind::RefObjPropBool:
                reinterpret_cast<void (*)(void*, bool, const MethodInfo*)>(fn)(o, boolVal != 0, m);
                ok = 1;
                break;
            default:
                break;
            }
        }
        catch (Il2CppExceptionWrapper& e)
        {
            caught = e.ex;
        }
        if (ZLUA_UNLIKELY(caught != nullptr))
        {
            LuaException::CallLuaError(L, caught);
            return 0;
        }
#if defined(ZLUA_FASTMT_V3)
        zlua_fast_leave_frame(L, &fastFrame);
#endif
        return ok;
    }
    default:
        return 0;
    }
}

extern "C" LUA_API int zlua_fast_array_get(lua_State* L, void* udata, lua_Integer index,
                                           lua_Integer* outInt, lua_Number* outNum, int* outBool)
{
    using namespace zlua;
    (void)L;
    if (ZLUA_UNLIKELY(udata == nullptr))
        return 0;
    const ZLuaObjectUserData* ud = reinterpret_cast<const ZLuaObjectUserData*>(udata);
    if (ZLUA_UNLIKELY(!ud->header.IsByObj()))
        return 0;
    Il2CppArray* arr = reinterpret_cast<Il2CppArray*>(ud->obj);
    if (ZLUA_UNLIKELY(arr == nullptr || arr->bounds != nullptr || arr->klass->rank != 1 || index < 0 ||
                      static_cast<uint64_t>(index) >= static_cast<uint64_t>(arr->max_length)))
        return 0;

    const Il2CppTypeEnum et = arr->klass->element_class->byval_arg.type;
    const void* base = il2cpp::vm::Array::GetFirstElementAddress(arr);
    switch (et)
    {
    case IL2CPP_TYPE_I4:
        *outInt = static_cast<const int32_t*>(base)[index];
        return 1;
    case IL2CPP_TYPE_U4:
        *outInt = static_cast<lua_Integer>(static_cast<const uint32_t*>(base)[index]);
        return 1;
    case IL2CPP_TYPE_I8:
        *outInt = static_cast<lua_Integer>(static_cast<const int64_t*>(base)[index]);
        return 1;
    case IL2CPP_TYPE_R4:
        *outNum = static_cast<lua_Number>(static_cast<const float*>(base)[index]);
        return 2;
    case IL2CPP_TYPE_R8:
        *outNum = static_cast<lua_Number>(static_cast<const double*>(base)[index]);
        return 2;
    case IL2CPP_TYPE_BOOLEAN:
        *outBool = static_cast<const bool*>(base)[index] ? 1 : 0;
        return 3;
    default:
        return 0;
    }
}

extern "C" LUA_API int zlua_fast_array_set(lua_State* L, void* udata, lua_Integer index,
                                           int valTag, lua_Integer intVal, lua_Number numVal, int boolVal)
{
    using namespace zlua;
    (void)L;
    if (ZLUA_UNLIKELY(udata == nullptr))
        return 0;
    const ZLuaObjectUserData* ud = reinterpret_cast<const ZLuaObjectUserData*>(udata);
    if (ZLUA_UNLIKELY(!ud->header.IsByObj()))
        return 0;
    Il2CppArray* arr = reinterpret_cast<Il2CppArray*>(ud->obj);
    if (ZLUA_UNLIKELY(arr == nullptr || arr->bounds != nullptr || arr->klass->rank != 1 || index < 0 ||
                      static_cast<uint64_t>(index) >= static_cast<uint64_t>(arr->max_length)))
        return 0;

    const Il2CppTypeEnum et = arr->klass->element_class->byval_arg.type;
    void* base = il2cpp::vm::Array::GetFirstElementAddress(arr);
    switch (et)
    {
    case IL2CPP_TYPE_I4:
        if (ZLUA_UNLIKELY(valTag != 1 || intVal < INT32_MIN || intVal > INT32_MAX))
            return 0;
        static_cast<int32_t*>(base)[index] = static_cast<int32_t>(intVal);
        return 1;
    case IL2CPP_TYPE_I8:
        if (ZLUA_UNLIKELY(valTag != 1))
            return 0;
        static_cast<int64_t*>(base)[index] = static_cast<int64_t>(intVal);
        return 1;
    case IL2CPP_TYPE_R4:
        if (ZLUA_UNLIKELY(valTag != 1 && valTag != 2))
            return 0;
        static_cast<float*>(base)[index] = (valTag == 2) ? static_cast<float>(numVal) : static_cast<float>(intVal);
        return 1;
    case IL2CPP_TYPE_R8:
        if (ZLUA_UNLIKELY(valTag != 1 && valTag != 2))
            return 0;
        static_cast<double*>(base)[index] = (valTag == 2) ? static_cast<double>(numVal) : static_cast<double>(intVal);
        return 1;
    case IL2CPP_TYPE_BOOLEAN:
        if (ZLUA_UNLIKELY(valTag != 3))
            return 0;
        static_cast<bool*>(base)[index] = (boolVal != 0);
        return 1;
    default:
        return 0;
    }
}

#if defined(ZLUA_FASTMT_V3)
namespace
{
struct BlitF2 { float a, b; };
struct BlitF3 { float a, b, c; };
struct BlitF4 { float a, b, c, d; };

static inline bool ExtractInt32Arg(const TValue& a, int32_t& out)
{
    if (ZLUA_LIKELY(ttisinteger(&a)))
    {
        const lua_Integer v = ivalue(&a);
        if (ZLUA_LIKELY(v >= INT32_MIN && v <= INT32_MAX))
        {
            out = static_cast<int32_t>(v);
            return true;
        }
    }
    return false;
}

static inline bool ExtractFloatArg(const TValue& a, float& out)
{
    if (ttisfloat(&a)) { out = static_cast<float>(fltvalue(&a)); return true; }
    if (ttisinteger(&a)) { out = static_cast<float>(ivalue(&a)); return true; }
    return false;
}

static inline bool ExtractDoubleArg(const TValue& a, double& out)
{
    if (ttisfloat(&a)) { out = static_cast<double>(fltvalue(&a)); return true; }
    if (ttisinteger(&a)) { out = static_cast<double>(ivalue(&a)); return true; }
    return false;
}

static inline Il2CppObject* ExtractRefSelf(const TValue& a, Il2CppClass* expectedKlass)
{
    if (ZLUA_UNLIKELY(!ttisfulluserdata(&a)))
        return nullptr;
    const Udata* u = uvalue(&a);
    if (ZLUA_UNLIKELY(u->len < sizeof(zlua::ZLuaObjectUserData)))
        return nullptr;
    const zlua::ZLuaObjectUserData* ud = reinterpret_cast<const zlua::ZLuaObjectUserData*>(getudatamem(u));
    if (ZLUA_UNLIKELY(!ud->header.IsByObj()))
        return nullptr;
    Il2CppObject* obj = ud->obj;
    if (ZLUA_UNLIKELY(obj == nullptr))
        return nullptr;
    if (ZLUA_UNLIKELY(expectedKlass != nullptr && obj->klass != expectedKlass && !il2cpp::vm::Class::IsAssignableFrom(expectedKlass, obj->klass)))
        return nullptr;
    return obj;
}

static inline const uint8_t* ExtractBlittablePayload(const TValue& a, Il2CppClass* expectedKlass, size_t expectedSize)
{
    if (ZLUA_UNLIKELY(!ttisfulluserdata(&a)))
        return nullptr;
    const Udata* u = uvalue(&a);
    if (ZLUA_UNLIKELY(u->len < sizeof(zlua::ByValUserDataHeader) + expectedSize))
        return nullptr;
    const zlua::ByValUserDataHeader* hdr = reinterpret_cast<const zlua::ByValUserDataHeader*>(getudatamem(u));
    if (ZLUA_UNLIKELY(!hdr->header.IsByVal() || hdr->pooled != 0 || hdr->klass != expectedKlass))
        return nullptr;
    return hdr->InlinePayload();
}

static inline bool CanExtractStringArg(const TValue& a)
{
    if (ZLUA_LIKELY(ttisshrstring(&a)))
        return true;
    if (ttislngstring(&a))
        return tsvalue(&a)->u.lnglen <= static_cast<size_t>(INT32_MAX);
    return ttisnil(&a);
}

static inline Il2CppString* ExtractStringArgInTry(const TValue& a)
{
    if (ZLUA_LIKELY(ttisshrstring(&a)))
    {
        const TString* ts = tsvalue(&a);
        return zlua::StringMarshal::PopFromRawUtf8(getstr(ts), ts->shrlen, ts->hash);
    }
    if (ttislngstring(&a))
    {
        const TString* ts = tsvalue(&a);
        return zlua::StringMarshal::PopFromRawUtf8(getstr(ts), ts->u.lnglen, 0);
    }
    return nullptr;
}

static inline void PackBlittableResult(ZLuaFastCallResult* outRes, Il2CppClass* klass, int mtRef, const void* payload, size_t payloadSize)
{
    static_assert(sizeof(zlua::ByValUserDataHeader) + 64 <= sizeof(outRes->u.blit.buf), "Blit buf too small");
    zlua::ByValUserDataHeader* hdr = reinterpret_cast<zlua::ByValUserDataHeader*>(outRes->u.blit.buf);
    hdr->header.Init(zlua::UserDataKind::ByVal);
    hdr->pooled = 0;
    hdr->klass = klass;
    std::memcpy(outRes->u.blit.buf + sizeof(zlua::ByValUserDataHeader), payload, payloadSize);
    outRes->u.blit.totalSize = sizeof(zlua::ByValUserDataHeader) + payloadSize;
    outRes->u.blit.mtRef = mtRef;
    outRes->retTag = 5;
    outRes->status = 1;
}

static inline bool ResolveVirtualIfNeeded(Il2CppObject* self, const zlua::MethodMarshalCtx* ctx, const MethodInfo*& m, Il2CppMethodPointer& fn)
{
    m = ctx->method;
    fn = ctx->fastFn;
    if (!ctx->sealed)
    {
        m = il2cpp::vm::Object::GetVirtualMethod(self, m);
        if (ZLUA_UNLIKELY(!zlua::ZLuaCanDirectCallMethodPointer(m) || il2cpp::vm::Class::IsValuetype(m->klass)))
            return false;
        fn = m->methodPointer;
    }
    return true;
}

static void InvokeFastMethodCtx(lua_State* L, const zlua::MethodMarshalCtx* ctx, int nargs, const TValue* args, ZLuaFastCallResult* outRes)
{
    using namespace zlua;
    const FastCallSig sig = ctx->fastSig;
    if (sig == FastCallSig::None)
        return;

    switch (sig)
    {
    case FastCallSig::Static_Void_RetVoid:
    {
        if (ZLUA_UNLIKELY(nargs != 0 || !ctx->method->klass->cctor_finished_or_no_cctor)) return;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            reinterpret_cast<void (*)(const MethodInfo*)>(ctx->fastFn)(ctx->method);
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
        outRes->retTag = 0;
        outRes->status = 1;
        return;
    }
    case FastCallSig::Static_I4_RetI4:
    {
        int32_t a0;
        if (ZLUA_UNLIKELY(nargs != 1 || !ctx->method->klass->cctor_finished_or_no_cctor || !ExtractInt32Arg(args[0], a0))) return;
        int32_t r = 0;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            r = reinterpret_cast<int32_t (*)(int32_t, const MethodInfo*)>(ctx->fastFn)(a0, ctx->method);
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
        outRes->u.i = r;
        outRes->retTag = 1;
        outRes->status = 1;
        return;
    }
    case FastCallSig::Static_I4_I4_RetI4:
    {
        int32_t a0, a1;
        if (ZLUA_UNLIKELY(nargs != 2 || !ctx->method->klass->cctor_finished_or_no_cctor || !ExtractInt32Arg(args[0], a0) || !ExtractInt32Arg(args[1], a1))) return;
        int32_t r = 0;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            r = reinterpret_cast<int32_t (*)(int32_t, int32_t, const MethodInfo*)>(ctx->fastFn)(a0, a1, ctx->method);
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
        outRes->u.i = r;
        outRes->retTag = 1;
        outRes->status = 1;
        return;
    }
    case FastCallSig::Static_F4_F4_RetF4:
    {
        float a0, a1;
        if (ZLUA_UNLIKELY(nargs != 2 || !ctx->method->klass->cctor_finished_or_no_cctor || !ExtractFloatArg(args[0], a0) || !ExtractFloatArg(args[1], a1))) return;
        float r = 0.0f;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            r = reinterpret_cast<float (*)(float, float, const MethodInfo*)>(ctx->fastFn)(a0, a1, ctx->method);
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
        outRes->u.n = static_cast<lua_Number>(r);
        outRes->retTag = 2;
        outRes->status = 1;
        return;
    }
    case FastCallSig::Static_F8_F8_RetF8:
    {
        double a0, a1;
        if (ZLUA_UNLIKELY(nargs != 2 || !ctx->method->klass->cctor_finished_or_no_cctor || !ExtractDoubleArg(args[0], a0) || !ExtractDoubleArg(args[1], a1))) return;
        double r = 0.0;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            r = reinterpret_cast<double (*)(double, double, const MethodInfo*)>(ctx->fastFn)(a0, a1, ctx->method);
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
        outRes->u.n = static_cast<lua_Number>(r);
        outRes->retTag = 2;
        outRes->status = 1;
        return;
    }
    case FastCallSig::Static_F2_F2_RetF2:
    case FastCallSig::Static_F3_F3_RetF3:
    case FastCallSig::Static_F4S_F4S_RetF4S:
    {
        if (ZLUA_UNLIKELY(nargs != 2 || !ctx->method->klass->cctor_finished_or_no_cctor)) return;
        const size_t expectedSize = (sig == FastCallSig::Static_F3_F3_RetF3) ? sizeof(BlitF3)
            : (sig == FastCallSig::Static_F2_F2_RetF2 ? sizeof(BlitF2) : sizeof(BlitF4));
        const uint8_t* p0 = ExtractBlittablePayload(args[0], ctx->fastArg0Klass, expectedSize);
        const uint8_t* p1 = ExtractBlittablePayload(args[1], ctx->fastArg1Klass, expectedSize);
        if (ZLUA_UNLIKELY(p0 == nullptr || p1 == nullptr)) return;
        const int mtRef = MarshalMeta::TryGetCachedByValMetatableRef(ctx->retMeta);
        if (ZLUA_UNLIKELY(mtRef <= 0)) return;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            if (sig == FastCallSig::Static_F3_F3_RetF3)
            {
                BlitF3 r = reinterpret_cast<BlitF3 (*)(BlitF3, BlitF3, const MethodInfo*)>(ctx->fastFn)(
                    *reinterpret_cast<const BlitF3*>(p0), *reinterpret_cast<const BlitF3*>(p1), ctx->method);
                PackBlittableResult(outRes, ctx->fastRetKlass, mtRef, &r, sizeof(BlitF3));
            }
            else if (sig == FastCallSig::Static_F2_F2_RetF2)
            {
                BlitF2 r = reinterpret_cast<BlitF2 (*)(BlitF2, BlitF2, const MethodInfo*)>(ctx->fastFn)(
                    *reinterpret_cast<const BlitF2*>(p0), *reinterpret_cast<const BlitF2*>(p1), ctx->method);
                PackBlittableResult(outRes, ctx->fastRetKlass, mtRef, &r, sizeof(BlitF2));
            }
            else
            {
                BlitF4 r = reinterpret_cast<BlitF4 (*)(BlitF4, BlitF4, const MethodInfo*)>(ctx->fastFn)(
                    *reinterpret_cast<const BlitF4*>(p0), *reinterpret_cast<const BlitF4*>(p1), ctx->method);
                PackBlittableResult(outRes, ctx->fastRetKlass, mtRef, &r, sizeof(BlitF4));
            }
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
        return;
    }
    case FastCallSig::InstRef_Void_RetVoid:
    {
        if (ZLUA_UNLIKELY(nargs != 1)) return;
        Il2CppObject* self = ExtractRefSelf(args[0], ctx->method->klass);
        if (ZLUA_UNLIKELY(self == nullptr)) return;
        const MethodInfo* m;
        Il2CppMethodPointer fn;
        if (ZLUA_UNLIKELY(!ResolveVirtualIfNeeded(self, ctx, m, fn))) return;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            reinterpret_cast<void (*)(void*, const MethodInfo*)>(fn)(self, m);
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
        outRes->retTag = 0;
        outRes->status = 1;
        return;
    }
    case FastCallSig::InstRef_Void_RetI4:
    {
        if (ZLUA_UNLIKELY(nargs != 1)) return;
        Il2CppObject* self = ExtractRefSelf(args[0], ctx->method->klass);
        if (ZLUA_UNLIKELY(self == nullptr)) return;
        const MethodInfo* m;
        Il2CppMethodPointer fn;
        if (ZLUA_UNLIKELY(!ResolveVirtualIfNeeded(self, ctx, m, fn))) return;
        int32_t r = 0;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            r = reinterpret_cast<int32_t (*)(void*, const MethodInfo*)>(fn)(self, m);
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
        outRes->u.i = r;
        outRes->retTag = 1;
        outRes->status = 1;
        return;
    }
    case FastCallSig::InstRef_I4_RetVoid:
    {
        int32_t a0;
        if (ZLUA_UNLIKELY(nargs != 2 || !ExtractInt32Arg(args[1], a0))) return;
        Il2CppObject* self = ExtractRefSelf(args[0], ctx->method->klass);
        if (ZLUA_UNLIKELY(self == nullptr)) return;
        const MethodInfo* m;
        Il2CppMethodPointer fn;
        if (ZLUA_UNLIKELY(!ResolveVirtualIfNeeded(self, ctx, m, fn))) return;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            reinterpret_cast<void (*)(void*, int32_t, const MethodInfo*)>(fn)(self, a0, m);
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
        outRes->retTag = 0;
        outRes->status = 1;
        return;
    }
    case FastCallSig::InstRef_I4_RetI4:
    {
        int32_t a0;
        if (ZLUA_UNLIKELY(nargs != 2 || !ExtractInt32Arg(args[1], a0))) return;
        Il2CppObject* self = ExtractRefSelf(args[0], ctx->method->klass);
        if (ZLUA_UNLIKELY(self == nullptr)) return;
        const MethodInfo* m;
        Il2CppMethodPointer fn;
        if (ZLUA_UNLIKELY(!ResolveVirtualIfNeeded(self, ctx, m, fn))) return;
        int32_t r = 0;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            r = reinterpret_cast<int32_t (*)(void*, int32_t, const MethodInfo*)>(fn)(self, a0, m);
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
        outRes->u.i = r;
        outRes->retTag = 1;
        outRes->status = 1;
        return;
    }
    case FastCallSig::InstRef_I4_I4_RetI4:
    {
        int32_t a0, a1;
        if (ZLUA_UNLIKELY(nargs != 3 || !ExtractInt32Arg(args[1], a0) || !ExtractInt32Arg(args[2], a1))) return;
        Il2CppObject* self = ExtractRefSelf(args[0], ctx->method->klass);
        if (ZLUA_UNLIKELY(self == nullptr)) return;
        const MethodInfo* m;
        Il2CppMethodPointer fn;
        if (ZLUA_UNLIKELY(!ResolveVirtualIfNeeded(self, ctx, m, fn))) return;
        int32_t r = 0;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            r = reinterpret_cast<int32_t (*)(void*, int32_t, int32_t, const MethodInfo*)>(fn)(self, a0, a1, m);
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
        outRes->u.i = r;
        outRes->retTag = 1;
        outRes->status = 1;
        return;
    }
    case FastCallSig::InstRef_I4_I4_RetVoid:
    {
        int32_t a0, a1;
        if (ZLUA_UNLIKELY(nargs != 3 || !ExtractInt32Arg(args[1], a0) || !ExtractInt32Arg(args[2], a1))) return;
        Il2CppObject* self = ExtractRefSelf(args[0], ctx->method->klass);
        if (ZLUA_UNLIKELY(self == nullptr)) return;
        const MethodInfo* m;
        Il2CppMethodPointer fn;
        if (ZLUA_UNLIKELY(!ResolveVirtualIfNeeded(self, ctx, m, fn))) return;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            reinterpret_cast<void (*)(void*, int32_t, int32_t, const MethodInfo*)>(fn)(self, a0, a1, m);
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
        outRes->retTag = 0;
        outRes->status = 1;
        return;
    }
    case FastCallSig::InstRef_Obj_RetI4:
    case FastCallSig::InstRef_Obj_RetVoid:
    {
        if (ZLUA_UNLIKELY(nargs != 2)) return;
        Il2CppObject* self = ExtractRefSelf(args[0], ctx->method->klass);
        if (ZLUA_UNLIKELY(self == nullptr)) return;
        Il2CppObject* argObj = nullptr;
        if (ttisfulluserdata(&args[1]))
        {
            const Udata* au = uvalue(&args[1]);
            if (ZLUA_UNLIKELY(au->len < sizeof(ZLuaObjectUserData))) return;
            const ZLuaObjectUserData* aud = reinterpret_cast<const ZLuaObjectUserData*>(getudatamem(au));
            if (ZLUA_UNLIKELY(!aud->header.IsByObj())) return;
            argObj = aud->obj;
            if (ZLUA_UNLIKELY(argObj != nullptr && MetadataUtil::IsXLuaRawObject(argObj))) return;
            if (ZLUA_UNLIKELY(argObj != nullptr && argObj->klass != ctx->fastArg0Klass && !il2cpp::vm::Class::IsAssignableFrom(ctx->fastArg0Klass, argObj->klass)))
                return;
        }
        else if (!ttisnil(&args[1]))
        {
            return;
        }
        const MethodInfo* m;
        Il2CppMethodPointer fn;
        if (ZLUA_UNLIKELY(!ResolveVirtualIfNeeded(self, ctx, m, fn))) return;
        Il2CppException* caught = nullptr;
        if (sig == FastCallSig::InstRef_Obj_RetI4)
        {
            int32_t r = 0;
            try
            {
                StructPayloadCallScope scope;
                r = reinterpret_cast<int32_t (*)(void*, Il2CppObject*, const MethodInfo*)>(fn)(self, argObj, m);
            }
            catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
            if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
            outRes->u.i = r;
            outRes->retTag = 1;
            outRes->status = 1;
        }
        else
        {
            try
            {
                StructPayloadCallScope scope;
                reinterpret_cast<void (*)(void*, Il2CppObject*, const MethodInfo*)>(fn)(self, argObj, m);
            }
            catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
            if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
            outRes->retTag = 0;
            outRes->status = 1;
        }
        return;
    }
    case FastCallSig::InstRef_Str_RetI4:
    {
        if (ZLUA_UNLIKELY(nargs != 2 || !CanExtractStringArg(args[1]))) return;
        Il2CppObject* self = ExtractRefSelf(args[0], ctx->method->klass);
        if (ZLUA_UNLIKELY(self == nullptr)) return;
        const MethodInfo* m;
        Il2CppMethodPointer fn;
        if (ZLUA_UNLIKELY(!ResolveVirtualIfNeeded(self, ctx, m, fn))) return;
        int32_t r = 0;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            Il2CppString* strObj = ExtractStringArgInTry(args[1]);
            r = reinterpret_cast<int32_t (*)(void*, Il2CppString*, const MethodInfo*)>(fn)(self, strObj, m);
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
        outRes->u.i = r;
        outRes->retTag = 1;
        outRes->status = 1;
        return;
    }
    case FastCallSig::InstRef_Str_I4_RetVoid:
    {
        int32_t a1;
        if (ZLUA_UNLIKELY(nargs != 3 || !ExtractInt32Arg(args[2], a1) || !CanExtractStringArg(args[1]))) return;
        Il2CppObject* self = ExtractRefSelf(args[0], ctx->method->klass);
        if (ZLUA_UNLIKELY(self == nullptr)) return;
        const MethodInfo* m;
        Il2CppMethodPointer fn;
        if (ZLUA_UNLIKELY(!ResolveVirtualIfNeeded(self, ctx, m, fn))) return;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            Il2CppString* strObj = ExtractStringArgInTry(args[1]);
            reinterpret_cast<void (*)(void*, Il2CppString*, int32_t, const MethodInfo*)>(fn)(self, strObj, a1, m);
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
        outRes->retTag = 0;
        outRes->status = 1;
        return;
    }
    case FastCallSig::InstRef_F2_RetF2:
    case FastCallSig::InstRef_F3_RetF3:
    case FastCallSig::InstRef_F4S_RetF4S:
    {
        if (ZLUA_UNLIKELY(nargs != 2)) return;
        Il2CppObject* self = ExtractRefSelf(args[0], ctx->method->klass);
        if (ZLUA_UNLIKELY(self == nullptr)) return;
        const size_t expectedSize = (sig == FastCallSig::InstRef_F3_RetF3) ? sizeof(BlitF3)
            : (sig == FastCallSig::InstRef_F2_RetF2 ? sizeof(BlitF2) : sizeof(BlitF4));
        const uint8_t* p0 = ExtractBlittablePayload(args[1], ctx->fastArg0Klass, expectedSize);
        if (ZLUA_UNLIKELY(p0 == nullptr)) return;
        const int mtRef = MarshalMeta::TryGetCachedByValMetatableRef(ctx->retMeta);
        if (ZLUA_UNLIKELY(mtRef <= 0)) return;
        const MethodInfo* m;
        Il2CppMethodPointer fn;
        if (ZLUA_UNLIKELY(!ResolveVirtualIfNeeded(self, ctx, m, fn))) return;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            if (sig == FastCallSig::InstRef_F3_RetF3)
            {
                BlitF3 r = reinterpret_cast<BlitF3 (*)(void*, BlitF3, const MethodInfo*)>(fn)(
                    self, *reinterpret_cast<const BlitF3*>(p0), m);
                PackBlittableResult(outRes, ctx->fastRetKlass, mtRef, &r, sizeof(BlitF3));
            }
            else if (sig == FastCallSig::InstRef_F2_RetF2)
            {
                BlitF2 r = reinterpret_cast<BlitF2 (*)(void*, BlitF2, const MethodInfo*)>(fn)(
                    self, *reinterpret_cast<const BlitF2*>(p0), m);
                PackBlittableResult(outRes, ctx->fastRetKlass, mtRef, &r, sizeof(BlitF2));
            }
            else
            {
                BlitF4 r = reinterpret_cast<BlitF4 (*)(void*, BlitF4, const MethodInfo*)>(fn)(
                    self, *reinterpret_cast<const BlitF4*>(p0), m);
                PackBlittableResult(outRes, ctx->fastRetKlass, mtRef, &r, sizeof(BlitF4));
            }
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
        return;
    }
    default:
        return;
    }
}
} // anonymous namespace

extern "C" LUA_API void zlua_fast_invoke_method(lua_State* L, int callKind, const void* ctxOrGroups,
                                                int nargs, const TValue* args, ZLuaFastCallResult* outRes)
{
    using namespace zlua;
    if (callKind == 2 || callKind == 1)
    {
        InvokeFastMethodCtx(L, static_cast<const MethodMarshalCtx*>(ctxOrGroups), nargs, args, outRes);
        return;
    }
    if (callKind == 3)
    {
        // Instance overloaded method group: O(1) 1-arg unambiguous dispatch.
        if (ZLUA_LIKELY(nargs == 2))
        {
            const MethodGroups* groups = static_cast<const MethodGroups*>(ctxOrGroups);
            const MethodGroup* grp = groups->smallArgCountMethodGroups[1];
            if (ZLUA_LIKELY(grp != nullptr))
            {
                const MethodMarshalCtx* target = nullptr;
                const TValue& a1 = args[1];
                if (ttisnumber(&a1))
                    target = grp->fastNumMethod;
                else if (ttisstring(&a1))
                    target = grp->fastStrMethod;
                else if (ttisboolean(&a1))
                    target = grp->fastBoolMethod;
                if (ZLUA_LIKELY(target != nullptr && target->fastSig != FastCallSig::None))
                {
                    InvokeFastMethodCtx(L, target, nargs, args, outRes);
                }
            }
        }
        return;
    }
    if (callKind == 4)
    {
        // ValueType __call constructor: args[0] = typeTable, args[1..] = ctor args.
        const TypeBinding* binding = static_cast<const TypeBinding*>(ctxOrGroups);
        const uint8_t arity = binding->fastStructCtorSig;
        if (ZLUA_UNLIKELY(arity == 0 || binding->byValMetatableRef <= 0 || nargs != static_cast<int>(arity) + 1 ||
                          !binding->klass->cctor_finished_or_no_cctor))
            return;
        float f0, f1, f2 = 0.0f, f3 = 0.0f;
        if (ZLUA_UNLIKELY(!ExtractFloatArg(args[1], f0) || !ExtractFloatArg(args[2], f1)))
            return;
        if (arity >= 3 && ZLUA_UNLIKELY(!ExtractFloatArg(args[3], f2)))
            return;
        if (arity >= 4 && ZLUA_UNLIKELY(!ExtractFloatArg(args[4], f3)))
            return;

        static_assert(sizeof(ByValUserDataHeader) + 64 <= sizeof(outRes->u.blit.buf), "Blit buf too small");
        ByValUserDataHeader* hdr = reinterpret_cast<ByValUserDataHeader*>(outRes->u.blit.buf);
        hdr->header.Init(UserDataKind::ByVal);
        hdr->pooled = 0;
        hdr->klass = binding->klass;
        uint8_t* payload = outRes->u.blit.buf + sizeof(ByValUserDataHeader);
        std::memset(payload, 0, binding->fastStructPayloadSize);
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            if (arity == 3)
                reinterpret_cast<void (*)(void*, float, float, float, const MethodInfo*)>(binding->fastStructCtorFn)(payload, f0, f1, f2, binding->fastStructCtorMethod);
            else if (arity == 2)
                reinterpret_cast<void (*)(void*, float, float, const MethodInfo*)>(binding->fastStructCtorFn)(payload, f0, f1, binding->fastStructCtorMethod);
            else
                reinterpret_cast<void (*)(void*, float, float, float, float, const MethodInfo*)>(binding->fastStructCtorFn)(payload, f0, f1, f2, f3, binding->fastStructCtorMethod);
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
        outRes->u.blit.totalSize = sizeof(ByValUserDataHeader) + binding->fastStructPayloadSize;
        outRes->u.blit.mtRef = binding->byValMetatableRef;
        outRes->retTag = 5;
        outRes->status = 1;
        return;
    }
#if defined(ZLUA_VM)
    if (callKind == 5)
    {
        // Fast event add/remove: obj:OnEvent('+', cb) or ('-', cb) with cached delegate.
        const EventMarshalCtx* evCtx = static_cast<const EventMarshalCtx*>(ctxOrGroups);
        if (ZLUA_UNLIKELY(evCtx->isStatic || evCtx->isByVal || nargs != 3))
            return;
        if (ZLUA_UNLIKELY(!ttisshrstring(&args[1])))
            return;
        const TString* opTs = tsvalue(&args[1]);
        if (ZLUA_UNLIKELY(opTs->shrlen != 1))
            return;
        const char opChar = getstr(opTs)[0];
        const MethodInfo* accessor = (opChar == '+') ? evCtx->addMethod : ((opChar == '-') ? evCtx->removeMethod : nullptr);
        if (ZLUA_UNLIKELY(accessor == nullptr))
            return;
        Il2CppObject* self = ExtractRefSelf(args[0], accessor->klass);
        if (ZLUA_UNLIKELY(self == nullptr))
            return;
        if (ZLUA_UNLIKELY((accessor->flags & METHOD_ATTRIBUTE_VIRTUAL) != 0))
            accessor = il2cpp::vm::Object::GetVirtualMethod(self, accessor);
        if (ZLUA_UNLIKELY(accessor == nullptr || !ZLuaCanDirectCallMethodPointer(accessor) || MetadataUtil::IsValueTypeClass(accessor->klass)))
            return;
        Il2CppDelegate* handler = nullptr;
        if (ZLUA_LIKELY(ttisfunction(&args[2])))
        {
            handler = DelegateMarshal::TryGetCachedDelegateFromTValue(L, &args[2], evCtx->handlerKlass);
            if (ZLUA_UNLIKELY(handler == nullptr))
                return;
        }
        else if (!ttisnil(&args[2]))
        {
            return;
        }
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            typedef void (*FnInstanceEvent)(void*, Il2CppDelegate*, const MethodInfo*);
            reinterpret_cast<FnInstanceEvent>(accessor->methodPointer)(self, handler, accessor);
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
        outRes->retTag = 0;
        outRes->status = 1;
        return;
    }
#endif
}

extern "C" LUA_API void zlua_fast_invoke_indexer_get(lua_State* L, const void* rawCtx,
                                                     const TValue* obj, const TValue* key, ZLuaFastCallResult* outRes)
{
    using namespace zlua;
    const MethodMarshalCtx* ctx = static_cast<const MethodMarshalCtx*>(rawCtx);
    const FastCallSig sig = ctx->fastSig;
    if (sig == FastCallSig::InstRef_I4_RetI4)
    {
        int32_t a0;
        if (ZLUA_UNLIKELY(!ExtractInt32Arg(*key, a0))) return;
        Il2CppObject* self = ExtractRefSelf(*obj, ctx->method->klass);
        if (ZLUA_UNLIKELY(self == nullptr)) return;
        const MethodInfo* m;
        Il2CppMethodPointer fn;
        if (ZLUA_UNLIKELY(!ResolveVirtualIfNeeded(self, ctx, m, fn))) return;
        int32_t r = 0;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            r = reinterpret_cast<int32_t (*)(void*, int32_t, const MethodInfo*)>(fn)(self, a0, m);
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
        outRes->u.i = r;
        outRes->retTag = 1;
        outRes->status = 1;
        return;
    }
    if (sig == FastCallSig::InstRef_Str_RetI4)
    {
        if (ZLUA_UNLIKELY(!CanExtractStringArg(*key))) return;
        Il2CppObject* self = ExtractRefSelf(*obj, ctx->method->klass);
        if (ZLUA_UNLIKELY(self == nullptr)) return;
        const MethodInfo* m;
        Il2CppMethodPointer fn;
        if (ZLUA_UNLIKELY(!ResolveVirtualIfNeeded(self, ctx, m, fn))) return;
        int32_t r = 0;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            Il2CppString* strObj = ExtractStringArgInTry(*key);
            r = reinterpret_cast<int32_t (*)(void*, Il2CppString*, const MethodInfo*)>(fn)(self, strObj, m);
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
        outRes->u.i = r;
        outRes->retTag = 1;
        outRes->status = 1;
        return;
    }
}

extern "C" LUA_API int zlua_fast_invoke_indexer_set(lua_State* L, const void* rawCtx,
                                                    const TValue* obj, const TValue* key, const TValue* val)
{
    using namespace zlua;
    const MethodMarshalCtx* ctx = static_cast<const MethodMarshalCtx*>(rawCtx);
    const FastCallSig sig = ctx->fastSig;
    if (sig == FastCallSig::InstRef_I4_I4_RetVoid)
    {
        int32_t a0, a1;
        if (ZLUA_UNLIKELY(!ExtractInt32Arg(*key, a0) || !ExtractInt32Arg(*val, a1))) return 0;
        Il2CppObject* self = ExtractRefSelf(*obj, ctx->method->klass);
        if (ZLUA_UNLIKELY(self == nullptr)) return 0;
        const MethodInfo* m;
        Il2CppMethodPointer fn;
        if (ZLUA_UNLIKELY(!ResolveVirtualIfNeeded(self, ctx, m, fn))) return 0;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            reinterpret_cast<void (*)(void*, int32_t, int32_t, const MethodInfo*)>(fn)(self, a0, a1, m);
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return 0; }
        return 1;
    }
    if (sig == FastCallSig::InstRef_Str_I4_RetVoid)
    {
        int32_t a1;
        if (ZLUA_UNLIKELY(!ExtractInt32Arg(*val, a1) || !CanExtractStringArg(*key))) return 0;
        Il2CppObject* self = ExtractRefSelf(*obj, ctx->method->klass);
        if (ZLUA_UNLIKELY(self == nullptr)) return 0;
        const MethodInfo* m;
        Il2CppMethodPointer fn;
        if (ZLUA_UNLIKELY(!ResolveVirtualIfNeeded(self, ctx, m, fn))) return 0;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            Il2CppString* strObj = ExtractStringArgInTry(*key);
            reinterpret_cast<void (*)(void*, Il2CppString*, int32_t, const MethodInfo*)>(fn)(self, strObj, a1, m);
        }
        catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
        if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return 0; }
        return 1;
    }
    return 0;
}
#endif /* ZLUA_FASTMT_V3 */
#endif /* ZLUA_FASTMT_V2 */

extern "C" LUA_API int zlua_index_getter(lua_State* L)
{
    using namespace zlua;
    ZLUA_TRY_BEGIN()
    const FastMemberCtx* ctx = (const FastMemberCtx*)lua_touserdata(L, lua_upvalueindex(1));
    IL2CPP_ASSERT(ctx != nullptr);

    switch (ctx->info.kind)
    {
    case MetaKind::Field:
    {
        const FieldMarshalCtx* field = ctx->info.field;
        const MarshalMetaInfo* meta = field->meta;
        FnMarshalCs2Lua writer = meta->cs2luaWriter;
        if (writer == nullptr)
            LuaException::Throw("zlua: field is write-only");
        void* fieldPtr = ResolveFieldAddress(L, 1, ctx);
        IL2CPP_ASSERT(fieldPtr != nullptr);
#if defined(ZLUA_FASTMT_V2)
        if (ctx->directKind == FastDirectKind::RefObjFieldBlittableStruct && ctx->directStructMtRef <= 0)
        {
            ctx->directStructMtRef = MetaTableCache::GetOrCreateByValMetatableRef(L, ctx->directStructKlass);
        }
#endif
        writer(L, fieldPtr, meta);
        return 1;
    }
    case MetaKind::Property:
    {
        const PropertyMarshalCtx* property = ctx->info.property;
        FnPropertyGetter getter = property->getter;
        if (getter == nullptr)
            LuaException::Throw("zlua: property has no getter");
        void* target = ResolvePropertyTarget(L, 1, ctx);
        PropertyBridge::InvokeGetter(L, target, property);
        return 1;
    }
    default:
        LuaException::Throw("zlua: invalid index getter");
        return 0;
    }
    ZLUA_TRY_END(L);
}

extern "C" LUA_API int zlua_index_setter(lua_State* L)
{
    using namespace zlua;
    ZLUA_TRY_BEGIN()
    const FastMemberCtx* ctx = (const FastMemberCtx*)lua_touserdata(L, lua_upvalueindex(1));
    IL2CPP_ASSERT(ctx != nullptr);

    switch (ctx->info.kind)
    {
    case MetaKind::Field:
    {
        const FieldMarshalCtx* field = ctx->info.field;
        const MarshalMetaInfo* meta = field->meta;
        FnMarshalLua2Cs writer = meta->lua2csWriter;
        if (field->isReadOnly || writer == nullptr)
            LuaException::Throw("zlua: field is read-only");
        void* fieldPtr = ResolveFieldAddress(L, 1, ctx);
        IL2CPP_ASSERT(fieldPtr != nullptr);
        writer(L, 2, fieldPtr, meta->needsWriteBarrier, meta);
        return 0;
    }
    case MetaKind::Property:
    {
        const PropertyMarshalCtx* property = ctx->info.property;
        FnPropertySetter setter = property->setter;
        if (setter == nullptr)
            LuaException::Throw("zlua: property is read-only");
        void* target = ResolvePropertyTarget(L, 1, ctx);
        PropertyBridge::InvokeSetter(L, target, 2, property);
        return 0;
    }
    default:
        LuaException::Throw("zlua: invalid index setter");
        return 0;
    }
    ZLUA_TRY_END(L);
}

namespace zlua
{

void FastMetatable::FillMemberTables(lua_State* L, TypeBinding* binding, const NameMetaMap* map, FastInstanceKind kind, int memberTableIndex, int setterTableIndex)
{
    for (NameMetaMap::const_iterator it = map->begin(); it != map->end(); ++it)
    {
        const char* name = it->first;
        const MetaInfo& info = it->second;
        switch (info.kind)
        {
        case MetaKind::Method:
            LuaUtil::PushRef(L, info.closureRef);
            lua_setfield(L, memberTableIndex, name);
            break;
        case MetaKind::Field:
        case MetaKind::Property:
        {
            const bool hasSetter = (info.kind == MetaKind::Field) ? (!info.field->isReadOnly && info.field->meta != nullptr && info.field->meta->lua2csWriter != nullptr) : (info.property->setter != nullptr);
            /* Always install getter so write-only members error like Dispatch* (not silent nil). */
            FastMemberCtx* ctx = AllocCtx(binding, kind, info);
            lua_pushlightuserdata(L, ctx);
            lua_pushcclosure(L, zlua_index_getter, 1);
            lua_setfield(L, memberTableIndex, name);
            if (hasSetter)
            {
                lua_pushlightuserdata(L, ctx);
                lua_pushcclosure(L, zlua_index_setter, 1);
                lua_setfield(L, setterTableIndex, name);
            }
            break;
        }
        default:
            break;
        }
    }
}

void FastMetatable::SealMetatable(lua_State* L, int mtIndex)
{
    zlua_mt_seal(L, mtIndex);
}

void FastMetatable::SealMetatableWithKind(lua_State* L, int mtIndex, int kind)
{
#if defined(ZLUA_FASTMT_V2)
    zlua_mt_seal_kind(L, mtIndex, kind);
#else
    (void)kind;
    zlua_mt_seal(L, mtIndex);
#endif
}

void FastMetatable::RawSetMethodOnIndexTable(lua_State* L, Il2CppClass* klass, bool isStatic, bool isByVal, const char* aliasName, int closureStackIndex)
{
    IL2CPP_ASSERT(klass != nullptr);
    IL2CPP_ASSERT(aliasName != nullptr);
    const int top = lua_gettop(L);
    closureStackIndex = lua_absindex(L, closureStackIndex);

    TypeRegistry::PushInternedTypeTable(L, klass);
    const int typeTableIndex = lua_gettop(L);

    if (isStatic)
    {
        if (lua_getmetatable(L, typeTableIndex) == 0)
        {
            lua_settop(L, top);
            return;
        }
    }
    else
    {
        lua_getfield(L, typeTableIndex, isByVal ? LuaConsts::ByValInstanceMt : LuaConsts::ByObjInstanceMt);
        if (!lua_istable(L, -1))
        {
            lua_settop(L, top);
            return;
        }
    }

    lua_getfield(L, -1, LuaConsts::MetaIndex);
    if (!lua_istable(L, -1))
    {
        lua_settop(L, top);
        return;
    }

    lua_pushstring(L, aliasName);
    lua_pushvalue(L, closureStackIndex);
    lua_rawset(L, -3);
    lua_settop(L, top);
}

void FastMetatable::RawSetMemberOnTables(lua_State* L, TypeBinding* binding, bool isStatic, bool isByVal, const char* name, const MetaInfo& info)
{
    IL2CPP_ASSERT(binding != nullptr && binding->klass != nullptr && name != nullptr);
    const int top = lua_gettop(L);

    TypeRegistry::PushInternedTypeTable(L, binding->klass);
    const int typeTableIndex = lua_gettop(L);

    if (isStatic)
    {
        if (lua_getmetatable(L, typeTableIndex) == 0)
        {
            lua_settop(L, top);
            return;
        }
    }
    else
    {
        lua_getfield(L, typeTableIndex, isByVal ? LuaConsts::ByValInstanceMt : LuaConsts::ByObjInstanceMt);
        if (!lua_istable(L, -1))
        {
            lua_settop(L, top);
            return;
        }
    }

    const int mtIndex = lua_gettop(L);
    lua_getfield(L, mtIndex, LuaConsts::MetaIndex);
    if (!lua_istable(L, -1))
    {
        lua_settop(L, top);
        return;
    }
    const int memberTableIndex = lua_gettop(L);

    lua_getfield(L, mtIndex, LuaConsts::MetaNewIndex);
    if (!lua_istable(L, -1))
    {
        lua_settop(L, top);
        return;
    }
    const int setterTableIndex = lua_gettop(L);

    const FastInstanceKind kind = isStatic ? FastInstanceKind::Static
                                           : (isByVal ? FastInstanceKind::StructByVal
                                                      : (MetadataUtil::IsValueTypeClass(binding->klass) ? FastInstanceKind::StructByObj
                                                                                                        : FastInstanceKind::ReferenceByObj));

    switch (info.kind)
    {
    case MetaKind::Method:
        lua_pushstring(L, name);
        LuaUtil::PushRef(L, info.closureRef);
        lua_rawset(L, memberTableIndex);
        break;
    case MetaKind::Field:
    case MetaKind::Property:
    {
        const bool hasSetter = (info.kind == MetaKind::Field) ? (!info.field->isReadOnly && info.field->meta != nullptr && info.field->meta->lua2csWriter != nullptr)
                                                              : (info.property->setter != nullptr);
        FastMemberCtx* ctx = AllocCtx(binding, kind, info);
        lua_pushstring(L, name);
        lua_pushlightuserdata(L, ctx);
        lua_pushcclosure(L, zlua_index_getter, 1);
        lua_rawset(L, memberTableIndex);
        if (hasSetter)
        {
            lua_pushstring(L, name);
            lua_pushlightuserdata(L, ctx);
            lua_pushcclosure(L, zlua_index_setter, 1);
            lua_rawset(L, setterTableIndex);
        }
        break;
    }
    default:
        break;
    }

    lua_settop(L, top);
}

} // namespace zlua

#endif /* ZLUA_FAST_METATABLE */
