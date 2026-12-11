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
using System.Reflection.Emit;
using System.Runtime.InteropServices;
using Unity.Collections.LowLevel.Unsafe;
using ZLua.Marshaling;
using ZLua.Utils;

namespace ZLua.Emit
{
    /// <summary>
    /// In-place ByVal field/method ops: blittable payload or non-blittable companion unbox (no WriteBack).
    /// </summary>
    internal static class ByValInstanceOps
    {
        private static readonly Dictionary<MethodInfo, Func<IntPtr, int, object[], object>> s_blittableInvokers =
            new Dictionary<MethodInfo, Func<IntPtr, int, object[], object>>();
        private static readonly Dictionary<FieldInfo, Func<IntPtr, object>> s_blittableFieldGetters =
            new Dictionary<FieldInfo, Func<IntPtr, object>>();
        private static readonly Dictionary<FieldInfo, Action<IntPtr, object>> s_blittableFieldSetters =
            new Dictionary<FieldInfo, Action<IntPtr, object>>();

        private static readonly MethodInfo AsRefOpen =
            typeof(StructMarshal).GetMethod(
                nameof(StructMarshal.AsRef),
                BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic)
            ?? throw new InvalidOperationException("zlua: StructMarshal.AsRef not found");

        private static readonly MethodInfo PointerArgToNativeIntMethod =
            typeof(PointerMethodInvoker).GetMethod(
                "PointerArgToNativeInt",
                BindingFlags.NonPublic | BindingFlags.Static)
            ?? throw new InvalidOperationException("zlua: PointerArgToNativeInt not found");

        private static readonly MethodInfo BoxNativePointerReturnMethod =
            typeof(PointerMethodInvoker).GetMethod(
                "BoxNativePointerReturn",
                BindingFlags.NonPublic | BindingFlags.Static)
            ?? throw new InvalidOperationException("zlua: BoxNativePointerReturn not found");

        internal static object GetField(IntPtr L, int index, Type structType, FieldInfo field)
        {
            if (!StructMarshal.IsBlittable(structType))
            {
                return field.GetValue(StructMarshal.GetCompanionBoxed(L, index, structType));
            }

            IntPtr data = StructMarshal.GetDataPointer(L, index, structType);
            Func<IntPtr, object> getter;
            lock (s_blittableFieldGetters)
            {
                if (!s_blittableFieldGetters.TryGetValue(field, out getter))
                {
                    getter = CreateBlittableFieldGetter(field);
                    s_blittableFieldGetters[field] = getter;
                }
            }

            return getter(data);
        }

        internal static void SetField(IntPtr L, int index, Type structType, FieldInfo field, object value)
        {
            if (!StructMarshal.IsBlittable(structType))
            {
                field.SetValue(StructMarshal.GetCompanionBoxed(L, index, structType), value);
                return;
            }

            IntPtr data = StructMarshal.GetDataPointer(L, index, structType);
            Type fieldType = field.FieldType;
            if (value == null)
            {
                value = Activator.CreateInstance(fieldType);
            }
            else if (fieldType.IsEnum)
            {
                value = Enum.ToObject(fieldType, value);
            }
            else if (value.GetType() != fieldType)
            {
                value = Convert.ChangeType(value, fieldType, System.Globalization.CultureInfo.InvariantCulture);
            }

            Action<IntPtr, object> setter;
            lock (s_blittableFieldSetters)
            {
                if (!s_blittableFieldSetters.TryGetValue(field, out setter))
                {
                    setter = CreateBlittableFieldSetter(field);
                    s_blittableFieldSetters[field] = setter;
                }
            }

            setter(data, value);
        }

        private static Func<IntPtr, object> CreateBlittableFieldGetter(FieldInfo field)
        {
            var dm = new DynamicMethod(
                $"zlua_byval_get_{field.DeclaringType?.Name}_{field.Name}",
                typeof(object),
                new[] { typeof(IntPtr) },
                typeof(ByValInstanceOps).Module,
                skipVisibility: true);
            ILGenerator il = dm.GetILGenerator();
            il.Emit(OpCodes.Ldarg_0);
            il.Emit(OpCodes.Ldfld, field);
            if (field.FieldType.IsValueType)
            {
                il.Emit(OpCodes.Box, field.FieldType);
            }
            il.Emit(OpCodes.Ret);
            return (Func<IntPtr, object>)dm.CreateDelegate(typeof(Func<IntPtr, object>));
        }

