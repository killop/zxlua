// Copyright 2026 Code Philosophy (ZXLua compatibility extension)

using System;
using System.Collections.Generic;
using System.ComponentModel;

namespace XLua
{
    /// <summary>
    /// Implemented by Lua-table-backed C# interface proxies (both AOT-generated for IL2CPP
    /// and dynamic proxies on Mono) so pushing the proxy back to Lua unwraps the original table.
    /// </summary>
    public interface IXLuaTableProxy
    {
        LuaTable UnderlyingTable { get; }
    }

    /// <summary>
    /// Registry for AOT-generated C# interface proxies backed by <see cref="LuaTable"/>.
    /// Enables <c>[CSharpCallLua]</c> interfaces on IL2CPP without <c>System.Reflection.Emit</c>.
    /// </summary>
    public static class XLuaInterfaceProxyRegistry
    {
        private static readonly object s_lock = new object();
        private static readonly Dictionary<Type, Func<LuaTable, object>> s_factories =
            new Dictionary<Type, Func<LuaTable, object>>();

        public static void Register(Type interfaceType, Func<LuaTable, object> factory)
        {
            if (interfaceType == null)
            {
                throw new ArgumentNullException(nameof(interfaceType));
            }

            if (factory == null)
            {
                throw new ArgumentNullException(nameof(factory));
            }

            lock (s_lock)
            {
                s_factories[interfaceType] = factory;
            }
        }

        public static bool IsRegistered(Type interfaceType)
        {
            if (interfaceType == null)
            {
                return false;
            }

            lock (s_lock)
            {
                return s_factories.ContainsKey(interfaceType);
            }
        }

        public static bool TryCreate(Type interfaceType, LuaTable table, out object proxy)
        {
            proxy = null;
            if (interfaceType == null || table == null)
            {
                return false;
            }

            Func<LuaTable, object> factory;
            lock (s_lock)
            {
                if (!s_factories.TryGetValue(interfaceType, out factory) || factory == null)
                {
                    return false;
                }
            }

            proxy = factory(table);
            return proxy != null;
        }
    }

    /// <summary>
    /// Base class for AOT-generated <c>[CSharpCallLua]</c> interface proxies.
    /// </summary>
    [EditorBrowsable(EditorBrowsableState.Never)]
    public abstract class XLuaAotInterfaceProxyBase : IXLuaTableProxy
    {
        private readonly LuaTable _table;

        protected XLuaAotInterfaceProxyBase(LuaTable table)
        {
            _table = table ?? throw new ArgumentNullException(nameof(table));
        }

        public LuaTable UnderlyingTable => _table;

        protected T GetProp<T>(string name)
        {
            return _table.Get<T>(name);
        }

        protected void SetProp<T>(string name, T value)
        {
            _table.Set(name, value);
        }

        protected TVal GetIndexer<TKey, TVal>(TKey key)
        {
            return _table.Get<TKey, TVal>(key);
        }

        protected void SetIndexer<TKey, TVal>(TKey key, TVal value)
        {
            _table.Set(key, value);
        }

        protected void AddEvent<THandler>(string name, THandler handler)
            where THandler : Delegate
        {
            if (handler == null)
            {
                return;
            }

            THandler existing = _table.Get<THandler>(name);
            _table.Set(name, Delegate.Combine(existing, handler));
        }

        protected void RemoveEvent<THandler>(string name, THandler handler)
            where THandler : Delegate
        {
            if (handler == null)
            {
                return;
            }

            THandler existing = _table.Get<THandler>(name);
            if (existing != null)
            {
                _table.Set(name, Delegate.Remove(existing, handler));
            }
        }

        protected void AddEvent(string name, Delegate handler)
        {
            AddEvent<Delegate>(name, handler);
        }

        protected void RemoveEvent(string name, Delegate handler)
        {
            RemoveEvent<Delegate>(name, handler);
        }

        private static bool IsMissingDelegateBridge(ZLua.LuaScriptException ex)
        {
            string msg = ex?.Message;
            return !string.IsNullOrEmpty(msg)
                && msg.IndexOf("Delegate bridge not found", StringComparison.OrdinalIgnoreCase) >= 0;
        }

        protected static Exception WrapLuaException(ZLua.LuaScriptException ex)
        {
            return ex is LuaException ? ex : new LuaException(ex.Message, ex);
        }

        protected TDelegate TryGetCachedMethod<TDelegate>(string declaringTypeName, string name,
            ref TDelegate cached, ref uint cachedVersion, ref bool bridgeUnavailable)
            where TDelegate : Delegate
        {
            if (bridgeUnavailable)
            {
                return null;
            }

            uint ver = _table.GetMutationVersion();
            if (ver != 0u && ver == cachedVersion && cached != null)
            {
                return cached;
            }

            using (LuaFunction fn = _table.Get<LuaFunction>(name))
            {
                if (fn == null)
                {
                    cached = null;
                    cachedVersion = 0u;
                    throw new MissingMethodException(declaringTypeName, name);
                }

                TDelegate del;
                try
                {
                    del = (TDelegate)_table.Runtime.FunctionCastDelegate(fn.LuaReference, typeof(TDelegate), allowNilValueReturn: true);
                }
                catch (ZLua.LuaScriptException ex) when (IsMissingDelegateBridge(ex))
                {
                    bridgeUnavailable = true;
                    cached = null;
                    cachedVersion = 0u;
                    return null;
                }
                catch (ZLua.LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }

                if (ver != 0u)
                {
                    cached = del;
                    cachedVersion = ver;
                }
                else
                {
                    cached = null;
                    cachedVersion = 0u;
                }
                return del;
            }
        }

        protected TDelegate GetCachedMethod<TDelegate>(string declaringTypeName, string name, ref TDelegate cached, ref uint cachedVersion)
            where TDelegate : class
        {
            uint ver = _table.GetMutationVersion();
            if (ver != 0u && ver == cachedVersion && cached != null)
            {
                return cached;
            }

            using (LuaFunction fn = _table.Get<LuaFunction>(name))
            {
                if (fn == null)
                {
                    cached = null;
                    cachedVersion = 0u;
                    throw new MissingMethodException(declaringTypeName, name);
                }

                TDelegate del;
                try
                {
                    del = (TDelegate)(object)_table.Runtime.FunctionCastDelegate(fn.LuaReference, typeof(TDelegate), allowNilValueReturn: true);
                }
                catch (ZLua.LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }

                if (ver != 0u)
                {
                    cached = del;
                    cachedVersion = ver;
                }
                else
                {
                    cached = null;
                    cachedVersion = 0u;
                }
                return del;
            }
        }

        protected object[] CallMethod(string declaringTypeName, string name, object[] argsWithSelf, Type[] returnTypes)
        {
            using (LuaFunction fn = _table.Get<LuaFunction>(name))
            {
                if (fn == null)
                {
                    throw new MissingMethodException(declaringTypeName, name);
                }

                return fn.Call(argsWithSelf, returnTypes);
            }
        }

        protected static T Coerce<T>(object[] results, int index)
        {
            object raw = (results != null && index >= 0 && index < results.Length) ? results[index] : null;
            if (raw == null)
            {
                return default;
            }

            if (raw is T typed)
            {
                return typed;
            }

            return (T)LuaTable.CoerceValue(raw, typeof(T));
        }
    }
}
