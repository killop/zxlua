// xLua LuaFunction compatibility class backed by ZLua.

using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;
using ZLua;

namespace XLua
{
    public partial class LuaFunction : LuaBase
    {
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
            try
            {
                GetOrCreateDelegate<Action>()();
            }
            catch (LuaScriptException ex)
            {
                throw WrapLuaException(ex);
            }
        }

        public void Action<T>(T a)
        {
            EnsureNotDisposed();
            if (_cachedDelegate is Action<T> cached)
            {
                try
                {
                    cached(a);
                    return;
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }
            if (FastDelegateEligibility<T>.ParamEligible)
            {
                try
                {
                    GetOrCreateDelegate<Action<T>>()(a);
                    return;
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }

            Runtime.FunctionCall(luaReference, new object[] { a }, Array.Empty<Type>());
        }

        public void Action<T1, T2>(T1 a1, T2 a2)
        {
            EnsureNotDisposed();
            if (_cachedDelegate is Action<T1, T2> cached)
            {
                try
                {
                    cached(a1, a2);
                    return;
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }
            if (FastDelegateEligibility<T1>.ParamEligible
                && FastDelegateEligibility<T2>.ParamEligible)
            {
                try
                {
                    GetOrCreateDelegate<Action<T1, T2>>()(a1, a2);
                    return;
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }

            Runtime.FunctionCall(luaReference, new object[] { a1, a2 }, Array.Empty<Type>());
        }

        public void Action<T1, T2, T3>(T1 a1, T2 a2, T3 a3)
        {
            EnsureNotDisposed();
            if (_cachedDelegate is Action<T1, T2, T3> cached)
            {
                try
                {
                    cached(a1, a2, a3);
                    return;
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }
            if (FastDelegateEligibility<T1>.ParamEligible
                && FastDelegateEligibility<T2>.ParamEligible
                && FastDelegateEligibility<T3>.ParamEligible)
            {
                try
                {
                    GetOrCreateDelegate<Action<T1, T2, T3>>()(a1, a2, a3);
                    return;
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }

            Runtime.FunctionCall(luaReference, new object[] { a1, a2, a3 }, Array.Empty<Type>());
        }

        public void Action<T1, T2, T3, T4>(T1 a1, T2 a2, T3 a3, T4 a4)
        {
            EnsureNotDisposed();
            if (_cachedDelegate is Action<T1, T2, T3, T4> cached)
            {
                try
                {
                    cached(a1, a2, a3, a4);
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
                && FastDelegateEligibility<T4>.ParamEligible)
            {
                try
                {
                    GetOrCreateDelegate<Action<T1, T2, T3, T4>>()(a1, a2, a3, a4);
                    return;
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }

            Runtime.FunctionCall(luaReference, new object[] { a1, a2, a3, a4 }, Array.Empty<Type>());
        }

        public TResult Func<TResult>()
        {
            EnsureNotDisposed();
            if (_cachedDelegate is Func<TResult> cached)
            {
                try
                {
                    return cached();
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }
            if (FastDelegateEligibility<TResult>.ReturnEligible)
            {
                try
                {
                    return GetOrCreateDelegate<Func<TResult>>()();
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }

            object[] rets = Runtime.FunctionCall(luaReference, Array.Empty<object>(), new[] { typeof(TResult) });
            return ExtractFirstResult<TResult>(rets);
        }

        public TResult Func<T, TResult>(T a)
        {
            EnsureNotDisposed();
            if (_cachedDelegate is Func<T, TResult> cached)
            {
                try
                {
                    return cached(a);
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }
            if (FastDelegateEligibility<T>.ParamEligible
                && FastDelegateEligibility<TResult>.ReturnEligible)
            {
                try
                {
                    return GetOrCreateDelegate<Func<T, TResult>>()(a);
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }

            object[] rets = Runtime.FunctionCall(luaReference, new object[] { a }, new[] { typeof(TResult) });
            return ExtractFirstResult<TResult>(rets);
        }

        public TResult Func<T1, T2, TResult>(T1 a1, T2 a2)
        {
            EnsureNotDisposed();
            if (_cachedDelegate is Func<T1, T2, TResult> cached)
            {
                try
                {
                    return cached(a1, a2);
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }
            if (FastDelegateEligibility<T1>.ParamEligible
                && FastDelegateEligibility<T2>.ParamEligible
                && FastDelegateEligibility<TResult>.ReturnEligible)
            {
                try
                {
                    return GetOrCreateDelegate<Func<T1, T2, TResult>>()(a1, a2);
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }

            object[] rets = Runtime.FunctionCall(luaReference, new object[] { a1, a2 }, new[] { typeof(TResult) });
            return ExtractFirstResult<TResult>(rets);
        }

        public TResult Func<T1, T2, T3, TResult>(T1 a1, T2 a2, T3 a3)
        {
            EnsureNotDisposed();
            if (_cachedDelegate is Func<T1, T2, T3, TResult> cached)
            {
                try
                {
                    return cached(a1, a2, a3);
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }
            if (FastDelegateEligibility<T1>.ParamEligible
                && FastDelegateEligibility<T2>.ParamEligible
                && FastDelegateEligibility<T3>.ParamEligible
                && FastDelegateEligibility<TResult>.ReturnEligible)
            {
                try
                {
                    return GetOrCreateDelegate<Func<T1, T2, T3, TResult>>()(a1, a2, a3);
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }

            object[] rets = Runtime.FunctionCall(luaReference, new object[] { a1, a2, a3 }, new[] { typeof(TResult) });
            return ExtractFirstResult<TResult>(rets);
        }

        public object[] Call(object[] args, Type[] returnTypes)
        {
            EnsureNotDisposed();
            return Runtime.FunctionCall(luaReference, args, returnTypes);
        }

        public object[] Call(params object[] args)
        {
            return Call(args, null);
        }

        public T Cast<T>()
        {
            EnsureNotDisposed();
            if (!typeof(T).IsSubclassOf(typeof(Delegate)))
            {
                throw new InvalidOperationException(typeof(T).Name + " is not a delegate type");
            }

            Delegate del = Runtime.FunctionCastDelegate(luaReference, typeof(T));
            return (T)(object)del;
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
            Runtime.FunctionSetEnv(luaReference, env.GetValidatedLuaReference());
        }

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        private TDelegate GetOrCreateDelegate<TDelegate>() where TDelegate : Delegate
        {
            Delegate cached = _cachedDelegate;
            if (cached is TDelegate direct)
            {
                return direct;
            }

            return GetOrCreateDelegateSlow<TDelegate>();
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        private TDelegate GetOrCreateDelegateSlow<TDelegate>() where TDelegate : Delegate
        {
            Type delType = typeof(TDelegate);
            if (_extraDelegates != null && _extraDelegates.TryGetValue(delType, out Delegate existing))
            {
                return (TDelegate)existing;
            }

            TDelegate created = (TDelegate)Runtime.FunctionCastDelegate(luaReference, delType);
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

            return created;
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
                    && Nullable.GetUnderlyingType(t) == null;
            }

            private static bool ComputeReturnEligible()
            {
                Type t = typeof(T);
                if (t == typeof(object) || t == typeof(byte[]) || Nullable.GetUnderlyingType(t) != null)
                {
                    return false;
                }

                if (t.IsGenericType)
                {
                    Type def = t.GetGenericTypeDefinition();
                    if (def == typeof(Dictionary<,>) || def == typeof(List<>))
                    {
                        return false;
                    }
                }

                return true;
            }
        }
    }
}
