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
    /// Fills registry three-tables and SMT.__call after empty tables are created.
    /// Method/Field/Property entries are lazy stubs (Expression.Compile on first use);
    /// <see cref="ConstructorEmitter.BindCall"/> remains eager.
    /// </summary>
    internal static class MemberTableEmitter
    {
        private static readonly (string OpName, string MetaName, bool IsUnary)[] s_operatorMap =
        {
            ("op_Addition", LuaConsts.MetaAdd, false),
            ("op_Subtraction", LuaConsts.MetaSub, false),
            ("op_Multiply", LuaConsts.MetaMul, false),
            ("op_Division", LuaConsts.MetaDiv, false),
            ("op_Modulus", LuaConsts.MetaMod, false),
            ("op_UnaryNegation", LuaConsts.MetaUnm, true),
            ("op_Equality", LuaConsts.MetaEq, false),
            ("op_LessThan", LuaConsts.MetaLt, false),
            ("op_LessThanOrEqual", LuaConsts.MetaLe, false),
            ("op_BitwiseAnd", LuaConsts.MetaBand, false),
            ("op_BitwiseOr", LuaConsts.MetaBor, false),
            ("op_ExclusiveOr", LuaConsts.MetaBxor, false),
            ("op_OnesComplement", LuaConsts.MetaBnot, true),
            ("op_LeftShift", LuaConsts.MetaShl, false),
            ("op_RightShift", LuaConsts.MetaShr, false),
        };

        internal static void Fill(IntPtr L, TypeBinding binding, int typeTableIndex)
        {
            if (binding == null)
            {
                return;
            }

            if (binding.StaticTables != null && binding.StaticTables.IsValid)
            {
                FillMap(L, binding, binding.StaticTables, binding.StaticMap, isStatic: true, isByVal: false);
            }

            if (binding.ByObjInstanceTables != null && binding.ByObjInstanceTables.IsValid)
            {
                FillMap(L, binding, binding.ByObjInstanceTables, binding.ByObjInstanceMap, isStatic: false, isByVal: false);
            }

            if (binding.ByValInstanceTables != null && binding.ByValInstanceTables.IsValid)
            {
                FillMap(L, binding, binding.ByValInstanceTables, binding.ByValInstanceMap, isStatic: false, isByVal: true);
            }

            BindOperatorsToInstanceMetatables(L, binding, typeTableIndex);
            ConstructorEmitter.BindCall(L, typeTableIndex, binding);
        }

        internal static void FillItems(
            IntPtr L,
            TypeBinding binding,
            MemberTableSet tables,
            List<MetaInfo> items,
            bool isStatic,
            bool isByVal)
        {
            if (items == null || items.Count == 0)
            {
                return;
            }

            for (int i = 0; i < items.Count; i++)
            {
                EmitSingle(L, binding, tables, items[i], isStatic, isByVal);
            }
        }

        private static void FillMap(
            IntPtr L,
            TypeBinding binding,
            MemberTableSet tables,
            Dictionary<string, MetaInfo> map,
            bool isStatic,
            bool isByVal)
        {
            foreach (KeyValuePair<string, MetaInfo> kv in map)
            {
                EmitSingle(L, binding, tables, kv.Value, isStatic, isByVal);
            }
        }

        private static void EmitSingle(
            IntPtr L,
            TypeBinding binding,
            MemberTableSet tables,
            MetaInfo info,
            bool isStatic,
            bool isByVal)
        {
            switch (info.Kind)
            {
                case MetaKind.Field:
                    FieldEmitter.Write(
                        L,
                        tables.FieldGetterTableRef,
                        tables.FieldSetterTableRef,
                        info.Field,
                        isStatic,
                        isByVal);
                    break;

                case MetaKind.Property:
                    PropertyEmitter.Write(
                        L,
                        tables.FieldGetterTableRef,
                        tables.FieldSetterTableRef,
                        info.Property,
                        isStatic,
                        isByVal,
                        includeNonPublic: MetaBinding.IsPrivateAccessible(binding.Type));
                    break;

                case MetaKind.Method:
                    MethodEmitter.Write(L, tables.MethodTableRef, info, binding.Type, isStatic, isByVal);
                    break;

                case MetaKind.Event:
                    EmitEventClosure(
                        L,
                        tables.MethodTableRef,
                        info.Event,
                        binding.Type,
                        isStatic,
                        isByVal,
                        includeNonPublic: MetaBinding.IsPrivateAccessible(binding.Type));
                    break;
            }
        }

        private static void EmitEventClosure(
            IntPtr L,
            int methodTableRef,
            EventInfo ev,
            Type ownerType,
            bool isStatic,
            bool isByVal,
            bool includeNonPublic = false)
        {
            if (ev == null)
            {
                return;
            }

            MethodInfo addMethod = ev.GetAddMethod(nonPublic: includeNonPublic);
            MethodInfo removeMethod = ev.GetRemoveMethod(nonPublic: includeNonPublic);
            Type handlerType = ev.EventHandlerType;
            if (handlerType == null)
            {
                return;
            }

            LuaCSFunction closure = luaState =>
            {
                LuaCallbackBoundary.Enter();
                try
                {
                    try
                    {
                        int opIdx = isStatic ? 1 : 2;
                        int fnIdx = isStatic ? 2 : 3;
                        // Support colon call on static events: CS.Hero:OnGlobal('+', fn)
                        if (isStatic
                            && LuaDll.lua_gettop(luaState) >= 3
                            && LuaDll.lua_type(luaState, 1) == LuaDataType.Table
                            && TypeRegistry.GetTypeFromTypeTable(luaState, 1) != null)
                        {
                            opIdx = 2;
                            fnIdx = 3;
                        }

                        if (LuaDll.lua_gettop(luaState) < fnIdx || LuaDll.lua_type(luaState, opIdx) != LuaDataType.String)
                        {
                            LuaCallbackBoundary.Throw($"xlua event '{ev.Name}' expects ('+'|'-', handler)");
                        }

                        string op = LuaDllExtension.tostring(luaState, opIdx);
                        MethodInfo targetMethod;
                        if (op == "+")
                        {
                            targetMethod = addMethod;
                        }
                        else if (op == "-")
                        {
                            targetMethod = removeMethod;
                        }
                        else
                        {
                            LuaCallbackBoundary.Throw($"xlua event '{ev.Name}' expects '+' or '-', got '{op}'");
                            return 0;
                        }

                        if (targetMethod == null)
                        {
                            LuaCallbackBoundary.Throw($"xlua event '{ev.Name}' does not support '{op}'");
                        }

                        Delegate handler = DelegateMarshal.Pop(luaState, fnIdx, handlerType);
                        if (!isStatic && isByVal && ownerType != null && ownerType.IsValueType)
                        {
                            // Mutate ByVal struct payload / companion box in-place so event subscription persists.
                            ByValInstanceOps.InvokeInstance(luaState, 1, ownerType, targetMethod, new object[] { handler });
                        }
                        else
                        {
                            object targetObj = isStatic ? null : ObjectRegistry.PopThis(luaState, 1);
                            targetMethod.Invoke(targetObj, new object[] { handler });
                        }

                        if (NestedLuaCallPendingError.TryTake(out string pending))
                        {
                            return LuaDllExtension.error(luaState, pending);
                        }

                        return 0;
                    }
                    catch (TargetInvocationException tie) when (tie.InnerException != null)
                    {
                        return LuaCallbackBoundary.ToLuaError(luaState, tie.InnerException);
                    }
                    catch (Exception ex)
                    {
                        return LuaCallbackBoundary.ToLuaError(luaState, ex);
                    }
                }
                finally
                {
                    LuaCallbackBoundary.Leave();
                }
            };

            ClosurePin.WriteToTable(L, methodTableRef, ev.Name, closure);
        }

        private static void BindOperatorsToInstanceMetatables(IntPtr L, TypeBinding binding, int typeTableIndex)
        {
            if (binding.StaticTables == null || !binding.StaticTables.IsValid || typeof(Delegate).IsAssignableFrom(binding.Type))
            {
                return;
            }

            int absTypeTable = LuaDll.lua_absindex(L, typeTableIndex);
            LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, binding.StaticTables.MethodTableRef);
            int staticMethodsIdx = LuaDll.lua_gettop(L);

            try
            {
                for (int i = 0; i < s_operatorMap.Length; i++)
                {
                    (string opName, string metaName, bool isUnary) = s_operatorMap[i];
                    if (!binding.StaticMap.ContainsKey(opName))
                    {
                        continue;
                    }

                    LuaDataType fnType = LuaDll.lua_getfield(L, staticMethodsIdx, opName);
                    if (fnType != LuaDataType.Function)
                    {
                        LuaDll.lua_pop(L, 1);
                        continue;
                    }

                    bool isEq = metaName == LuaConsts.MetaEq;
                    if (isUnary)
                    {
                        // Lua 5.2+ passes (a, a) to __unm / __bnot; trim to 1 arg for C# unary operator.
                        int opRef = LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex);
                        LuaCSFunction unaryWrap = WrapUnaryOperator(opRef);
                        ClosurePin.Push(L, unaryWrap);
                    }
                    else if (isEq)
                    {
                        // Cross-type comparisons (e.g. vec3 == vec2) must return false instead of throwing.
                        int opRef = LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex);
                        LuaCSFunction eqWrap = WrapEqualityOperator(opRef);
                        ClosurePin.Push(L, eqWrap);
                    }

                    int opClosureIdx = LuaDll.lua_gettop(L);

                    AssignMetamethodOnField(L, absTypeTable, LuaConsts.ByValInstanceMt, metaName, opClosureIdx);
                    // Value types keep ByObjDefaultEq on ByObjInstanceMt so boxed struct equality (box(v1)==box(v2)) works.
                    if (!isEq || !binding.Type.IsValueType)
                    {
                        AssignMetamethodOnField(L, absTypeTable, LuaConsts.ByObjInstanceMt, metaName, opClosureIdx);
                    }

                    LuaDll.lua_pop(L, 1);
                }
            }
            finally
            {
                LuaDll.lua_pop(L, 1); // staticMethodsIdx
            }
        }

        private static void AssignMetamethodOnField(IntPtr L, int typeTableIdx, string mtFieldName, string metaName, int closureIdx)
        {
            LuaDll.lua_pushstring(L, mtFieldName);
            LuaDll.lua_rawget(L, typeTableIdx);
            if (LuaDll.lua_istable(L, -1))
            {
                LuaDll.lua_pushvalue(L, closureIdx);
                LuaDll.lua_setfield(L, -2, metaName);
            }

            LuaDll.lua_pop(L, 1);
        }

        private static LuaCSFunction WrapUnaryOperator(int opClosureRef)
        {
            return L =>
            {
                LuaCallbackBoundary.Enter();
                try
                {
                    try
                    {
                        LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, opClosureRef);
                        LuaDll.lua_pushvalue(L, 1);
                        if (LuaDll.lua_pcall(L, 1, 1, 0) != 0)
                        {
                            return LuaCallbackGate.ErrorSentinel;
                        }

                        if (NestedLuaCallPendingError.TryTake(out string pending))
                        {
                            return LuaDllExtension.error(L, pending);
                        }

                        return 1;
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

        private static LuaCSFunction WrapEqualityOperator(int opClosureRef)
        {
            return L =>
            {
                LuaCallbackBoundary.Enter();
                try
                {
                    try
                    {
                        LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, opClosureRef);
                        LuaDll.lua_pushvalue(L, 1);
                        LuaDll.lua_pushvalue(L, 2);
                        if (LuaDll.lua_pcall(L, 2, 1, 0) != 0)
                        {
                            string err = LuaDllExtension.tostring(L, -1);
                            if (err != null
                                && (err.IndexOf("zlua argument mismatch", StringComparison.Ordinal) >= 0
                                    || err.IndexOf("zlua: no matching overload", StringComparison.Ordinal) >= 0
                                    || err.IndexOf("zlua: no overload", StringComparison.Ordinal) >= 0))
                            {
                                LuaDll.lua_pop(L, 1);
                                LuaDll.lua_pushboolean(L, 0);
                                return 1;
                            }

                            return LuaCallbackGate.ErrorSentinel;
                        }

                        if (NestedLuaCallPendingError.TryTake(out string pending))
                        {
                            return LuaDllExtension.error(L, pending);
                        }

                        return 1;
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
