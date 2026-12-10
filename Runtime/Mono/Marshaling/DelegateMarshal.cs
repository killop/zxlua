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
using ZLua;
using ZLua.DelegateImpl;
using ZLua.Lvm;
using ZLua.Utils;

namespace ZLua.Marshaling
{
    internal static class DelegateMarshal
    {
        private readonly struct DelegateCacheKey : IEquatable<DelegateCacheKey>
        {
            public readonly IntPtr FuncPtr;
            public readonly Type DelegateType;

            public DelegateCacheKey(IntPtr funcPtr, Type delegateType)
            {
                FuncPtr = funcPtr;
                DelegateType = delegateType;
            }

            public bool Equals(DelegateCacheKey other) => FuncPtr == other.FuncPtr && DelegateType == other.DelegateType;
            public override bool Equals(object obj) => obj is DelegateCacheKey other && Equals(other);
            public override int GetHashCode() => unchecked((FuncPtr.GetHashCode() * 397) ^ (DelegateType != null ? DelegateType.GetHashCode() : 0));
        }

        private static readonly Dictionary<DelegateCacheKey, WeakReference<Delegate>> s_luaFuncDelegateCache =
            new Dictionary<DelegateCacheKey, WeakReference<Delegate>>();
        private static int s_insertCountSinceSweep;

        internal static void Shutdown()
        {
            s_luaFuncDelegateCache.Clear();
            s_insertCountSinceSweep = 0;
        }

        private static void PruneDeadEntriesIfNeeded()
        {
            s_insertCountSinceSweep++;
            if (s_insertCountSinceSweep < 256 || s_luaFuncDelegateCache.Count < 256)
            {
                return;
            }

            s_insertCountSinceSweep = 0;
            List<DelegateCacheKey> dead = null;
            foreach (KeyValuePair<DelegateCacheKey, WeakReference<Delegate>> kv in s_luaFuncDelegateCache)
            {
                if (!kv.Value.TryGetTarget(out _))
                {
                    if (dead == null)
                    {
                        dead = new List<DelegateCacheKey>();
                    }

                    dead.Add(kv.Key);
                }
            }

            if (dead != null)
            {
                for (int i = 0; i < dead.Count; i++)
                {
                    s_luaFuncDelegateCache.Remove(dead[i]);
                }
            }
        }

        internal static void Push(IntPtr L, Delegate del, Type viewType = null)
        {
            if (del == null)
            {
                LuaDll.lua_pushnil(L);
                return;
            }

            if (DynamicBridgeFactory.TryGetLuaMethod(del, out LuaMethod luaMethod))
            {
                // Registry refs belong to a LuaEnv instance, not a reusable native
                // address. Coroutines share that env even though their L differs.
                LuaEnv owner = luaMethod.Env;
                if (owner == null || !owner.IsAlive || !ReferenceEquals(owner, LuaEnv.Active))
                {
                    LuaCallbackBoundary.Throw(
                        "ZLua domain was Reset; discard old GetFunction delegates and re-bind.");
                }

                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, luaMethod.RefIndex);
                return;
            }

            ObjectMarshal.Push(L, del, viewType ?? del.GetType());
        }

        internal static Delegate Pop(IntPtr L, int index, Type delegateType)
        {
            if (delegateType == null)
            {
                LuaCallbackBoundary.Throw("zlua internal error: delegateType is null");
            }

            if (!typeof(Delegate).IsAssignableFrom(delegateType))
            {
                LuaCallbackBoundary.Throw("zlua: argument mismatch: expected delegate");
            }

            LuaDataType valueType = LuaDll.lua_type(L, index);
            switch (valueType)
            {
            case LuaDataType.Function:
            {
                LuaEnv env = LuaEnv.Active;
                if (env == null)
                {
                    LuaCallbackBoundary.Throw("zlua internal error: no active LuaEnv");
                }

                int absIndex = LuaDll.lua_absindex(L, index);
                IntPtr funcPtr = LuaDll.lua_topointer(L, absIndex);
                DelegateCacheKey cacheKey = new DelegateCacheKey(funcPtr, delegateType);
                if (funcPtr != IntPtr.Zero
                    && s_luaFuncDelegateCache.TryGetValue(cacheKey, out WeakReference<Delegate> weak)
                    && weak.TryGetTarget(out Delegate cachedDel)
                    && cachedDel != null
                    && DynamicBridgeFactory.TryGetLuaMethod(cachedDel, out LuaMethod cachedMethod)
                    && ReferenceEquals(cachedMethod.Env, env))
                {
                    LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, cachedMethod.RefIndex);
                    bool same = LuaDll.lua_rawequal(L, -1, absIndex) != 0;
                    LuaDll.lua_pop(L, 1);
                    if (same)
                    {
                        return cachedDel;
                    }
                }

                int funcRef = LuaDelegateBinder.CreateFunctionRef(L, absIndex);
                Delegate created;
                try
                {
                    created = LuaDelegateBinder.Create(env, delegateType, funcRef);
                }
                catch
                {
                    if (funcRef != LuaConsts.LuaNoRef)
                    {
                        LuaDll.luaL_unref(L, LuaConsts.LuaRegistryIndex, funcRef);
                    }

                    throw;
                }

                if (funcPtr != IntPtr.Zero)
                {
                    PruneDeadEntriesIfNeeded();
                    s_luaFuncDelegateCache[cacheKey] = new WeakReference<Delegate>(created);
                }

                return created;
            }

            case LuaDataType.UserData:
            {
                object obj = ObjectRegistry.Pop(L, index);
                if (obj == null || !delegateType.IsInstanceOfType(obj))
                {
                    LuaCallbackBoundary.Throw("zlua: argument mismatch: expected delegate");
                }

                return (Delegate)obj;
            }

            case LuaDataType.Nil:
                return null;

            default:
                LuaCallbackBoundary.Throw("zlua: argument mismatch: expected delegate");
                return null;
            }
        }
    }
}
