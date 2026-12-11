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
using System.Reflection;
using ZLua.Marshaling;
using ZLua.Mt;
using ZLua.Utils;

namespace ZLua.Emit
{
    /// <summary>
    /// Interpreted Lua→C# method bridge for Table / UnpackedValues (stack-cursor + Σ stackSlots).
    /// </summary>
    internal static class InterpretedMethodInvoker
    {
        /// <summary>
        /// Exact-length buffers: <see cref="MethodInfo.Invoke"/> requires args.Length == parameter count.
        /// Idle arrays indexed by length. Renting removes a buffer from the pool so
        /// same-thread reentry cannot overwrite an active invocation's arguments.
        /// </summary>
        [ThreadStatic]
        private static Stack<object[]>[] s_argsByLength;

        /// <summary>
        /// Lua→C# <c>out</c>: omitted from arity / Pop; pushed as multi-return after Invoke (spec 03-BYREF §5).
        /// </summary>
        internal static bool IsOutParameter(ParameterInfo parameter)
        {
            return parameter != null
                && parameter.ParameterType.IsByRef
                && parameter.IsOut;
        }

        internal static bool IsReadOnlyInParameter(ParameterInfo parameter)
        {
            return parameter != null
                && parameter.ParameterType.IsByRef
                && parameter.IsIn
                && !parameter.IsOut
                && parameter.IsDefined(typeof(System.Runtime.CompilerServices.IsReadOnlyAttribute), inherit: false);
        }

        internal static bool IsByRefOutputParameter(ParameterInfo parameter)
        {
            return parameter != null
                && parameter.ParameterType.IsByRef
                && !IsReadOnlyInParameter(parameter);
        }

        private static object[] RentArgs(int length)
        {
            if (length < 0)
            {
                throw new ArgumentOutOfRangeException(nameof(length));
            }

            Stack<object[]>[] byLength = s_argsByLength;
            if (byLength == null || byLength.Length <= length)
            {
                int newLen = Math.Max(length + 1, 16);
                if (byLength != null && byLength.Length > newLen)
                {
                    newLen = byLength.Length;
                }

                var grown = new Stack<object[]>[newLen];
                if (byLength != null)
                {
                    Array.Copy(byLength, grown, byLength.Length);
                }

                s_argsByLength = byLength = grown;
            }

            Stack<object[]> pool = byLength[length];
            if (pool == null)
            {
                pool = byLength[length] = new Stack<object[]>();
            }

            return pool.Count != 0 ? pool.Pop() : new object[length];
        }

        private static void ReturnArgs(object[] args)
        {
            Array.Clear(args, 0, args.Length);
            s_argsByLength[args.Length].Push(args);
        }

        internal static bool NeedsInterpreted(MethodBase method)
        {
            if (method == null)
            {
                return false;
            }

            ParameterInfo[] parameters = method.GetParameters();
            for (int i = 0; i < parameters.Length; i++)
            {
                if (parameters[i].ParameterType.IsByRef)
                {
                    return true;
                }

                LuaMarshalBinding binding = LuaMarshalAsValidation.Current.ResolveParameterBinding(
                    parameters[i],
                    method,
                    LuaMarshalDirection.LuaToCSharp);
                if (binding.IsComposite || binding.MarshalType == LuaMarshalType.Bytes || binding.MarshalType == LuaMarshalType.UserData)
                {
                    return true;
                }
            }

            if (method is MethodInfo methodInfo && methodInfo.ReturnType != typeof(void))
            {
                LuaMarshalBinding ret = LuaMarshalAsValidation.Current.ResolveReturnBinding(
                    methodInfo,
                    LuaMarshalDirection.CSharpToLua);
                if (ret.IsComposite)
                {
                    return true;
                }

                // Bytes / UserData / ActualTypeUserData have typed return pushes; keep interpreted fallback
                // when the typed emitter cannot bind the signature (e.g. unsupported return/param shape).
                if ((ret.MarshalType == LuaMarshalType.ActualTypeUserData
                        || ret.MarshalType == LuaMarshalType.Bytes
                        || ret.MarshalType == LuaMarshalType.UserData)
                    && !BridgeMarshaling.CanExpressionEmitSignature(method))
                {
                    return true;
                }
            }

            return false;
        }

