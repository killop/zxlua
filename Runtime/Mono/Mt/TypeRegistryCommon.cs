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
using System.Collections;
using System.Reflection;
using ZLua.Emit;
using ZLua.Marshaling;
using ZLua.Utils;

namespace ZLua.Mt
{
    /// <summary>
    /// Shared type-table helpers: common fields, empty three-table indexer attach, SMT/IMT.
    /// </summary>
    internal static class TypeRegistryCommon
    {
        private static readonly LuaCSFunction s_typeTableToString = TypeTableToString;
        private static readonly LuaCSFunction s_ctorNotReady = ConstructorNotReady;
        private static readonly LuaCSFunction s_structDefault = InvokeStructDefault;
        private static readonly LuaCSFunction s_delegateInstanceCall = DelegateInstanceCall;
        private static readonly LuaCSFunction s_delegateAdd = DelegateCombine;
        private static readonly LuaCSFunction s_delegateSub = DelegateRemove;
        private static readonly LuaCSFunction s_byObjToString = ByObjInstanceToString;
        private static readonly LuaCSFunction s_byValToString = ByValInstanceToString;
        private static readonly LuaCSFunction s_byObjDefaultEq = ByObjDefaultEq;

        internal static MemberTableSet CreateEmptyMemberTableSet(IntPtr L)
        {
            MemberTableSet set = new MemberTableSet();
            LuaDll.lua_createtable(L, 0, 0);
            set.MethodTableRef = LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex);
            LuaDll.lua_createtable(L, 0, 0);
            set.FieldGetterTableRef = LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex);
            LuaDll.lua_createtable(L, 0, 0);
            set.FieldSetterTableRef = LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex);
            return set;
        }

        internal static void PushMemberTableSet(IntPtr L, MemberTableSet set)
        {
            LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, set.MethodTableRef);
            LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, set.FieldGetterTableRef);
            LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, set.FieldSetterTableRef);
        }

        /// <summary>
        /// Registers a native (non-Emit) instance method into the ByObj method table + map (Il2Cpp array get/set).
        /// </summary>
        internal static void RegisterNativeInstanceMethod(IntPtr L, TypeBinding binding, string name, LuaCSFunction fn)
        {
            if (binding == null || string.IsNullOrEmpty(name) || fn == null)
            {
                throw new ArgumentException("RegisterNativeInstanceMethod requires binding, name, and function");
            }

            if (binding.ByObjInstanceMap.ContainsKey(name))
            {
                LuaCallbackBoundary.Throw($"zlua: duplicate instance method: {name}");
            }

            if (binding.ByObjInstanceTables == null || !binding.ByObjInstanceTables.IsValid)
            {
                LuaCallbackBoundary.Throw($"zlua: instance method table not bound for {binding.Type?.FullName}");
            }

            ClosurePin.WriteToTable(L, binding.ByObjInstanceTables.MethodTableRef, name, fn);
            binding.ByObjInstanceMap[name] = new MetaInfo
            {
                Kind = MetaKind.Method,
                Name = name,
                IsStatic = false,
            };
        }

        internal static void WriteCommonTypeFields(IntPtr L, Type type, int typeTableIndex)
        {
            LuaDll.lua_pushstring(L, TypeRegistry.GetLuaFullName(type));
            LuaDll.lua_setfield(L, typeTableIndex, LuaConsts.FullName);
            TypeHandleStore.PushLightUserData(L, type);
            LuaDll.lua_setfield(L, typeTableIndex, LuaConsts.Klass);
        }

        internal static void RegisterStaticLiteralFields(IntPtr L, Type type, int typeTableIndex)
        {
            FieldInfo[] fields = type.GetFields(BindingFlags.Public | BindingFlags.Static);
            for (int i = 0; i < fields.Length; i++)
            {
                FieldInfo field = fields[i];
                if (!field.IsLiteral && !field.IsInitOnly)
                {
                    continue;
                }

                // Enum constants and const primitives → write onto type table when possible.
                object value;
                try
                {
                    value = field.GetValue(null);
                }
                catch
                {
                    continue;
                }

                Type fieldType = field.FieldType;
                if (fieldType.IsEnum)
                {
                    object underlying = Convert.ChangeType(value, Enum.GetUnderlyingType(fieldType));
                    PushIntegerLike(L, underlying);
                    LuaDll.lua_setfield(L, typeTableIndex, field.Name);
                    continue;
                }

                if (fieldType.IsPrimitive || fieldType == typeof(string))
                {
                    TypedMarshal.PushObject(L, value, fieldType);
                    LuaDll.lua_setfield(L, typeTableIndex, field.Name);
                }
            }
        }

        internal static void AttachReferenceInstanceMetatable(IntPtr L, Type type, int typeTableIndex, TypeBinding binding)
        {
            AttachByObjInstanceMetatableCore(L, type, typeTableIndex, binding, ObjectRegistry.GetOnReleaseFunctionPointer());
        }

        internal static void AttachByObjInstanceMetatable(IntPtr L, Type type, int typeTableIndex, TypeBinding binding)
        {
            AttachByObjInstanceMetatableCore(L, type, typeTableIndex, binding, ObjectRegistry.GetOnReleaseFunctionPointer());
        }

        internal static void AttachByValInstanceMetatable(IntPtr L, Type type, int typeTableIndex, TypeBinding binding)
        {
            TypeMemberLuaIndexer.EnsureLoaded(L);

            LuaDll.lua_createtable(L, 0, 8);
            int mtIndex = LuaDll.lua_gettop(L);

            LuaDll.lua_pushvalue(L, typeTableIndex);
            LuaDll.lua_setfield(L, mtIndex, LuaConsts.Type);
            LuaDll.lua_pushstring(L, LuaConsts.UdKindByVal);
            LuaDll.lua_setfield(L, mtIndex, LuaConsts.UdKind);

            if (!StructMarshal.IsBlittable(type))
            {
                LuaCallbackGate.PushCFunction(L, StructRegistry.GetOnReleaseFunctionPointer());
                LuaDll.lua_setfield(L, mtIndex, LuaConsts.MetaGc);
            }

            LuaCallbackGate.PushCFunction(
                L,
                global::System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(s_byValToString));
            LuaDll.lua_setfield(L, mtIndex, LuaConsts.MetaToString);

            binding.ByValInstanceTables = CreateEmptyMemberTableSet(L);
            PushMemberTableSet(L, binding.ByValInstanceTables);
            int setterIdx = LuaDll.lua_gettop(L);
            int getterIdx = setterIdx - 1;
            int methodIdx = setterIdx - 2;
            TypeMemberLuaIndexer.BindInstanceMetatable(L, type, mtIndex, methodIdx, getterIdx, setterIdx, isByVal: true);
            LuaDll.lua_pop(L, 3);

            if (typeof(IEnumerable).IsAssignableFrom(type) && type != typeof(string))
            {
                if (LuaDll.lua_getglobal(L, "__zlua_xlua_enumerable_pairs") == LuaDataType.Function)
                {
                    LuaDll.lua_setfield(L, mtIndex, LuaConsts.MetaPairs);
                }
                else
                {
                    LuaDll.lua_pop(L, 1);
                }
            }

            LuaDll.lua_setfield(L, typeTableIndex, LuaConsts.ByValInstanceMt);
        }

        internal static void AttachStaticTypeMetatable(
            IntPtr L,
            Type type,
            int typeTableIndex,
            TypeBinding binding,
            bool enableConstructorCall,
            bool enableStructDefault)
        {
            TypeMemberLuaIndexer.EnsureLoaded(L);

            LuaDll.lua_createtable(L, 0, 8);
            int smtIndex = LuaDll.lua_gettop(L);

            if (enableConstructorCall)
            {
                TypeHandleStore.PushLightUserData(L, type);
                LuaCallbackGate.PushCClosure(
                    L,
                    global::System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(s_ctorNotReady),
                    1);
                LuaDll.lua_setfield(L, smtIndex, LuaConsts.MetaCall);
            }

            if (enableStructDefault)
            {
                TypeHandleStore.PushLightUserData(L, type);
                LuaCallbackGate.PushCClosure(
                    L,
                    global::System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(s_structDefault),
                    1);
                LuaDll.lua_setfield(L, smtIndex, LuaConsts.Default);
            }

            LuaCallbackGate.PushCFunction(
                L,
                global::System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(s_typeTableToString));
            LuaDll.lua_setfield(L, smtIndex, LuaConsts.MetaToString);

            binding.StaticTables = CreateEmptyMemberTableSet(L);
            PushMemberTableSet(L, binding.StaticTables);
            int setterIdx = LuaDll.lua_gettop(L);
            int getterIdx = setterIdx - 1;
            int methodIdx = setterIdx - 2;
            TypeMemberLuaIndexer.BindStaticMetatable(L, type, smtIndex, methodIdx, getterIdx, setterIdx);
            LuaDll.lua_pop(L, 3);

            LuaDll.lua_setmetatable(L, typeTableIndex);
        }

        private static void AttachByObjInstanceMetatableCore(
            IntPtr L,
            Type type,
            int typeTableIndex,
            TypeBinding binding,
            IntPtr gcFn)
        {
            TypeMemberLuaIndexer.EnsureLoaded(L);

            LuaDll.lua_createtable(L, 0, 8);
            int mtIndex = LuaDll.lua_gettop(L);

            LuaDll.lua_pushvalue(L, typeTableIndex);
            LuaDll.lua_setfield(L, mtIndex, LuaConsts.Type);
            LuaDll.lua_pushstring(L, LuaConsts.UdKindByObj);
            LuaDll.lua_setfield(L, mtIndex, LuaConsts.UdKind);

            if (gcFn != IntPtr.Zero)
            {
                LuaCallbackGate.PushCFunction(L, gcFn);
                LuaDll.lua_setfield(L, mtIndex, LuaConsts.MetaGc);
            }

            LuaCallbackGate.PushCFunction(
                L,
                global::System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(s_byObjToString));
            LuaDll.lua_setfield(L, mtIndex, LuaConsts.MetaToString);

            LuaCallbackGate.PushCFunction(
                L,
                global::System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(s_byObjDefaultEq));
            LuaDll.lua_setfield(L, mtIndex, LuaConsts.MetaEq);

            binding.ByObjInstanceTables = CreateEmptyMemberTableSet(L);
            PushMemberTableSet(L, binding.ByObjInstanceTables);
            int setterIdx = LuaDll.lua_gettop(L);
            int getterIdx = setterIdx - 1;
            int methodIdx = setterIdx - 2;
            TypeMemberLuaIndexer.BindInstanceMetatable(L, type, mtIndex, methodIdx, getterIdx, setterIdx, isByVal: false);
            LuaDll.lua_pop(L, 3);

            if (typeof(Delegate).IsAssignableFrom(type))
            {
                LuaCallbackGate.PushCFunction(
                    L,
                    global::System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(s_delegateInstanceCall));
                LuaDll.lua_setfield(L, mtIndex, LuaConsts.MetaCall);

                LuaCallbackGate.PushCFunction(
                    L,
                    global::System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(s_delegateAdd));
                LuaDll.lua_setfield(L, mtIndex, LuaConsts.MetaAdd);

                LuaCallbackGate.PushCFunction(
                    L,
                    global::System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(s_delegateSub));
                LuaDll.lua_setfield(L, mtIndex, LuaConsts.MetaSub);
            }

            if (typeof(IEnumerable).IsAssignableFrom(type) && type != typeof(string))
            {
                if (LuaDll.lua_getglobal(L, "__zlua_xlua_enumerable_pairs") == LuaDataType.Function)
                {
                    LuaDll.lua_setfield(L, mtIndex, LuaConsts.MetaPairs);
                }
                else
                {
                    LuaDll.lua_pop(L, 1);
                }
            }

            LuaDll.lua_setfield(L, typeTableIndex, LuaConsts.ByObjInstanceMt);
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int DelegateInstanceCall(IntPtr L)
        {
            LuaCallbackBoundary.Enter();
            try
            {
                try
                {
                    object obj = ObjectRegistry.PopThis(L, 1);
                    int nrets = DelegateInvokerCache.Invoke(obj as Delegate, L);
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
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int DelegateCombine(IntPtr L)
        {
            LuaCallbackBoundary.Enter();
            try
            {
                try
                {
                    object first = LuaDll.lua_type(L, 1) == LuaDataType.UserData ? ObjectRegistry.Pop(L, 1) : null;
                    object second = LuaDll.lua_type(L, 2) == LuaDataType.UserData ? ObjectRegistry.Pop(L, 2) : null;
                    Type delegateType = (first as Delegate)?.GetType() ?? (second as Delegate)?.GetType();
                    if (delegateType == null)
                    {
                        LuaCallbackBoundary.Throw("one parameter must be a delegate, other one must be delegate or function");
                    }

                    Delegate d1 = DelegateMarshal.Pop(L, 1, delegateType);
                    Delegate d2 = DelegateMarshal.Pop(L, 2, delegateType);
                    Delegate combined = Delegate.Combine(d1, d2);
                    if (combined == null)
                    {
                        LuaDll.lua_pushnil(L);
                    }
                    else
                    {
                        ObjectMarshal.Push(L, combined, delegateType);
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
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int DelegateRemove(IntPtr L)
        {
            LuaCallbackBoundary.Enter();
            try
            {
                try
                {
                    Delegate d1 = LuaDll.lua_type(L, 1) == LuaDataType.UserData ? ObjectRegistry.Pop(L, 1) as Delegate : null;
                    if (d1 == null)
                    {
                        LuaCallbackBoundary.Throw("#1 parameter must be a delegate");
                    }

                    Type delegateType = d1.GetType();
                    Delegate d2 = DelegateMarshal.Pop(L, 2, delegateType);
                    Delegate remaining = Delegate.Remove(d1, d2);
                    if (remaining == null)
                    {
                        LuaDll.lua_pushnil(L);
                    }
                    else
                    {
                        ObjectMarshal.Push(L, remaining, delegateType);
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
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int ByObjInstanceToString(IntPtr L)
        {
            LuaCallbackBoundary.Enter();
            try
            {
                try
                {
                    object obj = ObjectRegistry.Pop(L, 1);
                    string text = obj != null ? (obj.ToString() ?? string.Empty) : "<null>";
                    if (NestedLuaCallPendingError.TryTake(out string pending))
                    {
                        return LuaDllExtension.error(L, pending);
                    }

                    PrimitiveMarshal.PushString(L, text);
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
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int ByValInstanceToString(IntPtr L)
        {
            LuaCallbackBoundary.Enter();
            try
            {
                try
                {
                    unsafe
                    {
                        ByValUserDataHeader* header = StructMarshal.GetByValHeader(L, 1);
                        if (header == null)
                        {
                            LuaDll.lua_pushstring(L, "<invalid struct>");
                            return 1;
                        }

                        Type structType = TypeHandleStore.GetType(header->TypeHandle);
                        object boxed = StructMarshal.PopValue(L, 1, structType);
                        string text = boxed?.ToString() ?? string.Empty;
                        if (NestedLuaCallPendingError.TryTake(out string pending))
                        {
                            return LuaDllExtension.error(L, pending);
                        }

                        PrimitiveMarshal.PushString(L, text);
                        return 1;
                    }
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
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int ByObjDefaultEq(IntPtr L)
        {
            LuaCallbackBoundary.Enter();
            try
            {
                try
                {
                    bool aOk = ObjectRegistry.TryGetObject(L, 1, out object a);
                    bool bOk = ObjectRegistry.TryGetObject(L, 2, out object b);
                    if (!aOk || !bOk)
                    {
                        LuaDll.lua_pushboolean(L, 0);
                        return 1;
                    }

                    bool eq = ReferenceEquals(a, b) || (a != null && a.Equals(b));
                    if (NestedLuaCallPendingError.TryTake(out string pending))
                    {
                        return LuaDllExtension.error(L, pending);
                    }

                    LuaDll.lua_pushboolean(L, eq ? 1 : 0);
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
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int TypeTableToString(IntPtr L)
        {
            try
            {
                // __tostring(typeTable) — self is argument 1
                LuaDll.lua_getfield(L, 1, LuaConsts.FullName);
                if (LuaDll.lua_type(L, -1) != LuaDataType.String)
                {
                    LuaDll.lua_pop(L, 1);
                    LuaDll.lua_pushstring(L, "zlua.type");
                }

                return 1;
            }
            catch (Exception ex)
            {
                return LuaCallbackBoundary.ToLuaError(L, ex);
            }
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int ConstructorNotReady(IntPtr L)
        {
            Type type = TypeHandleStore.ReadLightUserData(L, LuaDll.lua_upvalueindex(LuaCallbackGate.ManagedUpvalueIndex(1)));
            string name = type != null ? TypeRegistry.GetLuaFullName(type) : "?";
            return LuaDllExtension.error(L, $"zlua: constructor for {name} not bound yet (Phase 3 Emit)");
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int InvokeStructDefault(IntPtr L)
        {
            try
            {
                Type type = TypeHandleStore.ReadLightUserData(L, LuaDll.lua_upvalueindex(LuaCallbackGate.ManagedUpvalueIndex(1)));
                if (type == null)
                {
                    LuaCallbackBoundary.Throw("zlua: _default missing type");
                }

                if (LuaDll.lua_gettop(L) != 0)
                {
                    LuaCallbackBoundary.Throw($"zlua: {TypeRegistry.GetLuaFullName(type)}._default expects no arguments");
                }

                StructMarshal.PushZeroedValue(L, type);
                return 1;
            }
            catch (Exception ex)
            {
                return LuaCallbackBoundary.ToLuaError(L, ex);
            }
        }

        private static void PushIntegerLike(IntPtr L, object underlying)
        {
            switch (underlying)
            {
                case byte b: LuaDll.lua_pushinteger(L, b); break;
                case sbyte sb: LuaDll.lua_pushinteger(L, sb); break;
                case short s: LuaDll.lua_pushinteger(L, s); break;
                case ushort us: LuaDll.lua_pushinteger(L, us); break;
                case int i: LuaDll.lua_pushinteger(L, i); break;
                case uint ui: LuaDll.lua_pushinteger(L, ui); break;
                case long l: LuaDll.lua_pushinteger(L, l); break;
                case ulong ul: LuaDll.lua_pushinteger(L, (long)ul); break;
                default: LuaDll.lua_pushinteger(L, Convert.ToInt64(underlying)); break;
            }
        }
    }
}
