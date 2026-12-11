// Copyright 2026 Code Philosophy
// Dynamic System.Reflection.Emit proxy implementing C# interfaces backed by an XLua.LuaTable (Mono).

using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.ComponentModel;
using System.Reflection;
using System.Reflection.Emit;
using System.Runtime.CompilerServices;

namespace ZLua.Lvm
{
    internal interface ILuaTableBackedProxy
    {
        XLua.LuaTable UnderlyingTable { get; }
    }

    [EditorBrowsable(EditorBrowsableState.Never)]
    public abstract class LuaTableInterfaceProxyBase : ILuaTableBackedProxy, XLua.IXLuaTableProxy
    {
        private readonly XLua.LuaTable _table;

        protected LuaTableInterfaceProxyBase(XLua.LuaTable table)
        {
            _table = table ?? throw new ArgumentNullException(nameof(table));
        }

        XLua.LuaTable ILuaTableBackedProxy.UnderlyingTable => _table;
        XLua.LuaTable XLua.IXLuaTableProxy.UnderlyingTable => _table;

        protected T GetProp<T>(string name)
        {
            return _table.Get<T>(name);
        }

        protected void SetProp(string name, object value)
        {
            _table.Set(name, value);
        }

        protected T GetIndexer<T>(object key)
        {
            return _table.Get<object, T>(key);
        }

        protected void SetIndexer(object key, object value)
        {
            _table.Set(key, value);
        }

        protected void AddEvent<TDelegate>(string name, TDelegate handler)
            where TDelegate : Delegate
        {
            if (handler == null)
            {
                return;
            }

            TDelegate existing = _table.Get<TDelegate>(name);
            _table.Set(name, Delegate.Combine(existing, handler));
        }

        protected void RemoveEvent<TDelegate>(string name, TDelegate handler)
            where TDelegate : Delegate
        {
            if (handler == null)
            {
                return;
            }

            TDelegate existing = _table.Get<TDelegate>(name);
            if (existing != null)
            {
                _table.Set(name, Delegate.Remove(existing, handler));
            }
        }

        protected object InvokeMethodById(int methodId, object[] args)
        {
            LuaTableInterfaceProxyFactory.MethodMeta meta = LuaTableInterfaceProxyFactory.GetMethodMeta(methodId);
            using (XLua.LuaFunction fn = _table.Get<XLua.LuaFunction>(meta.Name))
            {
                if (fn == null)
                {
                    throw new MissingMethodException(meta.DeclaringTypeName, meta.Name);
                }

                // xLua interface convention: pass underlying LuaTable as first argument (`self`),
                // followed by non-out parameters in declaration order.
                var callArgs = new object[1 + meta.InArgCount];
                callArgs[0] = _table;
                int dst = 1;
                for (int i = 0; i < meta.ParamCount; i++)
                {
                    if (!meta.IsOut[i])
                    {
                        callArgs[dst++] = args[i];
                    }
                }

                object[] results = fn.Call(callArgs, meta.ReturnTypes);
                int rIdx = 0;
                object retVal = null;
                if (meta.ReturnType != typeof(void))
                {
                    retVal = (results != null && rIdx < results.Length) ? results[rIdx] : null;
                    rIdx++;
                    retVal = CoerceResult(retVal, meta.ReturnType);
                }

                for (int i = 0; i < meta.ParamCount; i++)
                {
                    if (meta.IsByRefOut[i])
                    {
                        object outVal = (results != null && rIdx < results.Length) ? results[rIdx] : null;
                        rIdx++;
                        args[i] = CoerceResult(outVal, meta.ElemTypes[i]);
                    }
                }

                return retVal;
            }
        }

        private static object CoerceResult(object value, Type targetType)
        {
            if (value == null)
            {
                return targetType.IsValueType ? Activator.CreateInstance(targetType) : null;
            }

            if (targetType.IsInstanceOfType(value))
            {
                return value;
            }

            if (targetType.IsEnum)
            {
                return Enum.ToObject(targetType, Convert.ChangeType(value, Enum.GetUnderlyingType(targetType)));
            }

            Type underlying = Nullable.GetUnderlyingType(targetType);
            if (underlying != null)
            {
                return CoerceResult(value, underlying);
            }

            if (value is IConvertible && (targetType.IsPrimitive || targetType == typeof(decimal) || targetType == typeof(string)))
            {
                return Convert.ChangeType(value, targetType, System.Globalization.CultureInfo.InvariantCulture);
            }

