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
#include "vm/Field.h"
#include "vm/Object.h"
#include "vm/Runtime.h"

#include <cstdio>

extern "C"
{
#include "lua/zlua_fastmt.h"
#if defined(ZLUA_VM)
#include "lua/zlua_ic.h"
#endif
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
            case IL2CPP_TYPE_STRING: ctx->directKind = FastDirectKind::RefObjFieldString; return;
            case IL2CPP_TYPE_VALUETYPE:
            case IL2CPP_TYPE_GENERICINST:
                if (fklass != nullptr && !fklass->enumtype && !fklass->nullabletype &&
                    !MetadataUtil::IsSystemDecimalClass(fklass) &&
                    MetadataUtil::IsValueTypeClass(fklass) && !fklass->has_references)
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
            // Auto-property fast path: strictly compiler-generated, public, sealed, non-init-only
            // '<PropName>k__BackingField' on the exact owner class and exact same type.
            if (ctx->ownerKlass != nullptr && prop->property->name != nullptr && prop->getter != nullptr && prop->setter != nullptr)
            {
                const bool getOk = (gm != nullptr &&
                                    MetadataUtil::IsPublicMethod(gm) &&
                                    MetadataUtil::IsMethodSealed(gm, false) &&
                                    gm->klass == ctx->ownerKlass &&
                                    MetadataUtil::HasCompilerGeneratedAttribute(gm));
                const bool setOk = (sm != nullptr &&
                                    MetadataUtil::IsPublicMethod(sm) &&
                                    MetadataUtil::IsMethodSealed(sm, false) &&
                                    sm->klass == ctx->ownerKlass &&
                                    sm->return_type != nullptr &&
                                    sm->return_type->num_mods == 0 &&
                                    MetadataUtil::HasCompilerGeneratedAttribute(sm));
                if (getOk && setOk)
                {
                    std::string backingName = std::string("<") + prop->property->name + ">k__BackingField";
                    FieldInfo* backing = il2cpp::vm::Class::GetFieldFromName(ctx->ownerKlass, backingName.c_str());
                    if (backing != nullptr &&
                        backing->parent == ctx->ownerKlass &&
                        il2cpp::vm::Field::IsInstance(backing) &&
                        (il2cpp::vm::Field::GetFlags(backing) & (FIELD_ATTRIBUTE_INIT_ONLY | FIELD_ATTRIBUTE_LITERAL)) == 0 &&
                        backing->type != nullptr && !backing->type->byref &&
                        backing->type->type == pt->type &&
                        il2cpp::vm::Class::FromIl2CppType(backing->type) == pklass &&
                        MetadataUtil::HasCompilerGeneratedAttribute(backing))
                    {
                        ctx->directOffset = backing->offset;
                        switch (te)
                        {
                        case IL2CPP_TYPE_I4: ctx->directKind = FastDirectKind::RefObjFieldInt32; return;
                        case IL2CPP_TYPE_I8: ctx->directKind = FastDirectKind::RefObjFieldInt64; return;
                        case IL2CPP_TYPE_R4: ctx->directKind = FastDirectKind::RefObjFieldFloat; return;
                        case IL2CPP_TYPE_R8: ctx->directKind = FastDirectKind::RefObjFieldDouble; return;
                        case IL2CPP_TYPE_BOOLEAN: ctx->directKind = FastDirectKind::RefObjFieldBool; return;
                        case IL2CPP_TYPE_STRING: ctx->directKind = FastDirectKind::RefObjFieldString; return;
                        default: break;
                        }
                    }
                }
            }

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
    case FastDirectKind::RefObjFieldString:
    {
        Il2CppObject* o = ExtractValidatedRefObj(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(o == nullptr || !lua_checkstack(L, 2)))
            return 0;
        Il2CppString* s = *reinterpret_cast<Il2CppString* const*>(reinterpret_cast<const uint8_t*>(o) + ctx->directOffset);
        Il2CppException* caughtIl2Cpp = nullptr;
        char errBuf[512];
        bool hasStdErr = false;
        try
        {
            StringMarshal::Push(L, s);
            return 4;
        }
        catch (const Il2CppExceptionWrapper& e)
        {
            caughtIl2Cpp = e.ex;
        }
        catch (const std::exception& e)
        {
            std::snprintf(errBuf, sizeof(errBuf), "%s", e.what() != nullptr ? e.what() : "zlua: string push error");
            hasStdErr = true;
        }
        catch (...)
        {
            std::snprintf(errBuf, sizeof(errBuf), "zlua: unknown C++ exception in RefObjFieldString");
            hasStdErr = true;
        }
        if (caughtIl2Cpp != nullptr)
            LuaException::CallLuaError(L, caughtIl2Cpp);
        if (hasStdErr)
            luaL_error(L, "%s", errBuf);
        return 0;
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
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
        const int fullTt = StructMarshal::TryGetOrRegisterInlineVecTag(L, ctx->directStructKlass, mtRef);
        if (fullTt > 0)
        {
            outBlit->payload = fieldPtr;
            outBlit->mtRef = fullTt;
            return ((fullTt & 0xFF) == LUA_TZVEC3_TAG) ? 6 : 7;
        }
#endif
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
#if defined(ZLUA_FASTMT_V3)
        zlua_fast_leave_frame(L, &fastFrame);
#endif
        if (ZLUA_UNLIKELY(caught != nullptr))
        {
            LuaException::CallLuaError(L, caught);
            return 0;
        }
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
#if defined(ZLUA_FASTMT_V3)
        zlua_fast_leave_frame(L, &fastFrame);
#endif
        if (ZLUA_UNLIKELY(caught != nullptr))
        {
            LuaException::CallLuaError(L, caught);
            return 0;
        }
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
        const bool isRo = (ctx->info.kind == MetaKind::Field) ? ctx->info.field->isReadOnly : (ctx->info.property->setter == nullptr);
        if (ZLUA_UNLIKELY(isRo || valTag != 1 || intVal < INT32_MIN || intVal > INT32_MAX))
            return 0;
        Il2CppObject* o = ExtractValidatedRefObj(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(o == nullptr))
            return 0;
        *reinterpret_cast<int32_t*>(reinterpret_cast<uint8_t*>(o) + ctx->directOffset) = static_cast<int32_t>(intVal);
        return 1;
    }
    case FastDirectKind::RefObjFieldInt64:
    {
        const bool isRo = (ctx->info.kind == MetaKind::Field) ? ctx->info.field->isReadOnly : (ctx->info.property->setter == nullptr);
        if (ZLUA_UNLIKELY(isRo || valTag != 1))
            return 0;
        Il2CppObject* o = ExtractValidatedRefObj(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(o == nullptr))
            return 0;
        *reinterpret_cast<int64_t*>(reinterpret_cast<uint8_t*>(o) + ctx->directOffset) = static_cast<int64_t>(intVal);
        return 1;
    }
    case FastDirectKind::RefObjFieldFloat:
    {
        const bool isRo = (ctx->info.kind == MetaKind::Field) ? ctx->info.field->isReadOnly : (ctx->info.property->setter == nullptr);
        if (ZLUA_UNLIKELY(isRo || (valTag != 1 && valTag != 2)))
            return 0;
        Il2CppObject* o = ExtractValidatedRefObj(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(o == nullptr))
            return 0;
        *reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(o) + ctx->directOffset) = (valTag == 2) ? static_cast<float>(numVal) : static_cast<float>(intVal);
        return 1;
    }
    case FastDirectKind::RefObjFieldDouble:
    {
        const bool isRo = (ctx->info.kind == MetaKind::Field) ? ctx->info.field->isReadOnly : (ctx->info.property->setter == nullptr);
        if (ZLUA_UNLIKELY(isRo || (valTag != 1 && valTag != 2)))
            return 0;
        Il2CppObject* o = ExtractValidatedRefObj(udata, ctx->ownerKlass);
        if (ZLUA_UNLIKELY(o == nullptr))
            return 0;
        *reinterpret_cast<double*>(reinterpret_cast<uint8_t*>(o) + ctx->directOffset) = (valTag == 2) ? static_cast<double>(numVal) : static_cast<double>(intVal);
        return 1;
    }
    case FastDirectKind::RefObjFieldBool:
    {
        const bool isRo = (ctx->info.kind == MetaKind::Field) ? ctx->info.field->isReadOnly : (ctx->info.property->setter == nullptr);
        if (ZLUA_UNLIKELY(isRo || valTag != 3))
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
#if defined(ZLUA_FASTMT_V3)
        zlua_fast_leave_frame(L, &fastFrame);
#endif
        if (ZLUA_UNLIKELY(caught != nullptr))
        {
            LuaException::CallLuaError(L, caught);
            return 0;
        }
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

static inline bool ExtractBlitF2(lua_State* L, const TValue& a, Il2CppClass* expectedKlass, BlitF2& out)
{
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
    if (ttis_zvec2(&a))
    {
        uint16_t vid = zvec_id(&a);
        if (ZLUA_LIKELY(vid > 0 && vid < G(L)->zlua_vtype_count && G(L)->zlua_vtypes[vid].klass == expectedKlass))
        {
            out.a = a.value_.v2.x;
            out.b = a.value_.v2.y;
            return true;
        }
        return false;
    }
#endif
    (void)L;
    const uint8_t* p = ExtractBlittablePayload(a, expectedKlass, sizeof(BlitF2));
    if (ZLUA_UNLIKELY(p == nullptr))
        return false;
    out = *reinterpret_cast<const BlitF2*>(p);
    return true;
}

static inline bool ExtractBlitF3(lua_State* L, const TValue& a, Il2CppClass* expectedKlass, BlitF3& out)
{
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
    if (ttis_zvec3(&a))
    {
        uint16_t vid = zvec_id(&a);
        if (ZLUA_LIKELY(vid > 0 && vid < G(L)->zlua_vtype_count && G(L)->zlua_vtypes[vid].klass == expectedKlass))
        {
            out.a = a.value_.v2.x;
            out.b = a.value_.v2.y;
            out.c = a.z_;
            return true;
        }
        return false;
    }
#endif
    (void)L;
    const uint8_t* p = ExtractBlittablePayload(a, expectedKlass, sizeof(BlitF3));
    if (ZLUA_UNLIKELY(p == nullptr))
        return false;
    out = *reinterpret_cast<const BlitF3*>(p);
    return true;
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

static inline void PackBlittableResult(lua_State* L, ZLuaFastCallResult* outRes, Il2CppClass* klass, int mtRef, const void* payload, size_t payloadSize)
{
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
    if (payloadSize == 12 || payloadSize == 8)
    {
        const int fullTt = zlua::StructMarshal::TryGetOrRegisterInlineVecTag(L, klass, mtRef);
        if (fullTt > 0)
        {
            const float* fp = reinterpret_cast<const float*>(payload);
            outRes->u.v3.fullTt = fullTt;
            outRes->u.v3.x = fp[0];
            outRes->u.v3.y = fp[1];
            outRes->u.v3.z = (payloadSize == 12) ? fp[2] : 0.0f;
            outRes->retTag = (payloadSize == 12) ? 6 : 7;
            outRes->status = 1;
            return;
        }
    }
#endif
    (void)L;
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
        const int mtRef = MarshalMeta::TryGetCachedByValMetatableRef(ctx->retMeta);
        if (ZLUA_UNLIKELY(mtRef <= 0)) return;
        if (sig == FastCallSig::Static_F3_F3_RetF3)
        {
            BlitF3 a0, a1;
            if (ZLUA_UNLIKELY(!ExtractBlitF3(L, args[0], ctx->fastArg0Klass, a0) || !ExtractBlitF3(L, args[1], ctx->fastArg1Klass, a1))) return;
            Il2CppException* caught = nullptr;
            try
            {
                StructPayloadCallScope scope;
                BlitF3 r = reinterpret_cast<BlitF3 (*)(BlitF3, BlitF3, const MethodInfo*)>(ctx->fastFn)(a0, a1, ctx->method);
                PackBlittableResult(L, outRes, ctx->fastRetKlass, mtRef, &r, sizeof(BlitF3));
            }
            catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
            if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
            return;
        }
        if (sig == FastCallSig::Static_F2_F2_RetF2)
        {
            BlitF2 a0, a1;
            if (ZLUA_UNLIKELY(!ExtractBlitF2(L, args[0], ctx->fastArg0Klass, a0) || !ExtractBlitF2(L, args[1], ctx->fastArg1Klass, a1))) return;
            Il2CppException* caught = nullptr;
            try
            {
                StructPayloadCallScope scope;
                BlitF2 r = reinterpret_cast<BlitF2 (*)(BlitF2, BlitF2, const MethodInfo*)>(ctx->fastFn)(a0, a1, ctx->method);
                PackBlittableResult(L, outRes, ctx->fastRetKlass, mtRef, &r, sizeof(BlitF2));
            }
            catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
            if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
            return;
        }
        const uint8_t* p0 = ExtractBlittablePayload(args[0], ctx->fastArg0Klass, sizeof(BlitF4));
        const uint8_t* p1 = ExtractBlittablePayload(args[1], ctx->fastArg1Klass, sizeof(BlitF4));
        if (ZLUA_UNLIKELY(p0 == nullptr || p1 == nullptr)) return;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            BlitF4 r = reinterpret_cast<BlitF4 (*)(BlitF4, BlitF4, const MethodInfo*)>(ctx->fastFn)(
                *reinterpret_cast<const BlitF4*>(p0), *reinterpret_cast<const BlitF4*>(p1), ctx->method);
            PackBlittableResult(L, outRes, ctx->fastRetKlass, mtRef, &r, sizeof(BlitF4));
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
        const int mtRef = MarshalMeta::TryGetCachedByValMetatableRef(ctx->retMeta);
        if (ZLUA_UNLIKELY(mtRef <= 0)) return;
        const MethodInfo* m;
        Il2CppMethodPointer fn;
        if (ZLUA_UNLIKELY(!ResolveVirtualIfNeeded(self, ctx, m, fn))) return;
        if (sig == FastCallSig::InstRef_F3_RetF3)
        {
            BlitF3 a0;
            if (ZLUA_UNLIKELY(!ExtractBlitF3(L, args[1], ctx->fastArg0Klass, a0))) return;
            Il2CppException* caught = nullptr;
            try
            {
                StructPayloadCallScope scope;
                BlitF3 r = reinterpret_cast<BlitF3 (*)(void*, BlitF3, const MethodInfo*)>(fn)(self, a0, m);
                PackBlittableResult(L, outRes, ctx->fastRetKlass, mtRef, &r, sizeof(BlitF3));
            }
            catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
            if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
            return;
        }
        if (sig == FastCallSig::InstRef_F2_RetF2)
        {
            BlitF2 a0;
            if (ZLUA_UNLIKELY(!ExtractBlitF2(L, args[1], ctx->fastArg0Klass, a0))) return;
            Il2CppException* caught = nullptr;
            try
            {
                StructPayloadCallScope scope;
                BlitF2 r = reinterpret_cast<BlitF2 (*)(void*, BlitF2, const MethodInfo*)>(fn)(self, a0, m);
                PackBlittableResult(L, outRes, ctx->fastRetKlass, mtRef, &r, sizeof(BlitF2));
            }
            catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
            if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
            return;
        }
        const uint8_t* p0 = ExtractBlittablePayload(args[1], ctx->fastArg0Klass, sizeof(BlitF4));
        if (ZLUA_UNLIKELY(p0 == nullptr)) return;
        Il2CppException* caught = nullptr;
        try
        {
            StructPayloadCallScope scope;
            BlitF4 r = reinterpret_cast<BlitF4 (*)(void*, BlitF4, const MethodInfo*)>(fn)(
                self, *reinterpret_cast<const BlitF4*>(p0), m);
            PackBlittableResult(L, outRes, ctx->fastRetKlass, mtRef, &r, sizeof(BlitF4));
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
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
        if (binding->fastStructPayloadSize == 12 || binding->fastStructPayloadSize == 8)
        {
            const int fullTt = StructMarshal::TryGetOrRegisterInlineVecTag(L, binding->klass, binding->byValMetatableRef);
            if (fullTt > 0)
            {
                const float* fp = reinterpret_cast<const float*>(payload);
                outRes->u.v3.fullTt = fullTt;
                outRes->u.v3.x = fp[0];
                outRes->u.v3.y = fp[1];
                outRes->u.v3.z = (binding->fastStructPayloadSize == 12) ? fp[2] : 0.0f;
                outRes->retTag = (binding->fastStructPayloadSize == 12) ? 6 : 7;
                outRes->status = 1;
                return;
            }
        }
#endif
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
        const bool isFuncArg = ttisfunction(&args[2]);
        if (!isFuncArg && !ttisnil(&args[2]))
            return;
        Il2CppException* caught = nullptr;
        try
        {
            Il2CppDelegate* handler = nullptr;
            if (ZLUA_LIKELY(isFuncArg))
            {
                handler = DelegateMarshal::TryGetCachedDelegateFromTValue(L, &args[2], evCtx->handlerKlass);
                if (ZLUA_UNLIKELY(handler == nullptr))
                    return;
            }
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

#if defined(ZLUA_VM)
static bool TryPopulateListIC(const Table* mt, const zlua::ZLuaObjectUserData* ud, Il2CppClass* klass, ZLuaICSlot* outSlot)
{
    if (ud == nullptr || ud->viewKlass != klass)
        return false;
    if (klass == nullptr || klass->namespaze == nullptr || klass->name == nullptr || klass->generic_class == nullptr)
        return false;
    if (std::strcmp(klass->namespaze, "System.Collections.Generic") != 0 || std::strcmp(klass->name, "List`1") != 0)
        return false;
    const Il2CppGenericInst* inst = klass->generic_class->context.class_inst;
    if (inst == nullptr || inst->type_argc != 1 || inst->type_argv[0] == nullptr)
        return false;
    ZLuaICKind kind = ZLUA_IC_EMPTY;
    int inlineVecFullTt = 0;
    switch (inst->type_argv[0]->type)
    {
    case IL2CPP_TYPE_I4: kind = ZLUA_IC_LIST_I32; break;
    case IL2CPP_TYPE_R4: kind = ZLUA_IC_LIST_F32; break;
    case IL2CPP_TYPE_R8: kind = ZLUA_IC_LIST_F64; break;
#if ZLUA_VM_INLINE_VEC
    case IL2CPP_TYPE_VALUETYPE:
    {
        Il2CppClass* elemKlass = il2cpp::vm::Class::FromIl2CppType(inst->type_argv[0]);
        inlineVecFullTt = zlua::StructMarshal::TryGetCachedInlineVecTag(elemKlass);
        if (inlineVecFullTt <= 0)
            return false;
        kind = ((inlineVecFullTt & 0xFF) == LUA_TZVEC3_TAG) ? ZLUA_IC_LIST_ZVEC3 : ZLUA_IC_LIST_ZVEC2;
        break;
    }
#endif
    default: return false;
    }
    FieldInfo* itemsField = il2cpp::vm::Class::GetFieldFromName(klass, "_items");
    FieldInfo* sizeField = il2cpp::vm::Class::GetFieldFromName(klass, "_size");
    FieldInfo* verField = il2cpp::vm::Class::GetFieldFromName(klass, "_version");
    if (itemsField == nullptr || sizeField == nullptr ||
        !il2cpp::vm::Field::IsInstance(itemsField) || !il2cpp::vm::Field::IsInstance(sizeField) ||
        itemsField->offset < 0 || sizeField->offset < 0 ||
        itemsField->type == nullptr || itemsField->type->type != IL2CPP_TYPE_SZARRAY ||
        sizeField->type == nullptr || sizeField->type->type != IL2CPP_TYPE_I4)
        return false;
    uint16_t verOff = 0;
    if (verField != nullptr && il2cpp::vm::Field::IsInstance(verField) &&
        verField->type != nullptr && verField->type->type == IL2CPP_TYPE_I4 &&
        verField->offset >= 0 && verField->offset <= UINT16_MAX)
    {
        verOff = static_cast<uint16_t>(verField->offset);
    }
    outSlot->kind = static_cast<uint8_t>(kind);
    outSlot->flags = 1;
    outSlot->ptrA = mt;
    outSlot->ptrC = reinterpret_cast<const void*>(static_cast<uintptr_t>(static_cast<uint32_t>(inlineVecFullTt)));
    outSlot->ptrF = klass;
    outSlot->u32A = static_cast<uint32_t>(itemsField->offset);
    outSlot->u32B = static_cast<uint32_t>(sizeField->offset);
    outSlot->aux16 = verOff;
    return true;
}

extern "C" LUA_API int zlua_rt_populate_get_ic(lua_State* L, const void* mtOrTable, const void* objUd,
                                               const void* keyTs, int isTableObj, int isKeyInt,
                                               ZLuaICSlot* outSlot)
{
    using namespace zlua;
    (void)L;
    if (mtOrTable == nullptr || outSlot == nullptr)
        return 0;
    *outSlot = {};

    if (isTableObj != 0)
    {
        if (keyTs == nullptr)
            return 0;
        const Table* h = static_cast<const Table*>(mtOrTable);
        const Table* mt = h->metatable;
        if (mt == nullptr || mt->zlua_mt_kind == 0 || !ttistable(&mt->zlua_index))
            return 0;
        const TValue* slot = zlua_tbl_getshortstr(hvalue(&mt->zlua_index), static_cast<const TString*>(keyTs));
        if (ttisnil(slot))
            return 0;
        if (zlua_is_getter(slot))
        {
            const CClosure* cl = clCvalue(slot);
            if (cl->nupvalues < 1 || !ttislightuserdata(&cl->upvalue[0]))
                return 0;
            const FastMemberCtx* fctx = static_cast<const FastMemberCtx*>(pvalue(&cl->upvalue[0]));
            if (fctx == nullptr || fctx->ownerKlass == nullptr || !fctx->ownerKlass->cctor_finished_or_no_cctor)
                return 0;
            if (fctx->directStaticAddr == nullptr)
                return 0;
            ZLuaICKind kind = ZLUA_IC_EMPTY;
            switch (fctx->directKind)
            {
            case FastDirectKind::StaticFieldInt32:  kind = ZLUA_IC_STATIC_FIELD_I32; break;
            case FastDirectKind::StaticFieldInt64:  kind = ZLUA_IC_STATIC_FIELD_I64; break;
            case FastDirectKind::StaticFieldFloat:  kind = ZLUA_IC_STATIC_FIELD_F32; break;
            case FastDirectKind::StaticFieldDouble: kind = ZLUA_IC_STATIC_FIELD_F64; break;
            case FastDirectKind::StaticFieldBool:   kind = ZLUA_IC_STATIC_FIELD_BOOL; break;
            default: return 0;
            }
            outSlot->kind = static_cast<uint8_t>(kind);
            outSlot->flags = 1;
            outSlot->ptrA = h;
            outSlot->ptrB = fctx->directStaticAddr;
            outSlot->ptrC = fctx->ownerKlass;
            return 1;
        }
        if (ttisCclosure(slot))
        {
            outSlot->kind = ZLUA_IC_STATIC_METHOD;
            outSlot->flags = 1;
            outSlot->ptrA = h;
            outSlot->ptrB = slot;
            return 1;
        }
        return 0;
    }

    const Table* mt = static_cast<const Table*>(mtOrTable);
    if (isKeyInt != 0)
    {
        if (objUd == nullptr)
            return 0;
        const ZLuaObjectUserData* ud = static_cast<const ZLuaObjectUserData*>(objUd);
        if (!ud->header.IsByObj() || ud->obj == nullptr)
            return 0;
        Il2CppClass* klass = ud->obj->klass;
        if (mt->zlua_mt_kind == 3 && IL2CPP_CLASS_IS_ARRAY(klass) && klass->byval_arg.type == IL2CPP_TYPE_SZARRAY && klass->rank == 1 && klass->element_class != nullptr)
        {
            ZLuaICKind kind = ZLUA_IC_EMPTY;
            uint32_t vecTt = 0;
            switch (klass->element_class->byval_arg.type)
            {
            case IL2CPP_TYPE_I4: kind = ZLUA_IC_SZARRAY_I32; break;
            case IL2CPP_TYPE_R4: kind = ZLUA_IC_SZARRAY_F32; break;
            case IL2CPP_TYPE_R8: kind = ZLUA_IC_SZARRAY_F64; break;
#if ZLUA_VM_INLINE_VEC
            case IL2CPP_TYPE_VALUETYPE:
            {
                const int fullTt = StructMarshal::TryGetCachedInlineVecTag(klass->element_class);
                if (fullTt <= 0)
                    return 0;
                kind = ((fullTt & 0xFF) == LUA_TZVEC3_TAG) ? ZLUA_IC_SZARRAY_ZVEC3 : ZLUA_IC_SZARRAY_ZVEC2;
                vecTt = static_cast<uint32_t>(fullTt);
                break;
            }
#endif
            default: return 0;
            }
            outSlot->kind = static_cast<uint8_t>(kind);
            outSlot->flags = 1;
            outSlot->u32B = vecTt;
            outSlot->ptrA = mt;
            outSlot->ptrF = klass;
            return 1;
        }
        if (mt->zlua_mt_kind == 2)
        {
            return TryPopulateListIC(mt, ud, klass, outSlot) ? 1 : 0;
        }
        return 0;
    }

    if (keyTs == nullptr || !ttistable(&mt->zlua_index))
        return 0;
    const TValue* slot = zlua_tbl_getshortstr(hvalue(&mt->zlua_index), static_cast<const TString*>(keyTs));
    if (ttisnil(slot))
        return 0;
    if (zlua_is_getter(slot))
    {
        const CClosure* cl = clCvalue(slot);
        if (cl->nupvalues < 1 || !ttislightuserdata(&cl->upvalue[0]))
            return 0;
        const FastMemberCtx* fctx = static_cast<const FastMemberCtx*>(pvalue(&cl->upvalue[0]));
        if (fctx == nullptr)
            return 0;
        if (fctx->info.kind == MetaKind::Property && (fctx->info.property == nullptr || fctx->info.property->getter == nullptr))
            return 0;
        auto resolveVerifiedObjKlass = [&]() -> Il2CppClass* {
            if (objUd == nullptr || fctx->ownerKlass == nullptr)
                return nullptr;
            const ZLuaObjectUserData* ud = static_cast<const ZLuaObjectUserData*>(objUd);
            if (!ud->header.IsByObj() || ud->obj == nullptr || ud->obj->klass == nullptr)
                return nullptr;
            if (ud->obj->klass != fctx->ownerKlass && !il2cpp::vm::Class::IsAssignableFrom(fctx->ownerKlass, ud->obj->klass))
                return nullptr;
            return ud->obj->klass;
        };
        auto verifyByValOwner = [&]() -> bool {
            if (objUd == nullptr)
                return false;
            const ByValUserDataHeader* bv = static_cast<const ByValUserDataHeader*>(objUd);
            if (!bv->header.IsByVal() || bv->klass == nullptr)
                return false;
            return fctx->ownerKlass == nullptr || bv->klass == fctx->ownerKlass;
        };
        switch (fctx->directKind)
        {
        case FastDirectKind::RefObjFieldInt32:
            if (Il2CppClass* ok = resolveVerifiedObjKlass()) { outSlot->kind = ZLUA_IC_OBJ_FIELD_I32; outSlot->flags = 1; outSlot->ptrA = mt; outSlot->u32A = static_cast<uint32_t>(fctx->directOffset); outSlot->ptrB = fctx; outSlot->ptrF = ok; return 1; }
            return 0;
        case FastDirectKind::RefObjFieldInt64:
            if (Il2CppClass* ok = resolveVerifiedObjKlass()) { outSlot->kind = ZLUA_IC_OBJ_FIELD_I64; outSlot->flags = 1; outSlot->ptrA = mt; outSlot->u32A = static_cast<uint32_t>(fctx->directOffset); outSlot->ptrB = fctx; outSlot->ptrF = ok; return 1; }
            return 0;
        case FastDirectKind::RefObjFieldFloat:
            if (Il2CppClass* ok = resolveVerifiedObjKlass()) { outSlot->kind = ZLUA_IC_OBJ_FIELD_F32; outSlot->flags = 1; outSlot->ptrA = mt; outSlot->u32A = static_cast<uint32_t>(fctx->directOffset); outSlot->ptrB = fctx; outSlot->ptrF = ok; return 1; }
            return 0;
        case FastDirectKind::RefObjFieldDouble:
            if (Il2CppClass* ok = resolveVerifiedObjKlass()) { outSlot->kind = ZLUA_IC_OBJ_FIELD_F64; outSlot->flags = 1; outSlot->ptrA = mt; outSlot->u32A = static_cast<uint32_t>(fctx->directOffset); outSlot->ptrB = fctx; outSlot->ptrF = ok; return 1; }
            return 0;
        case FastDirectKind::RefObjFieldBool:
            if (Il2CppClass* ok = resolveVerifiedObjKlass()) { outSlot->kind = ZLUA_IC_OBJ_FIELD_BOOL; outSlot->flags = 1; outSlot->ptrA = mt; outSlot->u32A = static_cast<uint32_t>(fctx->directOffset); outSlot->ptrB = fctx; outSlot->ptrF = ok; return 1; }
            return 0;
        case FastDirectKind::RefObjFieldString:
            if (Il2CppClass* ok = resolveVerifiedObjKlass()) { outSlot->kind = ZLUA_IC_OBJ_FIELD_STRING; outSlot->flags = 1; outSlot->ptrA = mt; outSlot->u32A = static_cast<uint32_t>(fctx->directOffset); outSlot->ptrB = fctx; outSlot->ptrF = ok; return 1; }
            return 0;
        case FastDirectKind::ByValFieldInt32:
            if (verifyByValOwner()) { outSlot->kind = ZLUA_IC_BYVAL_FIELD_I32; outSlot->flags = 1; outSlot->ptrA = mt; outSlot->u32A = static_cast<uint32_t>(fctx->directOffset); return 1; }
            return 0;
        case FastDirectKind::ByValFieldFloat:
            if (verifyByValOwner()) { outSlot->kind = ZLUA_IC_BYVAL_FIELD_F32; outSlot->flags = 1; outSlot->ptrA = mt; outSlot->u32A = static_cast<uint32_t>(fctx->directOffset); return 1; }
            return 0;
        case FastDirectKind::ByValFieldDouble:
            if (verifyByValOwner()) { outSlot->kind = ZLUA_IC_BYVAL_FIELD_F64; outSlot->flags = 1; outSlot->ptrA = mt; outSlot->u32A = static_cast<uint32_t>(fctx->directOffset); return 1; }
            return 0;
        case FastDirectKind::RefObjFieldBlittableStruct:
            if (fctx->directStructMtRef > 0 && fctx->directStructSize <= 64)
            {
                Il2CppClass* ok = resolveVerifiedObjKlass();
                if (ok == nullptr)
                    return 0;
#if ZLUA_VM_INLINE_VEC
                /* Strictly non-allocating: wait until the first regular read/write registers the inline tag. */
                const int fullTt = StructMarshal::TryGetCachedInlineVecTag(fctx->directStructKlass);
                if (fullTt > 0)
                {
                    outSlot->kind = ((fullTt & 0xFF) == LUA_TZVEC3_TAG) ? ZLUA_IC_OBJ_FIELD_ZVEC3 : ZLUA_IC_OBJ_FIELD_ZVEC2;
                    outSlot->flags = 1;
                    outSlot->ptrA = mt;
                    outSlot->u32A = static_cast<uint32_t>(fctx->directOffset);
                    outSlot->u32B = static_cast<uint32_t>(fullTt);
                    outSlot->ptrB = fctx;
                    outSlot->ptrC = fctx->directStructKlass;
                    outSlot->ptrF = ok;
                    return 1;
                }
#endif
                outSlot->kind = ZLUA_IC_OBJ_FIELD_BLIT;
                outSlot->flags = 1;
                outSlot->ptrA = mt;
                outSlot->u32A = static_cast<uint32_t>(fctx->directOffset);
                outSlot->u32B = static_cast<uint32_t>(fctx->directStructMtRef);
                outSlot->aux16 = static_cast<uint16_t>(fctx->directStructSize);
                outSlot->ptrB = fctx;
                outSlot->ptrC = fctx->directStructKlass;
                outSlot->ptrF = ok;
                return 1;
            }
            return 0;
        default:
            return 0;
        }
    }
    if (ttisCclosure(slot))
    {
        outSlot->kind = ZLUA_IC_OBJ_METHOD;
        outSlot->flags = 1;
        outSlot->ptrA = mt;
        outSlot->ptrB = slot;
        return 1;
    }
    return 0;
}

extern "C" LUA_API int zlua_rt_populate_set_ic(lua_State* L, const void* mtOrTable, const void* objUd,
                                               const void* keyTs, int isTableObj, int isKeyInt,
                                               ZLuaICSlot* outSlot)
{
    using namespace zlua;
    (void)L;
    if (mtOrTable == nullptr || outSlot == nullptr || isTableObj != 0)
        return 0;
    *outSlot = {};

    const Table* mt = static_cast<const Table*>(mtOrTable);
    if (isKeyInt != 0)
    {
        if (objUd == nullptr)
            return 0;
        const ZLuaObjectUserData* ud = static_cast<const ZLuaObjectUserData*>(objUd);
        if (!ud->header.IsByObj() || ud->obj == nullptr)
            return 0;
        Il2CppClass* klass = ud->obj->klass;
        if (mt->zlua_mt_kind == 3 && IL2CPP_CLASS_IS_ARRAY(klass) && klass->byval_arg.type == IL2CPP_TYPE_SZARRAY && klass->rank == 1 && klass->element_class != nullptr)
        {
            ZLuaICKind kind = ZLUA_IC_EMPTY;
            uint32_t vecTt = 0;
            switch (klass->element_class->byval_arg.type)
            {
            case IL2CPP_TYPE_I4: kind = ZLUA_IC_SZARRAY_I32; break;
            case IL2CPP_TYPE_R4: kind = ZLUA_IC_SZARRAY_F32; break;
            case IL2CPP_TYPE_R8: kind = ZLUA_IC_SZARRAY_F64; break;
#if ZLUA_VM_INLINE_VEC
            case IL2CPP_TYPE_VALUETYPE:
            {
                const int fullTt = StructMarshal::TryGetCachedInlineVecTag(klass->element_class);
                if (fullTt <= 0)
                    return 0;
                kind = ((fullTt & 0xFF) == LUA_TZVEC3_TAG) ? ZLUA_IC_SZARRAY_ZVEC3 : ZLUA_IC_SZARRAY_ZVEC2;
                vecTt = static_cast<uint32_t>(fullTt);
                break;
            }
#endif
            default: return 0;
            }
            outSlot->kind = static_cast<uint8_t>(kind);
            outSlot->flags = 1;
            outSlot->u32B = vecTt;
            outSlot->ptrA = mt;
            outSlot->ptrF = klass;
            return 1;
        }
        if (mt->zlua_mt_kind == 2)
        {
            return TryPopulateListIC(mt, ud, klass, outSlot) ? 1 : 0;
        }
        return 0;
    }

    if (keyTs == nullptr || !ttistable(&mt->zlua_newindex))
        return 0;
    const TValue* slot = zlua_tbl_getshortstr(hvalue(&mt->zlua_newindex), static_cast<const TString*>(keyTs));
    if (ttisnil(slot) || !zlua_is_setter(slot))
        return 0;
    const CClosure* cl = clCvalue(slot);
    if (cl->nupvalues < 1 || !ttislightuserdata(&cl->upvalue[0]))
        return 0;
    const FastMemberCtx* fctx = static_cast<const FastMemberCtx*>(pvalue(&cl->upvalue[0]));
    if (fctx == nullptr)
        return 0;
    if (fctx->info.kind == MetaKind::Field && (fctx->info.field == nullptr || fctx->info.field->isReadOnly))
        return 0;
    if (fctx->info.kind == MetaKind::Property && (fctx->info.property == nullptr || fctx->info.property->setter == nullptr))
        return 0;

    if (objUd == nullptr || fctx->ownerKlass == nullptr)
        return 0;
    const ZLuaObjectUserData* setUd = static_cast<const ZLuaObjectUserData*>(objUd);
    if (!setUd->header.IsByObj() || setUd->obj == nullptr || setUd->obj->klass == nullptr)
        return 0;
    if (setUd->obj->klass != fctx->ownerKlass && !il2cpp::vm::Class::IsAssignableFrom(fctx->ownerKlass, setUd->obj->klass))
        return 0;
    Il2CppClass* verifiedObjKlass = setUd->obj->klass;

    switch (fctx->directKind)
    {
    case FastDirectKind::RefObjFieldInt32:
        outSlot->kind = ZLUA_IC_OBJ_FIELD_I32; outSlot->flags = 1; outSlot->ptrA = mt; outSlot->u32A = static_cast<uint32_t>(fctx->directOffset); outSlot->ptrF = verifiedObjKlass; return 1;
    case FastDirectKind::RefObjFieldInt64:
        outSlot->kind = ZLUA_IC_OBJ_FIELD_I64; outSlot->flags = 1; outSlot->ptrA = mt; outSlot->u32A = static_cast<uint32_t>(fctx->directOffset); outSlot->ptrF = verifiedObjKlass; return 1;
    case FastDirectKind::RefObjFieldFloat:
        outSlot->kind = ZLUA_IC_OBJ_FIELD_F32; outSlot->flags = 1; outSlot->ptrA = mt; outSlot->u32A = static_cast<uint32_t>(fctx->directOffset); outSlot->ptrF = verifiedObjKlass; return 1;
    case FastDirectKind::RefObjFieldDouble:
        outSlot->kind = ZLUA_IC_OBJ_FIELD_F64; outSlot->flags = 1; outSlot->ptrA = mt; outSlot->u32A = static_cast<uint32_t>(fctx->directOffset); outSlot->ptrF = verifiedObjKlass; return 1;
    case FastDirectKind::RefObjFieldBool:
        outSlot->kind = ZLUA_IC_OBJ_FIELD_BOOL; outSlot->flags = 1; outSlot->ptrA = mt; outSlot->u32A = static_cast<uint32_t>(fctx->directOffset); outSlot->ptrF = verifiedObjKlass; return 1;
#if ZLUA_VM_INLINE_VEC
    case FastDirectKind::RefObjFieldBlittableStruct:
        if (fctx->directStructMtRef > 0)
        {
            /* Strictly non-allocating: wait until the first regular read/write registers the inline tag. */
            const int fullTt = StructMarshal::TryGetCachedInlineVecTag(fctx->directStructKlass);
            if (fullTt > 0)
            {
                outSlot->kind = ((fullTt & 0xFF) == LUA_TZVEC3_TAG) ? ZLUA_IC_OBJ_FIELD_ZVEC3 : ZLUA_IC_OBJ_FIELD_ZVEC2;
                outSlot->flags = 1;
                outSlot->ptrA = mt;
                outSlot->u32A = static_cast<uint32_t>(fctx->directOffset);
                outSlot->u32B = static_cast<uint32_t>(fullTt);
                outSlot->ptrF = verifiedObjKlass;
                return 1;
            }
        }
        return 0;
#endif
    default:
        return 0;
    }
}

extern "C" LUA_API int zlua_rt_populate_call_ic(lua_State* L, const void* rawClosure, int nargs,
                                                const void* rawArgsTv, ZLuaICSlot* outSlot)
{
    using namespace zlua;
    (void)L;
    if (rawClosure == nullptr || rawArgsTv == nullptr || outSlot == nullptr)
        return 0;
    *outSlot = {};
    const CClosure* cl = static_cast<const CClosure*>(rawClosure);
    const TValue* args = static_cast<const TValue*>(rawArgsTv);
    const MethodMarshalCtx* mctx = nullptr;

    if (cl->f == zlua_fast_call_instance || cl->f == zlua_fast_call_static)
    {
        if (cl->nupvalues >= 3 && ttislightuserdata(&cl->upvalue[2]))
            mctx = static_cast<const MethodMarshalCtx*>(pvalue(&cl->upvalue[2]));
    }
    else if (cl->f == zlua_fast_call_overload)
    {
        if (cl->nupvalues >= 3 && ttislightuserdata(&cl->upvalue[2]))
        {
            const MethodGroups* groups = static_cast<const MethodGroups*>(pvalue(&cl->upvalue[2]));
            if (groups != nullptr && nargs == 2 && ttisinteger(&args[1]) &&
                groups->smallArgCountMethodGroups[1] != nullptr)
            {
                mctx = groups->smallArgCountMethodGroups[1]->fastNumMethod;
            }
        }
    }
    else if (cl->f == zlua_fast_call_event)
    {
        if (cl->nupvalues >= 1 && ttislightuserdata(&cl->upvalue[0]) && nargs == 3 &&
            ttisfulluserdata(&args[0]) && ttisshrstring(&args[1]) && tsvalue(&args[1])->shrlen == 1 &&
            ttisfunction(&args[2]))
        {
            const EventMarshalCtx* evCtx = static_cast<const EventMarshalCtx*>(pvalue(&cl->upvalue[0]));
            if (evCtx != nullptr && !evCtx->isStatic && !evCtx->isByVal)
            {
                const char opChar = getstr(tsvalue(&args[1]))[0];
                const MethodInfo* accessor = (opChar == '+') ? evCtx->addMethod : ((opChar == '-') ? evCtx->removeMethod : nullptr);
                if (accessor != nullptr)
                {
                    Il2CppObject* self = ExtractRefSelf(args[0], accessor->klass);
                    if (self != nullptr)
                    {
                        if ((accessor->flags & METHOD_ATTRIBUTE_VIRTUAL) != 0)
                            accessor = il2cpp::vm::Object::GetVirtualMethod(self, accessor);
                        if (accessor != nullptr && ZLuaCanDirectCallMethodPointer(accessor) && !MetadataUtil::IsValueTypeClass(accessor->klass))
                        {
                            outSlot->kind = ZLUA_IC_CALL_EVENT;
                            outSlot->flags = 0;
                            outSlot->aux16 = static_cast<uint16_t>(static_cast<uint8_t>(opChar));
                            outSlot->ptrB = reinterpret_cast<const void*>(accessor->methodPointer);
                            outSlot->ptrC = accessor;
                            outSlot->ptrD = uvalue(&args[0])->metatable;
                            outSlot->ptrE = evCtx->handlerKlass;
                            outSlot->ptrF = self->klass;
                            return 1;
                        }
                    }
                }
            }
        }
        return 0;
    }
    else if (cl->f == zlua_fast_call_struct_ctor)
    {
        if (cl->nupvalues >= 1 && ttislightuserdata(&cl->upvalue[0]))
        {
            const TypeBinding* binding = static_cast<const TypeBinding*>(pvalue(&cl->upvalue[0]));
            if (binding != nullptr && binding->fastStructCtorSig == 3 &&
                nargs == 4 && ttistable(&args[0]) &&
                binding->byValMetatableRef > 0 && binding->klass->cctor_finished_or_no_cctor)
            {
#if ZLUA_VM_INLINE_VEC
                /* Strictly non-allocating: wait until the first regular call caches the inline vec tag. */
                const int fullTt = StructMarshal::TryGetCachedInlineVecTag(binding->klass);
                if (fullTt > 0 && (fullTt & 0xFF) == LUA_TZVEC3_TAG)
                {
                    outSlot->kind = ZLUA_IC_CALL_CTOR_F3;
                    outSlot->flags = 4; /* tableCallOnly: only valid via typeTable.__call */
                    outSlot->aux16 = static_cast<uint16_t>(zlua_vtype_get_flags(L, fullTt));
                    outSlot->ptrB = reinterpret_cast<const void*>(binding->fastStructCtorFn);
                    outSlot->ptrC = binding->fastStructCtorMethod;
                    outSlot->ptrD = binding->klass;
                    outSlot->u32A = binding->fastStructPayloadSize;
                    outSlot->u32B = static_cast<uint32_t>(fullTt);
                    return 1;
                }
#endif
            }
        }
        return 0;
    }

    if (mctx == nullptr || mctx->fastSig == FastCallSig::None)
        return 0;

    if (mctx->fastSig == FastCallSig::Static_I4_I4_RetI4 && nargs == 2)
    {
        if (!mctx->method->klass->cctor_finished_or_no_cctor || !ZLuaCanDirectCallMethodPointer(mctx->method))
            return 0;
        outSlot->kind = ZLUA_IC_CALL_STATIC_I4_I4_R4;
        outSlot->flags = 0;
        outSlot->ptrB = reinterpret_cast<const void*>(mctx->fastFn);
        outSlot->ptrC = mctx->method;
        return 1;
    }

    if (nargs < 1 || !ttisfulluserdata(&args[0]))
        return 0;
    Il2CppObject* self = ExtractRefSelf(args[0], mctx->method->klass);
    if (self == nullptr)
        return 0;
    const MethodInfo* m = nullptr;
    Il2CppMethodPointer fn = nullptr;
    if (!ResolveVirtualIfNeeded(self, mctx, m, fn))
        return 0;
    const Table* selfMt = uvalue(&args[0])->metatable;

    if (mctx->fastSig == FastCallSig::InstRef_I4_I4_RetI4 && nargs == 3)
    {
        outSlot->kind = ZLUA_IC_CALL_INST_I4_I4_R4;
        outSlot->flags = 0;
        outSlot->ptrB = reinterpret_cast<const void*>(fn);
        outSlot->ptrC = m;
        outSlot->ptrD = selfMt;
        outSlot->ptrF = self->klass;
        return 1;
    }
    if (mctx->fastSig == FastCallSig::InstRef_I4_RetI4 && nargs == 2)
    {
        outSlot->kind = ZLUA_IC_CALL_INST_I4_R4;
        outSlot->flags = 0;
        outSlot->ptrB = reinterpret_cast<const void*>(fn);
        outSlot->ptrC = m;
        outSlot->ptrD = selfMt;
        outSlot->ptrF = self->klass;
        return 1;
    }
    if (mctx->fastSig == FastCallSig::InstRef_Obj_RetI4 && nargs == 2 && ttisfulluserdata(&args[1]))
    {
        const Udata* argU = uvalue(&args[1]);
        if (argU->len < sizeof(ZLuaObjectUserData))
            return 0;
        const ZLuaObjectUserData* argUd = reinterpret_cast<const ZLuaObjectUserData*>(getudatamem(argU));
        if (!argUd->header.IsByObj() || argUd->obj == nullptr || argUd->viewKlass == nullptr)
            return 0;
        if (argUd->viewKlass == il2cpp_defaults.object_class ||
            !il2cpp::vm::Class::IsAssignableFrom(mctx->fastArg0Klass, argUd->viewKlass) ||
            argUd->obj->klass == nullptr ||
            !il2cpp::vm::Class::IsAssignableFrom(mctx->fastArg0Klass, argUd->obj->klass))
            return 0;
        Il2CppClass* rawObjKlass = MetadataUtil::GetXLuaRawObjectClass();
        if (MetadataUtil::IsXLuaRawObject(argUd->obj) ||
            (rawObjKlass != nullptr && il2cpp::vm::Class::IsAssignableFrom(rawObjKlass, argUd->viewKlass)))
            return 0;
        outSlot->kind = ZLUA_IC_CALL_INST_OBJ_R4;
        outSlot->flags = 0;
        outSlot->ptrB = reinterpret_cast<const void*>(fn);
        outSlot->ptrC = m;
        outSlot->ptrD = selfMt;
        outSlot->ptrE = argU->metatable;
        outSlot->ptrF = self->klass;
        outSlot->ptrG = argUd->obj->klass;
        return 1;
    }
    if (mctx->fastSig == FastCallSig::InstRef_Str_RetI4 && nargs == 2 && ttisshrstring(&args[1]))
    {
        outSlot->kind = ZLUA_IC_CALL_INST_STR_R4;
        outSlot->flags = 0;
        outSlot->ptrB = reinterpret_cast<const void*>(fn);
        outSlot->ptrC = m;
        outSlot->ptrD = selfMt;
        outSlot->ptrE = tsvalue(&args[1]);
        outSlot->ptrF = self->klass;
        return 1;
    }
#if ZLUA_VM_INLINE_VEC
    if (mctx->fastSig == FastCallSig::InstRef_F3_RetF3 && nargs == 2 && ttis_zvec3(&args[1]))
    {
        const uint32_t argFullTt = static_cast<uint32_t>(rttype(&args[1]));
        const uint16_t argVid = zvec_id(&args[1]);
        if (argVid == 0 || argVid >= G(L)->zlua_vtype_count || G(L)->zlua_vtypes[argVid].klass != mctx->fastArg0Klass)
            return 0;
        /* Strictly non-allocating: wait until the first regular call initializes retMeta & inline tag. */
        if (MarshalMeta::TryGetCachedByValMetatableRef(mctx->retMeta) <= 0)
            return 0;
        const int retFullTt = StructMarshal::TryGetCachedInlineVecTag(mctx->fastRetKlass);
        if (retFullTt <= 0 || (retFullTt & 0xFF) != LUA_TZVEC3_TAG)
            return 0;
        outSlot->kind = ZLUA_IC_CALL_INST_V3_RV3;
        outSlot->flags = 0;
        outSlot->ptrB = reinterpret_cast<const void*>(fn);
        outSlot->ptrC = m;
        outSlot->ptrD = selfMt;
        outSlot->ptrF = self->klass;
        outSlot->u32A = argFullTt;
        outSlot->u32B = static_cast<uint32_t>(retFullTt);
        return 1;
    }
#endif
    return 0;
}

extern "C" LUA_API int32_t zlua_rt_call_inst_i4_i4_r4(lua_State* L, const void* fnPtr, const void* methodInfo,
                                                      void* self, int32_t a0, int32_t a1)
{
    using namespace zlua;
    int32_t r = 0;
    Il2CppException* caught = nullptr;
    try
    {
        StructPayloadCallScope scope;
        r = reinterpret_cast<int32_t (*)(void*, int32_t, int32_t, const MethodInfo*)>(fnPtr)(
            self, a0, a1, static_cast<const MethodInfo*>(methodInfo));
    }
    catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
    if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); }
    return r;
}

extern "C" LUA_API int32_t zlua_rt_call_inst_obj_r4(lua_State* L, const void* fnPtr, const void* methodInfo,
                                                    void* self, void* arg0)
{
    using namespace zlua;
    int32_t r = 0;
    Il2CppException* caught = nullptr;
    try
    {
        StructPayloadCallScope scope;
        r = reinterpret_cast<int32_t (*)(void*, void*, const MethodInfo*)>(fnPtr)(
            self, arg0, static_cast<const MethodInfo*>(methodInfo));
    }
    catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
    if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); }
    return r;
}

extern "C" LUA_API int32_t zlua_rt_call_inst_i4_r4(lua_State* L, const void* fnPtr, const void* methodInfo,
                                                   void* self, int32_t a0)
{
    using namespace zlua;
    int32_t r = 0;
    Il2CppException* caught = nullptr;
    try
    {
        StructPayloadCallScope scope;
        r = reinterpret_cast<int32_t (*)(void*, int32_t, const MethodInfo*)>(fnPtr)(
            self, a0, static_cast<const MethodInfo*>(methodInfo));
    }
    catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
    if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); }
    return r;
}

