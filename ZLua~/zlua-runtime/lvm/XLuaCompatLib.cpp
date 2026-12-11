// Copyright 2026 Code Philosophy (ZXLua compatibility extension)

#include "XLuaCompatLib.h"

#include "../LuaConsts.h"
#include "../marshal/ObjectMarshal.h"
#include "../marshal/ObjectRegistry.h"
#include "../marshal/PrimitiveMarshal.h"
#include "../marshal/StringMarshal.h"
#include "../marshal/StructMarshal.h"
#include "../marshal/TypedMarshal.h"
#include "../mt/MetaBinding.h"
#include "../mt/MetaTableCache.h"
#include "../mt/TypeRegistry.h"
#include "../mt/TypeRegistryCommon.h"
#include "../utils/LuaException.h"
#include "../utils/LuaMetadataAlloc.h"
#include "../utils/LuaStackGuard.h"
#include "../utils/LuaUtil.h"
#include "../utils/MetadataUtil.h"
#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE
#include "lua/zlua_ic.h"
#endif

#include "gc/GarbageCollector.h"
#include "metadata/GenericMetadata.h"
#include "metadata/GenericMethod.h"
#include "vm/Assembly.h"
#include "vm/Class.h"
#include "vm/Field.h"
#include "vm/MetadataCache.h"
#include "vm/Object.h"
#include "vm/Runtime.h"

