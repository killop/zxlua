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

#include "vm/Class.h"
#include "vm/Object.h"

#include <vector>

namespace zlua
{
class MetadataUtil
{
public:
    static void Initialize();
    static const Il2CppAssembly* ResolveAssembly(const char* luaAssemblyName);
    static Il2CppClass* ResolveType(const Il2CppAssembly* assembly, const char* typeName);
    static Il2CppClass* ResolveCorlibType(const char* typeFullName);
    /// Same semantics as System.Type.GetType(string) / zlua.get_type_from_name.
    static Il2CppClass* ResolveTypeFromName(const char* typeFullName);
    /// Tuanjie delayed-init: Class::Init alone may not populate members.
    /// Prefer Ensure* + raw klass->methods/fields/events. Properties: use Class::GetProperties
    /// (Tuanjie stores klass->properties as PropertyInfo**).
    static inline void EnsureMethods(Il2CppClass* klass)
    {
        IL2CPP_ASSERT(klass != nullptr);
        il2cpp::vm::Class::SetupMethods(klass);
    }

    static inline void EnsureFields(Il2CppClass* klass)
    {
        IL2CPP_ASSERT(klass != nullptr);
        il2cpp::vm::Class::SetupFields(klass);
    }

    static const MethodInfo* FindMethod(Il2CppClass* klass, const char* name, int parameterCount, bool isStatic);
    /// Match name + parameter signature; ignores static vs instance.
    static const MethodInfo* FindMethodByParameterSignature(Il2CppClass* klass, const char* name, const char* parameterSignature);
    static const MethodInfo* FindMethodByParameterSignature(Il2CppClass* klass, const char* name, const char* parameterSignature, bool isStatic);
    static void AppendBridgeTypeIdentity(const Il2CppType* type, std::string& result);

    // Appends without clearing the caller-owned buffer.
    static void AppendLuaFullName(const Il2CppType* type, std::string& result);
    static std::string GetLuaFullName(Il2CppClass* klass);
    static std::string GetLuaFullName(const Il2CppType* type);
    static std::string GetSignatureTypeName(Il2CppClass* klass);
    static std::string CreateMethodNameWithParametersAndGenericArguments(const MethodInfo* method);
    // Mirrors NameUtil.CreateStubName(MethodDef): MethodDesc share reduction + short marshal type tokens.
    static void CreateStubName(const MethodInfo* method, std::string& result);
    static void CreateDelegateInvokeSignature(const MethodInfo* method, std::string& result);
    static void CreateMethodParameterSignatureOnly(const MethodInfo* method, std::string& signature);
    static std::string CreateMethodParameterSignatureOnly(const MethodInfo* method);
    // Clears and rewrites the caller-owned buffer.
    static void FormatParameterSignature(const MethodInfo* method, std::string& signature);
    static std::string FormatParameterSignature(const MethodInfo* method);
    static std::string BuildParameterSignature(const Il2CppType** parameterTypes, int count);
    static const char* GetTypeFullName(Il2CppClass* klass);
    static const MethodInfo* GetObjectToStringMethod();
    static Il2CppClass* GetLuaMarshalAsAttributeClass();
    static Il2CppClass* GetLuaAliasAttributeClass();
    static Il2CppClass* GetLuaExtensionAttributeClass();
    static Il2CppClass* GetLuaExceptionClass();
    static Il2CppClass* GetLuaMethodClass();
    static Il2CppClass* GetByteArrayClass();

    // xLua compatibility reflection helpers
    static Il2CppClass* GetXLuaBaseClass();
    static Il2CppClass* GetXLuaTableClass();
    static Il2CppClass* GetXLuaFunctionClass();
    static Il2CppClass* GetXLuaUserDataClass();
    static Il2CppClass* GetXLuaRawObjectClass();
    static Il2CppClass* GetXLuaTableProxyClass();
    static Il2CppClass* GetDecimalClass();
    static bool IsSystemDecimalClass(Il2CppClass* klass);
    static const MethodInfo* GetDecimalCtorDouble();
    static const MethodInfo* GetDecimalCtorInt64();
    static const MethodInfo* GetDecimalCtorUInt64();
    static const MethodInfo* GetDecimalToDouble();
    static const std::vector<Il2CppClass*>& GetXLuaExtensionClasses();
    static Il2CppClass* GetIEnumerableClass();
    static Il2CppClass* GetWeakReferenceClass();
    static const MethodInfo* GetWeakReferenceCtor();
    static const MethodInfo* GetWeakReferenceGetTarget();
    static const MethodInfo* GetDelegateCombineMethod();
    static const MethodInfo* GetDelegateRemoveMethod();