            return value;
        }
    }

    internal static class LuaTableInterfaceProxyFactory
    {
        internal sealed class MethodMeta
        {
            public string Name;
            public string DeclaringTypeName;
            public Type ReturnType;
            public int ParamCount;
            public int InArgCount;
            public bool[] IsOut;
            public bool[] IsByRefOut;
            public Type[] ElemTypes;
            public Type[] ReturnTypes;
        }

        private static readonly object s_emitLock = new object();
        private static ModuleBuilder s_moduleBuilder;
        private static int s_typeCounter;

        private static readonly ConcurrentDictionary<Type, Func<XLua.LuaTable, object>> s_factoryCache =
            new ConcurrentDictionary<Type, Func<XLua.LuaTable, object>>();

        private static readonly object s_metaLock = new object();
        private static readonly List<MethodMeta> s_methodMetas = new List<MethodMeta>();

        private static readonly ConstructorInfo BaseCtor = typeof(LuaTableInterfaceProxyBase).GetConstructor(
            BindingFlags.NonPublic | BindingFlags.Instance,
            null,
            new[] { typeof(XLua.LuaTable) },
            null);

        private static readonly MethodInfo GetPropOpen = typeof(LuaTableInterfaceProxyBase).GetMethod(
            "GetProp",
            BindingFlags.NonPublic | BindingFlags.Instance);

        private static readonly MethodInfo SetPropMethod = typeof(LuaTableInterfaceProxyBase).GetMethod(
            "SetProp",
            BindingFlags.NonPublic | BindingFlags.Instance);

        private static readonly MethodInfo GetIndexerOpen = typeof(LuaTableInterfaceProxyBase).GetMethod(
            "GetIndexer",
            BindingFlags.NonPublic | BindingFlags.Instance);

        private static readonly MethodInfo SetIndexerMethod = typeof(LuaTableInterfaceProxyBase).GetMethod(
            "SetIndexer",
            BindingFlags.NonPublic | BindingFlags.Instance);

        private static readonly MethodInfo AddEventOpen = typeof(LuaTableInterfaceProxyBase).GetMethod(
            "AddEvent",
            BindingFlags.NonPublic | BindingFlags.Instance);

        private static readonly MethodInfo RemoveEventOpen = typeof(LuaTableInterfaceProxyBase).GetMethod(
            "RemoveEvent",
            BindingFlags.NonPublic | BindingFlags.Instance);

        private static readonly MethodInfo InvokeMethodByIdMethod = typeof(LuaTableInterfaceProxyBase).GetMethod(
            "InvokeMethodById",
            BindingFlags.NonPublic | BindingFlags.Instance);

        internal static MethodMeta GetMethodMeta(int id)
        {
            lock (s_metaLock)
            {
                return s_methodMetas[id];
            }
        }

        private static int RegisterMethodMeta(MethodInfo method)
        {
            ParameterInfo[] ps = method.GetParameters();
            var isOut = new bool[ps.Length];
            var isByRefOut = new bool[ps.Length];
            var elemTypes = new Type[ps.Length];
            int inArgs = 0;
            var retTypes = new List<Type>();
            if (method.ReturnType != typeof(void))
            {
                retTypes.Add(method.ReturnType);
            }

            for (int i = 0; i < ps.Length; i++)
            {
                bool byRef = ps[i].ParameterType.IsByRef;
                Type elem = byRef ? ps[i].ParameterType.GetElementType() : ps[i].ParameterType;
                elemTypes[i] = elem;
                isOut[i] = byRef && ps[i].IsOut;
                bool isReadOnlyIn = byRef && ps[i].IsIn && !ps[i].IsOut
                    && ps[i].IsDefined(typeof(IsReadOnlyAttribute), inherit: false);
                isByRefOut[i] = byRef && !isReadOnlyIn;
                if (!isOut[i])
                {
                    inArgs++;
                }

                if (isByRefOut[i])
                {
                    retTypes.Add(elem);
                }
            }

            var meta = new MethodMeta
            {
                Name = method.Name,
                DeclaringTypeName = method.DeclaringType?.FullName ?? string.Empty,
                ReturnType = method.ReturnType,
                ParamCount = ps.Length,
                InArgCount = inArgs,
                IsOut = isOut,
                IsByRefOut = isByRefOut,
                ElemTypes = elemTypes,
                ReturnTypes = retTypes.ToArray(),
            };

            lock (s_metaLock)
            {
                int id = s_methodMetas.Count;
                s_methodMetas.Add(meta);
                return id;
            }
        }