        private static Action<IntPtr, object> CreateBlittableFieldSetter(FieldInfo field)
        {
            var dm = new DynamicMethod(
                $"zlua_byval_set_{field.DeclaringType?.Name}_{field.Name}",
                typeof(void),
                new[] { typeof(IntPtr), typeof(object) },
                typeof(ByValInstanceOps).Module,
                skipVisibility: true);
            ILGenerator il = dm.GetILGenerator();
            il.Emit(OpCodes.Ldarg_0);
            il.Emit(OpCodes.Ldarg_1);
            if (field.FieldType.IsValueType)
            {
                il.Emit(OpCodes.Unbox_Any, field.FieldType);
            }
            else
            {
                il.Emit(OpCodes.Castclass, field.FieldType);
            }
            il.Emit(OpCodes.Stfld, field);
            il.Emit(OpCodes.Ret);
            return (Action<IntPtr, object>)dm.CreateDelegate(typeof(Action<IntPtr, object>));
        }

        internal static object InvokeInstance(IntPtr L, int index, Type structType, MethodInfo method, object[] args)
        {
            if (args == null)
            {
                args = Array.Empty<object>();
            }

            if (!StructMarshal.IsBlittable(structType))
            {
                object companion = StructMarshal.GetCompanionBoxed(L, index, structType);
                if (PointerMarshal.MethodRequiresPointerInvoke(method))
                {
                    return PointerMethodInvoker.Invoke(method, companion, args);
                }

                return method.Invoke(companion, args);
            }

            Func<IntPtr, int, object[], object> invoker;
            lock (s_blittableInvokers)
            {
                if (!s_blittableInvokers.TryGetValue(method, out invoker))
                {
                    invoker = CreateBlittableInvoker(method, structType);
                    s_blittableInvokers[method] = invoker;
                }
            }

            return invoker(L, index, args);
        }

        internal static object InvokePropertyGetter(IntPtr L, int index, Type structType, MethodInfo getter)
        {
            return InvokeInstance(L, index, structType, getter, Array.Empty<object>());
        }

        internal static void InvokePropertySetter(IntPtr L, int index, Type structType, MethodInfo setter, object value)
        {
            InvokeInstance(L, index, structType, setter, new[] { value });
        }

