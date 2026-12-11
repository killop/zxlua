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

#include <cstring>
#include <vector>

#include "ObjectRegistry.h"
#include "StructMarshal.h"

#include "../LuaConsts.h"
#include "../mt/MetaTableCache.h"
#include "../mt/TypeRegistry.h"
#include "../utils/LuaException.h"
#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE
#include "lua/zlua_ic.h"
#endif

#include "gc/GarbageCollector.h"
#include "utils/Memory.h"
#include "vm/Class.h"

#include <unordered_map>

namespace zlua
{

static const uint32_t kInvalidSlotIndex = UINT32_MAX;
static int s_objectCacheRef = LUA_NOREF;

struct ObjectViewKey
{
    Il2CppObject* obj;
    Il2CppClass* viewKlass;
};

struct ObjectViewKeyHash
{
    size_t operator()(const ObjectViewKey& key) const
    {
        size_t h = reinterpret_cast<size_t>(key.obj);
        h ^= reinterpret_cast<size_t>(key.viewKlass) + 0x9e3779b9u + (h << 6) + (h >> 2);
        return h;
    }
};

struct ObjectViewKeyEqual
{
    bool operator()(const ObjectViewKey& lhs, const ObjectViewKey& rhs) const
    {
        return lhs.obj == rhs.obj && lhs.viewKlass == rhs.viewKlass;
    }
};

/* C++ map: (obj, view) -> int key in a single weak-values Lua table (no nested tables). */
static std::unordered_map<ObjectViewKey, int, ObjectViewKeyHash, ObjectViewKeyEqual> s_objectViewRefs;

class ObjectSlotRegistry
{
public:
    uint32_t RegisterObject(Il2CppObject* obj)
    {
        const uint32_t slotIndex = AllocateSlot();
        if (slotIndex == kInvalidSlotIndex)
            return kInvalidSlotIndex;

        _registeredObjects[slotIndex] = obj;
        return slotIndex;
    }

    void UnregisterObject(uint32_t slotIndex)
    {
        if (slotIndex >= (uint32_t)_nextSlotIndex)
            return;

        _registeredObjects[slotIndex] = nullptr;
        _freeSlots.push_back(slotIndex);
    }

    Il2CppObject* GetObject(uint32_t slotIndex) const
    {
        if (slotIndex >= (uint32_t)_nextSlotIndex)
            return nullptr;
        return _registeredObjects[slotIndex];
    }

    void Clear()
    {
        if (_registeredObjects != nullptr)
        {
            il2cpp::gc::GarbageCollector::UnregisterRoot((char*)_registeredObjects);
            ZLuaIl2CppFree(_registeredObjects);
            _registeredObjects = nullptr;
        }
        _capacity = 0;
        _nextSlotIndex = 0;
        _freeSlots.clear();
    }

private:
    // Larger initial capacity reduces RegisterRoot/UnregisterRoot churn on grow.
    static constexpr int32_t kInitialCapacity = 4096;

    Il2CppObject** _registeredObjects = nullptr;
    int32_t _capacity = 0;
    int32_t _nextSlotIndex = 0;
    std::vector<uint32_t> _freeSlots;

    uint32_t AllocateSlot()
    {
        if (!_freeSlots.empty())
        {
            const uint32_t slotIndex = _freeSlots.back();
            _freeSlots.pop_back();
            return slotIndex;
        }

        if (_nextSlotIndex >= _capacity)
            EnsureCapacity(_nextSlotIndex + 1);

        if (_nextSlotIndex >= _capacity)
            return kInvalidSlotIndex;

        return (uint32_t)_nextSlotIndex++;
    }

