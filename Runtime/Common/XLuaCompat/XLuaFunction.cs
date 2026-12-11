// xLua LuaFunction compatibility class backed by ZLua.

using System;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.CompilerServices;
using ZLua;

namespace XLua
{
    public partial class LuaFunction : LuaBase
    {
        private static readonly Delegate s_unavailableDelegate = new Action(() => { });

        private static class ExactTypeCache<T>
        {
            public static readonly Type Type = typeof(T);
        }

        private Delegate _cachedDelegate;
        private Type _cachedDelegateType;
        private Dictionary<Type, Delegate> _extraDelegates;

        public LuaFunction(int reference, LuaEnv luaenv)
            : base(reference, luaenv)
        {
        }

        public override void Dispose(bool disposeManagedResources)
        {
            base.Dispose(disposeManagedResources);
            _cachedDelegate = null;
            _cachedDelegateType = null;
            _extraDelegates = null;
        }

        public void Action()
        {
            EnsureNotDisposed();
            if (TryGetOrCreateDelegate<Action>(out Action del))
            {
                try
                {
                    del();
                    return;
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }

            InvokeFallback(Array.Empty<object>(), Array.Empty<Type>());
        }

        public void Action<T>(T a)
        {
            EnsureNotDisposed();
            if (ReferenceEquals(_cachedDelegateType, ExactTypeCache<Action<T>>.Type))
            {
                try
                {
                    ((Action<T>)_cachedDelegate)(a);
                    return;
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }
            if (FastDelegateEligibility<T>.ParamEligible && TryGetOrCreateDelegate<Action<T>>(out Action<T> del))
            {
                try
                {
                    del(a);
                    return;
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }

            InvokeFallback(new object[] { a }, Array.Empty<Type>());
        }

        public void Action<T1, T2>(T1 a1, T2 a2)
        {
            EnsureNotDisposed();
            if (ReferenceEquals(_cachedDelegateType, ExactTypeCache<Action<T1, T2>>.Type))
            {
                try
                {
                    ((Action<T1, T2>)_cachedDelegate)(a1, a2);
                    return;
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }
            if (FastDelegateEligibility<T1>.ParamEligible
                && FastDelegateEligibility<T2>.ParamEligible
                && TryGetOrCreateDelegate<Action<T1, T2>>(out Action<T1, T2> del))
            {
                try
                {
                    del(a1, a2);
                    return;
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }

            InvokeFallback(new object[] { a1, a2 }, Array.Empty<Type>());
        }

        public void Action<T1, T2, T3>(T1 a1, T2 a2, T3 a3)
        {
            EnsureNotDisposed();
            if (ReferenceEquals(_cachedDelegateType, ExactTypeCache<Action<T1, T2, T3>>.Type))
            {
                try
                {
                    ((Action<T1, T2, T3>)_cachedDelegate)(a1, a2, a3);
                    return;
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }
            if (FastDelegateEligibility<T1>.ParamEligible
                && FastDelegateEligibility<T2>.ParamEligible
                && FastDelegateEligibility<T3>.ParamEligible
                && TryGetOrCreateDelegate<Action<T1, T2, T3>>(out Action<T1, T2, T3> del))
            {
                try
                {
                    del(a1, a2, a3);
                    return;
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }

            InvokeFallback(new object[] { a1, a2, a3 }, Array.Empty<Type>());
        }

        public void Action<T1, T2, T3, T4>(T1 a1, T2 a2, T3 a3, T4 a4)
        {
            EnsureNotDisposed();
            if (ReferenceEquals(_cachedDelegateType, ExactTypeCache<Action<T1, T2, T3, T4>>.Type))
            {
                try
                {
                    ((Action<T1, T2, T3, T4>)_cachedDelegate)(a1, a2, a3, a4);
                    return;
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }
            if (FastDelegateEligibility<T1>.ParamEligible
                && FastDelegateEligibility<T2>.ParamEligible
                && FastDelegateEligibility<T3>.ParamEligible
                && FastDelegateEligibility<T4>.ParamEligible
                && TryGetOrCreateDelegate<Action<T1, T2, T3, T4>>(out Action<T1, T2, T3, T4> del))
            {
                try
                {
                    del(a1, a2, a3, a4);
                    return;
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }

            InvokeFallback(new object[] { a1, a2, a3, a4 }, Array.Empty<Type>());
        }

        public TResult Func<TResult>()
        {
            EnsureNotDisposed();
            if (ReferenceEquals(_cachedDelegateType, ExactTypeCache<Func<TResult>>.Type))
            {
                try
                {
                    return ((Func<TResult>)_cachedDelegate)();
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }
            if (FastDelegateEligibility<TResult>.ReturnEligible
                && TryGetOrCreateDelegate<Func<TResult>>(out Func<TResult> del))
            {
                try
                {
                    return del();
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }

            object[] rets = InvokeFallback(Array.Empty<object>(), new[] { typeof(TResult) });
            return ExtractFirstResult<TResult>(rets);
        }

        public TResult Func<T, TResult>(T a)
        {
            EnsureNotDisposed();
            if (ReferenceEquals(_cachedDelegateType, ExactTypeCache<Func<T, TResult>>.Type))
            {
                try
                {
                    return ((Func<T, TResult>)_cachedDelegate)(a);
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }
            if (FastDelegateEligibility<T>.ParamEligible
                && FastDelegateEligibility<TResult>.ReturnEligible
                && TryGetOrCreateDelegate<Func<T, TResult>>(out Func<T, TResult> del))
            {
                try
                {
                    return del(a);
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }

            object[] rets = InvokeFallback(new object[] { a }, new[] { typeof(TResult) });
            return ExtractFirstResult<TResult>(rets);
        }

        public TResult Func<T1, T2, TResult>(T1 a1, T2 a2)
        {
            EnsureNotDisposed();
            if (ReferenceEquals(_cachedDelegateType, ExactTypeCache<Func<T1, T2, TResult>>.Type))
            {
                try
                {
                    return ((Func<T1, T2, TResult>)_cachedDelegate)(a1, a2);
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }
            if (FastDelegateEligibility<T1>.ParamEligible
                && FastDelegateEligibility<T2>.ParamEligible
                && FastDelegateEligibility<TResult>.ReturnEligible
                && TryGetOrCreateDelegate<Func<T1, T2, TResult>>(out Func<T1, T2, TResult> del))
            {
                try
                {
                    return del(a1, a2);
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }

            object[] rets = InvokeFallback(new object[] { a1, a2 }, new[] { typeof(TResult) });
            return ExtractFirstResult<TResult>(rets);
        }

        public TResult Func<T1, T2, T3, TResult>(T1 a1, T2 a2, T3 a3)
        {
            EnsureNotDisposed();
            if (ReferenceEquals(_cachedDelegateType, ExactTypeCache<Func<T1, T2, T3, TResult>>.Type))
            {
                try
                {
                    return ((Func<T1, T2, T3, TResult>)_cachedDelegate)(a1, a2, a3);
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }
            if (FastDelegateEligibility<T1>.ParamEligible
                && FastDelegateEligibility<T2>.ParamEligible
                && FastDelegateEligibility<T3>.ParamEligible
                && FastDelegateEligibility<TResult>.ReturnEligible
                && TryGetOrCreateDelegate<Func<T1, T2, T3, TResult>>(out Func<T1, T2, T3, TResult> del))
            {
                try
                {
                    return del(a1, a2, a3);
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }

            object[] rets = InvokeFallback(new object[] { a1, a2, a3 }, new[] { typeof(TResult) });
            return ExtractFirstResult<TResult>(rets);
        }

        public object[] Call(object[] args, Type[] returnTypes)
        {
            EnsureNotDisposed();
            // xLua delegate signatures can start with void before their out parameters.
            // It describes the CLR return type and consumes no Lua result.
            if (returnTypes != null && returnTypes.Length != 0 && returnTypes[0] == typeof(void))
            {
                Type[] outputTypes = new Type[returnTypes.Length - 1];
                Array.Copy(returnTypes, 1, outputTypes, 0, outputTypes.Length);
                returnTypes = outputTypes;
            }
            return InvokeFallback(args, returnTypes);
        }

        public object[] Call(params object[] args)
        {
            return Call(args, null);
        }

        public T Cast<T>()
        {
            EnsureNotDisposed();
            if (typeof(T).IsAbstract || !typeof(T).IsSubclassOf(typeof(MulticastDelegate)))
            {
                throw new InvalidOperationException(typeof(T).Name + " is not a concrete delegate type");
            }

            try
            {
                Delegate del = Runtime.FunctionCastDelegate(luaReference, typeof(T), allowNilValueReturn: true);
                return (T)(object)del;
            }
            catch (LuaScriptException ex)
            {
                throw WrapLuaException(ex);
            }
        }

        public void SetEnv(LuaTable env)
        {
            EnsureNotDisposed();
            if (env == null)
            {
                throw new ArgumentNullException(nameof(env));
            }

            _cachedDelegate = null;
            _cachedDelegateType = null;
            _extraDelegates = null;
            try
            {
                Runtime.FunctionSetEnv(luaReference, env.GetValidatedLuaReference());
            }
            catch (LuaScriptException ex)
            {
                throw WrapLuaException(ex);
            }
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        private object[] InvokeFallback(object[] args, Type[] returnTypes)
        {
            try
            {
                return Runtime.FunctionCall(luaReference, args, returnTypes);
            }
            catch (LuaScriptException ex)
            {
                throw WrapLuaException(ex);
            }
        }

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        private bool TryGetOrCreateDelegate<TDelegate>(out TDelegate del) where TDelegate : Delegate
        {
            if (ReferenceEquals(_cachedDelegateType, ExactTypeCache<TDelegate>.Type))
            {
                del = (TDelegate)_cachedDelegate;
                return true;
            }

            return TryGetOrCreateDelegateSlow(out del);
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        private bool TryGetOrCreateDelegateSlow<TDelegate>(out TDelegate del) where TDelegate : Delegate
        {
            Type delType = typeof(TDelegate);
            if (_extraDelegates != null && _extraDelegates.TryGetValue(delType, out Delegate existing))
            {
                if (ReferenceEquals(existing, s_unavailableDelegate))
                {
                    del = null;
                    return false;
                }

                del = (TDelegate)existing;
                return true;
            }

            TDelegate created;
            try
            {
                created = (TDelegate)Runtime.FunctionCastDelegate(luaReference, delType, allowNilValueReturn: true);
            }
            catch (LuaScriptException ex) when (IsMissingDelegateBridge(ex))
            {
                if (_extraDelegates == null)
                {
                    _extraDelegates = new Dictionary<Type, Delegate>(2);
                }

                _extraDelegates[delType] = s_unavailableDelegate;
                del = null;
                return false;
            }
            catch (LuaScriptException ex)
            {
                throw WrapLuaException(ex);
            }

            if (_cachedDelegate == null)
            {
                _cachedDelegate = created;
                _cachedDelegateType = ExactTypeCache<TDelegate>.Type;
            }
            else
            {
                if (_extraDelegates == null)
                {
                    _extraDelegates = new Dictionary<Type, Delegate>(2);
                }

                _extraDelegates[delType] = created;
            }

            del = created;
            return true;
        }

        private static bool IsMissingDelegateBridge(LuaScriptException ex)
        {
            return ex != null
                && ex.Message != null
                && ex.Message.IndexOf("Delegate bridge not found", StringComparison.OrdinalIgnoreCase) >= 0;
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        private static Exception WrapLuaException(LuaScriptException ex)
        {
            return ex is LuaException ? ex : new LuaException(ex.Message, ex);
        }

        private static TResult ExtractFirstResult<TResult>(object[] rets)
        {
            if (rets == null || rets.Length == 0 || rets[0] == null)
            {
                return default;
            }

            if (rets[0] is TResult typed)
            {
                return typed;
            }

            return (TResult)LuaTable.CoerceValue(rets[0], typeof(TResult));
        }

        public override string ToString()
        {
            return "function :" + luaReference;
        }

        private static class FastDelegateEligibility<T>
        {
            internal static readonly bool ParamEligible = ComputeParamEligible();
            internal static readonly bool ReturnEligible = ComputeReturnEligible();

            private static bool ComputeParamEligible()
            {
                Type t = typeof(T);
                return t != typeof(object)
                    && t != typeof(IntPtr)
                    && t != typeof(byte[])
                    && t != typeof(decimal)
                    && Nullable.GetUnderlyingType(t) == null;
            }

            private static bool ComputeReturnEligible()
            {
                Type t = typeof(T);
                if (t == typeof(object)
                    || t == typeof(IntPtr)
                    || t == typeof(byte[])
                    || t == typeof(decimal)
                    || Nullable.GetUnderlyingType(t) != null)
                {
                    return false;
                }

                if (IsCollectionType(t))
                {
                    return false;
                }

                // Interfaces, abstract types, and classes without a public parameterless ctor
                // cannot be populated directly by ObjectMarshal.Pop from a Lua table; route via CastToType.
                if (t.IsInterface || t.IsAbstract)
                {
                    return false;
                }

                // User POCOs containing List<>/Dictionary<,> (at any nesting depth) or non-default-constructible
                // classes need CastToType.
                if (!t.IsPrimitive && !t.IsEnum && t != typeof(string) && !typeof(LuaBase).IsAssignableFrom(t) && !typeof(Delegate).IsAssignableFrom(t))
                {
                    if (t.IsClass && !t.IsArray && t.GetConstructor(Type.EmptyTypes) == null)
                    {
                        return false;
                    }

                    if (HasNestedCollectionMember(t, new HashSet<Type>()))
                    {
                        return false;
                    }
                }

                return true;
            }

            private static bool IsCollectionType(Type t)
            {
                return LuaTable.GetCollectionContract(t, out _) != null;
            }

            private static bool IsIneligibleNestedType(Type ft, HashSet<Type> visited)
            {
                if (ft == null || ft.IsPrimitive || ft.IsEnum || ft == typeof(string) || ft == typeof(decimal)
                    || ft == typeof(object) || typeof(LuaBase).IsAssignableFrom(ft) || typeof(Delegate).IsAssignableFrom(ft))
                {
                    return false;
                }

                Type nullableUnderlying = Nullable.GetUnderlyingType(ft);
                if (nullableUnderlying != null)
                {
                    return IsIneligibleNestedType(nullableUnderlying, visited);
                }

                if (ft.IsArray)
                {
                    return IsIneligibleNestedType(ft.GetElementType(), visited);
                }

                if (IsCollectionType(ft) || ft.IsInterface || ft.IsAbstract)
                {
                    return true;
                }

                if (ft.IsClass && ft.GetConstructor(Type.EmptyTypes) == null)
                {
                    return true;
                }

                return HasNestedCollectionMember(ft, visited);
            }

            private static bool HasNestedCollectionMember(Type t, HashSet<Type> visited)
            {
                if (t == null || t.IsPrimitive || t.IsEnum || t == typeof(string) || t == typeof(decimal)
                    || t == typeof(object) || typeof(LuaBase).IsAssignableFrom(t) || typeof(Delegate).IsAssignableFrom(t))
                {
                    return false;
                }

                Type nullableUnderlying = Nullable.GetUnderlyingType(t);
                if (nullableUnderlying != null)
                {
                    return IsIneligibleNestedType(nullableUnderlying, visited);
                }

                if (t.IsArray)
                {
                    return IsIneligibleNestedType(t.GetElementType(), visited);
                }

                if (!visited.Add(t))
                {
                    return false;
                }

                FieldInfo[] fields = t.GetFields(BindingFlags.Public | BindingFlags.Instance);
                for (int i = 0; i < fields.Length; i++)
                {
                    if (IsIneligibleNestedType(fields[i].FieldType, visited))
                    {
                        return true;
                    }
                }

                PropertyInfo[] props = t.GetProperties(BindingFlags.Public | BindingFlags.Instance);
                for (int i = 0; i < props.Length; i++)
                {
                    if (!props[i].CanWrite)
                    {
                        continue;
                    }

                    if (IsIneligibleNestedType(props[i].PropertyType, visited))
                    {
                        return true;
                    }
                }

                return false;
            }
        }
    }
}
