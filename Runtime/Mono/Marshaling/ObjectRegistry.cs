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

using System;
using System.Collections.Generic;
using ZLua.Utils;

namespace ZLua.Marshaling
{
    /// <summary>
    /// (obj, viewType) weak cache + slot strong refs. Mirrors Il2Cpp <c>ObjectRegistry</c>.
    /// </summary>
    internal static class ObjectRegistry
    {
        private const uint InvalidSlotIndex = uint.MaxValue;

        private readonly struct CacheEntry
        {
            public readonly int CacheKey;
            public readonly long CacheToken;

            public CacheEntry(int cacheKey, long cacheToken)
            {
                CacheKey = cacheKey;
                CacheToken = cacheToken;
            }
        }

        private static int s_objectCacheRef = LuaConsts.LuaNoRef;
        private static readonly Dictionary<ObjectViewKey, CacheEntry> s_objectViewRefs = new Dictionary<ObjectViewKey, CacheEntry>();
        // Manage weak-table integer keys in C# instead of luaL_ref/luaL_unref on a __mode="v" table
        // (luaL_ref stores freelist links inside the weak table itself and corrupts when GC clears entries).
        private static readonly Stack<int> s_freeCacheKeys = new Stack<int>();
        private static int s_nextCacheKey = 1;
        private static long s_nextCacheToken = 1;
        private static readonly ObjectSlotRegistry s_objectSlots = new ObjectSlotRegistry();
        private static readonly LuaCSFunction s_onRelease = OnReleaseObjectUserData;

        private readonly struct ObjectViewKey : IEquatable<ObjectViewKey>
        {
            public readonly object Obj;
            public readonly Type ViewType;

            public ObjectViewKey(object obj, Type viewType)
            {
                Obj = obj;
                ViewType = viewType;
            }

            public bool Equals(ObjectViewKey other) =>
                ReferenceEquals(Obj, other.Obj) && ViewType == other.ViewType;

            public override bool Equals(object obj) => obj is ObjectViewKey other && Equals(other);

            public override int GetHashCode()
            {
                unchecked
                {
                    int h = RuntimeHelpersHash(Obj);
                    h = (h * 397) ^ (ViewType != null ? ViewType.GetHashCode() : 0);
                    return h;
                }
            }

            private static int RuntimeHelpersHash(object obj) =>
                System.Runtime.CompilerServices.RuntimeHelpers.GetHashCode(obj);
        }

        private sealed class ObjectSlotRegistry
        {
            private const int InitialCapacity = 1024;
            private ObjectSlot[] _slots = Array.Empty<ObjectSlot>();
            private int _nextSlotIndex;
            private readonly Stack<uint> _freeSlots = new Stack<uint>();

            public uint Register(object obj, Type viewType)
            {
                uint slotIndex = AllocateSlot();
                _slots[slotIndex] = new ObjectSlot { Obj = obj, ViewType = viewType, CacheKey = 0, CacheToken = 0 };
                return slotIndex;
            }

            public void SetCacheEntry(uint slotIndex, int cacheKey, long cacheToken)
            {
                if (slotIndex < (uint)_nextSlotIndex)
                {
                    _slots[slotIndex].CacheKey = cacheKey;
                    _slots[slotIndex].CacheToken = cacheToken;
                }
            }

            public void Unregister(uint slotIndex)
            {
                if (slotIndex >= (uint)_nextSlotIndex)
                {
                    return;
                }

                _slots[slotIndex] = default;
                _freeSlots.Push(slotIndex);
            }

            public void UpdateViewType(uint slotIndex, Type viewType)
            {
                if (slotIndex < (uint)_nextSlotIndex)
                {
                    _slots[slotIndex].ViewType = viewType;
                }
            }

            public ObjectSlot Get(uint slotIndex)
            {
                if (slotIndex >= (uint)_nextSlotIndex)
                {
                    return default;
                }

                return _slots[slotIndex];
            }

            public void Clear()
            {
                Array.Clear(_slots, 0, _nextSlotIndex);
                _nextSlotIndex = 0;
                _freeSlots.Clear();
            }

