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

#include "ObjectMarshal.h"

#include "ObjectRegistry.h"
#include "DelegateMarshal.h"
#include "MarshalMeta.h"

#include "../utils/LuaException.h"
#include "../utils/MetadataUtil.h"
#include "../utils/LuaUtil.h"
#include "../marshal/StringMarshal.h"
#include "../marshal/ArrayMarshal.h"
#include "../marshal/StructMarshal.h"
#include "../marshal/TypedMarshal.h"

#include "vm/Class.h"
#include "vm/GenericClass.h"
#include "vm/Image.h"
#include "vm/Object.h"
#include "vm/Reflection.h"
#include "vm/Runtime.h"

namespace zlua
{

static bool TryPushXLuaCompatObject(lua_State* L, Il2CppObject* obj)
{
    if (MetadataUtil::IsXLuaBaseObject(obj))
    {
        int32_t luaRef = MetadataUtil::GetXLuaBaseLuaReference(obj);
        if (luaRef > 0)
            lua_rawgeti(L, LUA_REGISTRYINDEX, luaRef);
        else
            lua_pushnil(L);
        return true;
    }

    int32_t proxyRef = -1;
    if (MetadataUtil::TryGetXLuaTableProxyRef(obj, &proxyRef))
    {
        if (proxyRef > 0)
            lua_rawgeti(L, LUA_REGISTRYINDEX, proxyRef);
        else
            lua_pushnil(L);
        return true;
    }

    // XLua.RawObject (XLua.Cast.*) stays as a ByObj userdata in Lua and unwraps on Lua->C# Pop.
    return false;
}

void ObjectMarshal::Push(lua_State* L, Il2CppObject* obj, const MarshalMetaInfo* meta)
{
    if (obj == nullptr)
    {
        lua_pushnil(L);
        return;
    }
    if (TryPushXLuaCompatObject(L, obj))
        return;
    IL2CPP_ASSERT(meta != nullptr);
    /* ActualTypeUserData: ByObj with viewKlass = runtime actual type (string stays ByObj). */
    if (meta->marshalType == LuaMarshalType::ActualTypeUserData)
    {
        ObjectRegistry::Push(L, obj, obj->klass, LUA_NOREF);
        return;
    }
    Il2CppClass* viewKlass = meta->typeKlass;
    IL2CPP_ASSERT(viewKlass != nullptr);
    /* Declared-type facade only; never switch to runtime klass for Default / UserData. */
    int metatableRefIndex = MarshalMeta::EnsureByObjMetatableRef(L, meta);
    ObjectRegistry::Push(L, obj, viewKlass, metatableRefIndex);
}

void ObjectMarshal::Push(lua_State* L, Il2CppObject* obj, Il2CppClass* viewKlass)
{
    if (obj == nullptr)
    {
        lua_pushnil(L);
        return;
    }
    if (TryPushXLuaCompatObject(L, obj))
        return;
    IL2CPP_ASSERT(viewKlass != nullptr);
    ObjectRegistry::Push(L, obj, viewKlass, LUA_NOREF);
}

void ObjectMarshal::Push(lua_State* L, Il2CppObject* obj)
{
    if (obj == nullptr)
    {
        lua_pushnil(L);
        return;
    }
    if (TryPushXLuaCompatObject(L, obj))
        return;
    /* No MarshalMeta: facade is the instance runtime class (ctors / zlua helpers). */
    ObjectRegistry::Push(L, obj, obj->klass, LUA_NOREF);
}

static bool IsGenericListOrDictionaryClass(Il2CppClass* klass)
{
    if (klass == nullptr || il2cpp::vm::Class::IsAbstract(klass))
        return false;
    // Inflated classes acquire their interface offsets during vtable setup.
    il2cpp::vm::Class::Init(klass);
    const MethodInfo* defaultCtor = MetadataUtil::FindMethod(klass, ".ctor", 0, false);
    if (defaultCtor == nullptr || !MetadataUtil::IsPublicMethod(defaultCtor))
        return false;
    static Il2CppClass* const dictionaryDefinition = il2cpp::vm::Class::FromName(il2cpp::vm::Image::GetCorlib(), "System.Collections.Generic", "IDictionary`2");
    static Il2CppClass* const dictionary = il2cpp::vm::Class::FromName(il2cpp::vm::Image::GetCorlib(), "System.Collections", "IDictionary");
    static Il2CppClass* const list = il2cpp::vm::Class::FromName(il2cpp::vm::Image::GetCorlib(), "System.Collections", "IList");
    for (Il2CppClass* current = klass; current != nullptr; current = current->parent)
    {
        for (uint16_t i = 0; i < current->interface_offsets_count; ++i)
        {
            Il2CppClass* iface = current->interfaceOffsets[i].interfaceType;
            if (iface->generic_class == nullptr)
                continue;
            Il2CppClass* definition = il2cpp::vm::GenericClass::GetTypeDefinition(iface->generic_class);
            if ((definition == dictionaryDefinition && dictionary != nullptr && il2cpp::vm::Class::IsAssignableFrom(dictionary, klass))
                || (definition == il2cpp_defaults.generic_ilist_class && list != nullptr && il2cpp::vm::Class::IsAssignableFrom(list, klass)))
                return true;
        }
    }
    return false;
}

static Il2CppObject* CastLuaTableManaged(lua_State* L, int objIndex, Il2CppClass* targetKlass)
{
    const int luaRef = LuaUtil::ToLuaRef(L, objIndex);
    Il2CppObject* tblObj = nullptr;
    try
    {
        tblObj = MetadataUtil::CreateXLuaTable(luaRef);
    }
    catch (...)
    {
        if (luaRef > 0)
            luaL_unref(L, LUA_REGISTRYINDEX, luaRef);
        throw;
    }
    if (tblObj == nullptr)
    {
        if (luaRef > 0)
            luaL_unref(L, LUA_REGISTRYINDEX, luaRef);
        return nullptr;
    }

    static const MethodInfo* s_castToTypeMethod = nullptr;
    static const MethodInfo* s_disposeMethod = nullptr;
    if (s_castToTypeMethod == nullptr)
        s_castToTypeMethod = MetadataUtil::FindMethod(MetadataUtil::GetXLuaTableClass(), "CastToType", 1, false);
    if (s_disposeMethod == nullptr)
        s_disposeMethod = MetadataUtil::FindMethod(MetadataUtil::GetXLuaBaseClass(), "Dispose", 0, false);

    Il2CppObject* castRes = nullptr;
    Il2CppException* exc = nullptr;
    if (s_castToTypeMethod != nullptr)
    {
        Il2CppReflectionType* rt = il2cpp::vm::Reflection::GetTypeObject(&targetKlass->byval_arg);
        void* params[1] = { rt };
        castRes = il2cpp::vm::Runtime::Invoke(s_castToTypeMethod, tblObj, params, &exc);
    }
    if (s_disposeMethod != nullptr)
    {
        Il2CppException* dispExc = nullptr;
        il2cpp::vm::Runtime::Invoke(s_disposeMethod, tblObj, nullptr, &dispExc);
    }
    if (exc != nullptr)
        LuaException::Throw(exc);
    return castRes;
}

static Il2CppObject* UnwrapRawObjectIfNeeded(Il2CppObject* obj, Il2CppClass* klass)
{
    if (obj == nullptr || !MetadataUtil::IsXLuaRawObject(obj))
        return obj;
    // Keep RawObject wrapper only if caller explicitly asked for XLua.RawObject (or subclass),
    // otherwise unwrap its Target (including when declared type is System.Object or boxed primitive/type).
    if (klass != il2cpp_defaults.object_class && MetadataUtil::GetXLuaRawObjectClass() != nullptr
        && il2cpp::vm::Class::IsAssignableFrom(MetadataUtil::GetXLuaRawObjectClass(), klass))
    {
        return obj;
    }
    return MetadataUtil::UnwrapXLuaRawObject(obj);
}

Il2CppObject* ObjectMarshal::Pop(lua_State* L, int objIndex, Il2CppClass* klass)
{
    const int type = lua_type(L, objIndex);
    // Ultra-fast path for the 99% case: validated ByObj full userdata matching declared class.
    if (ZLUA_LIKELY(type == LUA_TUSERDATA))
    {
        ZLuaObjectUserData* fastUd = ObjectRegistry::TryGetUserData(L, objIndex);
        if (ZLUA_LIKELY(fastUd != nullptr))
        {
            Il2CppObject* obj = fastUd->obj;
            if (ZLUA_LIKELY(obj != nullptr && obj->klass == klass && !MetadataUtil::IsXLuaRawObject(obj)))
            {
                return obj;
            }
            if (ZLUA_LIKELY(klass != MetadataUtil::GetXLuaUserDataClass() && klass != MetadataUtil::GetXLuaBaseClass()))
            {
                obj = UnwrapRawObjectIfNeeded(obj, klass);
                if (obj == nullptr || il2cpp::vm::Class::IsAssignableFrom(klass, obj->klass))
                    return obj;
                LuaException::ThrowFormat("zlua argument mismatch: object is not of type: %s.%s", klass->namespaze, klass->name);
            }
        }
    }

    switch (type)
    {
    case LUA_TNIL:
    {
        return nullptr;
    }
    case LUA_TUSERDATA:
    {
        if (klass == MetadataUtil::GetXLuaUserDataClass() || klass == MetadataUtil::GetXLuaBaseClass())
        {
            int luaRef = LuaUtil::ToLuaRef(L, objIndex);
            try
            {
                Il2CppObject* wrapper = MetadataUtil::CreateXLuaUserData(luaRef);
                if (wrapper == nullptr)
                    luaL_unref(L, LUA_REGISTRYINDEX, luaRef);
                return wrapper;
            }
            catch (...)
            {
                luaL_unref(L, LUA_REGISTRYINDEX, luaRef);
                throw;
            }
        }

        ByValUserDataHeader* byVal = StructMarshal::GetByValHeader(L, objIndex);
        if (byVal != nullptr)
        {
            if (!il2cpp::vm::Class::IsAssignableFrom(klass, byVal->klass))
            {
                LuaException::ThrowFormat("zlua argument mismatch: struct %s.%s is not assignable to %s.%s",
                                          byVal->klass->namespaze, byVal->klass->name, klass->namespaze, klass->name);
            }
            return il2cpp::vm::Object::Box(byVal->klass, byVal->Payload());
        }
#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
        {
            void* rawKlass = nullptr;
            float f[3];
            if (zlua_try_read_zvec_any(L, objIndex, &rawKlass, f, nullptr))
            {
                Il2CppClass* vKlass = static_cast<Il2CppClass*>(rawKlass);
                if (!il2cpp::vm::Class::IsAssignableFrom(klass, vKlass))
                {
                    LuaException::ThrowFormat("zlua argument mismatch: struct %s.%s is not assignable to %s.%s",
                                              vKlass->namespaze, vKlass->name, klass->namespaze, klass->name);
                }
                return il2cpp::vm::Object::Box(vKlass, f);
            }
        }
#endif

        Il2CppObject* obj = UnwrapRawObjectIfNeeded(ObjectRegistry::Pop(L, objIndex), klass);
        if (obj != nullptr && !il2cpp::vm::Class::IsAssignableFrom(klass, obj->klass))
        {
            LuaException::ThrowFormat("zlua argument mismatch: object is not of type: %s.%s", klass->namespaze, klass->name);
        }
        return obj;
    }
    case LUA_TFUNCTION:
    {
        if (MetadataUtil::IsDelegateClass(klass))
        {
            return (Il2CppObject*)DelegateMarshal::Pop(L, objIndex, klass);
        }
        if (klass == MetadataUtil::GetXLuaFunctionClass() || klass == MetadataUtil::GetXLuaBaseClass() || klass == il2cpp_defaults.object_class)
        {
            int luaRef = LuaUtil::ToLuaRef(L, objIndex);
            try
            {
                Il2CppObject* wrapper = MetadataUtil::CreateXLuaFunction(luaRef);
                if (wrapper == nullptr)
                    luaL_unref(L, LUA_REGISTRYINDEX, luaRef);
                return wrapper;
            }
            catch (...)
            {
                luaL_unref(L, LUA_REGISTRYINDEX, luaRef);
                throw;
            }
        }
        break;
    }
    case LUA_TBOOLEAN:
    {
        Il2CppClass* booleanClass = il2cpp_defaults.boolean_class;
        if (!il2cpp::vm::Class::IsAssignableFrom(klass, booleanClass))
        {
            LuaException::ThrowFormat("zlua argument mismatch: boolean value can only be assigned to boolean type");
        }
        bool value = lua_toboolean(L, objIndex);
        return il2cpp::vm::Object::Box(booleanClass, &value);
    }
    case LUA_TNUMBER:
    {
        if (lua_isinteger(L, objIndex))
        {
            int64_t wide = zlua_to_int64(L, objIndex);
            if (wide >= (int64_t)INT32_MIN && wide <= (int64_t)INT32_MAX)
            {
                Il2CppClass* numberClass = il2cpp_defaults.int32_class;
                if (!il2cpp::vm::Class::IsAssignableFrom(klass, numberClass))
                {
                    LuaException::ThrowFormat("zlua argument mismatch: number value can only be assigned to int32 type");
                }
                int32_t value = (int32_t)wide;
                return il2cpp::vm::Object::Box(numberClass, &value);
            }

            Il2CppClass* numberClass = il2cpp_defaults.int64_class;
            if (!il2cpp::vm::Class::IsAssignableFrom(klass, numberClass))
            {
                LuaException::ThrowFormat("zlua argument mismatch: integer out of int32 range requires int64-compatible target");
            }
            return il2cpp::vm::Object::Box(numberClass, &wide);
        }
        else
        {
            double doubleValue = lua_tonumber(L, objIndex);
            Il2CppClass* numberClass = il2cpp_defaults.double_class;
            if (!il2cpp::vm::Class::IsAssignableFrom(klass, numberClass))
            {
                LuaException::ThrowFormat("zlua argument mismatch: number value can only be assigned to double type");
            }
            return il2cpp::vm::Object::Box(numberClass, &doubleValue);
        }
    }
    case LUA_TSTRING:
    {
        if (klass == MetadataUtil::GetByteArrayClass())
        {
            return (Il2CppObject*)ArrayMarshal::PopFromBytes(L, objIndex, klass);
        }
        Il2CppClass* stringClass = il2cpp_defaults.string_class;
        if (!il2cpp::vm::Class::IsAssignableFrom(klass, stringClass))
        {
            LuaException::ThrowFormat("zlua argument mismatch: string value can only be assigned to string type");
        }
        return (Il2CppObject*)StringMarshal::Pop(L, objIndex);
    }
    case LUA_TTABLE:
    {
        if (klass == MetadataUtil::GetXLuaTableClass() || klass == MetadataUtil::GetXLuaBaseClass() || klass == il2cpp_defaults.object_class)
        {
            int luaRef = LuaUtil::ToLuaRef(L, objIndex);
            try
            {
                Il2CppObject* wrapper = MetadataUtil::CreateXLuaTable(luaRef);
                if (wrapper == nullptr)
                    luaL_unref(L, LUA_REGISTRYINDEX, luaRef);
                return wrapper;
            }
            catch (...)
            {
                luaL_unref(L, LUA_REGISTRYINDEX, luaRef);
                throw;
            }
        }
        if (klass->rank != 0)
        {
            return (Il2CppObject*)ArrayMarshal::PopFromTable(L, objIndex, klass);
        }
        if (IsGenericListOrDictionaryClass(klass) || il2cpp::vm::Class::IsInterface(klass))
        {
            Il2CppObject* castObj = CastLuaTableManaged(L, objIndex, klass);
            if (castObj != nullptr)
                return castObj;
        }
        if (!il2cpp::vm::Class::IsAbstract(klass) && !il2cpp::vm::Class::IsInterface(klass) && !MetadataUtil::IsValueTypeClass(klass))
        {
            const MethodInfo* defaultCtor = MetadataUtil::FindMethod(klass, ".ctor", 0, false);
            if (defaultCtor != nullptr && MetadataUtil::IsPublicMethod(defaultCtor))
            {
                Il2CppObject* obj = il2cpp::vm::Object::New(klass);
                Il2CppException* exc = nullptr;
                il2cpp::vm::Runtime::Invoke(defaultCtor, obj, nullptr, &exc);
                if (exc != nullptr)
                    LuaException::Throw(exc);
                StructMarshal::PopulateObjectFromLuaTable(L, objIndex, obj);
                return obj;
            }
        }
        LuaException::ThrowFormat("zlua argument mismatch: table value cannot be assigned to type: %s.%s", klass->namespaze, klass->name);
        return nullptr;
    }
    default:
        break;
    }
    LuaException::ThrowFormat("zlua argument mismatch: unsupported object type: %s", lua_typename(L, type));
    return nullptr;
}
} // namespace zlua