#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace zlua
{

static int XLuaImportType(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    if (lua_type(L, 1) != LUA_TSTRING)
    {
        lua_pushnil(L);
        return 1;
    }

    const char* className = lua_tostring(L, 1);
    Il2CppClass* klass = MetadataUtil::FindTypeAcrossAssemblies(className);
    if (klass == nullptr)
    {
        lua_pushnil(L);
        return 1;
    }

    TypeRegistry::PushInternedTypeTable(L, klass);
    return 1;
    ZLUA_TRY_END(L)
}

static int XLuaImportGenericType(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const int top = lua_gettop(L);
    if (top < 2)
        LuaException::Throw("xlua.import_generic_type needs at least 2 arguments");

    const char* rawName = lua_tostring(L, 1);
    if (rawName == nullptr || rawName[0] == '\0')
    {
        lua_pushnil(L);
        return 1;
    }

    std::string className(rawName);
    if (className.size() >= 2 && className.compare(className.size() - 2, 2, "<>") == 0)
        className.resize(className.size() - 2);

    const int argCount = top - 1;
    if (argCount > 32)
        LuaException::Throw("xlua.import_generic_type: too many type arguments");

    std::string defName = className + "`" + std::to_string(argCount);
    Il2CppClass* genDef = MetadataUtil::FindTypeAcrossAssemblies(defName.c_str());
    if (genDef == nullptr || !ZLuaIsGenericTypeDefinition(genDef))
    {
        lua_pushnil(L);
        return 1;
    }

    const Il2CppType* typeArgs[32];
    for (int i = 0; i < argCount; ++i)
    {
        Il2CppClass* argClass = TypeRegistryCommon::ResolveTypeArg(L, i + 2);
        if (argClass == nullptr)
            LuaException::ThrowFormat("xlua.import_generic_type: param #%d must be a type", i + 2);
        if (argClass == il2cpp_defaults.void_class || argClass->is_byref_like || ZLuaIsGenericTypeDefinition(argClass))
            LuaException::ThrowFormat("xlua.import_generic_type: param #%d is not a valid generic type argument", i + 2);
        typeArgs[i] = &argClass->byval_arg;
    }

    Il2CppClass* closed = il2cpp::vm::MetadataCache::GetGenericInstanceType(genDef, typeArgs, (uint32_t)argCount);
    if (closed == nullptr)
    {
        lua_pushnil(L);
        return 1;
    }

    TypeRegistry::PushInternedTypeTable(L, closed);
    return 1;
    ZLUA_TRY_END(L)
}

static int XLuaLoadAssembly(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const int t = lua_type(L, 1);
    if (t != LUA_TSTRING && t != LUA_TNUMBER)
        LuaException::Throw("xlua.load_assembly: #1 param must be a string");
    const char* asmName = lua_tostring(L, 1);
    if (asmName != nullptr && asmName[0] != '\0')
    {
        il2cpp::vm::Assembly::Load(asmName);
        MetadataUtil::ClearXLuaTypeLookupCache();
    }
    return 0;
    ZLUA_TRY_END(L)
}

static int XLuaCast(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    if (lua_isnil(L, 1))
    {
        lua_pushnil(L);
        return 1;
    }

    Il2CppClass* targetKlass = TypeRegistryCommon::ResolveTypeArg(L, 2);
    if (targetKlass == nullptr)
        LuaException::Throw("xlua.cast: #2 param is not a valid type indicator");

    if (ObjectRegistry::CastInPlace(L, 1, targetKlass))
    {
        lua_pushvalue(L, 1);
        return 1;
    }

    ByValUserDataHeader* byVal = StructMarshal::GetByValHeader(L, 1);
    if (byVal != nullptr && byVal->klass != nullptr)
    {
        if (targetKlass == byVal->klass)
        {
            lua_pushvalue(L, 1);
            return 1;
        }
        if (il2cpp::vm::Class::IsAssignableFrom(targetKlass, byVal->klass))
        {
            Il2CppObject* boxed = il2cpp::vm::Object::Box(byVal->klass, byVal->Payload());
            ObjectMarshal::Push(L, boxed, targetKlass);
            return 1;
        }
    }
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
    {
        void* rawKlass = nullptr;
        float f[3];
        if (zlua_try_read_zvec_any(L, 1, &rawKlass, f, nullptr) && rawKlass != nullptr)
        {
            Il2CppClass* vKlass = static_cast<Il2CppClass*>(rawKlass);
            if (targetKlass == vKlass)
            {
                lua_pushvalue(L, 1);
                return 1;
            }
            if (il2cpp::vm::Class::IsAssignableFrom(targetKlass, vKlass))
            {
                Il2CppObject* boxed = il2cpp::vm::Object::Box(vKlass, f);
                ObjectMarshal::Push(L, boxed, targetKlass);
                return 1;
            }
        }
    }
#endif

    LuaException::ThrowFormat("xlua.cast failed: cannot cast argument #1 to %s", MetadataUtil::GetTypeFullName(targetKlass));
    return 0;
    ZLUA_TRY_END(L)
}

static int XLuaStructClone(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    if (lua_isnil(L, 1))
    {
        lua_pushnil(L);
        return 1;
    }
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
    if (zlua_get_zvec_klass(L, 1) != nullptr)
    {
        lua_pushvalue(L, 1);
        return 1;
    }
#endif
    ByValUserDataHeader* header = StructMarshal::GetByValHeader(L, 1);
    if (header == nullptr || header->klass == nullptr)
        LuaException::Throw("xlua.structclone: invalid c# struct!");

    StructMarshal::PushValue(L, header->Payload(), header->klass);
    return 1;
    ZLUA_TRY_END(L)
}

static FieldInfo* FindFieldInHierarchy(Il2CppClass* klass, const char* name)
{
    for (Il2CppClass* walk = klass; walk != nullptr; walk = walk->parent)
    {
        MetadataUtil::EnsureFields(walk);
        for (uint16_t i = 0; i < walk->field_count; ++i)
        {
            FieldInfo* field = walk->fields + i;
            if (field->name != nullptr && std::strcmp(field->name, name) == 0)
                return field;
        }
    }
    return nullptr;
}

static const PropertyInfo* FindPropertyInHierarchy(Il2CppClass* klass, const char* name)
{
    for (Il2CppClass* walk = klass; walk != nullptr; walk = walk->parent)
    {
        void* iter = nullptr;
        while (const PropertyInfo* prop = il2cpp::vm::Class::GetProperties(walk, &iter))
        {
            if (prop->name != nullptr && std::strcmp(prop->name, name) == 0 && MetadataUtil::IsZeroParameterProperty(prop))
                return prop;
        }
    }
    return nullptr;
}

static int XLuaAccess(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const int top = lua_gettop(L);
    if (top < 2)
        LuaException::Throw("xlua.access expects (typeOrObj, memberName [, value])");

    Il2CppClass* klass = nullptr;
    Il2CppObject* obj = nullptr;
    void* byValPayload = nullptr;

    const int firstType = lua_type(L, 1);
    if (firstType == LUA_TTABLE || firstType == LUA_TSTRING)
    {
        klass = TypeRegistryCommon::ResolveTypeArg(L, 1);
    }
    else if (firstType == LUA_TUSERDATA)
    {
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
        if (top > 2 && zlua_get_zvec_klass(L, 1) != nullptr)
        {
            LuaException::Throw("xlua.access: cannot mutate inline value-type struct in place (pass a boxed/struct instance or write via property)");
        }
        StructMarshal::MaterializeInlineVecIfNeeded(L, 1);
#endif
        ByValUserDataHeader* byVal = StructMarshal::GetByValHeader(L, 1);
        if (byVal != nullptr)
        {
            klass = byVal->klass;
            byValPayload = byVal->Payload();
        }
        else
        {
            Il2CppObject* inst = ObjectRegistry::Pop(L, 1);
            if (inst != nullptr)
            {
                if (il2cpp::vm::Object::IsInst(inst, il2cpp_defaults.systemtype_class) != nullptr)
                {
                    klass = il2cpp::vm::Class::FromSystemType(reinterpret_cast<Il2CppReflectionType*>(inst));
                }
                else
                {
                    obj = inst;
                    klass = inst->klass;
                }
            }
        }
    }

    if (klass == nullptr)
        LuaException::Throw("xlua.access: can not find c# type");
    il2cpp::vm::Class::Init(klass);

    const int nameType = lua_type(L, 2);
    if (nameType != LUA_TSTRING && nameType != LUA_TNUMBER)
        LuaException::Throw("xlua.access: #2 param must be a string");
    const char* memberName = lua_tostring(L, 2);
    FieldInfo* field = FindFieldInHierarchy(klass, memberName);
    const PropertyInfo* prop = field == nullptr ? FindPropertyInHierarchy(klass, memberName) : nullptr;

    if (top > 2)
    {
        if (field != nullptr)
        {
            const bool isStatic = !il2cpp::vm::Field::IsInstance(field);
            if (isStatic && MetadataUtil::IsStaticLiteralField(field))
                LuaException::ThrowFormat("xlua.access: cannot write to const field '%s'", memberName);

            const Il2CppType* fieldType = field->type;
            int32_t sz = MetadataUtil::GetValueSize(fieldType);
            void* buf = alloca(sz > 0 ? (size_t)sz : sizeof(void*));
            std::memset(buf, 0, sz > 0 ? (size_t)sz : sizeof(void*));
            TypedMarshal::PopByType(L, 3, buf, fieldType);

            // libil2cpp Field::SetValue / StaticSetValue expect the Il2CppObject* / pointer directly
            // for reference and pointer types, and a pointer to the value bytes for value types.
            void* fieldVal = (MetadataUtil::IsReferenceType(fieldType) || MetadataUtil::IsPointerType(fieldType))
                ? *(void**)buf
                : buf;

            if (isStatic)
            {
                il2cpp::vm::Runtime::ClassInit(field->parent);
                il2cpp::vm::Field::StaticSetValue(field, fieldVal);
            }
            else if (byValPayload != nullptr)
            {
                void* fieldPtr = reinterpret_cast<uint8_t*>(byValPayload) + (field->offset - sizeof(Il2CppObject));
                std::memcpy(fieldPtr, buf, (size_t)sz);
                if (klass->has_references)
                    il2cpp::gc::GarbageCollector::SetWriteBarrier((void**)fieldPtr, (size_t)sz);
            }
            else if (obj != nullptr)
            {
                il2cpp::vm::Field::SetValue(obj, field, fieldVal);
            }
            else
            {
                LuaException::ThrowFormat("xlua.access: instance required for field '%s'", memberName);
            }
            return 0;
        }

        if (prop != nullptr && prop->set != nullptr)
        {
            const bool isStatic = MetadataUtil::IsStaticMethod(prop->set);
            if (!isStatic && byValPayload == nullptr && obj == nullptr)
                LuaException::ThrowFormat("xlua.access: instance required for property '%s'", memberName);

            const Il2CppType* valType = prop->set->parameters[0];
            int32_t sz = MetadataUtil::GetValueSize(valType);
            void* buf = alloca(sz > 0 ? (size_t)sz : sizeof(void*));
            std::memset(buf, 0, sz > 0 ? (size_t)sz : sizeof(void*));
            TypedMarshal::PopByType(L, 3, buf, valType);
            void* argPtr = (MetadataUtil::IsReferenceType(valType) || MetadataUtil::IsPointerType(valType)) ? *(void**)buf : buf;
            void* params[1] = { argPtr };
            const MethodInfo* setter = (!isStatic && obj != nullptr) ? il2cpp::vm::Object::GetVirtualMethod(obj, prop->set) : prop->set;
            void* target = isStatic
                ? nullptr
                : (byValPayload != nullptr
                    ? byValPayload
                    : (MetadataUtil::IsValueTypeClass(setter->klass) ? ZLuaObjectUnbox(obj) : (void*)obj));
            Il2CppException* exc = nullptr;
            il2cpp::vm::Runtime::Invoke(setter, target, params, &exc);
            if (exc != nullptr)
                LuaException::Throw(exc);
            return 0;
        }

        LuaException::ThrowFormat("xlua.access: no writable field or property '%s'", memberName);
    }

    if (field != nullptr)
    {
        const bool isStatic = !il2cpp::vm::Field::IsInstance(field);
        const Il2CppType* fieldType = field->type;
        int32_t sz = MetadataUtil::GetValueSize(fieldType);
        void* buf = alloca(sz > 0 ? (size_t)sz : sizeof(void*));
        std::memset(buf, 0, sz > 0 ? (size_t)sz : sizeof(void*));

        if (isStatic)
        {
            il2cpp::vm::Runtime::ClassInit(field->parent);
            if (MetadataUtil::IsStaticLiteralField(field))
                il2cpp::vm::Field::GetDefaultFieldValue(field, buf);
            else
                il2cpp::vm::Field::StaticGetValue(field, buf);
        }
        else if (byValPayload != nullptr)
        {
            void* fieldPtr = reinterpret_cast<uint8_t*>(byValPayload) + (field->offset - sizeof(Il2CppObject));
            std::memcpy(buf, fieldPtr, (size_t)sz);
        }
        else if (obj != nullptr)
        {
            il2cpp::vm::Field::GetValue(obj, field, buf);
        }
        else
        {
            LuaException::ThrowFormat("xlua.access: instance required for field '%s'", memberName);
        }

        TypedMarshal::PushByType(L, buf, fieldType);
        return 1;
    }

    if (prop != nullptr && prop->get != nullptr)
    {
        const bool isStatic = MetadataUtil::IsStaticMethod(prop->get);
        if (!isStatic && byValPayload == nullptr && obj == nullptr)
            LuaException::ThrowFormat("xlua.access: instance required for property '%s'", memberName);

        const MethodInfo* getter = (!isStatic && obj != nullptr) ? il2cpp::vm::Object::GetVirtualMethod(obj, prop->get) : prop->get;
        void* target = isStatic
            ? nullptr
            : (byValPayload != nullptr
                ? byValPayload
                : (MetadataUtil::IsValueTypeClass(getter->klass) ? ZLuaObjectUnbox(obj) : (void*)obj));
        Il2CppException* exc = nullptr;
        Il2CppObject* ret = il2cpp::vm::Runtime::Invoke(getter, target, nullptr, &exc);
        if (exc != nullptr)
            LuaException::Throw(exc);
        const Il2CppType* retType = prop->get->return_type;
        if (ret == nullptr)
            lua_pushnil(L);
        else if (!MetadataUtil::IsReferenceType(retType))
            TypedMarshal::PushByType(L, ZLuaObjectUnbox(ret), &ret->klass->byval_arg);
        else
            TypedMarshal::PushByType(L, &ret, retType);
        return 1;
    }

    LuaException::ThrowFormat("xlua.access: no readable field or property '%s'", memberName);
    return 0;
    ZLUA_TRY_END(L)
}

static int XLuaPrivateAccessible(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    Il2CppClass* klass = TypeRegistryCommon::ResolveTypeArg(L, 1);
    if (klass == nullptr)
        LuaException::Throw("xlua.private_accessible: can not find c# type");
    MetaBinding::EnablePrivateAccessible(L, klass);
    return 0;
    ZLUA_TRY_END(L)
}

struct GenericMethodFactoryCtx
{
    Il2CppClass* ownerKlass;
    int explicitIndex;
    size_t matchCount;
    const MethodInfo* matches[1];
};

static int InvokeGenericMethodFactory(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const GenericMethodFactoryCtx* ctx = (const GenericMethodFactoryCtx*)lua_touserdata(L, lua_upvalueindex(1));
    IL2CPP_ASSERT(ctx != nullptr && ctx->matchCount > 0);

    const int n = lua_gettop(L);
    if (n < 1 || n > 32)
        LuaException::Throw("xlua.get_generic_method: invalid generic argument count");

    const Il2CppType* typeArgs[32];
    for (int i = 0; i < n; ++i)
    {
        Il2CppClass* argKlass = TypeRegistryCommon::ResolveTypeArg(L, i + 1);
        if (argKlass == nullptr || argKlass == il2cpp_defaults.void_class || argKlass->is_byref_like || ZLuaIsGenericTypeDefinition(argKlass))
            LuaException::ThrowFormat("xlua.get_generic_method: param #%d is not a valid generic type argument", i + 1);
        typeArgs[i] = &argKlass->byval_arg;
    }

    const MethodInfo* openMethod = nullptr;
    if (ctx->explicitIndex >= 0)
    {
        if ((size_t)ctx->explicitIndex >= ctx->matchCount)
            LuaException::ThrowFormat("xlua.get_generic_method: index %d out of range", ctx->explicitIndex);
        const MethodInfo* cand = ctx->matches[ctx->explicitIndex];
        if (MetadataUtil::GetMethodGenericParameterCount(cand) != n)
            LuaException::ThrowFormat("xlua.get_generic_method: generic argument count mismatch (expected %d, got %d)",
                                      MetadataUtil::GetMethodGenericParameterCount(cand), n);
        if (!MetadataUtil::MethodGenericTypeArgsSatisfyConstraints(cand, typeArgs, (uint32_t)n))
            LuaException::Throw("xlua.get_generic_method: generic type arguments do not satisfy constraints");
        openMethod = cand;
    }
    else
    {
        for (size_t i = 0; i < ctx->matchCount; ++i)
        {
            const MethodInfo* cand = ctx->matches[i];
            if (MetadataUtil::GetMethodGenericParameterCount(cand) == n
                && MetadataUtil::MethodGenericTypeArgsSatisfyConstraints(cand, typeArgs, (uint32_t)n))
            {
                openMethod = cand;
                break;
            }
        }
        if (openMethod == nullptr)
            LuaException::ThrowFormat("xlua.get_generic_method: no generic overload matches %d type argument(s) and constraints", n);
    }

    const bool isStatic = MetadataUtil::IsStaticMethod(openMethod);
    const bool isByVal = !isStatic && MetadataUtil::IsValueTypeClass(ctx->ownerKlass) && !ctx->ownerKlass->enumtype && !ctx->ownerKlass->nullabletype;
    TypeBinding* binding = MetaBinding::EnsureBinding(L, ctx->ownerKlass);
    const int closureRef = MetaBinding::InternClosedGenericMethod(L, openMethod, binding, isStatic, isByVal, typeArgs, (uint32_t)n);
    LuaUtil::PushRef(L, closureRef);
    return 1;
    ZLUA_TRY_END(L)
}

static int XLuaGetGenericMethod(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    Il2CppClass* klass = TypeRegistryCommon::ResolveTypeArg(L, 1);
    if (klass == nullptr)
        LuaException::Throw("xlua.get_generic_method: can not find c# type");

    const char* methodName = lua_tostring(L, 2);
    if (methodName == nullptr || methodName[0] == '\0')
        LuaException::Throw("xlua.get_generic_method: #2 param needs a string");

    std::vector<const MethodInfo*> matches;
    for (Il2CppClass* walk = klass; walk != nullptr; walk = walk->parent)
    {
        MetadataUtil::EnsureMethods(walk);
        for (uint16_t i = 0; i < walk->method_count; ++i)
        {
            const MethodInfo* m = walk->methods[i];
            if (m != nullptr && m->is_generic && m->name != nullptr && std::strcmp(m->name, methodName) == 0)
                matches.push_back(m);
        }
    }

    if (matches.empty())
    {
        lua_pushnil(L);
        return 1;
    }

    int explicitIndex = -1;
    if (lua_gettop(L) >= 3 && lua_isinteger(L, 3))
        explicitIndex = (int)lua_tointeger(L, 3);

    const size_t totalBytes = sizeof(GenericMethodFactoryCtx) + (matches.size() - 1) * sizeof(const MethodInfo*);
    GenericMethodFactoryCtx* ctx = static_cast<GenericMethodFactoryCtx*>(LuaNewUserData(L, totalBytes));
    ctx->ownerKlass = klass;
    ctx->explicitIndex = explicitIndex;
    ctx->matchCount = matches.size();
    for (size_t i = 0; i < matches.size(); ++i)
        ctx->matches[i] = matches[i];

    lua_pushcclosure(L, InvokeGenericMethodFactory, 1);
    return 1;
    ZLUA_TRY_END(L)
}

static int XLuaMetatableOperation(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    Il2CppClass* klass = TypeRegistryCommon::ResolveTypeArg(L, 1);
    if (klass == nullptr)
        LuaException::Throw("xlua.metatable_operation: can not find c# type");

    const int top = lua_gettop(L);
    const bool useByVal = MetadataUtil::IsValueTypeClass(klass) && !klass->enumtype && !klass->nullabletype;

    if (top == 1)
    {
        if (useByVal)
            MetaTableCache::PushByValMetatable(L, klass);
        else
            MetaTableCache::PushByObjMetatable(L, klass);
        if (lua_istable(L, -1))
        {
            /* Returning a mutable metatable: disable cached fast-path shortcuts so direct Lua edits take effect. */
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
            zlua_vtype_clear_flags_for_mt(L, -1, ZLUA_VTYPE_COMP_ADD | ZLUA_VTYPE_COMP_SUB | ZLUA_VTYPE_COMP_NEG | ZLUA_VTYPE_TRIVIAL_CTOR);
#endif
#if defined(ZLUA_MT_HAS_UNSEAL)
            zlua_mt_unseal(L, -1);
#endif
#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE
            zlua_ic_invalidate_all(L);
#endif
        }
        return 1;
    }

    if (top == 2)
    {
        if (!lua_istable(L, 2))
            LuaException::Throw("xlua.metatable_operation: argument #2 must be a table");

        if (useByVal)
            MetaTableCache::PushByValMetatable(L, klass);
        else
            MetaTableCache::PushByObjMetatable(L, klass);

        const int targetMt = lua_gettop(L);
        if (!lua_istable(L, targetMt))
        {
            lua_pop(L, 1);
            LuaException::ThrowFormat("xlua.metatable_operation: type '%s' has no editable metatable", MetadataUtil::GetTypeFullName(klass));
        }

        bool touchFastIndex = false;
        unsigned int clearVecFlags = 0;
        lua_pushnil(L);
        while (lua_next(L, 2) != 0)
        {
            if (lua_type(L, -2) == LUA_TSTRING)
            {
                const char* k = lua_tostring(L, -2);
                if (k != nullptr)
                {
                    if (std::strcmp(k, "__index") == 0 || std::strcmp(k, "__newindex") == 0)
                        touchFastIndex = true;
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
                    else if (std::strcmp(k, "__add") == 0)
                        clearVecFlags |= ZLUA_VTYPE_COMP_ADD;
                    else if (std::strcmp(k, "__sub") == 0)
                        clearVecFlags |= ZLUA_VTYPE_COMP_SUB;
                    else if (std::strcmp(k, "__unm") == 0)
                        clearVecFlags |= ZLUA_VTYPE_COMP_NEG;
                    else if (std::strcmp(k, "__call") == 0)
                        clearVecFlags |= ZLUA_VTYPE_TRIVIAL_CTOR;
#endif
                }
            }
            lua_pushvalue(L, -2);
            lua_insert(L, -2);
            lua_rawset(L, targetMt);
        }
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
        if (clearVecFlags != 0)
            zlua_vtype_clear_flags_for_mt(L, targetMt, clearVecFlags);
#else
        (void)clearVecFlags;
#endif
#if defined(ZLUA_MT_HAS_UNSEAL)
        if (touchFastIndex)
            zlua_mt_unseal(L, targetMt);
#else
        (void)touchFastIndex;
#endif
#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE
        zlua_ic_invalidate_all(L);
#endif
        lua_pop(L, 1);
        return 0;
    }

    LuaException::ThrowFormat("invalid argument num for xlua.metatable_operation: %d", top);
    return 0;
    ZLUA_TRY_END(L)
}

static int XLuaToFunction(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    Il2CppObject* obj = ObjectRegistry::Pop(L, 1);
    if (obj == nullptr || il2cpp::vm::Object::IsInst(obj, il2cpp_defaults.method_info_class) == nullptr)
        LuaException::Throw("xlua.tofunction: #1 argument must be a MethodInfo");

    Il2CppReflectionMethod* refMethod = reinterpret_cast<Il2CppReflectionMethod*>(obj);
    const MethodInfo* method = refMethod->method;
    if (method == nullptr)
        LuaException::Throw("xlua.tofunction: invalid MethodInfo");

    Il2CppClass* ownerKlass = method->klass != nullptr ? method->klass : il2cpp_defaults.object_class;
    TypeBinding* binding = MetaBinding::EnsureBinding(L, ownerKlass);
    const bool isStatic = MetadataUtil::IsStaticMethod(method);
    const bool isByVal = !isStatic && MetadataUtil::IsValueTypeClass(ownerKlass) && !ownerKlass->enumtype && !ownerKlass->nullabletype;
    const int closureRef = MetaBinding::CreateDirectMethodClosureRef(L, method, binding, isStatic, isByVal);
    LuaUtil::PushRef(L, closureRef);
    luaL_unref(L, LUA_REGISTRYINDEX, closureRef);
    return 1;
    ZLUA_TRY_END(L)
}

static int XLuaRelease(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    ObjectRegistry::ReleaseObject(L, 1);
    return 0;
    ZLUA_TRY_END(L)
}

static int XLuaType(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const int t = lua_type(L, 1);
    if (t == LUA_TUSERDATA)
    {
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
        if (void* rawKlass = zlua_get_zvec_klass(L, 1))
        {
            std::string name = MetadataUtil::GetLuaFullName(static_cast<Il2CppClass*>(rawKlass));
            lua_pushlstring(L, name.c_str(), name.size());
            return 1;
        }
#endif
        ByValUserDataHeader* byVal = StructMarshal::GetByValHeader(L, 1);
        if (byVal != nullptr && byVal->klass != nullptr)
        {
            std::string name = MetadataUtil::GetLuaFullName(byVal->klass);
            lua_pushlstring(L, name.c_str(), name.size());
            return 1;
        }
        ZLuaObjectUserData* ud = ObjectRegistry::TryGetUserData(L, 1);
        if (ud != nullptr && ud->obj != nullptr)
        {
            std::string name = MetadataUtil::GetLuaFullName(ud->obj->klass);
            lua_pushlstring(L, name.c_str(), name.size());
            return 1;
        }
    }
    else if (t == LUA_TTABLE)
    {
        Il2CppClass* klass = TypeRegistry::GetClassFromTypeTable(L, 1);
        if (klass != nullptr)
        {
            std::string name = MetadataUtil::GetLuaFullName(klass);
            lua_pushlstring(L, name.c_str(), name.size());
            return 1;
        }
    }

    lua_pushstring(L, lua_typename(L, t));
    return 1;
    ZLUA_TRY_END(L)
}

static bool TryParseStrictUInt64String(const char* s, size_t len, uint64_t& outVal)
{
    if (s == nullptr || len == 0)
        return false;
    size_t i = 0;
    while (i < len && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n'))
        ++i;
    if (i >= len || s[i] == '-')
        return false;
    if (s[i] == '+')
        ++i;
    uint64_t base = 10;
    if (i + 1 < len && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X'))
    {
        base = 16;
        i += 2;
    }
    if (i >= len)
        return false;

    uint64_t acc = 0;
    bool hasDigit = false;
    while (i < len)
    {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        uint64_t digit = 0;
        if (c >= '0' && c <= '9')
            digit = static_cast<uint64_t>(c - '0');
        else if (base == 16 && c >= 'a' && c <= 'f')
            digit = static_cast<uint64_t>(10 + (c - 'a'));
        else if (base == 16 && c >= 'A' && c <= 'F')
            digit = static_cast<uint64_t>(10 + (c - 'A'));
        else
            break;

        if (acc > (UINT64_MAX - digit) / base)
            return false;
        acc = acc * base + digit;
        hasDigit = true;
        ++i;
    }
    if (!hasDigit)
        return false;
    while (i < len && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n'))
        ++i;
    if (i != len)
        return false;
    outVal = acc;
    return true;
}

static void PushUInt64BitExact(lua_State* L, uint64_t v)
{
    PrimitiveMarshal::PushUInt64(L, v);
}

static uint64_t ReadUInt64Arg(lua_State* L, int index)
{
    const int t = lua_type(L, index);
    if (t == LUA_TUSERDATA)
    {
        ZLuaObjectUserData* ud = ObjectRegistry::TryGetUserData(L, index);
        if (ud != nullptr && ud->obj != nullptr)
        {
            Il2CppObject* obj = ud->obj;
            if (MetadataUtil::IsXLuaRawObject(obj))
                obj = MetadataUtil::UnwrapXLuaRawObject(obj);
            if (obj != nullptr && obj->klass == il2cpp_defaults.uint64_class)
                return *static_cast<uint64_t*>(ZLuaObjectUnbox(obj));
            if (obj != nullptr && obj->klass == il2cpp_defaults.int64_class)
                return static_cast<uint64_t>(*static_cast<int64_t*>(ZLuaObjectUnbox(obj)));
        }
    }
    if (t == LUA_TNUMBER)
    {
#if !ZLUA_USE_LUAJIT && (ZLUA_LUA_API_FAMILY >= 503)
        if (lua_isinteger(L, index))
            return static_cast<uint64_t>(zlua_to_int64(L, index));
#endif
        const double dv = lua_tonumber(L, index);
        if (!std::isfinite(dv))
            LuaException::ThrowFormat("uint64 helper got non-finite number at arg #%d", index);
        if (dv >= 0.0 && dv < 18446744073709551616.0)
            return static_cast<uint64_t>(dv);
        if (dv < 0.0 && dv >= -9223372036854775808.0)
            return static_cast<uint64_t>(static_cast<int64_t>(dv));
        LuaException::ThrowFormat("uint64 helper number out of range at arg #%d", index);
    }
    if (t == LUA_TSTRING)
    {
        size_t slen = 0;
        const char* str = lua_tolstring(L, index, &slen);
        uint64_t parsed = 0;
        if (TryParseStrictUInt64String(str, slen, parsed))
            return parsed;
    }
    LuaException::ThrowFormat("uint64 helper expects integer or numeric string at arg #%d", index);
    return 0;
}

static int XLuaUInt64ToString(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const uint64_t v = ReadUInt64Arg(L, 1);
    const std::string s = std::to_string(v);
    lua_pushlstring(L, s.c_str(), s.size());
    return 1;
    ZLUA_TRY_END(L)
}

static int XLuaUInt64Compare(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const uint64_t a = ReadUInt64Arg(L, 1);
    const uint64_t b = ReadUInt64Arg(L, 2);
    lua_pushinteger(L, a < b ? -1 : (a > b ? 1 : 0));
    return 1;
    ZLUA_TRY_END(L)
}

static int XLuaUInt64Divide(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const uint64_t a = ReadUInt64Arg(L, 1);
    const uint64_t b = ReadUInt64Arg(L, 2);
    if (b == 0)
        LuaException::Throw("uint64.divide: divide by zero");
    PushUInt64BitExact(L, a / b);
    return 1;
    ZLUA_TRY_END(L)
}

static int XLuaUInt64Remainder(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const uint64_t a = ReadUInt64Arg(L, 1);
    const uint64_t b = ReadUInt64Arg(L, 2);
    if (b == 0)
        LuaException::Throw("uint64.remainder: divide by zero");
    PushUInt64BitExact(L, a % b);
    return 1;
    ZLUA_TRY_END(L)
}

static int XLuaUInt64Parse(lua_State* L)
{
    ZLUA_TRY_BEGIN()
    const int t = lua_type(L, 1);
    if (t != LUA_TSTRING && t != LUA_TNUMBER)
        LuaException::Throw("uint64.parse: #1 param must be a string");
    size_t slen = 0;
    const char* s = lua_tolstring(L, 1, &slen);
    uint64_t v = 0;
    if (!TryParseStrictUInt64String(s, slen, v))
        LuaException::ThrowFormat("uint64.parse: invalid uint64 string '%s'", s != nullptr ? s : "");
    PushUInt64BitExact(L, v);
    return 1;
    ZLUA_TRY_END(L)
}

static int XLuaIsFastGetter(lua_State* L)
{
#if ZLUA_FAST_METATABLE
    if (lua_gettop(L) >= 1 && lua_iscfunction(L, 1) && lua_tocfunction(L, 1) == zlua_index_getter)
    {
        lua_pushboolean(L, 1);
        return 1;
    }
#endif
    lua_pushboolean(L, 0);
    return 1;
}

void XLuaCompatLib::RegisterGlobals(lua_State* L)
{
    lua_pushcfunction(L, XLuaImportType);
    lua_setglobal(L, "__zlua_xlua_import_type");
    lua_pushcfunction(L, XLuaImportGenericType);
    lua_setglobal(L, "__zlua_xlua_import_generic_type");
    lua_pushcfunction(L, XLuaLoadAssembly);
    lua_setglobal(L, "__zlua_xlua_load_assembly");
    lua_pushcfunction(L, XLuaCast);
    lua_setglobal(L, "__zlua_xlua_cast");
    lua_pushcfunction(L, XLuaStructClone);
    lua_setglobal(L, "__zlua_xlua_structclone");
    lua_pushcfunction(L, XLuaAccess);
    lua_setglobal(L, "__zlua_xlua_access");
    lua_pushcfunction(L, XLuaPrivateAccessible);
    lua_setglobal(L, "__zlua_xlua_private_accessible");
    lua_pushcfunction(L, XLuaGetGenericMethod);
    lua_setglobal(L, "__zlua_xlua_get_generic_method");
    lua_pushcfunction(L, XLuaMetatableOperation);
    lua_setglobal(L, "__zlua_xlua_metatable_operation");
    lua_pushcfunction(L, XLuaToFunction);
    lua_setglobal(L, "__zlua_xlua_tofunction");
    lua_pushcfunction(L, XLuaRelease);
    lua_setglobal(L, "__zlua_xlua_release");
    lua_pushcfunction(L, XLuaType);
    lua_setglobal(L, "__zlua_xlua_type");
    lua_pushcfunction(L, XLuaUInt64ToString);
    lua_setglobal(L, "__zlua_xlua_uint64_tostring");
    lua_pushcfunction(L, XLuaUInt64Compare);
    lua_setglobal(L, "__zlua_xlua_uint64_compare");
    lua_pushcfunction(L, XLuaUInt64Divide);
    lua_setglobal(L, "__zlua_xlua_uint64_divide");
    lua_pushcfunction(L, XLuaUInt64Remainder);
    lua_setglobal(L, "__zlua_xlua_uint64_remainder");
    lua_pushcfunction(L, XLuaUInt64Parse);
    lua_setglobal(L, "__zlua_xlua_uint64_parse");
    lua_pushcfunction(L, XLuaIsFastGetter);
    lua_setglobal(L, "__zlua_xlua_is_fast_getter");
}

void XLuaCompatLib::ShutdownState()
{
    MetadataUtil::ClearXLuaTypeCaches();
}

} // namespace zlua