        private static Func<IntPtr, int, object[], object> CreateBlittableInvoker(MethodInfo method, Type structType)
        {
            DynamicMethod dm = new DynamicMethod(
                $"zlua_byval_{structType.Name}_{method.Name}",
                typeof(object),
                new[] { typeof(IntPtr), typeof(int), typeof(object[]) },
                typeof(ByValInstanceOps).Module,
                skipVisibility: true);

            ILGenerator il = dm.GetILGenerator();
            MethodInfo asRef = AsRefOpen.MakeGenericMethod(structType);

            // this = ref StructMarshal.AsRef<T>(L, index)
            il.Emit(OpCodes.Ldarg_0);
            il.Emit(OpCodes.Ldarg_1);
            il.Emit(OpCodes.Call, asRef);

            ParameterInfo[] parameters = method.GetParameters();
            LocalBuilder[] byRefLocals = null;
            for (int i = 0; i < parameters.Length; i++)
            {
                Type paramType = parameters[i].ParameterType;
                if (paramType.IsByRef)
                {
                    Type elementType = paramType.GetElementType();
                    if (byRefLocals == null)
                    {
                        byRefLocals = new LocalBuilder[parameters.Length];
                    }

                    LocalBuilder local = il.DeclareLocal(elementType);
                    byRefLocals[i] = local;
                    if (!parameters[i].IsOut)
                    {
                        EmitLoadArg(il, elementType, i);
                        il.Emit(OpCodes.Stloc, local);
                    }

                    il.Emit(OpCodes.Ldloca, local);
                }
                else
                {
                    EmitLoadArg(il, paramType, i);
                }
            }

            il.Emit(OpCodes.Call, method);
            EmitBoxReturn(il, method.ReturnType);

            if (byRefLocals != null)
            {
                LocalBuilder retLocal = il.DeclareLocal(typeof(object));
                il.Emit(OpCodes.Stloc, retLocal);
                for (int i = 0; i < parameters.Length; i++)
                {
                    LocalBuilder local = byRefLocals[i];
                    if (local == null)
                    {
                        continue;
                    }

                    Type elementType = parameters[i].ParameterType.GetElementType();
                    il.Emit(OpCodes.Ldarg_2);
                    il.Emit(OpCodes.Ldc_I4, i);
                    il.Emit(OpCodes.Ldloc, local);
                    if (PointerMarshal.IsPointerLikeType(elementType))
                    {
                        if (IntPtr.Size == 8)
                        {
                            il.Emit(OpCodes.Conv_I8);
                        }
                        else
                        {
                            il.Emit(OpCodes.Conv_I4);
                            il.Emit(OpCodes.Conv_I8);
                        }

                        il.Emit(OpCodes.Call, BoxNativePointerReturnMethod);
                    }
                    else if (elementType.IsValueType)
                    {
                        il.Emit(OpCodes.Box, elementType);
                    }

                    il.Emit(OpCodes.Stelem_Ref);
                }

                il.Emit(OpCodes.Ldloc, retLocal);
            }

            il.Emit(OpCodes.Ret);

            return (Func<IntPtr, int, object[], object>)dm.CreateDelegate(
                typeof(Func<IntPtr, int, object[], object>));
        }

        private static void EmitLoadArg(ILGenerator il, Type parameterType, int index)
        {
            if (parameterType.IsByRef)
            {
                throw new NotSupportedException($"zlua byval invoke: by-ref parameter {parameterType.FullName}");
            }

            il.Emit(OpCodes.Ldarg_2);
            il.Emit(OpCodes.Ldc_I4, index);
            il.Emit(OpCodes.Ldelem_Ref);

            if (PointerMarshal.IsPointerLikeType(parameterType))
            {
                il.Emit(OpCodes.Call, PointerArgToNativeIntMethod);
                il.Emit(OpCodes.Conv_I);
                return;
            }

            // ECMA-335 III.4.33: unbox.any on Nullable<T> natively maps null -> default(Nullable<T>)
            // and boxed T -> new Nullable<T>(T). Never unwrap to T, which would push the wrong stack type.
            if (parameterType.IsEnum || parameterType.IsValueType)
            {
                il.Emit(OpCodes.Unbox_Any, parameterType);
                return;
            }

            Label hasValue = il.DefineLabel();
            Label done = il.DefineLabel();
            il.Emit(OpCodes.Dup);
            il.Emit(OpCodes.Brtrue_S, hasValue);
            il.Emit(OpCodes.Pop);
            il.Emit(OpCodes.Ldnull);
            il.Emit(OpCodes.Br_S, done);
            il.MarkLabel(hasValue);
            il.Emit(OpCodes.Castclass, parameterType);
            il.MarkLabel(done);
        }

        private static void EmitBoxReturn(ILGenerator il, Type returnType)
        {
            if (returnType == typeof(void))
            {
                il.Emit(OpCodes.Ldnull);
                return;
            }

            if (PointerMarshal.IsPointerLikeType(returnType))
            {
                if (IntPtr.Size == 8)
                {
                    il.Emit(OpCodes.Conv_I8);
                }
                else
                {
                    il.Emit(OpCodes.Conv_I4);
                    il.Emit(OpCodes.Conv_I8);
                }

                il.Emit(OpCodes.Call, BoxNativePointerReturnMethod);
                return;
            }

            if (returnType.IsValueType)
            {
                il.Emit(OpCodes.Box, returnType);
                return;
            }

            il.Emit(OpCodes.Castclass, typeof(object));
        }
    }
}