        internal static bool CanBind(MethodBase method)
        {
            if (method == null)
            {
                return false;
            }

            ParameterInfo[] parameters = method.GetParameters();
            for (int i = 0; i < parameters.Length; i++)
            {
                Type paramType = parameters[i].ParameterType;
                if (paramType.IsByRef)
                {
                    paramType = paramType.GetElementType();
                }

                if (PointerMarshal.TryGetRejectMessage(paramType, out _))
                {
                    return false;
                }
            }

            if (method is MethodInfo mi && mi.ReturnType != typeof(void))
            {
                if (mi.ReturnType.IsByRef || PointerMarshal.TryGetRejectMessage(mi.ReturnType, out _))
                {
                    return false;
                }
            }

            return NeedsInterpreted(method) || BridgeMarshaling.CanExpressionEmit(method);
        }

        /// <summary>
        /// Lua arity treating <c>params T[]</c> as one logical slot for min/default math
        /// (runtime expand uses <see cref="GetMaxLuaArity"/>). Extension methods omit CLR param 0 (this).
        /// <c>out</c> parameters contribute 0 slots (spec 03-BYREF §5 / 04-METHOD-OVERLOAD §3.3).
        /// </summary>
        internal static int GetLuaArity(MethodBase method)
        {
            ParameterInfo[] parameters = method.GetParameters();
            int start = ExtensionMethodUtil.IsExtensionMethod(method) ? 1 : 0;
            int slots = 0;
            for (int i = start; i < parameters.Length; i++)
            {
                if (IsOutParameter(parameters[i]))
                {
                    continue;
                }

                LuaMarshalBinding binding = LuaMarshalAsValidation.Current.ResolveParameterBinding(
                    parameters[i],
                    method,
                    LuaMarshalDirection.LuaToCSharp);
                slots += binding.StackSlots;
            }

            return slots;
        }

        internal static int GetOutParamCount(MethodBase method)
        {
            ParameterInfo[] parameters = method.GetParameters();
            int start = ExtensionMethodUtil.IsExtensionMethod(method) ? 1 : 0;
            int count = 0;
            for (int i = start; i < parameters.Length; i++)
            {
                if (IsOutParameter(parameters[i]))
                {
                    count++;
                }
            }

            return count;
        }

        /// <summary>
        /// Inclusive max Lua arg count for validate / GTAP. Unbounded when the method has params.
        /// Accepts up to <see cref="GetOutParamCount"/> trailing placeholder args for xLua <c>out</c> compat.
        /// </summary>
        internal static int GetMaxLuaArity(MethodBase method)
        {
            if (ParamsArrayUtil.HasParamsArray(method))
            {
                return int.MaxValue;
            }

            return GetLuaArity(method) + GetOutParamCount(method);
        }

        internal static void GetMethodArityRange(MethodInfo method, bool isStatic, out int min, out int max)
        {
            min = DefaultParameterUtil.GetMinLuaArity(method);
            max = GetMaxLuaArity(method);
            if (isStatic && ExtensionMethodUtil.IsExtensionMethod(method))
            {
                // The usual arity excludes "this". A call on the static class supplies it explicitly.
                ParameterInfo receiver = method.GetParameters()[0];
                int slots = LuaMarshalAsValidation.Current.ResolveParameterBinding(
                    receiver, method, LuaMarshalDirection.LuaToCSharp).StackSlots;
                min += slots;
                if (max != int.MaxValue)
                {
                    max += slots;
                }
            }
        }