    static bool IsXLuaBaseObject(Il2CppObject* obj);
    static int32_t GetXLuaBaseLuaReference(Il2CppObject* obj);
    static Il2CppObject* CreateXLuaTable(int32_t luaRef);
    static Il2CppObject* CreateXLuaFunction(int32_t luaRef);
    static Il2CppObject* CreateXLuaUserData(int32_t luaRef);
    static bool IsXLuaRawObject(Il2CppObject* obj);
    static Il2CppObject* UnwrapXLuaRawObject(Il2CppObject* obj);
    static bool TryGetXLuaTableProxyRef(Il2CppObject* obj, int32_t* outLuaRef);
    static bool CanCastLuaTableToInterface(Il2CppClass* klass);

    static Il2CppClass* FindTypeAcrossAssemblies(const char* className);
    static void RegisterTypeAlias(Il2CppClass* klass, const char* aliasTypeName);
    static void ClearXLuaTypeLookupCache();
    static void ClearXLuaTypeCaches();

    static bool TryReadLuaAlias(const MethodInfo* method, std::string& aliasOut);
    /// Collect [LuaExtension] extension classes on klass (AllowMultiple). Does not walk base types.
    static bool TryReadLuaExtensionTypes(Il2CppClass* klass, std::vector<Il2CppClass*>& outExtensionClasses);
    static bool IsExtensionMethod(const MethodInfo* method);
    static bool HasCompilerGeneratedAttribute(const MethodInfo* method);
    static bool HasCompilerGeneratedAttribute(FieldInfo* field);
    static bool MethodParameterHasParamArrayAttribute(const MethodInfo* method, int parameterIndex);

    /// Lua→C# out: omitted from arity / Pop; pushed as multi-return after Invoke (spec 03-BYREF §5).
    static bool IsOutParameter(const MethodInfo* method, uint8_t paramIndex)
    {
        const Il2CppType* type = method->parameters[paramIndex];
        return type->byref && (type->attrs & PARAM_ATTRIBUTE_OUT) != 0 && (type->attrs & PARAM_ATTRIBUTE_IN) == 0;
    }
    /// C# `in T` (readonly byref): takes 1 Lua input slot, NOT pushed as multi-return.
    static bool IsReadOnlyInParameter(const MethodInfo* method, uint8_t paramIndex)
    {
        const Il2CppType* type = method->parameters[paramIndex];
        return type->byref && (type->attrs & PARAM_ATTRIBUTE_IN) != 0 && (type->attrs & PARAM_ATTRIBUTE_OUT) == 0;
    }
    /// Any byref parameter that returns its updated value to Lua (both `out` and `ref`, excluding `in`).
    static bool IsByRefOutputParameter(const MethodInfo* method, uint8_t paramIndex)
    {
        const Il2CppType* type = method->parameters[paramIndex];
        return type->byref && !IsReadOnlyInParameter(method, paramIndex);
    }
    static bool IsDelegateClass(Il2CppClass* klass);

    static LuaMarshalType ResolveParameterMarshalType(const MethodInfo* method, int paramIndex);
    static LuaMarshalType ResolveReturnMarshalType(const MethodInfo* method);

    static int32_t GetValueSize(const Il2CppType* type);

    static int32_t GetInstanceSizeWithoutHeader(Il2CppClass* klass)
    {
        IL2CPP_ASSERT(klass->size_inited);
        return klass->instance_size - sizeof(Il2CppObject);
    }

    static bool IsStaticMethod(const MethodInfo* method)
    {
        return method->flags & METHOD_ATTRIBUTE_STATIC;
    }

    /* Effectively sealed for virtual dispatch: non-virtual, method final, klass sealed, or by-val this. */
    static bool IsMethodSealed(const MethodInfo* method, bool byVal)
    {
        if (byVal)
            return true;
        const uint16_t flags = method->flags;
        if ((flags & METHOD_ATTRIBUTE_VIRTUAL) == 0)
            return true;
        if ((flags & METHOD_ATTRIBUTE_FINAL) != 0)
            return true;
        if ((method->klass->flags & TYPE_ATTRIBUTE_SEALED) != 0)
            return true;
        return false;
    }

    /* declared MethodInfo + runtime this → final MethodInfo (no-op when sealed). */
    static inline const MethodInfo* ResolveInvokeMethod(const MethodInfo* declared, void* target, bool sealed)
    {
        if (sealed)
            return declared;
        return il2cpp::vm::Object::GetVirtualMethod(reinterpret_cast<Il2CppObject*>(target), declared);
    }

    static bool IsStaticField(const FieldInfo* field)
    {
        return (field->type->attrs & FIELD_ATTRIBUTE_STATIC) != 0;
    }

    static bool IsStaticLiteralField(const FieldInfo* field)
    {
        return (field->type->attrs & FIELD_ATTRIBUTE_STATIC) != 0 && (field->type->attrs & FIELD_ATTRIBUTE_LITERAL) != 0;
    }

    static bool IsNormalStaticField(const FieldInfo* field)
    {
        return (field->type->attrs & FIELD_ATTRIBUTE_STATIC) != 0 && (field->type->attrs & FIELD_ATTRIBUTE_LITERAL) == 0;
    }

