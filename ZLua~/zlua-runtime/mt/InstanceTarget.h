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

#pragma once

#include "../ZLuaCommon.h"
#include "../marshal/MarshalDefs.h"
#include "../marshal/ObjectMarshal.h"
#include "../marshal/StructMarshal.h"

#include "vm/Object.h"

namespace zlua
{

class InstanceTarget
{
  public:
    static UserDataKind GetUserDataKind(lua_State* L, int index);
    static bool TryGetUserDataInfo(lua_State* L, int index, UserDataInfo& outInfo);
    static UserDataInfo GetUserDataInfo(lua_State* L, int index);

    static inline void* ResolveStaticMethodTarget(lua_State* L, int index)
    {
        return nullptr;
    }

    static inline void* ResolveByValMethodTarget(lua_State* L, int index)
    {
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
        if (ByValUserDataHeader* boxed = StructMarshal::MaterializeInlineVecIfNeeded(L, index))
            return boxed->Payload();
#endif
        ByValUserDataHeader* header = StructMarshal::GetByValHeaderUnchecked(L, index);
        IL2CPP_ASSERT(header != nullptr);
        return header->Payload();
    }

    static inline void* ResolveByObjValueTypeMethodTarget(lua_State* L, int index)
    {
        Il2CppObject* obj = ObjectMarshal::PopByObjThis(L, index);
        IL2CPP_ASSERT(obj != nullptr);
        return reinterpret_cast<uint8_t*>(obj) + sizeof(Il2CppObject);
    }

    static inline Il2CppObject* ResolveBoxedByValMethodTarget(lua_State* L, int index)
    {
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
        void* rawKlass = nullptr;
        float f[3];
        if (zlua_try_read_zvec_any(L, index, &rawKlass, f, nullptr) && rawKlass != nullptr)
            return il2cpp::vm::Object::Box(static_cast<Il2CppClass*>(rawKlass), f);
#endif
        ByValUserDataHeader* header = StructMarshal::GetByValHeaderUnchecked(L, index);
        IL2CPP_ASSERT(header != nullptr);
        return il2cpp::vm::Object::Box(header->klass, header->Payload());
    }

    static inline Il2CppObject* ResolveBoxedByObjValueTypeMethodTarget(lua_State* L, int index)
    {
        Il2CppObject* obj = ObjectMarshal::PopByObjThis(L, index);
        IL2CPP_ASSERT(obj != nullptr);
        return obj;
    }

    static inline void* ResolveByObjReferenceMethodTarget(lua_State* L, int index)
    {
        Il2CppObject* obj = ObjectMarshal::PopByObjThis(L, index);
        IL2CPP_ASSERT(obj != nullptr);
        return obj;
    }

    static FnResolveMethodThis GetResolveMethodThisFunc(Il2CppClass* klass, bool isStatic, bool isByVal);

    static void* ResolveMethodTargetChecked(lua_State* L, int index, const MethodMarshalCtx* ctx);
    static void* ResolveByValMethodTargetChecked(lua_State* L, int index, Il2CppClass* expectedKlass);
    static void* ResolveByObjFieldAddressChecked(lua_State* L, int index, Il2CppClass* ownerKlass, int32_t payloadRelativeOffset);
    static void* ResolveByValFieldAddressChecked(lua_State* L, int index, Il2CppClass* ownerKlass, int32_t payloadRelativeOffset);
    static void* ResolveByObjReferenceTargetChecked(lua_State* L, int index, Il2CppClass* expectedKlass);
    static void* ResolveByObjValueTypeTargetChecked(lua_State* L, int index, Il2CppClass* expectedKlass);

    static inline void* ResolveByValFieldAddress(lua_State* L, int index, int32_t payloadRelativeOffset)
    {
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
        if (ByValUserDataHeader* boxed = StructMarshal::MaterializeInlineVecIfNeeded(L, index))
            return boxed->Payload() + payloadRelativeOffset;
#endif
        ByValUserDataHeader* header = StructMarshal::GetByValHeaderUnchecked(L, index);
        return header->Payload() + payloadRelativeOffset;
    }

    static inline void* ResolveByObjFieldAddress(lua_State* L, int index, int32_t payloadRelativeOffset)
    {
        Il2CppObject* obj = ObjectMarshal::PopByObjThis(L, index);
        IL2CPP_ASSERT(obj != nullptr);
        return reinterpret_cast<uint8_t*>(obj) + payloadRelativeOffset;
    }
};
} // namespace zlua