        internal static Func<IntPtr, int> CompileMethod(MethodInfo method, bool isStatic, bool isByVal, bool skipStaticColonCheck = false)
        {
            ParameterInfo[] parameters = method.GetParameters();
            var paramBindings = new LuaMarshalBinding[parameters.Length];
            for (int i = 0; i < parameters.Length; i++)
            {
                paramBindings[i] = LuaMarshalAsValidation.Current.ResolveParameterBinding(
                    parameters[i],
                    method,
                    LuaMarshalDirection.LuaToCSharp);
            }

            LuaMarshalBinding returnBinding = method.ReturnType == typeof(void)
                ? LuaMarshalBinding.Default
                : LuaMarshalAsValidation.Current.ResolveReturnBinding(method, LuaMarshalDirection.CSharpToLua);

            var outBindings = new LuaMarshalBinding[parameters.Length];
            bool isExtension = !isStatic && ExtensionMethodUtil.IsExtensionMethod(method);
            int byRefStart = isExtension ? 1 : 0;
            for (int i = byRefStart; i < parameters.Length; i++)
            {
                if (!IsByRefOutputParameter(parameters[i]))
                {
                    continue;
                }

                Type elementType = parameters[i].ParameterType.GetElementType();
                outBindings[i] = LuaMarshalAsValidation.Current.ResolveParameterBinding(
                    parameters[i],
                    method,
                    LuaMarshalDirection.CSharpToLua,
                    elementType);
            }

            bool requiresPointerInvoke = PointerMarshal.MethodRequiresPointerInvoke(method);
            int baseArgStart = isStatic ? 1 : 2;
            GetMethodArityRange(method, isStatic, out int minArgs, out int maxArgs);
            Type firstParamType = GetFirstLuaParamType(parameters, isExtension ? 1 : 0);
            object[] cachedDefaults = DefaultParameterUtil.HasOptionalDefaults(method)
                || ParamsArrayUtil.HasParamsArray(method)
                ? DefaultParameterUtil.GetCachedDefaults(method)
                : null;
            Type declaringType = method.DeclaringType;

            return L =>
            {
                int argStart = (isStatic && !skipStaticColonCheck && ShouldSkipStaticColonSelf(L, declaringType, firstParamType, minArgs, maxArgs))
                    ? 2
                    : baseArgStart;
                BridgeMarshaling.ValidateArgCountRange(L, minArgs, maxArgs, argStart);

                if (isExtension)
                {
                    object[] invokeArgs = PopExtensionArgs(L, argStart, parameters, paramBindings, cachedDefaults, out int[] extRefSlots);
                    try
                    {
                        object returnValue = requiresPointerInvoke
                            ? PointerMethodInvoker.Invoke(method, null, invokeArgs)
                            : method.Invoke(null, invokeArgs);
                        WriteBackRefByValStructs(L, parameters, extRefSlots, invokeArgs, startIndex: 0);
                        return PushInvokeResults(
                            L, method, parameters, returnValue, invokeArgs, returnBinding, outBindings, byRefStart);
                    }
                    finally
                    {
                        ReturnArgs(invokeArgs);
                    }
                }

                object target = null;
                if (!isStatic)
                {
                    if (isByVal && declaringType != null && declaringType.IsValueType)
                    {
                        object[] args = PopArgs(L, argStart, parameters, paramBindings, cachedDefaults, out int[] byValRefSlots);
                        try
                        {
                            object result = ByValInstanceOps.InvokeInstance(L, 1, declaringType, method, args);
                            WriteBackRefByValStructs(L, parameters, byValRefSlots, args, startIndex: 0);
                            return PushInvokeResults(
                                L, method, parameters, result, args, returnBinding, outBindings, byRefStart);
                        }
                        finally
                        {
                            ReturnArgs(args);
                        }
                    }

                    target = BridgeMarshaling.PopTarget(L, 1, declaringType, isByVal: false);
                }

                object[] invokeArgsNormal = PopArgs(L, argStart, parameters, paramBindings, cachedDefaults, out int[] normalRefSlots);
                try
                {
                    object returnValueNormal = requiresPointerInvoke
                        ? PointerMethodInvoker.Invoke(method, target, invokeArgsNormal)
                        : method.Invoke(target, invokeArgsNormal);
                    WriteBackRefByValStructs(L, parameters, normalRefSlots, invokeArgsNormal, startIndex: 0);
                    return PushInvokeResults(
                        L, method, parameters, returnValueNormal, invokeArgsNormal, returnBinding, outBindings, byRefStart);
                }
                finally
                {
                    ReturnArgs(invokeArgsNormal);
                }
            };
        }