        internal static bool CanCreateProxy(Type interfaceType)
        {
            if (interfaceType == null || !interfaceType.IsInterface || interfaceType.ContainsGenericParameters)
            {
                return false;
            }

            if (XLua.XLuaInterfaceProxyRegistry.IsRegistered(interfaceType))
            {
                return true;
            }

            return s_factoryCache.GetOrAdd(interfaceType, BuildFactory) != null;
        }

        internal static object Create(Type interfaceType, XLua.LuaTable ownedTable)
        {
            if (interfaceType == null || !interfaceType.IsInterface || interfaceType.ContainsGenericParameters)
            {
                return null;
            }

            Func<XLua.LuaTable, object> factory = s_factoryCache.GetOrAdd(interfaceType, BuildFactory);
            return factory?.Invoke(ownedTable);
        }

        private static bool IsAccessibleAndSupportedType(Type t)
        {
            if (t == null)
            {
                return false;
            }

            if (ZLua.Marshaling.PointerMarshal.IsPointerLikeType(t) || ZLua.Marshaling.PointerMarshal.IsByRefLikeType(t))
            {
                return false;
            }

            if (t.IsByRef || t.IsArray)
            {
                return IsAccessibleAndSupportedType(t.GetElementType());
            }

            if (t.IsGenericType && !t.IsGenericTypeDefinition)
            {
                if (!IsAccessibleAndSupportedType(t.GetGenericTypeDefinition()))
                {
                    return false;
                }

                Type[] args = t.GetGenericArguments();
                for (int i = 0; i < args.Length; i++)
                {
                    if (!IsAccessibleAndSupportedType(args[i]))
                    {
                        return false;
                    }
                }

                return true;
            }

            if (t.IsNested)
            {
                return t.IsNestedPublic && IsAccessibleAndSupportedType(t.DeclaringType);
            }

            return t.IsPublic;
        }

