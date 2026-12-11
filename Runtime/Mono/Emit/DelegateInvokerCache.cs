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
using System.Collections.Concurrent;
using System.Linq.Expressions;
using System.Reflection;
using System.Runtime.CompilerServices;
using ZLua.Marshaling;
using ZLua.Utils;

namespace ZLua.Emit
{
    /// <summary>
    /// Typed Expression-compiled invokers for Lua userdata <c>__call</c> on delegates.
    /// Avoids <see cref="Delegate.DynamicInvoke"/> and per-call <c>GetMethod("Invoke")</c>.
    /// </summary>
    internal static class DelegateInvokerCache
    {
        // Expressions capture the method's rules. A published XML registry is immutable.
        private static readonly ConditionalWeakTable<LuaMarshalAsXmlRegistry, ConcurrentDictionary<Type, Func<Delegate, IntPtr, int>>> RegistryCaches =
            new ConditionalWeakTable<LuaMarshalAsXmlRegistry, ConcurrentDictionary<Type, Func<Delegate, IntPtr, int>>>();

        private static readonly ConcurrentDictionary<Type, Func<Delegate, IntPtr, int>> NoRegistryCache =
            new ConcurrentDictionary<Type, Func<Delegate, IntPtr, int>>();

        internal static int Invoke(Delegate del, IntPtr L)
        {
            if (del == null)
            {
                LuaCallbackBoundary.Throw("zlua: __call expects delegate userdata");
                return 0;
            }

            Type delegateType = del.GetType();
            var registry = LuaMarshalAsXmlRegistry.Current;
            var cache = registry == null ? NoRegistryCache : RegistryCaches.GetOrCreateValue(registry);
            Func<Delegate, IntPtr, int> invoker = cache.GetOrAdd(delegateType, BuildInvoker);
            return invoker(del, L);
        }

        private static Func<Delegate, IntPtr, int> BuildInvoker(Type delegateType)
        {
            MethodInfo invoke = delegateType.GetMethod("Invoke");
            if (invoke == null)
            {
                return (_, __) =>
                {
                    LuaCallbackBoundary.Throw("zlua: delegate Invoke method not found");
                    return 0;
                };
            }

            ParameterInfo[] parameters = invoke.GetParameters();
            bool needsInterpreted = InterpretedMethodInvoker.NeedsInterpreted(invoke)
                || DefaultParameterUtil.HasOptionalDefaults(invoke)
                || ParamsArrayUtil.HasParamsArray(invoke)
                || PointerMarshal.MethodRequiresPointerInvoke(invoke);
            if (needsInterpreted)
            {
                Func<IntPtr, int> core = InterpretedMethodInvoker.CompileMethod(invoke, isStatic: false, isByVal: false);
                return (_, L) => core(L);
            }

            for (int i = 0; i < parameters.Length; i++)
            {
                if (!BridgeMarshaling.IsSupportedParameter(parameters[i]))
                {
                    return BuildReflectiveInvoker(invoke, parameters);
                }
            }

            if (invoke.ReturnType != typeof(void) && !BridgeMarshaling.IsSupportedType(invoke.ReturnType))
            {
                return BuildReflectiveInvoker(invoke, parameters);
            }

            return BuildTypedInvoker(delegateType, invoke, parameters);
        }

        private static Func<Delegate, IntPtr, int> BuildTypedInvoker(
            Type delegateType,
            MethodInfo invoke,
            ParameterInfo[] parameters)
        {
            ParameterExpression delParam = Expression.Parameter(typeof(Delegate), "del");
            ParameterExpression L = Expression.Parameter(typeof(IntPtr), "L");
            var exprs = new System.Collections.Generic.List<Expression>
            {
                Expression.Call(
                    EmitMethods.ValidateExactArgCount,
                    L,
                    Expression.Constant(parameters.Length),
                    Expression.Constant(2)),
            };

            Expression typedDel = Expression.Convert(delParam, delegateType);
            var argExprs = new Expression[parameters.Length];
            for (int i = 0; i < parameters.Length; i++)
            {
                Type paramType = parameters[i].ParameterType;
                argExprs[i] = TypedBridgeEmit.PopArg(L, i + 2, paramType);
            }

            Expression call = Expression.Call(typedDel, invoke, argExprs);
            if (invoke.ReturnType == typeof(void))
            {
                exprs.Add(call);
                exprs.Add(Expression.Constant(0));
            }
            else
            {
                ParameterExpression result = Expression.Variable(invoke.ReturnType, "result");
                exprs.Add(Expression.Assign(result, call));
                exprs.Add(TypedBridgeEmit.PushMethodReturn(L, invoke, result));
                return Expression.Lambda<Func<Delegate, IntPtr, int>>(
                    Expression.Block(new[] { result }, exprs),
                    delParam,
                    L).Compile();
            }

            return Expression.Lambda<Func<Delegate, IntPtr, int>>(
                Expression.Block(exprs),
                delParam,
                L).Compile();
        }