        internal static Func<IntPtr, int> CompileConstructor(ConstructorInfo ctor, Type type)
        {
            ParameterInfo[] parameters = ctor.GetParameters();
            var paramBindings = new LuaMarshalBinding[parameters.Length];
            for (int i = 0; i < parameters.Length; i++)
            {
                paramBindings[i] = LuaMarshalAsValidation.Current.ResolveParameterBinding(
                    parameters[i],
                    ctor,
                    LuaMarshalDirection.LuaToCSharp);
            }

            var outBindings = new LuaMarshalBinding[parameters.Length];
            for (int i = 0; i < parameters.Length; i++)
            {
                if (!IsByRefOutputParameter(parameters[i]))
                {
                    continue;
                }

                Type elementType = parameters[i].ParameterType.GetElementType();
                outBindings[i] = LuaMarshalAsValidation.Current.ResolveParameterBinding(
                    parameters[i],
                    ctor,
                    LuaMarshalDirection.CSharpToLua,
                    elementType);
            }

            const int argStart = 2;
            int maxArgs = GetMaxLuaArity(ctor);
            int minArgs = DefaultParameterUtil.GetMinLuaArity(ctor);
            object[] cachedDefaults = DefaultParameterUtil.HasOptionalDefaults(ctor)
                || ParamsArrayUtil.HasParamsArray(ctor)
                ? DefaultParameterUtil.GetCachedDefaults(ctor)
                : null;

            return L =>
            {
                BridgeMarshaling.ValidateArgCountRange(L, minArgs, maxArgs, argStart);
                object[] args = PopArgs(L, argStart, parameters, paramBindings, cachedDefaults, out int[] ctorRefSlots);
                try
                {
                    object instance = ctor.Invoke(args);
                    WriteBackRefByValStructs(L, parameters, ctorRefSlots, args, startIndex: 0);
                    int neededPushSlots = 1 + 4;
                    for (int i = 0; i < parameters.Length; i++)
                    {
                        if (IsByRefOutputParameter(parameters[i]))
                        {
                            neededPushSlots += outBindings[i] != null && outBindings[i].StackSlots > 0
                                ? outBindings[i].StackSlots
                                : 1;
                        }
                    }

                    if (LuaDll.lua_checkstack(L, neededPushSlots) == 0)
                    {
                        LuaCallbackBoundary.Throw("zlua: Lua stack overflow pushing constructor results");
                    }

                    TypeRegistry.PushConstructorInstance(L, instance, type);
                    int pushed = 1;
                    for (int i = 0; i < parameters.Length; i++)
                    {
                        if (!IsByRefOutputParameter(parameters[i]))
                        {
                            continue;
                        }

                        Type elementType = parameters[i].ParameterType.GetElementType();
                        pushed += CompositeMarshal.Push(L, args[i], elementType, outBindings[i]);
                    }

                    return pushed;
                }
                finally
                {
                    ReturnArgs(args);
                }
            };
        }

        private static object[] PopExtensionArgs(
            IntPtr L,
            int argStart,
            ParameterInfo[] parameters,
            LuaMarshalBinding[] bindings,
            object[] cachedDefaults,
            out int[] refSlots)
        {
            object[] args = RentArgs(parameters.Length);
            refSlots = null;
            try
            {
                // Slot 1 = receiver → CLR param 0 (P0 type; ByObj or ByVal via CompositeMarshal).
                Type p0Type = parameters[0].ParameterType;
                if (p0Type.IsByRef)
                {
                    p0Type = p0Type.GetElementType();
                    if (StructMarshal.IsStructType(p0Type) && !IsReadOnlyInParameter(parameters[0]))
                    {
                        refSlots = new int[parameters.Length];
                        refSlots[0] = 1;
                    }
                }

                args[0] = CompositeMarshal.Pop(L, 1, p0Type, bindings[0]);
                int slot = argStart;
                int top = LuaDll.lua_gettop(L);
                for (int i = 1; i < parameters.Length; i++)
                {
                    int paramSlot = slot;
                    args[i] = PopOne(L, ref slot, top, parameters, bindings, cachedDefaults, i);
                    if (IsByRefStructRefParam(parameters[i]))
                    {
                        if (refSlots == null)
                        {
                            refSlots = new int[parameters.Length];
                        }

                        refSlots[i] = paramSlot;
                    }
                }

                return args;
            }
            catch
            {
                ReturnArgs(args);
                throw;
            }
        }