            private uint AllocateSlot()
            {
                if (_freeSlots.Count > 0)
                {
                    return _freeSlots.Pop();
                }

                if (_nextSlotIndex >= _slots.Length)
                {
                    EnsureCapacity(_nextSlotIndex + 1);
                }

                return (uint)_nextSlotIndex++;
            }

            private void EnsureCapacity(int minCapacity)
            {
                if (minCapacity <= _slots.Length)
                {
                    return;
                }

                int newCapacity = _slots.Length == 0 ? InitialCapacity : _slots.Length;
                while (newCapacity < minCapacity)
                {
                    newCapacity *= 2;
                }

                Array.Resize(ref _slots, newCapacity);
            }
        }

        private struct ObjectSlot
        {
            public object Obj;
            public Type ViewType;
            public int CacheKey;
            public long CacheToken;
        }

        internal static void Initialize(IntPtr L)
        {
            if (s_objectCacheRef != LuaConsts.LuaNoRef)
            {
                return;
            }

            s_freeCacheKeys.Clear();
            s_nextCacheKey = 1;
            LuaDll.lua_createtable(L, 0, 0);
            LuaDll.lua_createtable(L, 0, 1);
            LuaDll.lua_pushstring(L, LuaConsts.WeakModeValue);
            LuaDll.lua_setfield(L, -2, LuaConsts.MetaMode);
            LuaDll.lua_setmetatable(L, -2);
            s_objectCacheRef = LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex);
        }

        internal static void Shutdown(IntPtr L)
        {
            s_objectViewRefs.Clear();
            s_freeCacheKeys.Clear();
            s_nextCacheKey = 1;
            s_objectSlots.Clear();
            PrimitiveMarshal.ResetBoxedNumericCaches();
            if (s_objectCacheRef != LuaConsts.LuaNoRef)
            {
                if (L != IntPtr.Zero)
                {
                    LuaDll.luaL_unref(L, LuaConsts.LuaRegistryIndex, s_objectCacheRef);
                }

                s_objectCacheRef = LuaConsts.LuaNoRef;
            }
        }

        internal static void Push(IntPtr L, object obj, Type viewType, int metatableRefIndex)
        {
            if (obj == null)
            {
                LuaDll.lua_pushnil(L);
                return;
            }

            if (viewType == null)
            {
                LuaCallbackBoundary.Throw("zlua internal error: viewType is null");
            }

            if (TryPushCachedObject(L, obj, viewType))
            {
                return;
            }

            uint slotIndex;
            unsafe
            {
                IntPtr udPtr = LuaDll.lua_newuserdatauv(L, (UIntPtr)sizeof(ZLuaObjectUserData), 0);
                ZLuaObjectUserData* ud = (ZLuaObjectUserData*)udPtr;
                ud->Header.Init(UserDataKind.ByObj);
                ud->SlotIndex = InvalidSlotIndex;

                // Attach metatable BEFORE registering strong slot so exceptions never leak a GC root.
                AttachObjectMetatable(L, viewType, metatableRefIndex);
                slotIndex = s_objectSlots.Register(obj, viewType);
                ud->SlotIndex = slotIndex;
            }

            AddToObjectCache(L, obj, viewType, -1, slotIndex);
        }

        internal static object Pop(IntPtr L, int idx)
        {
            if (LuaDll.lua_isnil(L, idx))
            {
                return null;
            }

            if (!TryGetObject(L, idx, out object obj))
            {
                LuaCallbackBoundary.Throw("zlua argument mismatch: expected by-obj userdata");
            }

            return obj;
        }

