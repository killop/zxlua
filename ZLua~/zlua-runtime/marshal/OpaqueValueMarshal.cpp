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

#include <vector>

#include "OpaqueValueMarshal.h"
#include "TypedMarshal.h"

#include "../utils/LuaException.h"
#include "../utils/MetadataUtil.h"

#include "vm/Class.h"

namespace zlua
{
#if ZLUA_ARCH_64
typedef uint64_t OpaqueParameterHandleType;
typedef uint32_t HandleGenerationType;
typedef uint32_t HandleIndexType;
#else
typedef uint32_t OpaqueParameterHandleType;
typedef uint16_t HandleGenerationType;
typedef uint16_t HandleIndexType;
#endif
constexpr size_t HandleGenerationShift = sizeof(HandleGenerationType) * 8;

struct OpaqueParameterData
{
    HandleGenerationType generation;
    const Il2CppType* type;
    void* valueAddress;
};

static std::vector<OpaqueParameterData> s_opaqueParameterDataStack;

size_t OpaqueParameterScope::g_stackSize = 0;
size_t OpaqueParameterScope::g_activeScopeDepth = 0;
uint32_t OpaqueParameterScope::g_generation = 0;

void OpaqueParameterScope::ShrinkStackSlow(size_t targetSize)
{
    s_opaqueParameterDataStack.resize(targetSize);
    g_stackSize = targetSize;
}

static OpaqueParameterHandleType ComposeHandle(HandleGenerationType generation, HandleIndexType index)
{
    return ((OpaqueParameterHandleType)generation << HandleGenerationShift) | (OpaqueParameterHandleType)index;
}

static void ExtractHandle(OpaqueParameterHandleType handle, HandleGenerationType& generation, HandleIndexType& index)
{
    generation = (HandleGenerationType)(handle >> HandleGenerationShift);
    index = (HandleIndexType)handle;
}

static OpaqueParameterHandleType AllocateOpaqueParameterHandle(const Il2CppType* type, void* valueAddress)
{
    if (ZLUA_UNLIKELY(OpaqueParameterScope::g_activeScopeDepth == 0))
    {
        LuaException::Throw("zlua: opaque value handle cannot be pushed outside an active OpaqueParameterScope");
    }
    IL2CPP_ASSERT(s_opaqueParameterDataStack.size() < ((size_t)1 << HandleGenerationShift));
    HandleIndexType index = (HandleIndexType)s_opaqueParameterDataStack.size();
    s_opaqueParameterDataStack.emplace_back(OpaqueParameterData{static_cast<HandleGenerationType>(OpaqueParameterScope::g_generation), type, valueAddress});
    OpaqueParameterScope::g_stackSize = s_opaqueParameterDataStack.size();
    return ComposeHandle(static_cast<HandleGenerationType>(OpaqueParameterScope::g_generation), index);
}

void OpaqueValueMarshal::Push(lua_State* L, void* valueAddress, const Il2CppType* type)
{
    OpaqueParameterHandleType handle = AllocateOpaqueParameterHandle(type, valueAddress);
    lua_pushlightuserdata(L, (void*)handle);
}

static bool IsIl2CppTypeCompatibleImpl(const Il2CppType* fromType, const Il2CppType* toType, bool requireExact)
{
    if (fromType == nullptr || toType == nullptr)
    {
        return false;
    }
    switch (toType->type)
    {
    case IL2CPP_TYPE_VOID:
    case IL2CPP_TYPE_BOOLEAN:
    case IL2CPP_TYPE_CHAR:
    case IL2CPP_TYPE_I1:
    case IL2CPP_TYPE_U1:
    case IL2CPP_TYPE_I2:
    case IL2CPP_TYPE_U2:
    case IL2CPP_TYPE_I4:
    case IL2CPP_TYPE_U4:
    case IL2CPP_TYPE_I8:
    case IL2CPP_TYPE_U8:
    case IL2CPP_TYPE_R4:
    case IL2CPP_TYPE_R8:
    case IL2CPP_TYPE_I:
    case IL2CPP_TYPE_U:
    case IL2CPP_TYPE_STRING:
    case IL2CPP_TYPE_TYPEDBYREF:
    {
        return fromType->type == toType->type;
    }
    case IL2CPP_TYPE_PTR:
    {
        return fromType->type == IL2CPP_TYPE_PTR && IsIl2CppTypeCompatibleImpl(fromType->data.type, toType->data.type, true);
    }
    case IL2CPP_TYPE_FNPTR:
    {
        return fromType->type == IL2CPP_TYPE_FNPTR && fromType->data.typeHandle == toType->data.typeHandle;
    }
    case IL2CPP_TYPE_SZARRAY:
    {
        if (fromType->type != IL2CPP_TYPE_SZARRAY)
        {
            return false;
        }
        if (requireExact)
        {
            return IsIl2CppTypeCompatibleImpl(fromType->data.type, toType->data.type, true);
        }
        // CLR array covariance only applies to reference-type elements (never value-type arrays).
        if (IsIl2CppTypeCompatibleImpl(fromType->data.type, toType->data.type, true))
        {
            return true;
        }
        return MetadataUtil::IsReferenceType(fromType->data.type) &&
               MetadataUtil::IsReferenceType(toType->data.type) &&
               IsIl2CppTypeCompatibleImpl(fromType->data.type, toType->data.type, false);
    }
    case IL2CPP_TYPE_ARRAY:
    {
        if (fromType->type != IL2CPP_TYPE_ARRAY)
        {
            return false;
        }
        if (fromType->data.array == nullptr || toType->data.array == nullptr ||
            fromType->data.array->rank != toType->data.array->rank)
        {
            return false;
        }
        if (requireExact)
        {
            return IsIl2CppTypeCompatibleImpl(fromType->data.array->etype, toType->data.array->etype, true);
        }
        if (IsIl2CppTypeCompatibleImpl(fromType->data.array->etype, toType->data.array->etype, true))
        {
            return true;
        }
        return MetadataUtil::IsReferenceType(fromType->data.array->etype) &&
               MetadataUtil::IsReferenceType(toType->data.array->etype) &&
               IsIl2CppTypeCompatibleImpl(fromType->data.array->etype, toType->data.array->etype, false);
    }
    case IL2CPP_TYPE_OBJECT:
    {
        if (fromType->type == IL2CPP_TYPE_OBJECT)
        {
            return true;
        }
        if (requireExact)
        {
            return false;
        }
        // slow path: only reference types share the Il2CppObject* slot representation.
        break;
    }
    case IL2CPP_TYPE_CLASS:
    case IL2CPP_TYPE_VALUETYPE:
    {
        if (fromType->type == toType->type && fromType->data.typeHandle == toType->data.typeHandle)
        {
            return true;
        }
        // slow path
        break;
    }
    case IL2CPP_TYPE_GENERICINST:
    {
        if (fromType->type == IL2CPP_TYPE_GENERICINST && fromType->data.generic_class == toType->data.generic_class)
        {
            return true;
        }
        // slow path
        break;
    }
    default:
        return false;
    }

    Il2CppClass* fromClass = il2cpp::vm::Class::FromIl2CppType(fromType);
    Il2CppClass* toClass = il2cpp::vm::Class::FromIl2CppType(toType);
    if (fromClass == nullptr || toClass == nullptr)
    {
        return false;
    }
    if (fromClass == toClass)
    {
        return true;
    }
    if (requireExact)
    {
        return false;
    }
    // OpaqueValueMarshal::Pop performs raw memcpy; never allow value types to be
    // bit-copied into reference-type (e.g. object/interface) slots or vice versa.
    if (MetadataUtil::IsValueTypeClass(fromClass) || MetadataUtil::IsValueTypeClass(toClass))
    {
        return false;
    }
    return il2cpp::vm::Class::IsAssignableFrom(toClass, fromClass);
}

bool IsIl2CppTypeCompatible(const Il2CppType* fromType, const Il2CppType* toType)
{
    if (fromType == nullptr || toType == nullptr)
    {
        return false;
    }
    if (fromType->byref != toType->byref)
    {
        return false;
    }
    // CLR byref (ref/in/out T) is strictly invariant: ref Derived is NOT assignable to ref Base.
    return IsIl2CppTypeCompatibleImpl(fromType, toType, toType->byref != 0);
}

static OpaqueParameterData& GetOpaqueParameterData(lua_State* L, int index)
{
    if (lua_islightuserdata(L, index))
    {
        OpaqueParameterHandleType handle = (OpaqueParameterHandleType)lua_touserdata(L, index);
        HandleGenerationType generation;
        HandleIndexType index;
        ExtractHandle(handle, generation, index);
        if (index < s_opaqueParameterDataStack.size())
        {
            OpaqueParameterData& data = s_opaqueParameterDataStack[index];
            if (data.generation == generation)
            {
                return data;
            }
        }
    }
    LuaException::Throw("zlua argument mismatch: invalid opaque value handle");
}

void OpaqueValueMarshal::Pop(lua_State* L, int index, void* valueAddress, const Il2CppType* type)
{
    OpaqueParameterData& data = GetOpaqueParameterData(L, index);
    if (!IsIl2CppTypeCompatible(data.type, type))
    {
        LuaException::Throw("zlua argument mismatch: opaque value handle type mismatch");
    }
    int32_t size = MetadataUtil::GetValueSize(type);
    memcpy(valueAddress, data.valueAddress, size);
}

void OpaqueValueMarshal::PushTypedReference(lua_State* L, void* valueAddress)
{
    LuaException::Throw("zlua: can't marshal typed reference type");
}

void OpaqueValueMarshal::PopTypedReference(lua_State* L, int index, void* valueAddress)
{
    LuaException::Throw("zlua: can't marshal typed reference type");
}

void OpaqueValueMarshal::PushValueFromHandle(lua_State* L, int handleIndex)
{
    OpaqueParameterData& data = GetOpaqueParameterData(L, handleIndex);
    if (data.valueAddress == nullptr)
    {
        lua_pushnil(L);
        return;
    }
    if (data.type->byref)
    {
        Il2CppType derefType = *data.type;
        derefType.byref = false;
        void* derefValueAddress = *((void**)data.valueAddress);
        if (derefValueAddress == nullptr)
        {
            lua_pushnil(L);
            return;
        }
        TypedMarshal::PushByType(L, derefValueAddress, &derefType);
    }
    else
    {
        TypedMarshal::PushByType(L, data.valueAddress, data.type);
    }
}

void OpaqueValueMarshal::SetValueToHandle(lua_State* L, int handleIndex, int valueIndex)
{
    OpaqueParameterData& data = GetOpaqueParameterData(L, handleIndex);
    if (data.valueAddress == nullptr)
    {
        LuaException::Throw("zlua: cannot write to null opaque handle");
    }
    if (data.type->byref)
    {
        Il2CppType derefType = *data.type;
        derefType.byref = false;
        void* derefValueAddress = *((void**)data.valueAddress);
        if (derefValueAddress == nullptr)
        {
            LuaException::Throw("zlua: cannot write to null byref handle");
        }
        // A byref handle may point directly into a managed heap field or array element.
        TypedMarshal::PopByType(L, valueIndex, derefValueAddress, &derefType, true);
    }
    else
    {
        TypedMarshal::PopByType(L, valueIndex, data.valueAddress, data.type, true);
    }
}

void OpaqueValueMarshal::ShutdownState()
{
    s_opaqueParameterDataStack.clear();
    OpaqueParameterScope::g_stackSize = 0;
    OpaqueParameterScope::g_activeScopeDepth = 0;
    ++OpaqueParameterScope::g_generation;
}
} // namespace zlua