        private static object[] PopArgs(
            IntPtr L,
            int argStart,
            ParameterInfo[] parameters,
            LuaMarshalBinding[] bindings,
            object[] cachedDefaults,
            out int[] refSlots)
        {
            object[] args = RentArgs(parameters.Length);
            refSlots = null;
            try
            {
                int slot = argStart;
                int top = LuaDll.lua_gettop(L);
                for (int i = 0; i < parameters.Length; i++)
                {
                    int paramSlot = slot;
                    args[i] = PopOne(L, ref slot, top, parameters, bindings, cachedDefaults, i);
                    if (IsByRefStructRefParam(parameters[i]))
                    {
                        if (refSlots == null)
                        {
                            refSlots = new int[parameters.Length];
                        }

                        refSlots[i] = paramSlot;
                    }
                }

                return args;
            }
            catch
            {
                ReturnArgs(args);
                throw;
            }
        }

        private static bool IsByRefStructRefParam(ParameterInfo p)
        {
            return p != null
                && p.ParameterType.IsByRef
                && !p.IsOut
                && !IsReadOnlyInParameter(p)
                && StructMarshal.IsStructType(p.ParameterType.GetElementType());
        }

        private static void WriteBackRefByValStructs(
            IntPtr L,
            ParameterInfo[] parameters,
            int[] refSlots,
            object[] invokeArgs,
            int startIndex)
        {
            if (refSlots == null)
            {
                return;
            }

            for (int i = startIndex; i < parameters.Length; i++)
            {
                int slot = refSlots[i];
                if (slot <= 0)
                {
                    continue;
                }

                Type elemType = parameters[i].ParameterType.GetElementType();
                StructMarshal.TryWriteBackByVal(L, slot, elemType, invokeArgs[i]);
            }
        }

        private static object PopOne(
            IntPtr L,
            ref int slot,
            int top,
            ParameterInfo[] parameters,
            LuaMarshalBinding[] bindings,
            object[] cachedDefaults,
            int paramIndex)
        {
            ParameterInfo parameter = parameters[paramIndex];
            Type paramType = parameter.ParameterType;
            LuaMarshalBinding binding = bindings[paramIndex];

            // out: no Lua slot; Method.Invoke needs a placeholder (value-type boxed default / null).
            if (IsOutParameter(parameter))
            {
                Type elementType = paramType.GetElementType();
                return elementType.IsValueType ? Activator.CreateInstance(elementType) : null;
            }

            if (paramType.IsByRef)
            {
                paramType = paramType.GetElementType();
            }

            if (ParamsArrayUtil.IsParamsParameter(parameter))
            {
                return PopParamsArray(L, ref slot, top, paramType);
            }

            int need = binding.StackSlots > 0 ? binding.StackSlots : 1;
            int available = top >= slot ? top - slot + 1 : 0;
            if (available >= need)
            {
                object value = CompositeMarshal.Pop(L, slot, paramType, binding);
                slot += need;
                return value;
            }

            if (cachedDefaults != null
                && paramIndex < cachedDefaults.Length
                && !ReferenceEquals(cachedDefaults[paramIndex], Missing.Value))
            {
                return cachedDefaults[paramIndex];
            }

            LuaCallbackBoundary.Throw(
                $"zlua argument mismatch: missing argument for parameter {paramIndex}");
            return null;
        }