        /// <summary>
        /// Soft peek for ByObj userdata; returns false for nil / non-ByObj (no throw).
        /// </summary>
        internal static bool TryGetObject(IntPtr L, int idx, out object obj)
        {
            obj = null;
            LuaDataType luaType = LuaDll.lua_type(L, idx);
            if (luaType == LuaDataType.Nil)
            {
                return true;
            }

            if (luaType != LuaDataType.UserData)
            {
                return false;
            }

            unsafe
            {
                if ((ulong)LuaDll.lua_rawlen(L, idx) < (ulong)sizeof(ZLuaObjectUserData))
                {
                    return false;
                }

                ZLuaObjectUserData* ud = (ZLuaObjectUserData*)LuaDll.lua_touserdata(L, idx);
                if (ud == null || !ud->Header.IsByObj || ud->SlotIndex == InvalidSlotIndex)
                {
                    return false;
                }

                obj = s_objectSlots.Get(ud->SlotIndex).Obj;
                return true;
            }
        }

        internal static object PopThis(IntPtr L, int idx)
        {
            if (LuaDll.lua_type(L, idx) != LuaDataType.UserData)
            {
                LuaCallbackBoundary.Throw("zlua argument mismatch: invalid 'this' object (did you use '.' instead of ':'?)");
            }

            unsafe
            {
                if ((ulong)LuaDll.lua_rawlen(L, idx) < (ulong)sizeof(ZLuaObjectUserData))
                {
                    LuaCallbackBoundary.Throw("zlua argument mismatch: invalid or foreign 'this' userdata");
                }

                ZLuaObjectUserData* ud = (ZLuaObjectUserData*)LuaDll.lua_touserdata(L, idx);
                if (ud == null || !ud->Header.IsByObj || ud->SlotIndex == InvalidSlotIndex)
                {
                    LuaCallbackBoundary.Throw("zlua argument mismatch: invalid or released 'this' userdata");
                }

                object obj = s_objectSlots.Get(ud->SlotIndex).Obj;
                if (obj == null)
                {
                    LuaCallbackBoundary.Throw("zlua argument mismatch: 'this' object is null or disposed");
                }

                return obj;
            }
        }

        internal static Type GetViewType(IntPtr L, int idx)
        {
            if (LuaDll.lua_type(L, idx) != LuaDataType.UserData)
            {
                return null;
            }

            unsafe
            {
                if ((ulong)LuaDll.lua_rawlen(L, idx) < (ulong)sizeof(ZLuaObjectUserData))
                {
                    return null;
                }

                ZLuaObjectUserData* ud = (ZLuaObjectUserData*)LuaDll.lua_touserdata(L, idx);
                if (ud == null || !ud->Header.IsByObj || ud->SlotIndex == InvalidSlotIndex)
                {
                    return null;
                }

                return s_objectSlots.Get(ud->SlotIndex).ViewType;
            }
        }

        internal static bool CastInPlace(IntPtr L, int idx, Type targetType)
        {
            if (targetType == null)
            {
                return false;
            }

            if (Nullable.GetUnderlyingType(targetType) != null)
            {
                LuaCallbackBoundary.Throw($"xlua.cast failed: cannot cast in-place to Nullable type {targetType.FullName}");
            }

            int absIdx = LuaDll.lua_absindex(L, idx);
            if (LuaDll.lua_type(L, absIdx) != LuaDataType.UserData)
            {
                return false;
            }

            unsafe
            {
                if ((ulong)LuaDll.lua_rawlen(L, absIdx) < (ulong)sizeof(ZLuaObjectUserData))
                {
                    return false;
                }

                ZLuaObjectUserData* ud = (ZLuaObjectUserData*)LuaDll.lua_touserdata(L, absIdx);
                if (ud == null || !ud->Header.IsByObj || ud->SlotIndex == InvalidSlotIndex)
                {
                    return false;
                }

                uint slotIndex = ud->SlotIndex;
                ObjectSlot slot = s_objectSlots.Get(slotIndex);
                if (slot.Obj == null)
                {
                    return false;
                }

                if (!targetType.IsAssignableFrom(slot.Obj.GetType()))
                {
                    LuaCallbackBoundary.Throw(
                        $"xlua.cast failed: {slot.Obj.GetType().FullName} is not assignable to {targetType.FullName}");
                }

                if (slot.ViewType != targetType)
                {
                    // Attach new metatable FIRST so an error never leaves ViewType out of sync with metatable.
                    LuaDll.lua_pushvalue(L, absIdx);
                    try
                    {
                        AttachObjectMetatable(L, targetType, LuaConsts.LuaNoRef);
                    }
                    finally
                    {
                        LuaDll.lua_pop(L, 1);
                    }

                    RemoveFromObjectCache(L, slot.Obj, slot.ViewType, slot.CacheKey, slot.CacheToken);
                    s_objectSlots.SetCacheEntry(slotIndex, 0, 0);
                    s_objectSlots.UpdateViewType(slotIndex, targetType);
                    if (!s_objectViewRefs.ContainsKey(new ObjectViewKey(slot.Obj, targetType)))
                    {
                        AddToObjectCache(L, slot.Obj, targetType, absIdx, slotIndex);
                    }
                }

                return true;
            }
        }

