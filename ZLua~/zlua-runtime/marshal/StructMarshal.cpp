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

#include "StructMarshal.h"
#include "StructRegistry.h"
#include "TypedMarshal.h"

#include "../LuaConsts.h"
#include "../utils/MetadataUtil.h"
#include "../utils/LuaStackGuard.h"
#include "../utils/LuaException.h"
#include "../mt/MetaTableCache.h"
#include "../bridge/FieldBridge.h"

#include "gc/GarbageCollector.h"
#include "vm/Class.h"
#include "vm/Field.h"
#include "vm/Runtime.h"
#include "vm/Type.h"
#include "vm/Object.h"

namespace zlua
{

static ByValUserDataHeader* CreateByValUserDataHeader(lua_State* L, Il2CppClass* klass, size_t payloadSize, int metatableRefIndex)
{
    const size_t totalSize = klass->has_references ? StructRegistry::GetPooledUserDataSize() : sizeof(ByValUserDataHeader) + payloadSize;
    ByValUserDataHeader* header = static_cast<ByValUserDataHeader*>(LuaNewUserData(L, totalSize));
    header->header.kind = UserDataKind::ByVal;
    header->klass = klass;
    header->pooled = klass->has_references ? 1 : 0;
    // Initialize before installing a finalizer: later construction can fail.
    if (klass->has_references)
        StructRegistry::InitializeUserData(header);
    if (metatableRefIndex != LUA_NOREF)
    {
        lua_rawgeti(L, LUA_REGISTRYINDEX, metatableRefIndex);
        lua_setmetatable(L, -2);
    }
    else
    {
        MetaTableCache::PushByValMetatable(L, klass);
        lua_setmetatable(L, -2);
    }
    if (klass->has_references)
        StructRegistry::AllocatePayload(header, payloadSize);
    return header;
}

void StructMarshal::PushValue(lua_State* L, void* dataAddr, Il2CppClass* klass, int metatableRefIndex)
{
    const size_t payloadSize = (size_t)MetadataUtil::GetInstanceSizeWithoutHeader(klass);
    if (ZLUA_LIKELY(!klass->has_references && metatableRefIndex != LUA_NOREF))
    {
        PushBlittableFast(L, dataAddr, klass, payloadSize, metatableRefIndex);
        return;
    }
    ByValUserDataHeader* header = CreateByValUserDataHeader(L, klass, payloadSize, metatableRefIndex);
    std::memcpy(header->Payload(), dataAddr, payloadSize);
    if (klass->has_references)
    {
        il2cpp::gc::GarbageCollector::SetWriteBarrier(reinterpret_cast<void**>(header->Payload()), payloadSize);
        StructRegistry::AccountAllocation(L, payloadSize);
    }
}

void* StructMarshal::PushZeroedValue(lua_State* L, Il2CppClass* klass)
{
    IL2CPP_ASSERT(klass != nullptr);
    const size_t payloadSize = (size_t)MetadataUtil::GetInstanceSizeWithoutHeader(klass);
    ByValUserDataHeader* header = CreateByValUserDataHeader(L, klass, payloadSize, LUA_NOREF);
    void* payload = header->Payload();
    std::memset(payload, 0, payloadSize);
    if (klass->has_references)
    {
        StructRegistry::AccountAllocation(L, payloadSize);
        // A GC step can run user finalizers. Revalidate before handing a writable
        // address to the constructor, in case a callback explicitly released it.
        return header->Payload();
    }
    return payload;
}

void StructMarshal::PopFromLuaTable(lua_State* L, int index, Il2CppClass* klass, void* outDataAddr, bool needsWriteBarrierOnWriteReference)
{
    IL2CPP_ASSERT(klass != nullptr && outDataAddr != nullptr);
    il2cpp::vm::Class::Init(klass);
    const size_t payloadSize = (size_t)MetadataUtil::GetInstanceSizeWithoutHeader(klass);
    std::memset(outDataAddr, 0, payloadSize);

    const int absIdx = lua_absindex(L, index);
    MetadataUtil::EnsureFields(klass);
    for (uint16_t i = 0; i < klass->field_count; ++i)
    {
        FieldInfo* field = klass->fields + i;
        if (!il2cpp::vm::Field::IsInstance(field))
            continue;
        if ((il2cpp::vm::Field::GetFlags(field) & FIELD_ATTRIBUTE_FIELD_ACCESS_MASK) != FIELD_ATTRIBUTE_PUBLIC)
            continue;

        lua_getfield(L, absIdx, field->name);
        if (!lua_isnil(L, -1))
        {
            void* fieldAddr = reinterpret_cast<uint8_t*>(outDataAddr) + (field->offset - sizeof(Il2CppObject));
            TypedMarshal::PopByType(L, -1, fieldAddr, field->type);
        }
        lua_pop(L, 1);
    }

    void* propIter = nullptr;
    while (const PropertyInfo* prop = il2cpp::vm::Class::GetProperties(klass, &propIter))
    {
        if (prop->set == nullptr || !MetadataUtil::IsPublicMethod(prop->set) || MetadataUtil::IsStaticMethod(prop->set))
            continue;
        if (prop->set->parameters_count != 1)
            continue;

        lua_getfield(L, absIdx, prop->name);
        if (!lua_isnil(L, -1))
        {
            const Il2CppType* valType = prop->set->parameters[0];
            int32_t valSize = MetadataUtil::GetValueSize(valType);
            void* valStorage = alloca(valSize > 0 ? (size_t)valSize : sizeof(void*));
            std::memset(valStorage, 0, valSize > 0 ? (size_t)valSize : sizeof(void*));
            TypedMarshal::PopByType(L, -1, valStorage, valType);
            void* argPtr = MetadataUtil::IsReferenceType(valType) ? *(void**)valStorage : valStorage;
            void* params[1] = { argPtr };
            Il2CppException* exc = nullptr;
            il2cpp::vm::Runtime::Invoke(prop->set, outDataAddr, params, &exc);
            if (exc != nullptr)
            {
                lua_pop(L, 1);
                LuaException::Throw(exc);
            }
        }
        lua_pop(L, 1);
    }

    if (klass->has_references && needsWriteBarrierOnWriteReference)
    {
        il2cpp::gc::GarbageCollector::SetWriteBarrier((void**)outDataAddr, payloadSize);
    }
}

void StructMarshal::PopulateObjectFromLuaTable(lua_State* L, int index, Il2CppObject* obj)
{
    if (obj == nullptr)
        return;

    const int absIdx = lua_absindex(L, index);
    for (Il2CppClass* walk = obj->klass; walk != nullptr && walk != il2cpp_defaults.object_class; walk = walk->parent)
    {
        MetadataUtil::EnsureFields(walk);
        for (uint16_t i = 0; i < walk->field_count; ++i)
        {
            FieldInfo* field = walk->fields + i;
            if (!il2cpp::vm::Field::IsInstance(field))
                continue;
            if ((il2cpp::vm::Field::GetFlags(field) & FIELD_ATTRIBUTE_FIELD_ACCESS_MASK) != FIELD_ATTRIBUTE_PUBLIC)
                continue;

            lua_getfield(L, absIdx, field->name);
            if (!lua_isnil(L, -1))
            {
                void* fieldAddr = reinterpret_cast<uint8_t*>(obj) + field->offset;
                TypedMarshal::PopByType(L, -1, fieldAddr, field->type);
                Il2CppClass* fieldKlass = il2cpp::vm::Class::FromIl2CppType(field->type, false);
                if (fieldKlass != nullptr && MetadataUtil::NeedsWriteBarrier(fieldKlass))
                {
                    int32_t sz = MetadataUtil::GetValueSize(field->type);
                    il2cpp::gc::GarbageCollector::SetWriteBarrier((void**)fieldAddr, (size_t)sz);
                }
            }
            lua_pop(L, 1);
        }

        void* propIter = nullptr;
        while (const PropertyInfo* prop = il2cpp::vm::Class::GetProperties(walk, &propIter))
        {
            if (prop->set == nullptr || !MetadataUtil::IsPublicMethod(prop->set) || MetadataUtil::IsStaticMethod(prop->set))
                continue;
            if (prop->set->parameters_count != 1)
                continue;

            lua_getfield(L, absIdx, prop->name);
            if (!lua_isnil(L, -1))
            {
                const Il2CppType* valType = prop->set->parameters[0];
                int32_t valSize = MetadataUtil::GetValueSize(valType);
                void* valStorage = alloca(valSize > 0 ? (size_t)valSize : sizeof(void*));
                std::memset(valStorage, 0, valSize > 0 ? (size_t)valSize : sizeof(void*));
                TypedMarshal::PopByType(L, -1, valStorage, valType);
                void* argPtr = MetadataUtil::IsReferenceType(valType) ? *(void**)valStorage : valStorage;
                void* params[1] = { argPtr };
                const MethodInfo* setter = il2cpp::vm::Object::GetVirtualMethod(obj, prop->set);
                Il2CppException* exc = nullptr;
                il2cpp::vm::Runtime::Invoke(setter, obj, params, &exc);
                if (exc != nullptr)
                {
                    lua_pop(L, 1);
                    LuaException::Throw(exc);
                }
            }
            lua_pop(L, 1);
        }
    }
}

void StructMarshal::PopValue(lua_State* L, int index, Il2CppClass* klass, void* outDataAddr, bool needsWriteBarrierOnWriteReference)
{
    IL2CPP_ASSERT(!klass->enumtype && !klass->nullabletype);
    ByValUserDataHeader* header = GetByValHeader(L, index);
    if (ZLUA_LIKELY(header != nullptr))
    {
        if (ZLUA_UNLIKELY(klass != header->klass))
            LuaException::ThrowFormat("zlua argument mismatch: cannot convert userdata %s.%s to struct: %s.%s", header->klass->namespaze, header->klass->name,
                                      klass->namespaze, klass->name);

        const size_t payloadSize = MetadataUtil::GetInstanceSizeWithoutHeader(klass);
        std::memcpy(outDataAddr, header->Payload(), payloadSize);
        if (ZLUA_UNLIKELY(klass->has_references && needsWriteBarrierOnWriteReference))
        {
            il2cpp::gc::GarbageCollector::SetWriteBarrier((void**)outDataAddr, payloadSize);
        }
        return;
    }

    if (lua_istable(L, index))
    {
        PopFromLuaTable(L, index, klass, outDataAddr, needsWriteBarrierOnWriteReference);
        return;
    }

    LuaException::ThrowFormat("zlua argument mismatch: cannot convert non-by-val userdata to struct: %s.%s", klass->namespaze, klass->name);
}

void StructMarshal::PushNullableValue(lua_State* L, void* dataAddr, Il2CppClass* klass, int metatableRefIndex)
{
    if (!il2cpp::vm::Object::NullableHasValue(klass, dataAddr))
    {
        lua_pushnil(L);
        return;
    }

    void* ptr = MetadataUtil::GetNullableValue(dataAddr, klass);
    Il2CppClass* elementClass = klass->element_class;
    if (elementClass->enumtype)
    {
        TypedMarshal::PushByType(L, ptr, il2cpp::vm::Class::GetEnumBaseType(elementClass));
        return;
    }
    Il2CppTypeEnum typeEnum = elementClass->byval_arg.type;
    if (typeEnum == IL2CPP_TYPE_VALUETYPE || typeEnum == IL2CPP_TYPE_GENERICINST)
    {
        IL2CPP_ASSERT(metatableRefIndex != LUA_NOREF);
        PushValue(L, ptr, elementClass, metatableRefIndex);
        return;
    }

    TypedMarshal::PushByType(L, ptr, &elementClass->byval_arg);
}

void StructMarshal::PopNullableValue(lua_State* L, int index, Il2CppClass* klass, void* outDataAddr, bool needsWriteBarrierOnWriteReference)
{
    int type = lua_type(L, index);
    if (type == LUA_TNIL)
    {
        MetadataUtil::InitNullableValue(outDataAddr, klass);
        return;
    }
    Il2CppClass* elementClass = klass->element_class;
    void* valueAddr = MetadataUtil::GetNullableValue(outDataAddr, klass);
    TypedMarshal::PopByType(L, index, valueAddr, elementClass->enumtype ? il2cpp::vm::Class::GetEnumBaseType(elementClass) : &elementClass->byval_arg);
    MetadataUtil::NullableSetHasValue(outDataAddr, klass);
    if (needsWriteBarrierOnWriteReference && elementClass->has_references)
    {
        const size_t payloadSize = MetadataUtil::GetInstanceSizeWithoutHeader(elementClass);
        il2cpp::gc::GarbageCollector::SetWriteBarrier((void**)valueAddr, payloadSize);
    }
}

} // namespace zlua