    void EnsureCapacity(int32_t minCapacity)
    {
        if (minCapacity <= _capacity)
            return;

        int32_t newCapacity = _capacity == 0 ? kInitialCapacity : _capacity;
        while (newCapacity < minCapacity)
            newCapacity *= 2;

        Il2CppObject** newObjects = (Il2CppObject**)ZLuaIl2CppCalloc((size_t)newCapacity, sizeof(Il2CppObject*));
        if (newObjects == nullptr)
            return;

        Il2CppObject** oldObjects = _registeredObjects;
        if (oldObjects != nullptr)
            std::memcpy(newObjects, oldObjects, (size_t)_capacity * sizeof(Il2CppObject*));

        _registeredObjects = newObjects;
        _capacity = newCapacity;

        il2cpp::gc::GarbageCollector::RegisterRoot((char*)_registeredObjects, (size_t)_capacity * sizeof(Il2CppObject*));

        if (oldObjects != nullptr)
        {
            il2cpp::gc::GarbageCollector::UnregisterRoot((char*)oldObjects);
            ZLuaIl2CppFree(oldObjects);
        }
    }
};

static ObjectSlotRegistry s_objectSlots;

static std::vector<int> s_freeCacheIds;
static int s_nextCacheId = 1;

static int AllocCacheId()
{
    if (!s_freeCacheIds.empty())
    {
        int id = s_freeCacheIds.back();
        s_freeCacheIds.pop_back();
        return id;
    }
    return s_nextCacheId++;
}

static void FreeCacheId(lua_State* L, int cacheKey)
{
    if (cacheKey <= 0)
        return;
    if (L != nullptr && s_objectCacheRef != LUA_NOREF)
    {
        lua_rawgeti(L, LUA_REGISTRYINDEX, s_objectCacheRef);
        lua_pushnil(L);
        lua_rawseti(L, -2, cacheKey);
        lua_pop(L, 1);
    }
    s_freeCacheIds.push_back(cacheKey);
}

void ObjectRegistry::Initialize(lua_State* L)
{
    IL2CPP_ASSERT(s_objectCacheRef == LUA_NOREF);
    IL2CPP_ASSERT(s_objectViewRefs.empty());
    /* Slots must be empty (Shutdown clears them); never leave a previous state's GC root. */
    s_objectSlots.Clear();
    s_freeCacheIds.clear();
    s_nextCacheId = 1;

    /* Single weak-values table; C++ manages integer keys to avoid luaL_ref freelist corruption on weak holes. */
    lua_newtable(L);
    lua_newtable(L);
    lua_pushstring(L, LuaConsts::WeakModeValue);
    lua_setfield(L, -2, LuaConsts::MetaMode);
    lua_setmetatable(L, -2);
    s_objectCacheRef = luaL_ref(L, LUA_REGISTRYINDEX);
}

void ObjectRegistry::Shutdown(lua_State* L)
{
    s_objectViewRefs.clear();
    s_freeCacheIds.clear();
    s_nextCacheId = 1;
    s_objectSlots.Clear();
    if (s_objectCacheRef != LUA_NOREF)
    {
        if (L != nullptr)
            luaL_unref(L, LUA_REGISTRYINDEX, s_objectCacheRef);
        s_objectCacheRef = LUA_NOREF;
    }
}

static void RemoveFromObjectCache(lua_State* L, Il2CppObject* obj, Il2CppClass* viewKlass, const ZLuaObjectUserData* expectedUd)
{
    if (obj == nullptr || viewKlass == nullptr)
        return;

    /* A detached cache has no registry entry to update. */
    if (s_objectCacheRef == LUA_NOREF)
        return;

    ObjectViewKey key{obj, viewKlass};
    auto it = s_objectViewRefs.find(key);
    if (it == s_objectViewRefs.end())
        return;

    const int cacheKey = it->second;
    if (expectedUd != nullptr)
    {
        lua_rawgeti(L, LUA_REGISTRYINDEX, s_objectCacheRef);
        lua_rawgeti(L, -1, cacheKey);
        const void* cachedPtr = lua_type(L, -1) == LUA_TUSERDATA ? lua_touserdata(L, -1) : nullptr;
        lua_pop(L, 2);
        // If a newer userdata replaced this (obj, viewKlass) entry before __gc ran, leave the live entry intact.
        if (cachedPtr != nullptr && cachedPtr != expectedUd)
            return;
    }

    s_objectViewRefs.erase(it);
    FreeCacheId(L, cacheKey);
}

static bool TryPushCachedObject(lua_State* L, Il2CppObject* obj, Il2CppClass* viewKlass)
{
    IL2CPP_ASSERT(s_objectCacheRef != LUA_NOREF);
    IL2CPP_ASSERT(viewKlass != nullptr);

    ObjectViewKey key{obj, viewKlass};
    auto it = s_objectViewRefs.find(key);
    if (it == s_objectViewRefs.end())
        return false;

    const int cacheKey = it->second;
    lua_rawgeti(L, LUA_REGISTRYINDEX, s_objectCacheRef);
    lua_rawgeti(L, -1, cacheKey);
    lua_remove(L, -2); /* drop weak table */

    ZLuaObjectUserData* ud = ObjectRegistry::TryGetUserData(L, -1);
    if (ud == nullptr || ud->obj != obj || ud->viewKlass != viewKlass || ud->slotIndex == kInvalidSlotIndex)
    {
        lua_pop(L, 1);
        s_objectViewRefs.erase(it);
        FreeCacheId(L, cacheKey);
        return false;
    }

    return true;
}

static void AddToObjectCache(lua_State* L, Il2CppObject* obj, Il2CppClass* viewKlass, int userdataIndex)
{
    IL2CPP_ASSERT(s_objectCacheRef != LUA_NOREF);
    IL2CPP_ASSERT(viewKlass != nullptr);

    const int absUserdataIndex = lua_absindex(L, userdataIndex);
    ObjectViewKey key{obj, viewKlass};

    auto existing = s_objectViewRefs.find(key);
    int cacheKey;
    if (existing != s_objectViewRefs.end())
    {
        cacheKey = existing->second;
    }
    else
    {
        cacheKey = AllocCacheId();
        s_objectViewRefs.insert({key, cacheKey});
    }

    lua_rawgeti(L, LUA_REGISTRYINDEX, s_objectCacheRef);
    lua_pushvalue(L, absUserdataIndex);
    lua_rawseti(L, -2, cacheKey);
    lua_pop(L, 1); /* weak table */
}

static bool AttachObjectMetatable(lua_State* L, Il2CppClass* viewKlass, int metatableRefIndex)
{
    if (metatableRefIndex != LUA_NOREF)
    {
        lua_rawgeti(L, LUA_REGISTRYINDEX, metatableRefIndex);
    }
    else
    {
        MetaTableCache::PushByObjMetatable(L, viewKlass);
    }

    if (!lua_istable(L, -1))
    {
        lua_pop(L, 1);
        return false;
    }

    lua_setmetatable(L, -2);
    return true;
}

void ObjectRegistry::Push(lua_State* L, Il2CppObject* obj, Il2CppClass* viewKlass, int metatableRefIndex)
{
    if (obj == nullptr)
    {
        lua_pushnil(L);
        return;
    }

    IL2CPP_ASSERT(viewKlass != nullptr);
    if (viewKlass->nullabletype && viewKlass->element_class != nullptr)
        viewKlass = viewKlass->element_class;

    if (TryPushCachedObject(L, obj, viewKlass))
        return;

    ZLuaObjectUserData* ud = (ZLuaObjectUserData*)LuaNewUserData(L, sizeof(ZLuaObjectUserData));
    ud->header.Init(UserDataKind::ByObj);
    ud->slotIndex = kInvalidSlotIndex;
    ud->obj = nullptr;
    ud->viewKlass = viewKlass;

    // Attach metatable (with __gc) BEFORE registering GC root so a throw here never leaks a slot.
    if (!AttachObjectMetatable(L, viewKlass, metatableRefIndex))
    {
        lua_pop(L, 1);
        LuaException::ThrowFormat("zlua internal error: failed to attach ByObj metatable for %s.%s", viewKlass->namespaze, viewKlass->name);
    }

    const uint32_t slotIndex = s_objectSlots.RegisterObject(obj);
    if (slotIndex == kInvalidSlotIndex)
    {
        LuaException::Throw("zlua internal error: failed to register managed object");
    }

    ud->slotIndex = slotIndex;
    ud->obj = obj;
    AddToObjectCache(L, obj, viewKlass, -1);
}

Il2CppObject* ObjectRegistry::Pop(lua_State* L, int idx)
{
    if (lua_isnil(L, idx))
        return nullptr;
    ZLuaObjectUserData* ud = TryGetUserData(L, idx);
    if (ud == nullptr)
    {
        LuaException::Throw("zlua argument mismatch: expected by-obj userdata");
    }
    return ud->obj;
}

bool ObjectRegistry::CastInPlace(lua_State* L, int idx, Il2CppClass* targetKlass)
{
    if (targetKlass == nullptr)
        return false;

    if (targetKlass->nullabletype)
        return false;

    ZLuaObjectUserData* ud = TryGetUserData(L, idx);
    if (ud == nullptr || ud->obj == nullptr || ud->slotIndex == kInvalidSlotIndex)
        return false;

    if (!il2cpp::vm::Class::IsAssignableFrom(targetKlass, ud->obj->klass))
        return false;

    if (ud->viewKlass != targetKlass)
    {
        const int absIdx = lua_absindex(L, idx);
        Il2CppClass* oldView = ud->viewKlass;
        // Attach new metatable FIRST so an error never leaves viewKlass out of sync with its metatable.
        lua_pushvalue(L, absIdx);
        const bool attached = AttachObjectMetatable(L, targetKlass, LUA_NOREF);
        lua_pop(L, 1);
        if (!attached)
            return false;

        RemoveFromObjectCache(L, ud->obj, oldView, ud);
        ud->viewKlass = targetKlass;
        AddToObjectCache(L, ud->obj, targetKlass, absIdx);
    }

    return true;
}

void ObjectRegistry::ReleaseObject(lua_State* L, int idx)
{
    ZLuaObjectUserData* ud = TryGetUserData(L, idx);
    if (ud == nullptr || ud->slotIndex == kInvalidSlotIndex)
        return;

    Il2CppObject* obj = ud->obj;
    Il2CppClass* viewKlass = ud->viewKlass;
    s_objectSlots.UnregisterObject(ud->slotIndex);
    ud->slotIndex = kInvalidSlotIndex;
    ud->obj = nullptr;
    RemoveFromObjectCache(L, obj, viewKlass, ud);
#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE
    zlua_ic_invalidate_all(L);
#endif
}

int ObjectRegistry::OnReleaseObjectUserData(lua_State* L)
{
    ZLuaObjectUserData* ud = TryGetUserData(L, 1);
    if (ud == nullptr || ud->slotIndex == kInvalidSlotIndex)
        return 0;

    Il2CppObject* obj = ud->obj;
    Il2CppClass* viewKlass = ud->viewKlass;
    s_objectSlots.UnregisterObject(ud->slotIndex);
    ud->slotIndex = kInvalidSlotIndex;
    ud->obj = nullptr;
    RemoveFromObjectCache(L, obj, viewKlass, ud);
#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE
    if (L != nullptr)
        zlua_ic_invalidate_if_in_jit(L);
#endif
    return 0;
}
} // namespace zlua
