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

#include <cmath>
#include <cstring>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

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

#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
static std::unordered_map<Il2CppClass*, int> s_inlineVecTags;

struct ProbeVec2 { float x, y; };
struct ProbeVec3 { float x, y, z; };

static inline bool FloatExactEq(float a, float b)
{
    return a == b && std::signbit(a) == std::signbit(b);
}

static unsigned int ProbeInlineVecFlags(Il2CppClass* klass, int dims)
{
    if (!klass->cctor_finished_or_no_cctor)
        il2cpp::vm::Runtime::ClassInit(klass);
    unsigned int flags = 0;
    void* iter = nullptr;
    while (const MethodInfo* m = il2cpp::vm::Class::GetMethods(klass, &iter))
    {
        if (m->name == nullptr || !ZLuaCanDirectCallMethodPointer(m))
            continue;
        if (MetadataUtil::IsStaticMethod(m))
        {
            if (m->parameters_count == 2 &&
                il2cpp::vm::Class::FromIl2CppType(m->parameters[0]) == klass &&
                il2cpp::vm::Class::FromIl2CppType(m->parameters[1]) == klass &&
                il2cpp::vm::Class::FromIl2CppType(m->return_type) == klass)
            {
                const bool isAdd = std::strcmp(m->name, "op_Addition") == 0;
                const bool isSub = !isAdd && std::strcmp(m->name, "op_Subtraction") == 0;
                if (isAdd || isSub)
                {
                    try
                    {
                        if (dims == 3)
                        {
                            typedef ProbeVec3 (*FnBin3)(ProbeVec3, ProbeVec3, const MethodInfo*);
                            FnBin3 fn = reinterpret_cast<FnBin3>(m->methodPointer);
                            ProbeVec3 a1{ 1.5f, -2.25f, 3.75f }, b1{ 4.25f, 5.5f, -6.125f };
                            ProbeVec3 a2{ 0.5f, 1.0f, -1.5f }, b2{ -2.0f, 3.0f, 4.0f };
                            ProbeVec3 r1 = fn(a1, b1, m);
                            ProbeVec3 r2 = fn(a2, b2, m);
                            if (isAdd &&
                                FloatExactEq(r1.x, a1.x + b1.x) && FloatExactEq(r1.y, a1.y + b1.y) && FloatExactEq(r1.z, a1.z + b1.z) &&
                                FloatExactEq(r2.x, a2.x + b2.x) && FloatExactEq(r2.y, a2.y + b2.y) && FloatExactEq(r2.z, a2.z + b2.z))
                                flags |= ZLUA_VTYPE_COMP_ADD;
                            else if (isSub &&
                                     FloatExactEq(r1.x, a1.x - b1.x) && FloatExactEq(r1.y, a1.y - b1.y) && FloatExactEq(r1.z, a1.z - b1.z) &&
                                     FloatExactEq(r2.x, a2.x - b2.x) && FloatExactEq(r2.y, a2.y - b2.y) && FloatExactEq(r2.z, a2.z - b2.z))
                                flags |= ZLUA_VTYPE_COMP_SUB;
                        }
                        else
                        {
                            typedef ProbeVec2 (*FnBin2)(ProbeVec2, ProbeVec2, const MethodInfo*);
                            FnBin2 fn = reinterpret_cast<FnBin2>(m->methodPointer);
                            ProbeVec2 a1{ 1.5f, -2.25f }, b1{ 4.25f, 5.5f };
                            ProbeVec2 a2{ 0.5f, 1.0f }, b2{ -2.0f, 3.0f };
                            ProbeVec2 r1 = fn(a1, b1, m);
                            ProbeVec2 r2 = fn(a2, b2, m);
                            if (isAdd &&
                                FloatExactEq(r1.x, a1.x + b1.x) && FloatExactEq(r1.y, a1.y + b1.y) &&
                                FloatExactEq(r2.x, a2.x + b2.x) && FloatExactEq(r2.y, a2.y + b2.y))
                                flags |= ZLUA_VTYPE_COMP_ADD;
                            else if (isSub &&
                                     FloatExactEq(r1.x, a1.x - b1.x) && FloatExactEq(r1.y, a1.y - b1.y) &&
                                     FloatExactEq(r2.x, a2.x - b2.x) && FloatExactEq(r2.y, a2.y - b2.y))
                                flags |= ZLUA_VTYPE_COMP_SUB;
                        }
                    }
                    catch (...)
                    {
                    }
                }
            }
            else if (m->parameters_count == 1 &&
                     std::strcmp(m->name, "op_UnaryNegation") == 0 &&
                     il2cpp::vm::Class::FromIl2CppType(m->parameters[0]) == klass &&
                     il2cpp::vm::Class::FromIl2CppType(m->return_type) == klass)
            {
                try
                {
                    if (dims == 3)
                    {
                        typedef ProbeVec3 (*FnUn3)(ProbeVec3, const MethodInfo*);
                        FnUn3 fn = reinterpret_cast<FnUn3>(m->methodPointer);
                        ProbeVec3 a1{ 1.5f, -2.25f, 3.75f }, a2{ -0.5f, 4.0f, -6.5f };
                        ProbeVec3 r1 = fn(a1, m), r2 = fn(a2, m);
                        if (FloatExactEq(r1.x, -a1.x) && FloatExactEq(r1.y, -a1.y) && FloatExactEq(r1.z, -a1.z) &&
                            FloatExactEq(r2.x, -a2.x) && FloatExactEq(r2.y, -a2.y) && FloatExactEq(r2.z, -a2.z))
                            flags |= ZLUA_VTYPE_COMP_NEG;
                    }
                    else
                    {
                        typedef ProbeVec2 (*FnUn2)(ProbeVec2, const MethodInfo*);
                        FnUn2 fn = reinterpret_cast<FnUn2>(m->methodPointer);
                        ProbeVec2 a1{ 1.5f, -2.25f }, a2{ -0.5f, 4.0f };
                        ProbeVec2 r1 = fn(a1, m), r2 = fn(a2, m);
                        if (FloatExactEq(r1.x, -a1.x) && FloatExactEq(r1.y, -a1.y) &&
                            FloatExactEq(r2.x, -a2.x) && FloatExactEq(r2.y, -a2.y))
                            flags |= ZLUA_VTYPE_COMP_NEG;
                    }
                }
                catch (...)
                {
                }
            }
        }
        else if (std::strcmp(m->name, ".ctor") == 0 && m->parameters_count == dims)
        {
            bool allFloat = true;
            for (uint8_t pi = 0; pi < m->parameters_count; ++pi)
            {
                if (m->parameters[pi]->byref || m->parameters[pi]->type != IL2CPP_TYPE_R4)
                {
                    allFloat = false;
                    break;
                }
            }
            if (allFloat)
            {
                try
                {
                    if (dims == 3)
                    {
                        typedef void (*FnCtor3)(void*, float, float, float, const MethodInfo*);
                        FnCtor3 fn = reinterpret_cast<FnCtor3>(m->methodPointer);
                        ProbeVec3 p1{ 0, 0, 0 }, p2{ 0, 0, 0 };
                        fn(&p1, 1.5f, -2.25f, 3.75f, m);
                        fn(&p2, -4.25f, 5.5f, 6.125f, m);
                        if (FloatExactEq(p1.x, 1.5f) && FloatExactEq(p1.y, -2.25f) && FloatExactEq(p1.z, 3.75f) &&
                            FloatExactEq(p2.x, -4.25f) && FloatExactEq(p2.y, 5.5f) && FloatExactEq(p2.z, 6.125f))
                            flags |= ZLUA_VTYPE_TRIVIAL_CTOR;
                    }
                    else
                    {
                        typedef void (*FnCtor2)(void*, float, float, const MethodInfo*);
                        FnCtor2 fn = reinterpret_cast<FnCtor2>(m->methodPointer);
                        ProbeVec2 p1{ 0, 0 }, p2{ 0, 0 };
                        fn(&p1, 1.5f, -2.25f, m);
                        fn(&p2, -4.25f, 5.5f, m);
                        if (FloatExactEq(p1.x, 1.5f) && FloatExactEq(p1.y, -2.25f) &&
                            FloatExactEq(p2.x, -4.25f) && FloatExactEq(p2.y, 5.5f))
                            flags |= ZLUA_VTYPE_TRIVIAL_CTOR;
                    }
                }
                catch (...)
                {
                }
            }
        }
    }
    return flags;
}

