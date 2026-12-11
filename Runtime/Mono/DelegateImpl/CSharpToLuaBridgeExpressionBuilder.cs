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
using System.Linq.Expressions;
using System.Reflection;
using ZLua;
using ZLua.Marshaling;
using ZLua.Utils;

namespace ZLua.DelegateImpl
{
    /// <summary>
    /// Expression trees for C# → Lua compiled delegate bridges (typed push/pop without object[]).
    /// </summary>
    internal static class CSharpToLuaBridgeExpressionBuilder
    {
        private static readonly MethodInfo PushComposite = typeof(CompositeMarshal).GetMethod(
            nameof(CompositeMarshal.Push), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopComposite = typeof(CompositeMarshal).GetMethod(
            nameof(CompositeMarshal.Pop), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PushObjectMethod = typeof(TypedMarshal).GetMethod(
            nameof(TypedMarshal.PushObject),
            BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopObjectMethod = typeof(TypedMarshal).GetMethod(
            nameof(TypedMarshal.PopObject),
            BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopDelegateValueMethod = typeof(ZLua.Lvm.XLuaCompatRuntimeMono).GetMethod(
            nameof(ZLua.Lvm.XLuaCompatRuntimeMono.PopDelegateValue),
            BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PushInt64Method = typeof(PrimitiveMarshal).GetMethod(
            nameof(PrimitiveMarshal.PushInt64), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PushUInt64Method = typeof(PrimitiveMarshal).GetMethod(
            nameof(PrimitiveMarshal.PushUInt64), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PushIntPtrMethod = typeof(PrimitiveMarshal).GetMethod(
            nameof(PrimitiveMarshal.PushIntPtr), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PushUIntPtrMethod = typeof(PrimitiveMarshal).GetMethod(
            nameof(PrimitiveMarshal.PushUIntPtr), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopBoolMethod = typeof(PrimitiveMarshal).GetMethod(
            nameof(PrimitiveMarshal.PopBool), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopInt8Method = typeof(PrimitiveMarshal).GetMethod(
            nameof(PrimitiveMarshal.PopInt8), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopUInt8Method = typeof(PrimitiveMarshal).GetMethod(
            nameof(PrimitiveMarshal.PopUInt8), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopInt16Method = typeof(PrimitiveMarshal).GetMethod(
            nameof(PrimitiveMarshal.PopInt16), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopUInt16Method = typeof(PrimitiveMarshal).GetMethod(
            nameof(PrimitiveMarshal.PopUInt16), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopInt32Method = typeof(PrimitiveMarshal).GetMethod(
            nameof(PrimitiveMarshal.PopInt32), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopUInt32Method = typeof(PrimitiveMarshal).GetMethod(
            nameof(PrimitiveMarshal.PopUInt32), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopInt64Method = typeof(PrimitiveMarshal).GetMethod(
            nameof(PrimitiveMarshal.PopInt64), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopUInt64Method = typeof(PrimitiveMarshal).GetMethod(
            nameof(PrimitiveMarshal.PopUInt64), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopFloatMethod = typeof(PrimitiveMarshal).GetMethod(
            nameof(PrimitiveMarshal.PopFloat), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopDoubleMethod = typeof(PrimitiveMarshal).GetMethod(
            nameof(PrimitiveMarshal.PopDouble), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopIntPtrMethod = typeof(PrimitiveMarshal).GetMethod(
            nameof(PrimitiveMarshal.PopIntPtr), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopUIntPtrMethod = typeof(PrimitiveMarshal).GetMethod(
            nameof(PrimitiveMarshal.PopUIntPtr), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopDecimalMethod = typeof(PrimitiveMarshal).GetMethod(
            nameof(PrimitiveMarshal.PopDecimal),
            BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo LuaPushBoolean = typeof(LuaDll).GetMethod(
            nameof(LuaDll.lua_pushboolean),
            new[] { typeof(IntPtr), typeof(int) });

        private static readonly MethodInfo LuaPushInteger = typeof(LuaDll).GetMethod(
            nameof(LuaDll.lua_pushinteger),
            new[] { typeof(IntPtr), typeof(long) });

        private static readonly MethodInfo LuaPushNumber = typeof(LuaDll).GetMethod(
            nameof(LuaDll.lua_pushnumber),
            new[] { typeof(IntPtr), typeof(double) });

        private static readonly MethodInfo LuaPushNil = typeof(LuaDll).GetMethod(
            nameof(LuaDll.lua_pushnil),
            new[] { typeof(IntPtr) });

        private static readonly MethodInfo LuaPushString = typeof(PrimitiveMarshal).GetMethod(
            nameof(PrimitiveMarshal.PushString), BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo LuaIsNil = typeof(LuaDll).GetMethod(
            nameof(LuaDll.lua_isnil),
            new[] { typeof(IntPtr), typeof(int) });

        private static readonly MethodInfo LuaToBoolean = typeof(LuaDll).GetMethod(
            nameof(LuaDll.lua_toboolean),
            new[] { typeof(IntPtr), typeof(int) });

        private static readonly MethodInfo LuaToInteger = typeof(LuaDll).GetMethod(
            nameof(LuaDll.lua_tointeger),
            new[] { typeof(IntPtr), typeof(int) });

        private static readonly MethodInfo LuaToNumber = typeof(LuaDll).GetMethod(
            nameof(LuaDll.lua_tonumber),
            new[] { typeof(IntPtr), typeof(int) });

        private static readonly MethodInfo ToStringMethod = typeof(LuaDllExtension).GetMethod(
            nameof(LuaDllExtension.tostring),
            new[] { typeof(IntPtr), typeof(int) });

        private static readonly MethodInfo PushByteArrayMethod = typeof(CSharpToLuaMarshaling).GetMethod(
            nameof(CSharpToLuaMarshaling.PushByteArray),
            BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PushStringMethod = typeof(CSharpToLuaMarshaling).GetMethod(
            nameof(CSharpToLuaMarshaling.PushString),
            BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PushObjectMarshalMethod = typeof(CSharpToLuaMarshaling).GetMethod(
            nameof(CSharpToLuaMarshaling.PushObject),
            BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PushByRefOpaqueMethod = typeof(CSharpToLuaMarshaling).GetMethod(
            nameof(CSharpToLuaMarshaling.PushByRefOpaque),
            BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo WriteBackByRefOpaqueMethod = typeof(CSharpToLuaMarshaling).GetMethod(
            nameof(CSharpToLuaMarshaling.WriteBackByRefOpaque),
            BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PushStructMethodDefinition = typeof(CSharpToLuaMarshaling).GetMethod(
            nameof(CSharpToLuaMarshaling.PushStruct),
            BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopByteArrayMethod = typeof(CSharpToLuaMarshaling).GetMethod(
            nameof(CSharpToLuaMarshaling.PopByteArray),
            BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopStringMethod = typeof(CSharpToLuaMarshaling).GetMethod(
            nameof(CSharpToLuaMarshaling.PopString),
            BindingFlags.NonPublic | BindingFlags.Static);

        private static readonly MethodInfo PopObjectMarshalMethod = typeof(CSharpToLuaMarshaling).GetMethod(
            nameof(CSharpToLuaMarshaling.PopObject),
            BindingFlags.NonPublic | BindingFlags.Static);

        internal static LuaMarshalType ResolveMarshalType(ICustomAttributeProvider provider, Type declaredType)
        {
            if (provider != null && provider.IsDefined(typeof(LuaMarshalAsAttribute), inherit: false))
            {
                LuaMarshalAsAttribute attr = null;
                if (provider is MemberInfo mi)
                {
                    attr = mi.GetCustomAttribute<LuaMarshalAsAttribute>(inherit: false);
                }
                else if (provider is ParameterInfo pi)
                {
                    attr = pi.GetCustomAttribute<LuaMarshalAsAttribute>(inherit: false);
                }

                if (attr != null)
                {
                    return NormalizeMarshalType(attr.LuaMarshalType, declaredType);
                }
            }

            return LuaMarshalType.Default;
        }

        internal static LuaMarshalBinding ResolveBinding(ParameterInfo slot, LuaMarshalDirection direction)
        {
            MethodInfo invoke = (MethodInfo)slot.Member;
            bool isReturn = slot.Position < 0;
            LuaMarshalType marshalType = isReturn ? ResolveReturnMarshalType(invoke) : ResolveParameterMarshalType(slot);
            // Only explicit opaque out parameters have an input slot. In particular, an
            // output-only table may name write-only properties that require no getter.
            if (direction == LuaMarshalDirection.CSharpToLua && slot.IsOut && slot.ParameterType.IsByRef
                && marshalType != LuaMarshalType.OpaqueValue)
            {
                return LuaMarshalBinding.Default;
            }

            if (marshalType == LuaMarshalType.Table || marshalType == LuaMarshalType.UnpackedValues)
            {
                // Resolve readable input members and writable output members for this delegate's Invoke.
                Type valueType = slot.ParameterType.IsByRef ? slot.ParameterType.GetElementType() : slot.ParameterType;
                return isReturn
                    ? LuaMarshalAsValidation.Current.ResolveReturnBinding(invoke, direction)
                    : LuaMarshalAsValidation.Current.ResolveParameterBinding(slot, invoke, direction, valueType);
            }

            return marshalType == LuaMarshalType.Default ? LuaMarshalBinding.Default : new LuaMarshalBinding(marshalType);
        }

        private static LuaMarshalType ResolveParameterMarshalType(ParameterInfo parameter)
        {
            Type declared = parameter.ParameterType.IsByRef
                ? parameter.ParameterType.GetElementType()
                : parameter.ParameterType;

            LuaMarshalAsAttribute attr = parameter.GetCustomAttribute<LuaMarshalAsAttribute>(inherit: false);
            if (attr != null && attr.LuaMarshalType != LuaMarshalType.Default)
            {
                return NormalizeMarshalType(attr.LuaMarshalType, declared);
            }

            LuaMarshalAsXmlRegistry marshalAsXml = LuaMarshalAsXmlRegistry.Current;
            if (marshalAsXml != null
                && marshalAsXml.TryGetParameterRule(parameter, parameter.Member as MethodBase, out LuaMarshalAsXmlRule paramRule)
                && paramRule.MarshalType != LuaMarshalType.Default)
            {
                return NormalizeMarshalType(paramRule.MarshalType, declared);
            }

            LuaMarshalAsAttribute typeAttr = GetTypeLevelAttribute(declared);
            if (typeAttr != null && typeAttr.LuaMarshalType != LuaMarshalType.Default)
            {
                return NormalizeMarshalType(typeAttr.LuaMarshalType, declared);
            }

            if (marshalAsXml != null
                && marshalAsXml.TryGetTypeRule(declared, out LuaMarshalAsXmlRule typeRule)
                && typeRule.MarshalType != LuaMarshalType.Default)
            {
                return NormalizeMarshalType(typeRule.MarshalType, declared);
            }

            return LuaMarshalType.Default;
        }

        private static LuaMarshalType ResolveReturnMarshalType(MethodInfo invokeMethod)
        {
            ParameterInfo ret = invokeMethod.ReturnParameter;
            LuaMarshalAsAttribute attr = ret?.GetCustomAttribute<LuaMarshalAsAttribute>(inherit: false);
            if (attr != null && attr.LuaMarshalType != LuaMarshalType.Default)
            {
                return NormalizeMarshalType(attr.LuaMarshalType, invokeMethod.ReturnType);
            }

            LuaMarshalAsXmlRegistry marshalAsXml = LuaMarshalAsXmlRegistry.Current;
            if (marshalAsXml != null
                && marshalAsXml.TryGetReturnRule(invokeMethod, out LuaMarshalAsXmlRule returnRule)
                && returnRule.MarshalType != LuaMarshalType.Default)
            {
                return NormalizeMarshalType(returnRule.MarshalType, invokeMethod.ReturnType);
            }

            LuaMarshalAsAttribute typeAttr = GetTypeLevelAttribute(invokeMethod.ReturnType);
            if (typeAttr != null && typeAttr.LuaMarshalType != LuaMarshalType.Default)
            {
                return NormalizeMarshalType(typeAttr.LuaMarshalType, invokeMethod.ReturnType);
            }

            if (marshalAsXml != null
                && marshalAsXml.TryGetTypeRule(invokeMethod.ReturnType, out LuaMarshalAsXmlRule typeRule)
                && typeRule.MarshalType != LuaMarshalType.Default)
            {
                return NormalizeMarshalType(typeRule.MarshalType, invokeMethod.ReturnType);
            }

            return LuaMarshalType.Default;
        }

        private static LuaMarshalAsAttribute GetTypeLevelAttribute(Type declared)
        {
            if (declared == null)
            {
                return null;
            }

            if (declared.IsByRef)
            {
                declared = declared.GetElementType();
            }

            Type underlying = Nullable.GetUnderlyingType(declared);
            if (underlying != null)
            {
                declared = underlying;
            }

            // Type-level rules never apply to open or closed generic types (spec §1.1).
            if (declared == null || declared.IsGenericType)
            {
                return null;
            }

            return declared.GetCustomAttribute<LuaMarshalAsAttribute>(inherit: false);
        }

        private static LuaMarshalType NormalizeMarshalType(LuaMarshalType marshalType, Type declaredType)
        {
            switch (marshalType)
            {
            case LuaMarshalType.Table:
            case LuaMarshalType.UnpackedValues:
                return marshalType;
            case LuaMarshalType.Bytes:
                if (declaredType == typeof(byte[]) || declaredType == typeof(string))
                {
                    return LuaMarshalType.Bytes;
                }

                return LuaMarshalType.Default;
            case LuaMarshalType.UserData:
                if (!declaredType.IsValueType || declaredType.IsEnum)
                {
                    // reference types + string ok; structs also ok for UserData
                }

                if (declaredType.IsPrimitive && declaredType != typeof(IntPtr) && declaredType != typeof(UIntPtr))
                {
                    return LuaMarshalType.Default;
                }

                return LuaMarshalType.UserData;
            case LuaMarshalType.OpaqueValue:
                return LuaMarshalType.OpaqueValue;
            case LuaMarshalType.ActualTypeUserData:
            {
                // Expression path soft-filters like Attribute validation (ByObj facades only).
                Type target = Nullable.GetUnderlyingType(declaredType) ?? declaredType;
                if (target == null
                    || target == typeof(string)
                    || target.IsValueType
                    || typeof(Delegate).IsAssignableFrom(target)
                    || target.IsPointer
                    || target.IsByRef)
                {
                    return LuaMarshalType.Default;
                }

                if (target.IsArray
                    || target == typeof(object)
                    || target.IsClass
                    || target.IsInterface)
                {
                    return LuaMarshalType.ActualTypeUserData;
                }

                return LuaMarshalType.Default;
            }
            default:
                return LuaMarshalType.Default;
            }
        }

        /// <summary>
        /// Builds push expression. Returns null for non-opaque <c>out</c> parameters (not passed to Lua).
        /// When explicit byref opaque, returns handle expression for write-back.
        /// </summary>
        internal static Expression BuildPushArgument(
            ParameterExpression luaStateParam,
            Expression valueExpression,
            ParameterInfo parameter,
            LuaMarshalBinding binding,
            out ParameterExpression opaqueHandleVar,
            out Expression writeBackExpression,
            out bool isMultiReturnOutRef)
        {
            opaqueHandleVar = null;
            writeBackExpression = null;
            isMultiReturnOutRef = false;

            Type parameterType = parameter.ParameterType;
            LuaMarshalType marshalType = binding.MarshalType;

            if (parameterType.IsByRef)
            {
                Type elementType = parameterType.GetElementType();
                if (marshalType == LuaMarshalType.OpaqueValue)
                {
                    if (elementType == null || !elementType.IsValueType)
                    {
                        throw new NotSupportedException(
                            $"zlua: delegate byref parameter '{parameter.Name}' must be a value type.");
                    }

                    opaqueHandleVar = Expression.Variable(typeof(IntPtr), parameter.Name + "_opaque");
                    MethodInfo push = PushByRefOpaqueMethod.MakeGenericMethod(elementType);
                    MethodInfo writeBack = WriteBackByRefOpaqueMethod.MakeGenericMethod(elementType);
                    Expression pushCall = Expression.Call(push, luaStateParam, valueExpression);
                    writeBackExpression = Expression.Call(writeBack, opaqueHandleVar, valueExpression);
                    return Expression.Assign(opaqueHandleVar, pushCall);
                }

                bool isReadOnlyIn = parameter.IsIn && !parameter.IsOut
                    && parameter.IsDefined(typeof(System.Runtime.CompilerServices.IsReadOnlyAttribute), inherit: false);
                isMultiReturnOutRef = !isReadOnlyIn;
                if (parameter.IsOut)
                {
                    // xLua delegate convention: out parameters are not pushed as Lua arguments;
                    // they are populated from Lua multi-return values.
                    return null;
                }

                parameterType = elementType;
            }

            if (binding.IsComposite)
            {
                return Expression.Call(PushComposite, luaStateParam, Expression.Convert(valueExpression, typeof(object)),
                    Expression.Constant(parameterType), Expression.Constant(binding));
            }

            if (marshalType == LuaMarshalType.OpaqueValue)
            {
                if (!parameterType.IsValueType)
                {
                    throw new NotSupportedException(
                        $"zlua: OpaqueValue on non-struct parameter '{parameter.Name}' is not supported.");
                }

                MethodInfo pushStruct = PushStructMethodDefinition.MakeGenericMethod(parameterType);
                return Expression.Call(
                    pushStruct,
                    luaStateParam,
                    valueExpression,
                    Expression.Constant(LuaMarshalType.OpaqueValue));
            }

            if (marshalType == LuaMarshalType.Bytes)
            {
                if (parameterType == typeof(byte[]))
                {
                    return Expression.Call(
                        PushByteArrayMethod,
                        luaStateParam,
                        valueExpression,
                        Expression.Constant(LuaMarshalType.Bytes));
                }

                if (parameterType == typeof(string))
                {
                    return Expression.Call(
                        PushStringMethod,
                        luaStateParam,
                        valueExpression,
                        Expression.Constant(LuaMarshalType.Bytes));
                }
            }

            if (marshalType == LuaMarshalType.UserData || marshalType == LuaMarshalType.ActualTypeUserData)
            {
                if (marshalType == LuaMarshalType.UserData && parameterType == typeof(string))
                {
                    return Expression.Call(
                        PushStringMethod,
                        luaStateParam,
                        valueExpression,
                        Expression.Constant(LuaMarshalType.UserData));
                }

                return Expression.Call(
                    PushObjectMarshalMethod,
                    luaStateParam,
                    Expression.Convert(valueExpression, typeof(object)),
                    Expression.Constant(parameterType),
                    Expression.Constant(marshalType));
            }

            return BuildDefaultPush(luaStateParam, valueExpression, parameterType);
        }

        private static Expression BuildDefaultPush(
            ParameterExpression luaStateParam,
            Expression valueExpression,
            Type parameterType)
        {
            Type targetType = Nullable.GetUnderlyingType(parameterType) ?? parameterType;

            if (parameterType != targetType)
            {
                return Expression.IfThenElse(
                    Expression.Property(valueExpression, nameof(Nullable<int>.HasValue)),
                    BuildDefaultPush(
                        luaStateParam,
                        Expression.Property(valueExpression, nameof(Nullable<int>.Value)),
                        targetType),
                    Expression.Call(LuaPushNil, luaStateParam));
            }

            if (targetType == typeof(bool))
            {
                return Expression.Call(
                    LuaPushBoolean,
                    luaStateParam,
                    Expression.Condition(valueExpression, Expression.Constant(1), Expression.Constant(0)));
            }

            if (targetType == typeof(long))
            {
                return Expression.Call(PushInt64Method, luaStateParam, valueExpression);
            }

            if (targetType == typeof(ulong))
            {
                return Expression.Call(PushUInt64Method, luaStateParam, valueExpression);
            }

            if (targetType == typeof(int) || targetType == typeof(char) || targetType == typeof(byte)
                || targetType == typeof(sbyte) || targetType == typeof(short) || targetType == typeof(ushort)
                || targetType == typeof(uint))
            {
                return Expression.Call(
                    LuaPushInteger,
                    luaStateParam,
                    Expression.Convert(valueExpression, typeof(long)));
            }

            if (targetType == typeof(float) || targetType == typeof(double))
            {
                return Expression.Call(
                    LuaPushNumber,
                    luaStateParam,
                    Expression.Convert(valueExpression, typeof(double)));
            }

            if (targetType == typeof(decimal))
            {
                return Expression.Call(
                    LuaPushNumber,
                    luaStateParam,
                    Expression.Convert(valueExpression, typeof(double)));
            }

            if (targetType == typeof(string))
            {
                return Expression.Condition(
                    Expression.Equal(valueExpression, Expression.Constant(null, typeof(string))),
                    Expression.Call(LuaPushNil, luaStateParam),
                    Expression.Block(
                        Expression.Call(LuaPushString, luaStateParam, valueExpression),
                        Expression.Empty()));
            }

            if (targetType == typeof(IntPtr))
            {
                return Expression.Call(PushIntPtrMethod, luaStateParam, valueExpression);
            }

            if (targetType == typeof(UIntPtr))
            {
                return Expression.Call(PushUIntPtrMethod, luaStateParam, valueExpression);
            }

            return Expression.Call(
                PushObjectMethod,
                luaStateParam,
                Expression.Convert(valueExpression, typeof(object)),
                Expression.Constant(parameterType));
        }

        private static readonly PropertyInfo NilReturnAsDefaultProperty = typeof(LuaMethod).GetProperty(
            nameof(LuaMethod.NilReturnAsDefault),
            BindingFlags.NonPublic | BindingFlags.Instance);

        internal static Expression BuildPopAtIndex(
            ParameterExpression luaStateParam,
            ParameterExpression targetParam,
            Type returnType,
            int stackIndex,
            LuaMarshalBinding binding,
            bool isByRefOutput = false)
        {
            if (returnType == typeof(void))
            {
                return Expression.Empty();
            }

            ConstantExpression idxConst = Expression.Constant(stackIndex);
            LuaMarshalType marshalType = binding.MarshalType;
            Expression allowNilValueExpr = isByRefOutput
                ? (Expression)Expression.Constant(true)
                : (targetParam != null
                    ? (Expression)Expression.Property(targetParam, NilReturnAsDefaultProperty)
                    : Expression.Constant(false));

            if (binding.IsComposite)
            {
                Expression value = Expression.Convert(Expression.Call(PopComposite, luaStateParam, idxConst,
                    Expression.Constant(returnType), Expression.Constant(binding)), returnType);
                // A nil first member of an expanded result is not a nil struct.
                if (binding.StackSlots == 1)
                {
                    value = Expression.Condition(
                        Expression.AndAlso(allowNilValueExpr, Expression.Call(LuaIsNil, luaStateParam, idxConst)),
                        Expression.Default(returnType), value);
                }
                return value;
            }

            if (marshalType == LuaMarshalType.Bytes)
            {
                if (returnType == typeof(byte[]))
                {
                    return Expression.Call(
                        PopByteArrayMethod,
                        luaStateParam,
                        idxConst,
                        Expression.Constant(LuaMarshalType.Bytes));
                }

                if (returnType == typeof(string))
                {
                    return Expression.Call(
                        PopStringMethod,
                        luaStateParam,
                        idxConst,
                        Expression.Constant(LuaMarshalType.Bytes));
                }
            }

            if (marshalType == LuaMarshalType.UserData)
            {
                if (returnType == typeof(string))
                {
                    return Expression.Call(
                        PopStringMethod,
                        luaStateParam,
                        idxConst,
                        Expression.Constant(LuaMarshalType.UserData));
                }

                Expression popUdObj = Expression.Call(
                    PopObjectMarshalMethod,
                    luaStateParam,
                    idxConst,
                    Expression.Constant(returnType),
                    Expression.Constant(LuaMarshalType.UserData));

                if (Nullable.GetUnderlyingType(returnType) != null)
                {
                    return Expression.Condition(
                        Expression.Call(LuaIsNil, luaStateParam, idxConst),
                        Expression.Default(returnType),
                        Expression.Convert(popUdObj, returnType));
                }

                if (returnType.IsValueType)
                {
                    return Expression.Condition(
                        Expression.Call(LuaIsNil, luaStateParam, idxConst),
                        Expression.Condition(
                            allowNilValueExpr,
                            Expression.Default(returnType),
                            Expression.Convert(
                                Expression.Call(PopObjectMethod, luaStateParam, idxConst, Expression.Constant(returnType)),
                                returnType)),
                        Expression.Convert(popUdObj, returnType));
                }

                return Expression.Convert(popUdObj, returnType);
            }

            Type unwrapped = Nullable.GetUnderlyingType(returnType) ?? returnType;

            Expression popResult;
            if (unwrapped == typeof(bool))
            {
                popResult = Expression.Call(PopBoolMethod, luaStateParam, idxConst);
            }
            else if (unwrapped == typeof(char))
            {
                popResult = Expression.Convert(
                    Expression.Call(PopUInt16Method, luaStateParam, idxConst),
                    typeof(char));
            }
            else if (unwrapped == typeof(byte))
            {
                popResult = Expression.Call(PopUInt8Method, luaStateParam, idxConst);
            }
            else if (unwrapped == typeof(sbyte))
            {
                popResult = Expression.Call(PopInt8Method, luaStateParam, idxConst);
            }
            else if (unwrapped == typeof(short))
            {
                popResult = Expression.Call(PopInt16Method, luaStateParam, idxConst);
            }
            else if (unwrapped == typeof(ushort))
            {
                popResult = Expression.Call(PopUInt16Method, luaStateParam, idxConst);
            }
            else if (unwrapped == typeof(int))
            {
                popResult = Expression.Call(PopInt32Method, luaStateParam, idxConst);
            }
            else if (unwrapped == typeof(uint))
            {
                popResult = Expression.Call(PopUInt32Method, luaStateParam, idxConst);
            }
            else if (unwrapped == typeof(long))
            {
                popResult = Expression.Call(PopInt64Method, luaStateParam, idxConst);
            }
            else if (unwrapped == typeof(ulong))
            {
                popResult = Expression.Call(PopUInt64Method, luaStateParam, idxConst);
            }
            else if (unwrapped == typeof(float))
            {
                popResult = Expression.Call(PopFloatMethod, luaStateParam, idxConst);
            }
            else if (unwrapped == typeof(double))
            {
                popResult = Expression.Call(PopDoubleMethod, luaStateParam, idxConst);
            }
            else if (unwrapped == typeof(decimal))
            {
                popResult = Expression.Call(PopDecimalMethod, luaStateParam, idxConst);
            }
            else if (unwrapped == typeof(IntPtr))
            {
                popResult = Expression.Call(PopIntPtrMethod, luaStateParam, idxConst);
            }
            else if (unwrapped == typeof(UIntPtr))
            {
                popResult = Expression.Call(PopUIntPtrMethod, luaStateParam, idxConst);
            }
            else if (unwrapped == typeof(string))
            {
                popResult = Expression.Condition(
                    Expression.Call(LuaIsNil, luaStateParam, idxConst),
                    Expression.Constant(null, typeof(string)),
                    Expression.Call(ToStringMethod, luaStateParam, idxConst));
            }
            else
            {
                popResult = Expression.Call(
                    PopDelegateValueMethod,
                    luaStateParam,
                    idxConst,
                    Expression.Constant(returnType),
                    allowNilValueExpr);
            }

            Expression converted = popResult.Type == returnType
                ? popResult
                : Expression.Convert(popResult, returnType);

            if (Nullable.GetUnderlyingType(returnType) != null)
            {
                return Expression.Condition(
                    Expression.Call(LuaIsNil, luaStateParam, idxConst),
                    Expression.Default(returnType),
                    converted);
            }

            if (returnType.IsValueType)
            {
                return Expression.Condition(
                    Expression.AndAlso(
                        allowNilValueExpr,
                        Expression.Call(LuaIsNil, luaStateParam, idxConst)),
                    Expression.Default(returnType),
                    converted);
            }

            return converted;
        }
    }
}