extern "C" LUA_API int32_t zlua_rt_call_static_i4_i4_r4(lua_State* L, const void* fnPtr, const void* methodInfo,
                                                        int32_t a0, int32_t a1)
{
    using namespace zlua;
    int32_t r = 0;
    Il2CppException* caught = nullptr;
    try
    {
        StructPayloadCallScope scope;
        r = reinterpret_cast<int32_t (*)(int32_t, int32_t, const MethodInfo*)>(fnPtr)(
            a0, a1, static_cast<const MethodInfo*>(methodInfo));
    }
    catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
    if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); }
    return r;
}

#if ZLUA_VM_INLINE_VEC
extern "C" LUA_API void zlua_rt_call_inst_v3_rv3(lua_State* L, const void* fnPtr, const void* methodInfo,
                                                 void* self, float x, float y, float z,
                                                 float* outX, float* outY, float* outZ)
{
    using namespace zlua;
    BlitF3 in{ x, y, z };
    BlitF3 r{ 0.0f, 0.0f, 0.0f };
    Il2CppException* caught = nullptr;
    try
    {
        StructPayloadCallScope scope;
        r = reinterpret_cast<BlitF3 (*)(void*, BlitF3, const MethodInfo*)>(fnPtr)(
            self, in, static_cast<const MethodInfo*>(methodInfo));
    }
    catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
    if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
    *outX = r.a;
    *outY = r.b;
    *outZ = r.c;
}