void StructMarshal::ShutdownState()
{
    s_inlineVecTags.clear();
}

int StructMarshal::TryGetOrRegisterInlineVecTag(lua_State* L, Il2CppClass* klass, int metatableRefIndex)
{
    if (ZLUA_UNLIKELY(klass == nullptr || klass->has_references || klass->enumtype || klass->nullabletype || !MetadataUtil::IsValueTypeClass(klass)))
        return 0;
    auto it = s_inlineVecTags.find(klass);
    if (ZLUA_LIKELY(it != s_inlineVecTags.end()))
        return it->second > 0 ? it->second : 0;

    il2cpp::vm::Class::Init(klass);
    const size_t sz = static_cast<size_t>(MetadataUtil::GetInstanceSizeWithoutHeader(klass));
    if (sz != 8 && sz != 12)
    {
        s_inlineVecTags[klass] = -1;
        return 0;
    }
    const int dims = (sz == 12) ? 3 : 2;
    MetadataUtil::EnsureFields(klass);
    char fieldChars[3] = { 0, 0, 0 };
    int instFieldCount = 0;
    for (uint16_t i = 0; i < klass->field_count; ++i)
    {
        FieldInfo* f = klass->fields + i;
        if (!il2cpp::vm::Field::IsInstance(f))
            continue;
        ++instFieldCount;
        if (f->type == nullptr || f->type->byref || f->type->type != IL2CPP_TYPE_R4)
        {
            s_inlineVecTags[klass] = -1;
            return 0;
        }
        const int fflags = il2cpp::vm::Field::GetFlags(f);
        if ((fflags & FIELD_ATTRIBUTE_FIELD_ACCESS_MASK) != FIELD_ATTRIBUTE_PUBLIC ||
            (fflags & (FIELD_ATTRIBUTE_INIT_ONLY | FIELD_ATTRIBUTE_LITERAL)) != 0)
        {
            s_inlineVecTags[klass] = -1;
            return 0;
        }
        if (f->name == nullptr || f->name[0] == '\0' || f->name[1] != '\0')
        {
            s_inlineVecTags[klass] = -1;
            return 0;
        }
        const int32_t relOff = f->offset - static_cast<int32_t>(sizeof(Il2CppObject));
        if (relOff != 0 && relOff != 4 && !(dims == 3 && relOff == 8))
        {
            s_inlineVecTags[klass] = -1;
            return 0;
        }
        const int slot = relOff / 4;
        if (fieldChars[slot] != 0)
        {
            s_inlineVecTags[klass] = -1;
            return 0;
        }
        fieldChars[slot] = f->name[0];
    }
    if (instFieldCount != dims || fieldChars[0] == 0 || fieldChars[1] == 0 || (dims == 3 && fieldChars[2] == 0))
    {
        s_inlineVecTags[klass] = -1;
        return 0;
    }
    if (fieldChars[0] == fieldChars[1] || (dims == 3 && (fieldChars[0] == fieldChars[2] || fieldChars[1] == fieldChars[2])))
    {
        s_inlineVecTags[klass] = -1;
        return 0;
    }

    const int mtRef = (metatableRefIndex != LUA_NOREF) ? metatableRefIndex : MetaTableCache::GetOrCreateByValMetatableRef(L, klass);
    const unsigned int flags = ProbeInlineVecFlags(klass, dims);
    const int fullTt = zlua_vtype_register(L, klass, mtRef, dims, flags, fieldChars[0], fieldChars[1], fieldChars[2]);
    s_inlineVecTags[klass] = (fullTt > 0) ? fullTt : -1;
    return fullTt;
}