        internal static void ReleaseObject(IntPtr L, int idx)
        {
            if (LuaDll.lua_type(L, idx) != LuaDataType.UserData)
            {
                return;
            }

            unsafe
            {
                if ((ulong)LuaDll.lua_rawlen(L, idx) < (ulong)sizeof(ZLuaObjectUserData))
                {
                    return;
                }

                ZLuaObjectUserData* ud = (ZLuaObjectUserData*)LuaDll.lua_touserdata(L, idx);
                if (ud == null || !ud->Header.IsByObj || ud->SlotIndex == InvalidSlotIndex)
                {
                    return;
                }

                ObjectSlot slot = s_objectSlots.Get(ud->SlotIndex);
                s_objectSlots.Unregister(ud->SlotIndex);
                ud->SlotIndex = InvalidSlotIndex;
                RemoveFromObjectCache(L, slot.Obj, slot.ViewType, slot.CacheKey, slot.CacheToken);
            }
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int OnReleaseObjectUserData(IntPtr L)
        {
            if (LuaDll.lua_type(L, 1) != LuaDataType.UserData)
            {
                return 0;
            }

            unsafe
            {
                if ((ulong)LuaDll.lua_rawlen(L, 1) < (ulong)sizeof(ZLuaObjectUserData))
                {
                    return 0;
                }

                ZLuaObjectUserData* ud = (ZLuaObjectUserData*)LuaDll.lua_touserdata(L, 1);
                if (ud == null || !ud->Header.IsByObj || ud->SlotIndex == InvalidSlotIndex)
                {
                    return 0;
                }

                ObjectSlot slot = s_objectSlots.Get(ud->SlotIndex);
                s_objectSlots.Unregister(ud->SlotIndex);
                ud->SlotIndex = InvalidSlotIndex;
                RemoveFromObjectCache(L, slot.Obj, slot.ViewType, slot.CacheKey, slot.CacheToken);
            }

            return 0;
        }

        internal static IntPtr GetOnReleaseFunctionPointer()
        {
            return global::System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(s_onRelease);
        }

        private static void AttachObjectMetatable(IntPtr L, Type viewType, int metatableRefIndex)
        {
            if (metatableRefIndex != LuaConsts.LuaNoRef)
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, metatableRefIndex);
                LuaDll.lua_setmetatable(L, -2);
                return;
            }

            Action<IntPtr, Type> push = MetatableHooks.PushByObjMetatable;
            if (push == null)
            {
                LuaCallbackBoundary.Throw("zlua internal error: ByObj metatable hook not registered");
            }

