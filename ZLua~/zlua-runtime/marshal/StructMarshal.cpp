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
#include "ObjectRegistry.h"
#include "PrimitiveMarshal.h"
#include "StructRegistry.h"
#include "TypedMarshal.h"

#include "../LuaConsts.h"
#include "../utils/MetadataUtil.h"
#include "../utils/LuaStackGuard.h"
#include "../utils/LuaException.h"
#include "../utils/LuaUtil.h"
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

struct CanonicalInlineVecClasses
{
    Il2CppClass* unityVec2 = nullptr;
    Il2CppClass* unityVec3 = nullptr;
    Il2CppClass* sysNumVec2 = nullptr;
    Il2CppClass* sysNumVec3 = nullptr;
    Il2CppClass* unityMathFloat2 = nullptr;
    Il2CppClass* unityMathFloat3 = nullptr;
};
static CanonicalInlineVecClasses s_canonicalVecClasses;

static Il2CppClass* ResolveFromCanonicalAssemblies(Il2CppClass*& slot, const char* ns, const char* name, const char* const* assemblies, size_t count)
{
    if (slot != nullptr)
        return slot;
    for (size_t i = 0; i < count; ++i)
    {
        const Il2CppAssembly* asmRef = MetadataUtil::ResolveAssembly(assemblies[i]);
        if (asmRef == nullptr || asmRef->image == nullptr)
            continue;
        Il2CppClass* found = il2cpp::vm::Class::FromName(asmRef->image, ns, name);
        if (found != nullptr)
        {
            slot = found;
            return found;
        }
    }
    return nullptr;
}

// Strict identity allowlist of pure standard math vector types resolved from their
// canonical assemblies, whose component-wise +, -, unary -, and (float, float[, float])
// constructors are guaranteed side-effect free. Never inline same-named types from other assemblies.
static bool IsAllowedInlineVecClass(const Il2CppClass* klass, int dims)
{
    if (klass == nullptr || klass->namespaze == nullptr || klass->name == nullptr)
        return false;
    static const char* const kUnityEngineAsms[] = { "UnityEngine.CoreModule", "UnityEngine" };
    static const char* const kSysNumericsAsms[] = { "System.Numerics.Vectors", "System.Numerics", "mscorlib", "System.Private.CoreLib", "netstandard" };
    static const char* const kUnityMathAsms[] = { "Unity.Mathematics" };

    if (dims == 3)
    {
        if (std::strcmp(klass->namespaze, "UnityEngine") == 0 && std::strcmp(klass->name, "Vector3") == 0)
            return klass == ResolveFromCanonicalAssemblies(s_canonicalVecClasses.unityVec3, "UnityEngine", "Vector3", kUnityEngineAsms, 2);
        if (std::strcmp(klass->namespaze, "System.Numerics") == 0 && std::strcmp(klass->name, "Vector3") == 0)
            return klass == ResolveFromCanonicalAssemblies(s_canonicalVecClasses.sysNumVec3, "System.Numerics", "Vector3", kSysNumericsAsms, 5);
        if (std::strcmp(klass->namespaze, "Unity.Mathematics") == 0 && std::strcmp(klass->name, "float3") == 0)
            return klass == ResolveFromCanonicalAssemblies(s_canonicalVecClasses.unityMathFloat3, "Unity.Mathematics", "float3", kUnityMathAsms, 1);
        return false;
    }
    if (dims == 2)
    {
        if (std::strcmp(klass->namespaze, "UnityEngine") == 0 && std::strcmp(klass->name, "Vector2") == 0)
            return klass == ResolveFromCanonicalAssemblies(s_canonicalVecClasses.unityVec2, "UnityEngine", "Vector2", kUnityEngineAsms, 2);
        if (std::strcmp(klass->namespaze, "System.Numerics") == 0 && std::strcmp(klass->name, "Vector2") == 0)
            return klass == ResolveFromCanonicalAssemblies(s_canonicalVecClasses.sysNumVec2, "System.Numerics", "Vector2", kSysNumericsAsms, 5);
        if (std::strcmp(klass->namespaze, "Unity.Mathematics") == 0 && std::strcmp(klass->name, "float2") == 0)
            return klass == ResolveFromCanonicalAssemblies(s_canonicalVecClasses.unityMathFloat2, "Unity.Mathematics", "float2", kUnityMathAsms, 1);
        return false;
    }
    return false;
}