extern "C" LUA_API void zlua_rt_call_ctor_f3(lua_State* L, const void* fnPtr, const void* methodInfo,
                                             float x, float y, float z,
                                             float* outX, float* outY, float* outZ)
{
    using namespace zlua;
    BlitF3 r{ 0.0f, 0.0f, 0.0f };
    Il2CppException* caught = nullptr;
    try
    {
        StructPayloadCallScope scope;
        reinterpret_cast<void (*)(void*, float, float, float, const MethodInfo*)>(fnPtr)(
            &r, x, y, z, static_cast<const MethodInfo*>(methodInfo));
    }
    catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
    if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); return; }
    *outX = r.a;
    *outY = r.b;
    *outZ = r.c;
}
#endif

extern "C" LUA_API int32_t zlua_rt_call_inst_str_r4(lua_State* L, const void* fnPtr, const void* methodInfo,
                                                    void* self, const void* keyTs)
{
    using namespace zlua;
    int32_t r = 0;
    Il2CppException* caught = nullptr;
    try
    {
        StructPayloadCallScope scope;
        const TString* ts = static_cast<const TString*>(keyTs);
        Il2CppString* strObj = StringMarshal::PopFromRawUtf8(getstr(ts), ts->shrlen, ts->hash);
        r = reinterpret_cast<int32_t (*)(void*, Il2CppString*, const MethodInfo*)>(fnPtr)(
            self, strObj, static_cast<const MethodInfo*>(methodInfo));
    }
    catch (Il2CppExceptionWrapper& e) { caught = e.ex; }
    if (ZLUA_UNLIKELY(caught != nullptr)) { LuaException::CallLuaError(L, caught); }
    return r;
}