        private static Func<XLua.LuaTable, object> BuildFactory(Type interfaceType)
        {
            lock (s_emitLock)
            {
                if (!IsAccessibleAndSupportedType(interfaceType))
                {
                    return null;
                }

                if (s_moduleBuilder == null)
                {
                    var asmName = new AssemblyName("ZLua.InterfaceProxies.Dynamic");
                    AssemblyBuilder asmBuilder = AssemblyBuilder.DefineDynamicAssembly(asmName, AssemblyBuilderAccess.Run);
                    s_moduleBuilder = asmBuilder.DefineDynamicModule("MainModule");
                }

                // Collect interface + all inherited interfaces.
                var allInterfaces = new List<Type> { interfaceType };
                Type[] inherited = interfaceType.GetInterfaces();
                for (int i = 0; i < inherited.Length; i++)
                {
                    if (!allInterfaces.Contains(inherited[i]))
                    {
                        allInterfaces.Add(inherited[i]);
                    }
                }

                var singleArgIndexerGetters = new HashSet<MethodInfo>();
                var singleArgIndexerSetters = new HashSet<MethodInfo>();

                // Validate visibility & unsupported CLR signatures (generic methods, ref returns, pointers, ByRefLike).
                for (int i = 0; i < allInterfaces.Count; i++)
                {
                    Type iface = allInterfaces[i];
                    if (!IsAccessibleAndSupportedType(iface))
                    {
                        return null;
                    }

                    PropertyInfo[] props = iface.GetProperties(BindingFlags.Public | BindingFlags.Instance | BindingFlags.DeclaredOnly);
                    for (int p = 0; p < props.Length; p++)
                    {
                        if (props[p].GetIndexParameters().Length == 1)
                        {
                            if (props[p].GetMethod != null) singleArgIndexerGetters.Add(props[p].GetMethod);
                            if (props[p].SetMethod != null) singleArgIndexerSetters.Add(props[p].SetMethod);
                        }
                    }

                    MethodInfo[] checkMethods = iface.GetMethods(BindingFlags.Public | BindingFlags.Instance | BindingFlags.DeclaredOnly);
                    for (int m = 0; m < checkMethods.Length; m++)
                    {
                        MethodInfo cm = checkMethods[m];
                        if (cm.IsGenericMethodDefinition || cm.ContainsGenericParameters)
                        {
                            return null;
                        }

                        if (cm.ReturnType.IsByRef || !IsAccessibleAndSupportedType(cm.ReturnType))
                        {
                            return null;
                        }

                        ParameterInfo[] ps = cm.GetParameters();
                        for (int pi = 0; pi < ps.Length; pi++)
                        {
                            if (!IsAccessibleAndSupportedType(ps[pi].ParameterType))
                            {
                                return null;
                            }
                        }
                    }
                }

                string typeName = $"ZLua_IProxy_{++s_typeCounter}_{interfaceType.Name}";
                TypeBuilder tb = s_moduleBuilder.DefineType(
                    typeName,
                    TypeAttributes.Public | TypeAttributes.Sealed | TypeAttributes.Class,
                    typeof(LuaTableInterfaceProxyBase),
                    new[] { interfaceType });

                ConstructorBuilder ctor = tb.DefineConstructor(
                    MethodAttributes.Public,
                    CallingConventions.Standard,
                    new[] { typeof(XLua.LuaTable) });
                ILGenerator ctorIl = ctor.GetILGenerator();
                ctorIl.Emit(OpCodes.Ldarg_0);
                ctorIl.Emit(OpCodes.Ldarg_1);
                ctorIl.Emit(OpCodes.Call, BaseCtor);
                ctorIl.Emit(OpCodes.Ret);

                for (int i = 0; i < allInterfaces.Count; i++)
                {
                    Type iface = allInterfaces[i];
                    MethodInfo[] methods = iface.GetMethods(BindingFlags.Public | BindingFlags.Instance | BindingFlags.DeclaredOnly);
                    for (int m = 0; m < methods.Length; m++)
                    {
                        EmitInterfaceMethod(tb, methods[m], singleArgIndexerGetters, singleArgIndexerSetters);
                    }
                }

                Type proxyType = tb.CreateTypeInfo().AsType();
                ConstructorInfo runtimeCtor = proxyType.GetConstructor(new[] { typeof(XLua.LuaTable) });
                var tableParam = System.Linq.Expressions.Expression.Parameter(typeof(XLua.LuaTable), "table");
                var newExpr = System.Linq.Expressions.Expression.New(runtimeCtor, tableParam);
                return System.Linq.Expressions.Expression.Lambda<Func<XLua.LuaTable, object>>(
                    System.Linq.Expressions.Expression.Convert(newExpr, typeof(object)),
                    tableParam).Compile();
            }
        }

        private static void EmitLoadArgAsObject(ILGenerator il, int argIndex, Type paramType)
        {
            il.Emit(OpCodes.Ldarg, argIndex);
            if (paramType.IsByRef)
            {
                Type elem = paramType.GetElementType();
                EmitLdind(il, elem);
                if (elem.IsValueType)
                {
                    il.Emit(OpCodes.Box, elem);
                }
            }
            else if (paramType.IsValueType)
            {
                il.Emit(OpCodes.Box, paramType);
            }
        }

