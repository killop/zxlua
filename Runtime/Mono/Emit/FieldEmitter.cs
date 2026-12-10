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
using System.Linq.Expressions;
using System.Reflection;
using System.Reflection.Emit;
using ZLua.Marshaling;
using ZLua.Utils;

namespace ZLua.Emit
{
    internal static class FieldEmitter
    {
        internal static void Write(IntPtr L, int getterTableRef, int setterTableRef, FieldInfo field, bool isStatic, bool isByVal)
        {
            if (field == null)
            {
                return;
            }

            if (!BridgeMarshaling.IsSupportedType(field.FieldType))
            {
                // Soft-skip: cannot throw under reverse P/Invoke (Tuanjie Mono SIGSEGV).
                return;
            }

            ClosurePin.WriteToTable(
                L,
                getterTableRef,
                field.Name,
                CreateLazyAccessor(getterTableRef, field.Name, () => CompileGetter(field, isStatic, isByVal)));

            if (!field.IsInitOnly && !field.IsLiteral)
            {
                ClosurePin.WriteToTable(
                    L,
                    setterTableRef,
                    field.Name,
                    CreateLazyAccessor(setterTableRef, field.Name, () => CompileSetter(field, isStatic, isByVal)));
            }
        }

        private static LuaMarshalBinding ResolveFieldBinding(FieldInfo field, LuaMarshalDirection direction)
        {
            return LuaMarshalAsValidation.Current.ResolveMemberBinding(field, direction);
        }

        private sealed class LazyAccessorBind
        {
            public int TableRef;
            public string Name;
            public Func<LuaCSFunction> Factory;
            public readonly object Gate = new object();
            public volatile LuaCSFunction Compiled;
        }

        private static LuaCSFunction CreateLazyAccessor(int tableRef, string name, Func<LuaCSFunction> factory)
        {
            var bind = new LazyAccessorBind
            {
                TableRef = tableRef,
                Name = name,
                Factory = factory,
            };

            return L =>
            {
                LuaCSFunction compiled = bind.Compiled;
                if (compiled == null)
                {
                    lock (bind.Gate)
                    {
                        compiled = bind.Compiled;
                        if (compiled == null)
                        {
                            try
                            {
                                compiled = bind.Factory();
                                ClosurePin.WriteToTable(L, bind.TableRef, bind.Name, compiled);
                                bind.Compiled = compiled;
                            }
                            catch (Exception ex)
                            {
                                LuaCallbackBoundary.Enter();
                                try
                                {
                                    return LuaCallbackBoundary.ToLuaError(L, ex);
                                }
                                finally
                                {
                                    LuaCallbackBoundary.Leave();
                                }
                            }
                        }
                    }
                }

                return compiled(L);
            };
        }

        private static LuaCSFunction CompileGetter(FieldInfo field, bool isStatic, bool isByVal)
        {
            LuaMarshalBinding binding = ResolveFieldBinding(field, LuaMarshalDirection.CSharpToLua);
            if (binding.IsComposite || binding.MarshalType == LuaMarshalType.ActualTypeUserData)
            {
                return CompileGetterInterpreted(field, isStatic, isByVal, binding);
            }

            // Const / enum literal fields have no runtime storage address; Expression.Field fails on them.
            if (field.IsLiteral)
            {
                object literalValue = field.GetValue(null);
                Type literalType = field.FieldType;
                return Wrap(L =>
                {
                    if (binding.MarshalType == LuaMarshalType.Bytes)
                    {
                        if (literalType == typeof(string))
                        {
                            BytesMarshal.PushStringAsOctets(L, literalValue as string);
                            return 1;
                        }

                        if (literalType == typeof(byte[]))
                        {
                            BytesMarshal.PushByteArray(L, literalValue as byte[]);
                            return 1;
                        }
                    }

                    if (binding.MarshalType == LuaMarshalType.UserData)
                    {
                        ObjectMarshal.Push(L, literalValue, literalType);
                        return 1;
                    }

                    TypedMarshal.PushObject(L, literalValue, literalType);
                    return 1;
                });
            }

            Type declaringType = field.DeclaringType;
            Type fieldType = field.FieldType;
            if (PointerMarshal.IsPointerLikeType(fieldType))
            {
                return CompilePointerGetter(field, isStatic, isByVal);
            }

            ParameterExpression L = Expression.Parameter(typeof(IntPtr), "L");

            Expression value;
            if (isStatic)
            {
                value = Expression.Field(null, field);
            }
            else if (isByVal && declaringType.IsValueType)
            {
                value = Expression.Call(
                    EmitMethods.ByValGetField,
                    L,
                    Expression.Constant(1),
                    Expression.Constant(declaringType, typeof(Type)),
                    Expression.Constant(field, typeof(FieldInfo)));
            }
            else
            {
                Expression targetObj = Expression.Call(
                    EmitMethods.PopTarget,
                    L,
                    Expression.Constant(1),
                    Expression.Constant(declaringType, typeof(Type)),
                    Expression.Constant(false));
                value = Expression.Field(Expression.Convert(targetObj, declaringType), field);
            }

            Expression body = TypedBridgeEmit.PushMember(L, fieldType, value, binding);

            Func<IntPtr, int> core = Expression.Lambda<Func<IntPtr, int>>(body, L).Compile();
            return Wrap(core);
        }