        /// <summary>
        /// Fallback for byref / unsupported signatures: cached MethodInfo.Invoke (still faster than DynamicInvoke).
        /// </summary>
        private static Func<Delegate, IntPtr, int> BuildReflectiveInvoker(
            MethodInfo invoke,
            ParameterInfo[] parameters)
        {
            Type returnType = invoke.ReturnType;
            LuaMarshalBinding returnBinding = returnType == typeof(void)
                ? LuaMarshalBinding.Default
                : LuaMarshalAsValidation.Current.ResolveReturnBinding(invoke, LuaMarshalDirection.CSharpToLua);
            var paramBindings = new LuaMarshalBinding[parameters.Length];
            var outBindings = new LuaMarshalBinding[parameters.Length];
            for (int i = 0; i < parameters.Length; i++)
            {
                paramBindings[i] = LuaMarshalAsValidation.Current.ResolveParameterBinding(
                    parameters[i], invoke, LuaMarshalDirection.LuaToCSharp);
                if (parameters[i].ParameterType.IsByRef && (parameters[i].IsOut || !parameters[i].IsIn))
                {
                    Type elem = parameters[i].ParameterType.GetElementType();
                    outBindings[i] = LuaMarshalAsValidation.Current.ResolveParameterBinding(
                        parameters[i], invoke, LuaMarshalDirection.CSharpToLua, elem);
                }
            }

            bool hasOptional = DefaultParameterUtil.HasOptionalDefaults(invoke);
            object[] cachedDefaults = hasOptional ? DefaultParameterUtil.GetCachedDefaults(invoke) : null;
            int minArgs = 0;
            int maxArgs = 0;
            for (int i = 0; i < parameters.Length; i++)
            {
                if (InterpretedMethodInvoker.IsOutParameter(parameters[i]))
                {
                    continue;
                }

                maxArgs++;
                if (!parameters[i].IsOptional)
                {
                    minArgs++;
                }
            }

            return (del, L) =>
            {
                BridgeMarshaling.ValidateArgCountRange(L, minArgs, maxArgs, 2);
                int top = LuaDll.lua_gettop(L);
                var args = new object[parameters.Length];
                IntPtr[] opaqueHandles = null;
                int slot = 2;
                for (int i = 0; i < parameters.Length; i++)
                {
                    ParameterInfo p = parameters[i];
                    Type pType = p.ParameterType;
                    if (InterpretedMethodInvoker.IsOutParameter(p))
                    {
                        Type elem = pType.GetElementType();
                        args[i] = elem != null && elem.IsValueType ? Activator.CreateInstance(elem) : null;
                        continue;
                    }

                    if (pType.IsByRef)
                    {
                        Type elem = pType.GetElementType();
                        if (slot <= top && LuaDll.lua_type(L, slot) == LuaDataType.LightUserData)
                        {
                            IntPtr handle = LuaDll.lua_touserdata(L, slot);
                            if (StructOpaqueScope.TryResolve(handle, elem, out object opaqueVal))
                            {
                                if (opaqueHandles == null) opaqueHandles = new IntPtr[parameters.Length];
                                opaqueHandles[i] = handle;
                                args[i] = opaqueVal;
                                slot++;
                                continue;
                            }
                        }

                        args[i] = slot <= top
                            ? CompositeMarshal.Pop(L, slot++, elem, paramBindings[i])
                            : (elem != null && elem.IsValueType ? Activator.CreateInstance(elem) : null);
                        continue;
                    }

                    if (slot <= top)
                    {
                        args[i] = CompositeMarshal.Pop(L, slot++, pType, paramBindings[i]);
                    }
                    else if (cachedDefaults != null && i < cachedDefaults.Length && !ReferenceEquals(cachedDefaults[i], Missing.Value))
                    {
                        args[i] = cachedDefaults[i];
                    }
                    else
                    {
                        LuaCallbackBoundary.Throw($"zlua argument mismatch: missing argument for delegate parameter {i}");
                    }
                }

                object result = invoke.Invoke(del, args);
                int neededPushSlots = (returnType != typeof(void) ? (returnBinding.StackSlots > 0 ? returnBinding.StackSlots : 1) : 0) + 4;
                for (int i = 0; i < parameters.Length; i++)
                {
                    if (outBindings[i] != null)
                    {
                        neededPushSlots += outBindings[i].StackSlots > 0 ? outBindings[i].StackSlots : 1;
                    }
                }

                if (LuaDll.lua_checkstack(L, neededPushSlots) == 0)
                {
                    LuaCallbackBoundary.Throw("zlua: Lua stack overflow pushing delegate results");
                }

                int pushed = 0;
                if (returnType != typeof(void))
                {
                    pushed += CompositeMarshal.Push(L, result, returnType, returnBinding);
                }

                for (int i = 0; i < parameters.Length; i++)
                {
                    ParameterInfo p = parameters[i];
                    if (!p.ParameterType.IsByRef)
                    {
                        continue;
                    }

                    if (opaqueHandles != null && opaqueHandles[i] != IntPtr.Zero)
                    {
                        StructOpaqueScope.TryUpdate(opaqueHandles[i], args[i]);
                    }
                    else if (p.IsOut || !p.IsIn)
                    {
                        Type elem = p.ParameterType.GetElementType();
                        pushed += CompositeMarshal.Push(L, args[i], elem, outBindings[i] ?? LuaMarshalBinding.Default);
                    }
                }

                return pushed;
            };
        }
    }
}