        private static void EmitInterfaceMethod(
            TypeBuilder tb,
            MethodInfo ifaceMethod,
            HashSet<MethodInfo> singleArgIndexerGetters,
            HashSet<MethodInfo> singleArgIndexerSetters)
        {
            ParameterInfo[] parameters = ifaceMethod.GetParameters();
            var paramTypes = new Type[parameters.Length];
            var paramReqMods = new Type[parameters.Length][];
            var paramOptMods = new Type[parameters.Length][];
            for (int i = 0; i < parameters.Length; i++)
            {
                paramTypes[i] = parameters[i].ParameterType;
                paramReqMods[i] = parameters[i].GetRequiredCustomModifiers();
                paramOptMods[i] = parameters[i].GetOptionalCustomModifiers();
            }

            Type[] retReqMods = ifaceMethod.ReturnParameter?.GetRequiredCustomModifiers();
            Type[] retOptMods = ifaceMethod.ReturnParameter?.GetOptionalCustomModifiers();

            string implName = ifaceMethod.DeclaringType.FullName + "." + ifaceMethod.Name;
            MethodBuilder mb = tb.DefineMethod(
                implName,
                MethodAttributes.Private | MethodAttributes.HideBySig | MethodAttributes.NewSlot | MethodAttributes.Virtual | MethodAttributes.Final,
                ifaceMethod.CallingConvention,
                ifaceMethod.ReturnType,
                retReqMods,
                retOptMods,
                paramTypes,
                paramReqMods,
                paramOptMods);

            tb.DefineMethodOverride(mb, ifaceMethod);
            ILGenerator il = mb.GetILGenerator();

            if (ifaceMethod.IsSpecialName)
            {
                string name = ifaceMethod.Name;
                if (name.StartsWith("get_", StringComparison.Ordinal))
                {
                    string propName = name.Substring(4);
                    if (parameters.Length == 0)
                    {
                        il.Emit(OpCodes.Ldarg_0);
                        il.Emit(OpCodes.Ldstr, propName);
                        il.Emit(OpCodes.Call, GetPropOpen.MakeGenericMethod(ifaceMethod.ReturnType));
                        il.Emit(OpCodes.Ret);
                        return;
                    }

                    if (parameters.Length == 1 && singleArgIndexerGetters.Contains(ifaceMethod))
                    {
                        il.Emit(OpCodes.Ldarg_0);
                        EmitLoadArgAsObject(il, 1, paramTypes[0]);
                        il.Emit(OpCodes.Call, GetIndexerOpen.MakeGenericMethod(ifaceMethod.ReturnType));
                        il.Emit(OpCodes.Ret);
                        return;
                    }
                }
                else if (name.StartsWith("set_", StringComparison.Ordinal))
                {
                    string propName = name.Substring(4);
                    if (parameters.Length == 1)
                    {
                        il.Emit(OpCodes.Ldarg_0);
                        il.Emit(OpCodes.Ldstr, propName);
                        EmitLoadArgAsObject(il, 1, paramTypes[0]);
                        il.Emit(OpCodes.Call, SetPropMethod);
                        il.Emit(OpCodes.Ret);
                        return;
                    }

                    if (parameters.Length == 2 && singleArgIndexerSetters.Contains(ifaceMethod))
                    {
                        il.Emit(OpCodes.Ldarg_0);
                        EmitLoadArgAsObject(il, 1, paramTypes[0]);
                        EmitLoadArgAsObject(il, 2, paramTypes[1]);
                        il.Emit(OpCodes.Call, SetIndexerMethod);
                        il.Emit(OpCodes.Ret);
                        return;
                    }
                }
                else if (name.StartsWith("add_", StringComparison.Ordinal) && parameters.Length == 1 && typeof(Delegate).IsAssignableFrom(paramTypes[0]))
                {
                    il.Emit(OpCodes.Ldarg_0);
                    il.Emit(OpCodes.Ldstr, name.Substring(4));
                    il.Emit(OpCodes.Ldarg_1);
                    il.Emit(OpCodes.Call, AddEventOpen.MakeGenericMethod(paramTypes[0]));
                    il.Emit(OpCodes.Ret);
                    return;
                }
                else if (name.StartsWith("remove_", StringComparison.Ordinal) && parameters.Length == 1 && typeof(Delegate).IsAssignableFrom(paramTypes[0]))
                {
                    il.Emit(OpCodes.Ldarg_0);
                    il.Emit(OpCodes.Ldstr, name.Substring(7));
                    il.Emit(OpCodes.Ldarg_1);
                    il.Emit(OpCodes.Call, RemoveEventOpen.MakeGenericMethod(paramTypes[0]));
                    il.Emit(OpCodes.Ret);
                    return;
                }
            }

            // General method call: pack args -> InvokeMethodById -> write back byref -> return.
            int methodId = RegisterMethodMeta(ifaceMethod);
            LocalBuilder argsLocal = il.DeclareLocal(typeof(object[]));
            il.Emit(OpCodes.Ldc_I4, parameters.Length);
            il.Emit(OpCodes.Newarr, typeof(object));
            il.Emit(OpCodes.Stloc, argsLocal);

            for (int i = 0; i < parameters.Length; i++)
            {
                bool isByRef = paramTypes[i].IsByRef;
                if (isByRef && parameters[i].IsOut)
                {
                    continue;
                }

                Type elemType = isByRef ? paramTypes[i].GetElementType() : paramTypes[i];
                il.Emit(OpCodes.Ldloc, argsLocal);
                il.Emit(OpCodes.Ldc_I4, i);
                il.Emit(OpCodes.Ldarg, i + 1);
                if (isByRef)
                {
                    EmitLdind(il, elemType);
                }

                if (elemType.IsValueType)
                {
                    il.Emit(OpCodes.Box, elemType);
                }

                il.Emit(OpCodes.Stelem_Ref);
            }

            il.Emit(OpCodes.Ldarg_0);
            il.Emit(OpCodes.Ldc_I4, methodId);
            il.Emit(OpCodes.Ldloc, argsLocal);
            il.Emit(OpCodes.Call, InvokeMethodByIdMethod);

            LocalBuilder retLocal = null;
            if (ifaceMethod.ReturnType != typeof(void))
            {
                retLocal = il.DeclareLocal(typeof(object));
                il.Emit(OpCodes.Stloc, retLocal);
            }
            else
            {
                il.Emit(OpCodes.Pop);
            }

            for (int i = 0; i < parameters.Length; i++)
            {
                if (!paramTypes[i].IsByRef)
                {
                    continue;
                }

                bool isReadOnlyIn = parameters[i].IsIn && !parameters[i].IsOut
                    && parameters[i].IsDefined(typeof(IsReadOnlyAttribute), inherit: false);
                if (isReadOnlyIn)
                {
                    continue;
                }

                Type elemType = paramTypes[i].GetElementType();
                il.Emit(OpCodes.Ldarg, i + 1);
                il.Emit(OpCodes.Ldloc, argsLocal);
                il.Emit(OpCodes.Ldc_I4, i);
                il.Emit(OpCodes.Ldelem_Ref);
                if (elemType.IsValueType)
                {
                    il.Emit(OpCodes.Unbox_Any, elemType);
                }
                else
                {
                    il.Emit(OpCodes.Castclass, elemType);
                }

                EmitStind(il, elemType);
            }

            if (ifaceMethod.ReturnType != typeof(void))
            {
                il.Emit(OpCodes.Ldloc, retLocal);
                if (ifaceMethod.ReturnType.IsValueType)
                {
                    il.Emit(OpCodes.Unbox_Any, ifaceMethod.ReturnType);
                }
                else
                {
                    il.Emit(OpCodes.Castclass, ifaceMethod.ReturnType);
                }
            }

            il.Emit(OpCodes.Ret);
        }