        private static LuaCSFunction CompileGetterInterpreted(
            FieldInfo field,
            bool isStatic,
            bool isByVal,
            LuaMarshalBinding binding)
        {
            Type declaringType = field.DeclaringType;
            Type fieldType = field.FieldType;
            return Wrap(L =>
            {
                object value;
                if (isStatic)
                {
                    value = field.GetValue(null);
                }
                else if (isByVal && declaringType != null && declaringType.IsValueType)
                {
                    value = ByValInstanceOps.GetField(L, 1, declaringType, field);
                }
                else
                {
                    object target = BridgeMarshaling.PopTarget(L, 1, declaringType, isByVal: false);
                    value = field.GetValue(target);
                }

                return CompositeMarshal.Push(L, value, fieldType, binding);
            });
        }

        private static LuaCSFunction CompileSetter(FieldInfo field, bool isStatic, bool isByVal)
        {
            LuaMarshalBinding binding = ResolveFieldBinding(field, LuaMarshalDirection.LuaToCSharp);
            if (binding.IsComposite || binding.MarshalType == LuaMarshalType.ActualTypeUserData)
            {
                return CompileSetterInterpreted(field, isStatic, isByVal, binding);
            }

            Type declaringType = field.DeclaringType;
            Type fieldType = field.FieldType;
            if (PointerMarshal.IsPointerLikeType(fieldType))
            {
                return CompilePointerSetter(field, isStatic, isByVal);
            }

            ParameterExpression L = Expression.Parameter(typeof(IntPtr), "L");

            Expression typedValue = TypedBridgeEmit.PopMember(L, 2, fieldType, binding);

            Expression body;
            if (isStatic)
            {
                body = Expression.Block(
                    Expression.Assign(Expression.Field(null, field), typedValue),
                    Expression.Constant(0));
            }
            else if (isByVal && declaringType.IsValueType)
            {
                Expression valueObj = Expression.Convert(typedValue, typeof(object));
                body = Expression.Block(
                    Expression.Call(
                        EmitMethods.ByValSetField,
                        L,
                        Expression.Constant(1),
                        Expression.Constant(declaringType, typeof(Type)),
                        Expression.Constant(field, typeof(FieldInfo)),
                        valueObj),
                    Expression.Constant(0));
            }
            else
            {
                Expression targetObj = Expression.Call(
                    EmitMethods.PopTarget,
                    L,
                    Expression.Constant(1),
                    Expression.Constant(declaringType, typeof(Type)),
                    Expression.Constant(false));
                body = Expression.Block(
                    Expression.Assign(
                        Expression.Field(Expression.Convert(targetObj, declaringType), field),
                        typedValue),
                    Expression.Constant(0));
            }

            Func<IntPtr, int> core = Expression.Lambda<Func<IntPtr, int>>(body, L).Compile();
            return Wrap(core);
        }

        private static LuaCSFunction CompileSetterInterpreted(
            FieldInfo field,
            bool isStatic,
            bool isByVal,
            LuaMarshalBinding binding)
        {
            Type declaringType = field.DeclaringType;
            Type fieldType = field.FieldType;
            return Wrap(L =>
            {
                object value = CompositeMarshal.Pop(L, 2, fieldType, binding);
                if (isStatic)
                {
                    field.SetValue(null, value);
                }
                else if (isByVal && declaringType != null && declaringType.IsValueType)
                {
                    ByValInstanceOps.SetField(L, 1, declaringType, field, value);
                }
                else
                {
                    object target = BridgeMarshaling.PopTarget(L, 1, declaringType, isByVal: false);
                    field.SetValue(target, value);
                }

                return 0;
            });
        }