    static bool IsPublicMethod(const MethodInfo* method)
    {
        return (method->flags & METHOD_ATTRIBUTE_MEMBER_ACCESS_MASK) == METHOD_ATTRIBUTE_PUBLIC;
    }

    static bool IsPublicProperty(const PropertyInfo* property)
    {
        if (property->get != nullptr && IsPublicMethod(property->get))
            return true;
        if (property->set != nullptr && IsPublicMethod(property->set))
            return true;
        return false;
    }

    static bool IsVoidType(const Il2CppType* type)
    {
        return type->type == IL2CPP_TYPE_VOID;
    }

    static bool IsValueTypeClass(Il2CppClass* klass)
    {
        return il2cpp::vm::Class::IsValuetype(klass);
    }

    static bool IsReferenceType(const Il2CppType* type);
    static bool IsByteArrayClass(Il2CppClass* klass);
    static bool IsSzArrayClass(Il2CppClass* klass);
    static bool IsSzOrMdArrayClass(Il2CppClass* klass);

    static bool IsIntPtrClass(Il2CppClass* klass);
    static bool IsUIntPtrClass(Il2CppClass* klass);
    static bool IsPointerType(const Il2CppType* type);
    static bool IsUnsupportedMarshalType(Il2CppClass* klass);

    static const Il2CppType* GetPropertyReturnType(const PropertyInfo* property)
    {
        return property->get != nullptr ? property->get->return_type : property->set->parameters[0];
    }

    static bool IsZeroParameterProperty(const PropertyInfo* property)
    {
        if (property->get != nullptr)
        {
            return property->get->parameters_count == 0;
        }
        if (property->set != nullptr)
        {
            return property->set->parameters_count == 1;
        }
        return false;
    }

    static bool IsStaticProperty(const PropertyInfo* property)
    {
        if (property->get)
        {
            return (property->get->flags & METHOD_ATTRIBUTE_STATIC) != 0;
        }
        if (property->set != nullptr)
        {
            return (property->set->flags & METHOD_ATTRIBUTE_STATIC) != 0;
        }
        return false;
    }

    static bool IsStaticEvent(const EventInfo* eventInfo)
    {
        if (eventInfo->add != nullptr)
        {
            return (eventInfo->add->flags & METHOD_ATTRIBUTE_STATIC) != 0;
        }
        if (eventInfo->remove != nullptr)
        {
            return (eventInfo->remove->flags & METHOD_ATTRIBUTE_STATIC) != 0;
        }
        if (eventInfo->raise != nullptr)
        {
            return (eventInfo->raise->flags & METHOD_ATTRIBUTE_STATIC) != 0;
        }
        return false;
    }

    static bool IsCtorOrCCtor(const MethodInfo* method)
    {
        const char* name = method->name;
        return (std::strcmp(name, ".ctor") == 0 || std::strcmp(name, ".cctor") == 0);
    }

    static bool IsCtor(const MethodInfo* method)
    {
        return std::strcmp(method->name, ".ctor") == 0;
    }

    static bool IsCCtor(const MethodInfo* method)
    {
        return std::strcmp(method->name, ".cctor") == 0;
    }

    static void* GetNullableValue(void* dataAddr, Il2CppClass* klass);
    static void InitNullableValue(void* dataAddr, Il2CppClass* klass);
    static void NullableSetHasValue(void* dataAddr, Il2CppClass* klass);

    static int32_t GetMethodGenericParameterCount(const MethodInfo* method)
    {
        if (method == nullptr)
            return 0;
        if (method->is_inflated)
        {
            if (method->genericMethod != nullptr && method->genericMethod->context.method_inst != nullptr)
                return static_cast<int32_t>(method->genericMethod->context.method_inst->type_argc);
            if (method->genericMethod != nullptr && method->genericMethod->methodDefinition != nullptr &&
                method->genericMethod->methodDefinition->genericContainerHandle != nullptr)
                return il2cpp::vm::MetadataCache::GetGenericContainerCount(method->genericMethod->methodDefinition->genericContainerHandle);
            return 0;
        }
        return method->genericContainerHandle != nullptr
            ? il2cpp::vm::MetadataCache::GetGenericContainerCount(method->genericContainerHandle)
            : 0;
    }

    /// True when typeArgs satisfy the open method's generic parameter constraints (class / struct / new() / type bounds).
    static bool MethodGenericTypeArgsSatisfyConstraints(const MethodInfo* openMethod, const Il2CppType* const* typeArgs, uint32_t typeArgCount);

    static uint32_t GetParameterToken(const MethodInfo* method, int paramIndex /* -1 for return type */);
    static bool HasParameterMarshalAsAttribute(const Il2CppImage* image, uint32_t token);

    static bool NeedsWriteBarrier(Il2CppClass* klass)
    {
        return il2cpp::vm::Type::IsReference(&klass->byval_arg) || klass->has_references;
    }
};
} // namespace zlua