ByValUserDataHeader* StructMarshal::MaterializeInlineVecIfNeeded(lua_State* L, int index)
{
    Il2CppClass* klass = static_cast<Il2CppClass*>(zlua_get_zvec_klass(L, index));
    if (klass == nullptr)
        return nullptr;
    ByValUserDataHeader hdr{};
    hdr.header.Init(UserDataKind::ByVal);
    hdr.pooled = 0;
    hdr.klass = klass;
    return static_cast<ByValUserDataHeader*>(zlua_box_zvec_to_udata(L, index, &hdr, sizeof(ByValUserDataHeader)));
}
#endif

static ByValUserDataHeader* CreateByValUserDataHeader(lua_State* L, Il2CppClass* klass, size_t payloadSize, int metatableRefIndex)
{
    const size_t totalSize = klass->has_references ? StructRegistry::GetPooledUserDataSize() : sizeof(ByValUserDataHeader) + payloadSize;
    ByValUserDataHeader* header = static_cast<ByValUserDataHeader*>(LuaNewUserData(L, totalSize));
    header->header.Init(UserDataKind::ByVal);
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
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
    if (ZLUA_LIKELY(!klass->has_references))
    {
        const int fullTt = TryGetOrRegisterInlineVecTag(L, klass, metatableRefIndex);
        if (fullTt > 0)
        {
            const float* fp = reinterpret_cast<const float*>(dataAddr);
            if ((fullTt & 0xFF) == LUA_TZVEC3_TAG)
                zlua_push_zvec3(L, fullTt, fp[0], fp[1], fp[2]);
            else
                zlua_push_zvec2(L, fullTt, fp[0], fp[1]);
            return;
        }
    }
#endif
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
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
    if (!klass->has_references)
    {
        const int fullTt = TryGetOrRegisterInlineVecTag(L, klass, LUA_NOREF);
        if (fullTt > 0)
        {
            if ((fullTt & 0xFF) == LUA_TZVEC3_TAG)
                zlua_push_zvec3(L, fullTt, 0.0f, 0.0f, 0.0f);
            else
                zlua_push_zvec2(L, fullTt, 0.0f, 0.0f);
            return nullptr;
        }
    }
#endif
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

    LuaStackGuard guard(L);
    const int absIdx = lua_absindex(L, index);
    MetadataUtil::EnsureFields(klass);
    for (uint16_t i = 0; i < klass->field_count; ++i)
    {
        FieldInfo* field = klass->fields + i;
        if (!il2cpp::vm::Field::IsInstance(field))
            continue;
        const int flags = il2cpp::vm::Field::GetFlags(field);
        if ((flags & FIELD_ATTRIBUTE_FIELD_ACCESS_MASK) != FIELD_ATTRIBUTE_PUBLIC)
            continue;
        if ((flags & (FIELD_ATTRIBUTE_INIT_ONLY | FIELD_ATTRIBUTE_LITERAL)) != 0)
            continue;

        lua_getfield(L, absIdx, field->name);
        if (!lua_isnil(L, -1))
        {
            void* fieldAddr = reinterpret_cast<uint8_t*>(outDataAddr) + (field->offset - sizeof(Il2CppObject));
            TypedMarshal::PopByType(L, -1, fieldAddr, field->type, needsWriteBarrierOnWriteReference);
        }
        lua_pop(L, 1);
    }

    std::vector<uint8_t> propScratch;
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
            const int32_t valSize = MetadataUtil::GetValueSize(valType);
            const size_t allocSize = valSize > 0 ? static_cast<size_t>(valSize) : sizeof(void*);
            propScratch.assign(allocSize, 0);
            void* valStorage = propScratch.data();
            TypedMarshal::PopByType(L, -1, valStorage, valType);
            void* argPtr = MetadataUtil::IsReferenceType(valType) ? *(void**)valStorage : valStorage;
            void* params[1] = { argPtr };
            Il2CppException* exc = nullptr;
            il2cpp::vm::Runtime::Invoke(prop->set, outDataAddr, params, &exc);
            if (exc != nullptr)
                LuaException::Throw(exc);
        }
        lua_pop(L, 1);
    }
}