        private static void EmitLdind(ILGenerator il, Type t)
        {
            if (!t.IsValueType)
            {
                il.Emit(OpCodes.Ldind_Ref);
            }
            else if (t == typeof(bool) || t == typeof(sbyte))
            {
                il.Emit(OpCodes.Ldind_I1);
            }
            else if (t == typeof(byte))
            {
                il.Emit(OpCodes.Ldind_U1);
            }
            else if (t == typeof(short))
            {
                il.Emit(OpCodes.Ldind_I2);
            }
            else if (t == typeof(ushort) || t == typeof(char))
            {
                il.Emit(OpCodes.Ldind_U2);
            }
            else if (t == typeof(int))
            {
                il.Emit(OpCodes.Ldind_I4);
            }
            else if (t == typeof(uint))
            {
                il.Emit(OpCodes.Ldind_U4);
            }
            else if (t == typeof(long) || t == typeof(ulong))
            {
                il.Emit(OpCodes.Ldind_I8);
            }
            else if (t == typeof(float))
            {
                il.Emit(OpCodes.Ldind_R4);
            }
            else if (t == typeof(double))
            {
                il.Emit(OpCodes.Ldind_R8);
            }
            else
            {
                il.Emit(OpCodes.Ldobj, t);
            }
        }

        private static void EmitStind(ILGenerator il, Type t)
        {
            if (!t.IsValueType)
            {
                il.Emit(OpCodes.Stind_Ref);
            }
            else if (t == typeof(bool) || t == typeof(sbyte) || t == typeof(byte))
            {
                il.Emit(OpCodes.Stind_I1);
            }
            else if (t == typeof(short) || t == typeof(ushort) || t == typeof(char))
            {
                il.Emit(OpCodes.Stind_I2);
            }
            else if (t == typeof(int) || t == typeof(uint))
            {
                il.Emit(OpCodes.Stind_I4);
            }
            else if (t == typeof(long) || t == typeof(ulong))
            {
                il.Emit(OpCodes.Stind_I8);
            }
            else if (t == typeof(float))
            {
                il.Emit(OpCodes.Stind_R4);
            }
            else if (t == typeof(double))
            {
                il.Emit(OpCodes.Stind_R8);
            }
            else
            {
                il.Emit(OpCodes.Stobj, t);
            }
        }
    }
}