extern "C" LUA_API void zlua_rt_raise_pending_exc(lua_State* L, void* exc)
{
    if (exc != nullptr)
        zlua::LuaException::CallLuaError(L, static_cast<Il2CppException*>(exc));
}

extern "C" LUA_API int zlua_jit_tramp_inst_i4_i4_r4(const void* fnPtr, const void* methodInfo,
                                                    void* self, int32_t a0, int32_t a1,
                                                    int32_t* outRet, void** outExc)
{
    try
    {
        zlua::StructPayloadCallScope scope;
        *outRet = reinterpret_cast<int32_t (*)(void*, int32_t, int32_t, const MethodInfo*)>(fnPtr)(
            self, a0, a1, static_cast<const MethodInfo*>(methodInfo));
        return 0;
    }
    catch (Il2CppExceptionWrapper& e)
    {
        *outExc = e.ex;
        return 1;
    }
    catch (...)
    {
        *outExc = nullptr;
        return -1;
    }
}

extern "C" LUA_API int zlua_jit_tramp_inst_obj_r4(const void* fnPtr, const void* methodInfo,
                                                  void* self, void* arg0,
                                                  int32_t* outRet, void** outExc)
{
    try
    {
        zlua::StructPayloadCallScope scope;
        *outRet = reinterpret_cast<int32_t (*)(void*, void*, const MethodInfo*)>(fnPtr)(
            self, arg0, static_cast<const MethodInfo*>(methodInfo));
        return 0;
    }
    catch (Il2CppExceptionWrapper& e)
    {
        *outExc = e.ex;
        return 1;
    }
    catch (...)
    {
        *outExc = nullptr;
        return -1;
    }
}

