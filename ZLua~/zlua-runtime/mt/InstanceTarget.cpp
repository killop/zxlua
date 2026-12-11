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

#include "InstanceTarget.h"

#include "../utils/LuaException.h"
#include "../utils/MetadataUtil.h"

namespace zlua
{
UserDataKind InstanceTarget::GetUserDataKind(lua_State* L, int index)
{
    if (lua_type(L, index) != LUA_TUSERDATA)
        return UserDataKind::Unknown;
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
    if (zlua_get_zvec_klass(L, index) != nullptr)
        return UserDataKind::ByVal;
#endif
    const size_t len = zlua_rawlen(L, index);
    if (len < sizeof(UserDataHeader))
        return UserDataKind::Unknown;
    UserDataHeader* header = (UserDataHeader*)lua_touserdata(L, index);
    if (header == nullptr)
        return UserDataKind::Unknown;
    if (len >= sizeof(ByValUserDataHeader) && header->IsByVal())
        return UserDataKind::ByVal;
    if (len >= sizeof(ZLuaObjectUserData) && header->IsByObj())
        return UserDataKind::ByObj;
    return UserDataKind::Unknown;
}

bool InstanceTarget::TryGetUserDataInfo(lua_State* L, int index, UserDataInfo& outInfo)
{
    outInfo = UserDataInfo{UserDataKind::Unknown, nullptr};
    if (lua_type(L, index) != LUA_TUSERDATA)
        return false;
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
    if (void* rawKlass = zlua_get_zvec_klass(L, index))
    {
        outInfo = UserDataInfo{UserDataKind::ByVal, static_cast<Il2CppClass*>(rawKlass)};
        return true;
    }
#endif
    const size_t len = zlua_rawlen(L, index);
    UserDataHeader* header = (UserDataHeader*)lua_touserdata(L, index);
    if (header != nullptr && len >= sizeof(ByValUserDataHeader) && header->IsByVal())
    {
        ByValUserDataHeader* byValHeader = (ByValUserDataHeader*)header;
        outInfo = UserDataInfo{UserDataKind::ByVal, byValHeader->klass};
        return true;
    }
    if (header != nullptr && len >= sizeof(ZLuaObjectUserData) && header->IsByObj())
    {
        // Overload / facade must use declared view, not runtime obj->klass (e.g. cast to object).
        ZLuaObjectUserData* ud = (ZLuaObjectUserData*)header;
        outInfo = UserDataInfo{UserDataKind::ByObj, ud->viewKlass};
        return true;
    }
    return false;
}

UserDataInfo InstanceTarget::GetUserDataInfo(lua_State* L, int index)
{
    if (lua_type(L, index) != LUA_TUSERDATA)
        LuaException::Throw("zlua: full userdata expected");
    UserDataInfo info{};
    if (TryGetUserDataInfo(L, index, info))
        return info;
    LuaException::Throw("zlua: userdata must have a valid ZLua header");
    return UserDataInfo{UserDataKind::Unknown, nullptr};
}

FnResolveMethodThis InstanceTarget::GetResolveMethodThisFunc(Il2CppClass* klass, bool isStatic, bool isByVal)
{
    if (isStatic)
    {
        return InstanceTarget::ResolveStaticMethodTarget;
    }
    bool isValueType = MetadataUtil::IsValueTypeClass(klass);
    if (isByVal)
    {
        if (isValueType)
        {
            return InstanceTarget::ResolveByValMethodTarget;
        }
        else
        {
            // luaL_error(L, "zlua: can't call method defined in parent class of struct, because needs to box the value. it is too expensive.");
            return (FnResolveMethodThis)InstanceTarget::ResolveBoxedByValMethodTarget;
        }
    }
    else
    {
        if (isValueType)
        {
            return InstanceTarget::ResolveByObjValueTypeMethodTarget;
        }
        else
        {
            return InstanceTarget::ResolveByObjReferenceMethodTarget;
        }
    }
}

void* InstanceTarget::ResolveByValMethodTargetChecked(lua_State* L, int index, Il2CppClass* expectedKlass)
{
    if (lua_type(L, index) != LUA_TUSERDATA)
        LuaException::Throw("zlua: invalid 'this' target (userdata expected)");
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
    if (ByValUserDataHeader* boxed = StructMarshal::MaterializeInlineVecIfNeeded(L, index))
    {
        if (ZLUA_UNLIKELY(expectedKlass != nullptr && boxed->klass != expectedKlass &&
                          !il2cpp::vm::Class::IsAssignableFrom(expectedKlass, boxed->klass)))
        {
            LuaException::ThrowFormat("zlua: invalid 'this' target: expected %s", MetadataUtil::GetTypeFullName(expectedKlass));
        }
        if (expectedKlass != nullptr && !MetadataUtil::IsValueTypeClass(expectedKlass))
            return il2cpp::vm::Object::Box(boxed->klass, boxed->Payload());
        return boxed->Payload();
    }
#endif
    const size_t len = zlua_rawlen(L, index);
    UserDataHeader* rawHdr = reinterpret_cast<UserDataHeader*>(lua_touserdata(L, index));
    if (ZLUA_LIKELY(rawHdr != nullptr && len >= sizeof(ByValUserDataHeader) && rawHdr->IsByVal()))
    {
        ByValUserDataHeader* hdr = reinterpret_cast<ByValUserDataHeader*>(rawHdr);
        if (ZLUA_UNLIKELY(expectedKlass != nullptr && hdr->klass != expectedKlass &&
                          !il2cpp::vm::Class::IsAssignableFrom(expectedKlass, hdr->klass)))
        {
            LuaException::ThrowFormat("zlua: invalid 'this' target: expected %s", MetadataUtil::GetTypeFullName(expectedKlass));
        }
        if (expectedKlass != nullptr && !MetadataUtil::IsValueTypeClass(expectedKlass))
            return il2cpp::vm::Object::Box(hdr->klass, hdr->Payload());
        return hdr->Payload();
    }
    if (rawHdr != nullptr && len >= sizeof(ZLuaObjectUserData) && rawHdr->IsByObj())
    {
        ZLuaObjectUserData* ud = reinterpret_cast<ZLuaObjectUserData*>(rawHdr);
        Il2CppObject* obj = ud->obj;
        if (obj == nullptr)
            LuaException::Throw("zlua: object has been released");
        if (ZLUA_UNLIKELY(expectedKlass != nullptr && obj->klass != expectedKlass &&
                          !il2cpp::vm::Class::IsAssignableFrom(expectedKlass, obj->klass)))
        {
            LuaException::ThrowFormat("zlua: invalid 'this' target: expected %s", MetadataUtil::GetTypeFullName(expectedKlass));
        }
        if (expectedKlass != nullptr && !MetadataUtil::IsValueTypeClass(expectedKlass))
            return obj;
        return ZLuaObjectUnbox(obj);
    }
    LuaException::Throw("zlua: invalid 'this' target (ZLua userdata expected)");
    return nullptr;
}

void* InstanceTarget::ResolveByObjReferenceTargetChecked(lua_State* L, int index, Il2CppClass* expectedKlass)
{
    Il2CppObject* obj = ObjectMarshal::PopByObjThis(L, index);
    if (ZLUA_UNLIKELY(expectedKlass != nullptr && obj->klass != expectedKlass &&
                      !il2cpp::vm::Class::IsAssignableFrom(expectedKlass, obj->klass)))
    {
        LuaException::ThrowFormat("zlua: invalid 'this' target: expected %s", MetadataUtil::GetTypeFullName(expectedKlass));
    }
    return obj;
}

void* InstanceTarget::ResolveByObjValueTypeTargetChecked(lua_State* L, int index, Il2CppClass* expectedKlass)
{
    Il2CppObject* obj = ObjectMarshal::PopByObjThis(L, index);
    if (ZLUA_UNLIKELY(expectedKlass != nullptr && obj->klass != expectedKlass &&
                      !il2cpp::vm::Class::IsAssignableFrom(expectedKlass, obj->klass)))
    {
        LuaException::ThrowFormat("zlua: invalid 'this' target: expected %s", MetadataUtil::GetTypeFullName(expectedKlass));
    }
    if (ZLUA_UNLIKELY(!MetadataUtil::IsValueTypeClass(obj->klass)))
        LuaException::Throw("zlua: invalid 'this' target: value type expected");
    return ZLuaObjectUnbox(obj);
}

void* InstanceTarget::ResolveMethodTargetChecked(lua_State* L, int index, const MethodMarshalCtx* ctx)
{
    Il2CppClass* expectedKlass = ctx->method->klass;
    if (ctx->byVal)
    {
        return ResolveByValMethodTargetChecked(L, index, expectedKlass);
    }
    if (MetadataUtil::IsValueTypeClass(expectedKlass))
    {
        return ResolveByObjValueTypeTargetChecked(L, index, expectedKlass);
    }
    return ResolveByObjReferenceTargetChecked(L, index, expectedKlass);
}

void* InstanceTarget::ResolveByValFieldAddressChecked(lua_State* L, int index, Il2CppClass* ownerKlass, int32_t payloadRelativeOffset)
{
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
    if (ByValUserDataHeader* boxed = StructMarshal::MaterializeInlineVecIfNeeded(L, index))
    {
        if (ZLUA_UNLIKELY(ownerKlass != nullptr && boxed->klass != ownerKlass))
            LuaException::ThrowFormat("zlua: invalid 'this' target for field on %s", MetadataUtil::GetTypeFullName(ownerKlass));
        return boxed->Payload() + payloadRelativeOffset;
    }
#endif
    ByValUserDataHeader* header = StructMarshal::GetByValHeaderUnchecked(L, index);
    if (ZLUA_UNLIKELY(ownerKlass != nullptr && header->klass != ownerKlass))
        LuaException::ThrowFormat("zlua: invalid 'this' target for field on %s", MetadataUtil::GetTypeFullName(ownerKlass));
    return header->Payload() + payloadRelativeOffset;
}

void* InstanceTarget::ResolveByObjFieldAddressChecked(lua_State* L, int index, Il2CppClass* ownerKlass, int32_t payloadRelativeOffset)
{
    Il2CppObject* obj = ObjectMarshal::PopByObjThis(L, index);
    if (ZLUA_UNLIKELY(ownerKlass != nullptr && obj->klass != ownerKlass &&
                      !il2cpp::vm::Class::IsAssignableFrom(ownerKlass, obj->klass)))
    {
        LuaException::ThrowFormat("zlua: invalid 'this' target for field on %s", MetadataUtil::GetTypeFullName(ownerKlass));
    }
    return reinterpret_cast<uint8_t*>(obj) + payloadRelativeOffset;
}
} // namespace zlua