            push(L, viewType);
            LuaDll.lua_setmetatable(L, -2);
        }

        private static bool TryPushCachedObject(IntPtr L, object obj, Type viewType)
        {
            ObjectViewKey key = new ObjectViewKey(obj, viewType);
            if (!s_objectViewRefs.TryGetValue(key, out CacheEntry entry))
            {
                return false;
            }

            LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, s_objectCacheRef);
            LuaDll.lua_rawgeti(L, -1, entry.CacheKey);
            LuaDll.lua_remove(L, -2);

            if (LuaDll.lua_type(L, -1) != LuaDataType.UserData)
            {
                LuaDll.lua_pop(L, 1);
                InvalidateCacheEntry(L, key, entry);
                return false;
            }

            unsafe
            {
                if ((ulong)LuaDll.lua_rawlen(L, -1) < (ulong)sizeof(ZLuaObjectUserData))
                {
                    LuaDll.lua_pop(L, 1);
                    InvalidateCacheEntry(L, key, entry);
                    return false;
                }

                ZLuaObjectUserData* ud = (ZLuaObjectUserData*)LuaDll.lua_touserdata(L, -1);
                ObjectSlot slot = (ud != null && ud->Header.IsByObj) ? s_objectSlots.Get(ud->SlotIndex) : default;
                if (ud == null
                    || !ud->Header.IsByObj
                    || !ReferenceEquals(slot.Obj, obj)
                    || slot.ViewType != viewType
                    || slot.CacheToken != entry.CacheToken
                    || ud->SlotIndex == InvalidSlotIndex)
                {
                    LuaDll.lua_pop(L, 1);
                    InvalidateCacheEntry(L, key, entry);
                    return false;
                }
            }

            return true;
        }

        private static int AllocateCacheKey()
        {
            return s_freeCacheKeys.Count > 0 ? s_freeCacheKeys.Pop() : s_nextCacheKey++;
        }

        private static void ReleaseCacheKey(IntPtr L, int cacheKey)
        {
            if (cacheKey <= 0)
            {
                return;
            }

            if (s_objectCacheRef != LuaConsts.LuaNoRef)
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, s_objectCacheRef);
                LuaDll.lua_pushnil(L);
                LuaDll.lua_rawseti(L, -2, cacheKey);
                LuaDll.lua_pop(L, 1);
            }

            s_freeCacheKeys.Push(cacheKey);
        }

        private static void AddToObjectCache(IntPtr L, object obj, Type viewType, int userdataIndex, uint slotIndex)
        {
            int absUserdataIndex = LuaDll.lua_absindex(L, userdataIndex);
            ObjectViewKey key = new ObjectViewKey(obj, viewType);

            if (s_objectViewRefs.TryGetValue(key, out CacheEntry existing))
            {
                s_objectViewRefs.Remove(key);
                ReleaseCacheKey(L, existing.CacheKey);
            }

            int cacheKey = AllocateCacheKey();
            long cacheToken = s_nextCacheToken++;
            LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, s_objectCacheRef);
            LuaDll.lua_pushvalue(L, absUserdataIndex);
            LuaDll.lua_rawseti(L, -2, cacheKey);
            LuaDll.lua_pop(L, 1);
            s_objectViewRefs[key] = new CacheEntry(cacheKey, cacheToken);
            s_objectSlots.SetCacheEntry(slotIndex, cacheKey, cacheToken);
        }

        private static void RemoveFromObjectCache(IntPtr L, object obj, Type viewType, int expectedCacheKey, long expectedCacheToken)
        {
            if (obj == null || viewType == null || expectedCacheKey <= 0 || expectedCacheToken <= 0 || s_objectCacheRef == LuaConsts.LuaNoRef)
            {
                return;
            }

            ObjectViewKey key = new ObjectViewKey(obj, viewType);
            // Identity guard: compare monotonic CacheToken (immune to LIFO cacheKey reuse ABA).
            if (!s_objectViewRefs.TryGetValue(key, out CacheEntry current)
                || current.CacheToken != expectedCacheToken
                || current.CacheKey != expectedCacheKey)
            {
                return;
            }

            s_objectViewRefs.Remove(key);
            ReleaseCacheKey(L, expectedCacheKey);
        }

        private static void InvalidateCacheEntry(IntPtr L, ObjectViewKey key, CacheEntry expected)
        {
            if (s_objectViewRefs.TryGetValue(key, out CacheEntry current)
                && current.CacheToken == expected.CacheToken
                && current.CacheKey == expected.CacheKey)
            {
                s_objectViewRefs.Remove(key);
                ReleaseCacheKey(L, expected.CacheKey);
            }
        }
    }
}