        private static Type GetFirstLuaParamType(ParameterInfo[] parameters, int start)
        {
            for (int i = start; i < parameters.Length; i++)
            {
                if (IsOutParameter(parameters[i]))
                {
                    continue;
                }

                Type t = parameters[i].ParameterType;
                if (t.IsByRef)
                {
                    t = t.GetElementType();
                }

                if (ParamsArrayUtil.IsParamsParameter(parameters[i]) && t != null && t.IsArray)
                {
                    t = t.GetElementType();
                }

                return t;
            }

            return null;
        }

        internal static bool ShouldSkipStaticColonSelf(
            IntPtr L,
            Type declaringType,
            Type firstParamType,
            int minArgs,
            int maxArgs)
        {
            int top = LuaDll.lua_gettop(L);
            if (top < 1 || LuaDll.lua_type(L, 1) != LuaDataType.Table)
            {
                return false;
            }

            Type tblType = TypeRegistry.GetTypeFromTypeTable(L, 1);
            if (tblType == null)
            {
                return false;
            }

            if (declaringType != null && !declaringType.IsAssignableFrom(tblType))
            {
                return false;
            }

            if (top >= minArgs && top <= maxArgs
                && (firstParamType == typeof(object)
                    || firstParamType == typeof(XLua.LuaTable)
                    || firstParamType == typeof(XLua.LuaBase)))
            {
                return false;
            }

            if (top - 1 < minArgs)
            {
                return false;
            }

            return true;
        }

        /// <summary>
        /// Push CLR return then each <c>out</c>/<c>ref</c> in declaration order (spec 03-BYREF §5).
        /// </summary>
        private static int PushInvokeResults(
            IntPtr L,
            MethodInfo method,
            ParameterInfo[] parameters,
            object returnValue,
            object[] invokeArgs,
            LuaMarshalBinding returnBinding,
            LuaMarshalBinding[] outBindings,
            int firstOutputParameter)
        {
            int neededPushSlots = (method.ReturnType != typeof(void)
                ? (returnBinding != null && returnBinding.StackSlots > 0 ? returnBinding.StackSlots : 1)
                : 0) + 4;
            for (int i = firstOutputParameter; i < parameters.Length; i++)
            {
                if (IsByRefOutputParameter(parameters[i]))
                {
                    neededPushSlots += outBindings[i] != null && outBindings[i].StackSlots > 0
                        ? outBindings[i].StackSlots
                        : 1;
                }
            }

            if (LuaDll.lua_checkstack(L, neededPushSlots) == 0)
            {
                LuaCallbackBoundary.Throw("zlua: Lua stack overflow pushing method results");
            }

            int pushed = CompositeMarshal.Push(L, returnValue, method.ReturnType, returnBinding);
            for (int i = firstOutputParameter; i < parameters.Length; i++)
            {
                if (!IsByRefOutputParameter(parameters[i]))
                {
                    continue;
                }

                Type elementType = parameters[i].ParameterType.GetElementType();
                pushed += CompositeMarshal.Push(L, invokeArgs[i], elementType, outBindings[i]);
            }

            return pushed;
        }

        private static object PopParamsArray(
            IntPtr L,
            ref int slot,
            int top,
            Type arrayType)
        {
            int available = top >= slot ? top - slot + 1 : 0;
            Type elementType = arrayType.GetElementType();
            if (available == 0)
            {
                return Array.CreateInstance(elementType, 0);
            }

            // Single matching szarray userdata → pass through as whole T[] (not table / nil).
            if (available == 1 && ParamsArrayUtil.LooksLikeArrayUserDataArg(L, slot, arrayType))
            {
                Array existing = ArrayMarshal.PopSzArray(L, slot, arrayType);
                slot += 1;
                return existing;
            }

            // Expand: each Lua arg is one T element (nil → null element, not null T[]).
            Array packed = Array.CreateInstance(elementType, available);
            for (int i = 0; i < available; i++)
            {
                ArrayMarshal.SetElement1D(L, packed, i, slot, elementType);
                slot++;
            }

            return packed;
        }
    }
}