extern "C" LUA_API int zlua_jit_tramp_inst_i4_r4(const void* fnPtr, const void* methodInfo,
                                                 void* self, int32_t a0,
                                                 int32_t* outRet, void** outExc)
{
    try
    {
        zlua::StructPayloadCallScope scope;
        *outRet = reinterpret_cast<int32_t (*)(void*, int32_t, const MethodInfo*)>(fnPtr)(
            self, a0, static_cast<const MethodInfo*>(methodInfo));
        return 0;
    }
    catch (Il2CppExceptionWrapper& e)
    {
        *outExc = e.ex;
        return 1;
    }
    catch (...)
    {
        *outExc = nullptr;
        return -1;
    }
}

extern "C" LUA_API int zlua_jit_tramp_static_i4_i4_r4(const void* fnPtr, const void* methodInfo,
                                                      int32_t a0, int32_t a1,
                                                      int32_t* outRet, void** outExc)
{
    try
    {
        zlua::StructPayloadCallScope scope;
        *outRet = reinterpret_cast<int32_t (*)(int32_t, int32_t, const MethodInfo*)>(fnPtr)(
            a0, a1, static_cast<const MethodInfo*>(methodInfo));
        return 0;
    }
    catch (Il2CppExceptionWrapper& e)
    {
        *outExc = e.ex;
        return 1;
    }
    catch (...)
    {
        *outExc = nullptr;
        return -1;
    }
}