void StructMarshal::PopulateObjectFromLuaTable(lua_State* L, int index, Il2CppObject* obj)
{
    if (obj == nullptr)
        return;

    LuaStackGuard guard(L);
    const int absIdx = lua_absindex(L, index);
    std::unordered_set<std::string> visitedFields;
    std::unordered_set<std::string> visitedProps;
    std::vector<uint8_t> propScratch;
    for (Il2CppClass* walk = obj->klass; walk != nullptr && walk != il2cpp_defaults.object_class; walk = walk->parent)
    {
        MetadataUtil::EnsureFields(walk);
        for (uint16_t i = 0; i < walk->field_count; ++i)
        {
            FieldInfo* field = walk->fields + i;
            if (!il2cpp::vm::Field::IsInstance(field))
                continue;
            const int flags = il2cpp::vm::Field::GetFlags(field);
            if ((flags & FIELD_ATTRIBUTE_FIELD_ACCESS_MASK) != FIELD_ATTRIBUTE_PUBLIC)
                continue;
            if ((flags & (FIELD_ATTRIBUTE_INIT_ONLY | FIELD_ATTRIBUTE_LITERAL)) != 0)
                continue;
            if (!visitedFields.insert(field->name).second)
                continue;

            lua_getfield(L, absIdx, field->name);
            if (!lua_isnil(L, -1))
            {
                void* fieldAddr = reinterpret_cast<uint8_t*>(obj) + field->offset;
                TypedMarshal::PopByType(L, -1, fieldAddr, field->type, true);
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
            if (!visitedProps.insert(prop->name).second)
                continue;

            lua_getfield(L, absIdx, prop->name);
            if (!lua_isnil(L, -1))
            {
                const Il2CppType* valType = prop->set->parameters[0];
                const int32_t valSize = MetadataUtil::GetValueSize(valType);
                const size_t allocSize = valSize > 0 ? static_cast<size_t>(valSize) : sizeof(void*);
                propScratch.assign(allocSize, 0);
                void* valStorage = propScratch.data();
                TypedMarshal::PopByType(L, -1, valStorage, valType);
                void* argPtr = MetadataUtil::IsReferenceType(valType) ? *(void**)valStorage : valStorage;
                void* params[1] = { argPtr };
                const MethodInfo* setter = il2cpp::vm::Object::GetVirtualMethod(obj, prop->set);
                Il2CppException* exc = nullptr;
                il2cpp::vm::Runtime::Invoke(setter, obj, params, &exc);
                if (exc != nullptr)
                    LuaException::Throw(exc);
            }
            lua_pop(L, 1);
        }
    }
}

void StructMarshal::PopValue(lua_State* L, int index, Il2CppClass* klass, void* outDataAddr, bool needsWriteBarrierOnWriteReference)
{
    IL2CPP_ASSERT(!klass->enumtype && !klass->nullabletype);
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
    {
        float f[3];
        int dims = 0;
        const int rc = zlua_try_read_zvec(L, index, klass, f, &dims);
        if (rc == 1)
        {
            std::memcpy(outDataAddr, f, static_cast<size_t>(dims) * sizeof(float));
            return;
        }
        if (ZLUA_UNLIKELY(rc < 0))
        {
            Il2CppClass* actualKlass = static_cast<Il2CppClass*>(zlua_get_zvec_klass(L, index));
            LuaException::ThrowFormat("zlua argument mismatch: cannot convert userdata %s.%s to struct: %s.%s",
                                      actualKlass != nullptr ? actualKlass->namespaze : "", actualKlass != nullptr ? actualKlass->name : "?",
                                      klass->namespaze, klass->name);
        }
    }
#endif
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
    TypedMarshal::PopByType(L, index, valueAddr, elementClass->enumtype ? il2cpp::vm::Class::GetEnumBaseType(elementClass) : &elementClass->byval_arg,
                            needsWriteBarrierOnWriteReference);
    MetadataUtil::NullableSetHasValue(outDataAddr, klass);
}

} // namespace zlua
