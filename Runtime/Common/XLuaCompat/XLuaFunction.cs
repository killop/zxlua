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

        private Delegate _cachedDelegate;
        private Dictionary<Type, Delegate> _extraDelegates;

        public LuaFunction(int reference, LuaEnv luaenv)
            : base(reference, luaenv)
        {
        }

        public override void Dispose(bool disposeManagedResources)
        {
            _cachedDelegate = null;
            _extraDelegates = null;
            base.Dispose(disposeManagedResources);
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
            Delegate cachedDel = _cachedDelegate;
            if (cachedDel != null && cachedDel.GetType() == typeof(Action<T>))
            {
                try
                {
                    ((Action<T>)cachedDel)(a);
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
            Delegate cachedDel = _cachedDelegate;
            if (cachedDel != null && cachedDel.GetType() == typeof(Action<T1, T2>))
            {
                try
                {
                    ((Action<T1, T2>)cachedDel)(a1, a2);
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
            Delegate cachedDel = _cachedDelegate;
            if (cachedDel != null && cachedDel.GetType() == typeof(Action<T1, T2, T3>))
            {
                try
                {
                    ((Action<T1, T2, T3>)cachedDel)(a1, a2, a3);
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
            Delegate cachedDel = _cachedDelegate;
            if (cachedDel != null && cachedDel.GetType() == typeof(Action<T1, T2, T3, T4>))
            {
                try
                {
                    ((Action<T1, T2, T3, T4>)cachedDel)(a1, a2, a3, a4);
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
            Delegate cachedDel = _cachedDelegate;
            if (cachedDel != null && cachedDel.GetType() == typeof(Func<TResult>))
            {
                try
                {
                    return ((Func<TResult>)cachedDel)();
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
            Delegate cachedDel = _cachedDelegate;
            if (cachedDel != null && cachedDel.GetType() == typeof(Func<T, TResult>))
            {
                try
                {
                    return ((Func<T, TResult>)cachedDel)(a);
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
            Delegate cachedDel = _cachedDelegate;
            if (cachedDel != null && cachedDel.GetType() == typeof(Func<T1, T2, TResult>))
            {
                try
                {
                    return ((Func<T1, T2, TResult>)cachedDel)(a1, a2);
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
            Delegate cachedDel = _cachedDelegate;
            if (cachedDel != null && cachedDel.GetType() == typeof(Func<T1, T2, T3, TResult>))
            {
                try
                {
                    return ((Func<T1, T2, T3, TResult>)cachedDel)(a1, a2, a3);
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
                Delegate del = Runtime.FunctionCastDelegate(luaReference, typeof(T));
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
            Delegate cached = _cachedDelegate;
            if (cached != null && cached.GetType() == typeof(TDelegate))
            {
                del = (TDelegate)cached;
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
                created = (TDelegate)Runtime.FunctionCastDelegate(luaReference, delType);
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
                    && t != typeof(byte[])
                    && t != typeof(decimal)
                    && Nullable.GetUnderlyingType(t) == null;
            }

            private static bool ComputeReturnEligible()
            {
                Type t = typeof(T);
                if (t == typeof(object)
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

                // User POCOs containing List<>/Dictionary<,> fields/properties need CastToType.
                if (!t.IsPrimitive && !t.IsEnum && t != typeof(string) && !typeof(LuaBase).IsAssignableFrom(t) && !typeof(Delegate).IsAssignableFrom(t))
                {
                    if (HasNestedCollectionMember(t))
                    {
                        return false;
                    }
                }

                return true;
            }

            private static bool IsCollectionType(Type t)
            {
                if (!t.IsGenericType)
                {
                    return false;
                }

                Type def = t.GetGenericTypeDefinition();
                return def == typeof(Dictionary<,>) || def == typeof(List<>);
            }

            private static bool HasNestedCollectionMember(Type t)
            {
                FieldInfo[] fields = t.GetFields(BindingFlags.Public | BindingFlags.Instance);
                for (int i = 0; i < fields.Length; i++)
                {
                    if (IsCollectionType(fields[i].FieldType))
                    {
                        return true;
                    }
                }

                PropertyInfo[] props = t.GetProperties(BindingFlags.Public | BindingFlags.Instance);
                for (int i = 0; i < props.Length; i++)
                {
                    if (props[i].CanWrite && IsCollectionType(props[i].PropertyType))
                    {
                        return true;
                    }
                }

                return false;
            }
        }
    }
}