extern "C" LUA_API int zlua_jit_tramp_inst_v3_rv3(const void* fnPtr, const void* methodInfo,
                                                  void* self, const float* in3,
                                                  float* out3, void** outExc)
{
    try
    {
        zlua::StructPayloadCallScope scope;
        BlitF3 in{ in3[0], in3[1], in3[2] };
        BlitF3 r = reinterpret_cast<BlitF3 (*)(void*, BlitF3, const MethodInfo*)>(fnPtr)(
            self, in, static_cast<const MethodInfo*>(methodInfo));
        out3[0] = r.a;
        out3[1] = r.b;
        out3[2] = r.c;
        return 0;
    }
    catch (Il2CppExceptionWrapper& e)
    {
        *outExc = e.ex;
        return 1;
    }
    catch (...)
    {
        *outExc = nullptr;
        return -1;
    }
}

extern "C" LUA_API int zlua_jit_tramp_inst_str_r4(const void* fnPtr, const void* methodInfo,
                                                  void* self, const void* keyTs,
                                                  int32_t* outRet, void** outExc)
{
    try
    {
        zlua::StructPayloadCallScope scope;
        const TString* ts = static_cast<const TString*>(keyTs);
        Il2CppString* strObj = zlua::StringMarshal::PopFromRawUtf8(getstr(ts), ts->shrlen, ts->hash);
        *outRet = reinterpret_cast<int32_t (*)(void*, Il2CppString*, const MethodInfo*)>(fnPtr)(
            self, strObj, static_cast<const MethodInfo*>(methodInfo));
        return 0;
    }
    catch (Il2CppExceptionWrapper& e)
    {
        *outExc = e.ex;
        return 1;
    }
    catch (...)
    {
        *outExc = nullptr;
        return -1;
    }
}