static unsigned int InspectInlineVecFlags(Il2CppClass* klass, int dims)
{
    unsigned int flags = 0;
    void* iter = nullptr;
    while (const MethodInfo* m = il2cpp::vm::Class::GetMethods(klass, &iter))
    {
        if (m->name == nullptr || !MetadataUtil::IsPublicMethod(m))
            continue;
        if (MetadataUtil::IsStaticMethod(m))
        {
            if (m->parameters_count == 2 &&
                !m->parameters[0]->byref && !m->parameters[1]->byref && !m->return_type->byref &&
                il2cpp::vm::Class::FromIl2CppType(m->parameters[0]) == klass &&
                il2cpp::vm::Class::FromIl2CppType(m->parameters[1]) == klass &&
                il2cpp::vm::Class::FromIl2CppType(m->return_type) == klass)
            {
                if (std::strcmp(m->name, "op_Addition") == 0)
                    flags |= ZLUA_VTYPE_COMP_ADD;
                else if (std::strcmp(m->name, "op_Subtraction") == 0)
                    flags |= ZLUA_VTYPE_COMP_SUB;
            }
            else if (m->parameters_count == 1 &&
                     !m->parameters[0]->byref && !m->return_type->byref &&
                     std::strcmp(m->name, "op_UnaryNegation") == 0 &&
                     il2cpp::vm::Class::FromIl2CppType(m->parameters[0]) == klass &&
                     il2cpp::vm::Class::FromIl2CppType(m->return_type) == klass)
            {
                flags |= ZLUA_VTYPE_COMP_NEG;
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
                flags |= ZLUA_VTYPE_TRIVIAL_CTOR;
        }
    }
    return flags;
}

void StructMarshal::ShutdownState()
{
    s_inlineVecTags.clear();
    s_canonicalVecClasses = {};
}

int StructMarshal::TryGetCachedInlineVecTag(Il2CppClass* klass)
{
    if (ZLUA_UNLIKELY(klass == nullptr))
        return 0;
    auto it = s_inlineVecTags.find(klass);
    if (it != s_inlineVecTags.end() && it->second > 0)
        return it->second;
    return 0;
}

int StructMarshal::TryGetOrRegisterInlineVecTag(lua_State* L, Il2CppClass* klass, int metatableRefIndex)
{
    if (ZLUA_UNLIKELY(klass == nullptr || klass->has_references || klass->enumtype || klass->nullabletype || !MetadataUtil::IsValueTypeClass(klass)))
        return 0;
    auto it = s_inlineVecTags.find(klass);
    if (ZLUA_LIKELY(it != s_inlineVecTags.end()))
        return it->second > 0 ? it->second : 0;

    if ((klass->flags & TYPE_ATTRIBUTE_LAYOUT_MASK) == TYPE_ATTRIBUTE_EXPLICIT_LAYOUT)
    {
        s_inlineVecTags[klass] = -1;
        return 0;
    }

    try
    {
        il2cpp::vm::Class::Init(klass);
        if (!klass->cctor_finished_or_no_cctor)
            il2cpp::vm::Runtime::ClassInit(klass);
    }
    catch (Il2CppExceptionWrapper&)
    {
        return 0;
    }

    if (klass->minimumAlignment != 4 || (klass->packingSize != 0 && klass->packingSize < 4))
    {
        s_inlineVecTags[klass] = -1;
        return 0;
    }
    const size_t sz = static_cast<size_t>(MetadataUtil::GetInstanceSizeWithoutHeader(klass));
    if (sz != 8 && sz != 12)
    {
        s_inlineVecTags[klass] = -1;
        return 0;
    }
    const int dims = (sz == 12) ? 3 : 2;
    if (!IsAllowedInlineVecClass(klass, dims))
    {
        s_inlineVecTags[klass] = -1;
        return 0;
    }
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
    const unsigned int flags = InspectInlineVecFlags(klass, dims);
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
    if (ZLUA_UNLIKELY(MetadataUtil::IsSystemDecimalClass(klass)))
    {
        PrimitiveMarshal::PushDecimal(L, dataAddr);
        return;
    }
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

struct ActiveTablePopGuard
{
    static constexpr size_t kMaxDepth = 32;
    const void* tablePtr;
    bool inserted;

    static std::unordered_set<const void*>& ActiveSet()
    {
        thread_local std::unordered_set<const void*> s_active;
        return s_active;
    }

    ActiveTablePopGuard(lua_State* L, int absIdx, Il2CppClass* klass) : tablePtr(lua_topointer(L, absIdx)), inserted(false)
    {
        auto& active = ActiveSet();
        if (active.size() >= kMaxDepth)
        {
            LuaException::ThrowFormat("zlua: maximum table conversion nesting depth (%zu) exceeded for %s.%s", kMaxDepth,
                                      klass->namespaze != nullptr ? klass->namespaze : "", klass->name != nullptr ? klass->name : "");
        }
        if (tablePtr != nullptr)
        {
            if (!active.insert(tablePtr).second)
            {
                LuaException::ThrowFormat("zlua: cyclic Lua table reference detected while converting to %s.%s",
                                          klass->namespaze != nullptr ? klass->namespaze : "", klass->name != nullptr ? klass->name : "");
            }
            inserted = true;
        }
    }

    ~ActiveTablePopGuard()
    {
        if (inserted)
            ActiveSet().erase(tablePtr);
    }
};

void StructMarshal::PopFromLuaTable(lua_State* L, int index, Il2CppClass* klass, void* outDataAddr, bool needsWriteBarrierOnWriteReference)
{
    IL2CPP_ASSERT(klass != nullptr && outDataAddr != nullptr);
    il2cpp::vm::Class::Init(klass);
    const size_t payloadSize = (size_t)MetadataUtil::GetInstanceSizeWithoutHeader(klass);
    std::memset(outDataAddr, 0, payloadSize);

    LuaStackGuard guard(L);
    const int absIdx = lua_absindex(L, index);
    if (ZLUA_UNLIKELY(!lua_checkstack(L, 6)))
        LuaException::Throw("zlua: Lua stack overflow");
    ActiveTablePopGuard cycleGuard(L, absIdx, klass);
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

        LuaUtil::ProtectedGetField(L, absIdx, field->name);
        if (!lua_isnil(L, -1))
        {
            void* fieldAddr = reinterpret_cast<uint8_t*>(outDataAddr) + (field->offset - sizeof(Il2CppObject));
            TypedMarshal::PopByType(L, -1, fieldAddr, field->type, needsWriteBarrierOnWriteReference);
        }
        lua_pop(L, 1);
    }

    uint64_t stackBuf[16];
    std::vector<uint8_t> podScratch;
    void* propIter = nullptr;
    while (const PropertyInfo* prop = il2cpp::vm::Class::GetProperties(klass, &propIter))
    {
        if (prop->set == nullptr || !MetadataUtil::IsPublicMethod(prop->set) || MetadataUtil::IsStaticMethod(prop->set))
            continue;
        if (prop->set->parameters_count != 1)
            continue;

        LuaUtil::ProtectedGetField(L, absIdx, prop->name);
        if (!lua_isnil(L, -1))
        {
            const Il2CppType* valType = prop->set->parameters[0];
            const int32_t valSize = MetadataUtil::GetValueSize(valType);
            const size_t allocSize = valSize > 0 ? static_cast<size_t>(valSize) : sizeof(void*);
            Il2CppObject* gcTemp = nullptr;
            void* valStorage = nullptr;
            bool needsWriteBarrier = false;
            if (allocSize <= sizeof(stackBuf))
            {
                std::memset(stackBuf, 0, allocSize);
                valStorage = stackBuf;
            }
            else
            {
                Il2CppClass* valKlass = il2cpp::vm::Class::FromIl2CppType(valType);
                if (valKlass != nullptr && MetadataUtil::IsValueTypeClass(valKlass) && valKlass->has_references)
                {
                    // Keep managed references inside a GC-scanned heap object rather than native ::operator new memory.
                    gcTemp = il2cpp::vm::Object::New(valKlass);
                    valStorage = ZLuaObjectUnbox(gcTemp);
                    needsWriteBarrier = true;
                }
                else
                {
                    podScratch.assign(allocSize, 0);
                    valStorage = podScratch.data();
                }
            }
            TypedMarshal::PopByType(L, -1, valStorage, valType, needsWriteBarrier);
            void* argPtr = (MetadataUtil::IsReferenceType(valType) || MetadataUtil::IsPointerType(valType))
                               ? *reinterpret_cast<void**>(valStorage)
                               : valStorage;
            void* params[1] = { argPtr };
            Il2CppException* exc = nullptr;
            il2cpp::vm::Runtime::Invoke(prop->set, outDataAddr, params, &exc);
            (void)gcTemp;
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
    if (ZLUA_UNLIKELY(!lua_checkstack(L, 6)))
        LuaException::Throw("zlua: Lua stack overflow");
    ActiveTablePopGuard cycleGuard(L, absIdx, obj->klass);
    std::unordered_set<std::string> visitedFields;
    std::unordered_set<std::string> visitedProps;
    uint64_t stackBuf[16];
    std::vector<uint8_t> podScratch;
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

            lua_pushstring(L, field->name);
            lua_rawget(L, absIdx);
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

            lua_pushstring(L, prop->name);
            lua_rawget(L, absIdx);
            if (!lua_isnil(L, -1))
            {
                const Il2CppType* valType = prop->set->parameters[0];
                const int32_t valSize = MetadataUtil::GetValueSize(valType);
                const size_t allocSize = valSize > 0 ? static_cast<size_t>(valSize) : sizeof(void*);
                Il2CppObject* gcTemp = nullptr;
                void* valStorage = nullptr;
                bool needsWriteBarrier = false;
                if (allocSize <= sizeof(stackBuf))
                {
                    std::memset(stackBuf, 0, allocSize);
                    valStorage = stackBuf;
                }
                else
                {
                    Il2CppClass* valKlass = il2cpp::vm::Class::FromIl2CppType(valType);
                    if (valKlass != nullptr && MetadataUtil::IsValueTypeClass(valKlass) && valKlass->has_references)
                    {
                        gcTemp = il2cpp::vm::Object::New(valKlass);
                        valStorage = ZLuaObjectUnbox(gcTemp);
                        needsWriteBarrier = true;
                    }
                    else
                    {
                        podScratch.assign(allocSize, 0);
                        valStorage = podScratch.data();
                    }
                }
                TypedMarshal::PopByType(L, -1, valStorage, valType, needsWriteBarrier);
                void* argPtr = (MetadataUtil::IsReferenceType(valType) || MetadataUtil::IsPointerType(valType))
                                   ? *reinterpret_cast<void**>(valStorage)
                                   : valStorage;
                void* params[1] = { argPtr };
                const MethodInfo* setter = il2cpp::vm::Object::GetVirtualMethod(obj, prop->set);
                Il2CppException* exc = nullptr;
                il2cpp::vm::Runtime::Invoke(setter, obj, params, &exc);
                (void)gcTemp;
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
    if (ZLUA_UNLIKELY(MetadataUtil::IsSystemDecimalClass(klass)))
    {
        PrimitiveMarshal::PopDecimal(L, index, outDataAddr);
        return;
    }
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

    if (ZLuaObjectUserData* objUd = ObjectRegistry::TryGetUserData(L, index))
    {
        Il2CppObject* obj = objUd->obj;
        if (obj != nullptr && MetadataUtil::IsXLuaRawObject(obj))
            obj = MetadataUtil::UnwrapXLuaRawObject(obj);
        if (obj != nullptr && obj->klass == klass)
        {
            const size_t payloadSize = MetadataUtil::GetInstanceSizeWithoutHeader(klass);
            std::memcpy(outDataAddr, ZLuaObjectUnbox(obj), payloadSize);
            if (ZLUA_UNLIKELY(klass->has_references && needsWriteBarrierOnWriteReference))
            {
                il2cpp::gc::GarbageCollector::SetWriteBarrier((void**)outDataAddr, payloadSize);
            }
            return;
        }
    }

    if (lua_istable(L, index))
    {
        PopFromLuaTable(L, index, klass, outDataAddr, needsWriteBarrierOnWriteReference);
        return;
    }

    LuaException::ThrowFormat("zlua argument mismatch: cannot convert non-by-val userdata to struct: %s.%s", klass->namespaze, klass->name);
}

bool StructMarshal::TryWriteBackByVal(lua_State* L, int index, Il2CppClass* klass, const void* dataAddr)
{
    if (klass == nullptr || dataAddr == nullptr)
        return false;
    ByValUserDataHeader* header = GetByValHeader(L, index);
    if (header != nullptr && header->klass == klass)
    {
        const size_t payloadSize = static_cast<size_t>(MetadataUtil::GetInstanceSizeWithoutHeader(klass));
        void* dst = header->Payload();
        std::memcpy(dst, dataAddr, payloadSize);
        if (klass->has_references)
            il2cpp::gc::GarbageCollector::SetWriteBarrier(reinterpret_cast<void**>(dst), payloadSize);
        return true;
    }
    if (ZLuaObjectUserData* objUd = ObjectRegistry::TryGetUserData(L, index))
    {
        if (objUd->obj != nullptr && objUd->obj->klass == klass)
        {
            const size_t payloadSize = static_cast<size_t>(MetadataUtil::GetInstanceSizeWithoutHeader(klass));
            void* dst = ZLuaObjectUnbox(objUd->obj);
            std::memcpy(dst, dataAddr, payloadSize);
            if (klass->has_references)
                il2cpp::gc::GarbageCollector::SetWriteBarrier(reinterpret_cast<void**>(dst), payloadSize);
            return true;
        }
    }
    return false;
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