        private static LuaCSFunction CompilePointerGetter(FieldInfo field, bool isStatic, bool isByVal)
        {
            Type declaringType = field.DeclaringType;
            var dm = new DynamicMethod(
                $"zlua_ptr_get_{declaringType?.Name}_{field.Name}",
                typeof(long),
                new[] { typeof(object) },
                typeof(FieldEmitter).Module,
                skipVisibility: true);
            ILGenerator il = dm.GetILGenerator();
            if (isStatic)
            {
                il.Emit(OpCodes.Ldsfld, field);
            }
            else
            {
                il.Emit(OpCodes.Ldarg_0);
                if (declaringType.IsValueType)
                {
                    il.Emit(OpCodes.Unbox, declaringType);
                }
                else
                {
                    il.Emit(OpCodes.Castclass, declaringType);
                }

                il.Emit(OpCodes.Ldfld, field);
            }

            if (IntPtr.Size == 8)
            {
                il.Emit(OpCodes.Conv_I8);
            }
            else
            {
                il.Emit(OpCodes.Conv_I4);
                il.Emit(OpCodes.Conv_I8);
            }

            il.Emit(OpCodes.Ret);
            var getter = (Func<object, long>)dm.CreateDelegate(typeof(Func<object, long>));

            return Wrap(L =>
            {
                long addr;
                if (isStatic)
                {
                    addr = getter(null);
                }
                else if (isByVal && declaringType != null && declaringType.IsValueType)
                {
                    if (StructMarshal.IsBlittable(declaringType))
                    {
                        unsafe
                        {
                            IntPtr data = StructMarshal.GetDataPointer(L, 1, declaringType);
                            IntPtr fieldPtr = (IntPtr)((byte*)data + Unity.Collections.LowLevel.Unsafe.UnsafeUtility.GetFieldOffset(field));
                            addr = (*(IntPtr*)fieldPtr).ToInt64();
                        }
                    }
                    else
                    {
                        addr = getter(StructMarshal.GetCompanionBoxed(L, 1, declaringType));
                    }
                }
                else
                {
                    object target = BridgeMarshaling.PopTarget(L, 1, declaringType, isByVal: false);
                    addr = getter(target);
                }

                PointerMarshal.PushPointer(L, new IntPtr(addr));
                return 1;
            });
        }

        private static LuaCSFunction CompilePointerSetter(FieldInfo field, bool isStatic, bool isByVal)
        {
            Type declaringType = field.DeclaringType;
            var dm = new DynamicMethod(
                $"zlua_ptr_set_{declaringType?.Name}_{field.Name}",
                typeof(void),
                new[] { typeof(object), typeof(long) },
                typeof(FieldEmitter).Module,
                skipVisibility: true);
            ILGenerator il = dm.GetILGenerator();
            if (isStatic)
            {
                il.Emit(OpCodes.Ldarg_1);
                il.Emit(OpCodes.Conv_I);
                il.Emit(OpCodes.Stsfld, field);
            }
            else
            {
                il.Emit(OpCodes.Ldarg_0);
                if (declaringType.IsValueType)
                {
                    il.Emit(OpCodes.Unbox, declaringType);
                }
                else
                {
                    il.Emit(OpCodes.Castclass, declaringType);
                }

                il.Emit(OpCodes.Ldarg_1);
                il.Emit(OpCodes.Conv_I);
                il.Emit(OpCodes.Stfld, field);
            }

            il.Emit(OpCodes.Ret);
            var setter = (Action<object, long>)dm.CreateDelegate(typeof(Action<object, long>));

            return Wrap(L =>
            {
                IntPtr addr = PointerMarshal.PopPointer(L, 2);
                if (isStatic)
                {
                    setter(null, addr.ToInt64());
                }
                else if (isByVal && declaringType != null && declaringType.IsValueType)
                {
                    if (StructMarshal.IsBlittable(declaringType))
                    {
                        unsafe
                        {
                            IntPtr data = StructMarshal.GetDataPointer(L, 1, declaringType);
                            IntPtr fieldPtr = (IntPtr)((byte*)data + Unity.Collections.LowLevel.Unsafe.UnsafeUtility.GetFieldOffset(field));
                            *(IntPtr*)fieldPtr = addr;
                        }
                    }
                    else
                    {
                        setter(StructMarshal.GetCompanionBoxed(L, 1, declaringType), addr.ToInt64());
                    }
                }
                else
                {
                    object target = BridgeMarshaling.PopTarget(L, 1, declaringType, isByVal: false);
                    setter(target, addr.ToInt64());
                }

                return 0;
            });
        }

        private static LuaCSFunction Wrap(Func<IntPtr, int> core)
        {
            return L =>
            {
                LuaCallbackBoundary.Enter();
                try
                {
                    try
                    {
                        int nrets = core(L);
                        if (NestedLuaCallPendingError.TryTake(out string pending))
                        {
                            return LuaDllExtension.error(L, pending);
                        }

                        return nrets;
                    }
                    catch (Exception ex)
                    {
                        return LuaCallbackBoundary.ToLuaError(L, ex);
                    }
                }
                finally
                {
                    LuaCallbackBoundary.Leave();
                }
            };
        }
    }
}