extern "C" LUA_API int zlua_jit_tramp_event(lua_State* L, const void* accessorFn, const void* accessorMethod,
                                            void* self, const void* cbTv, void* handlerKlass,
                                            void** outExc)
{
    using namespace zlua;
    const TValue* cb = static_cast<const TValue*>(cbTv);
    if (ZLUA_UNLIKELY(!ttisfunction(cb)))
        return -1; /* deopt to Lua path */
    try
    {
        Il2CppDelegate* handler = DelegateMarshal::TryGetCachedDelegateFromTValue(
            L, cb, static_cast<Il2CppClass*>(handlerKlass));
        if (ZLUA_UNLIKELY(handler == nullptr))
            return -1; /* deopt so full DelegateMarshal::Pop creates and caches it */
        StructPayloadCallScope scope;
        typedef void (*FnInstanceEvent)(void*, Il2CppDelegate*, const MethodInfo*);
        reinterpret_cast<FnInstanceEvent>(accessorFn)(self, handler, static_cast<const MethodInfo*>(accessorMethod));
        return 0;
    }
    catch (Il2CppExceptionWrapper& e)
    {
        *outExc = e.ex;
        return 1;
    }
    catch (...)
    {
        *outExc = nullptr;
        return -1;
    }
}
#endif /* ZLUA_VM */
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
#if defined(ZLUA_VM)
    zlua_ic_invalidate_all(L);
#endif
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

#if defined(ZLUA_VM)
    zlua_ic_invalidate_all(L);
#endif
    lua_settop(L, top);
}

} // namespace zlua

#endif /* ZLUA_FAST_METATABLE */
