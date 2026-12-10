// xLua native Lua-side compatibility callbacks for ZLua Mono runtime.

using System;
using System.Collections.Generic;
using System.Globalization;
using System.Reflection;
using System.Runtime.InteropServices;
using ZLua.Emit;
using ZLua.Marshaling;
using ZLua.Mt;
using ZLua.Utils;

namespace ZLua.Lvm
{
    internal static class XLuaCompatLib
    {
        private static readonly Dictionary<string, Type> s_typeCache =
            new Dictionary<string, Type>(StringComparer.Ordinal);
        private static readonly Dictionary<string, Type> s_aliasTypes =
            new Dictionary<string, Type>(StringComparer.Ordinal);

        private static readonly LuaCSFunction s_importType = Guard(ImportType);
        private static readonly LuaCSFunction s_importGenericType = Guard(ImportGenericType);
        private static readonly LuaCSFunction s_loadAssembly = Guard(LoadAssembly);
        private static readonly LuaCSFunction s_cast = Guard(Cast);
        private static readonly LuaCSFunction s_structClone = Guard(StructClone);
        private static readonly LuaCSFunction s_access = Guard(Access);
        private static readonly LuaCSFunction s_privateAccessible = Guard(PrivateAccessible);
        private static readonly LuaCSFunction s_getGenericMethod = Guard(GetGenericMethod);
        private static readonly LuaCSFunction s_metatableOperation = Guard(MetatableOperation);
        private static readonly LuaCSFunction s_toFunction = Guard(ToFunction);
        private static readonly LuaCSFunction s_release = Guard(Release);
        private static readonly LuaCSFunction s_type = Guard(XLuaType);
        private static readonly LuaCSFunction s_uint64ToString = Guard(UInt64ToString);
        private static readonly LuaCSFunction s_uint64Compare = Guard(UInt64Compare);
        private static readonly LuaCSFunction s_uint64Divide = Guard(UInt64Divide);
        private static readonly LuaCSFunction s_uint64Remainder = Guard(UInt64Remainder);
        private static readonly LuaCSFunction s_uint64Parse = Guard(UInt64Parse);

        internal static void RegisterGlobals(LuaEnv env)
        {
            IntPtr L = env.L;

            Register(L, "__zlua_xlua_import_type", s_importType);
            Register(L, "__zlua_xlua_import_generic_type", s_importGenericType);
            Register(L, "__zlua_xlua_load_assembly", s_loadAssembly);
            Register(L, "__zlua_xlua_cast", s_cast);
            Register(L, "__zlua_xlua_structclone", s_structClone);
            Register(L, "__zlua_xlua_access", s_access);
            Register(L, "__zlua_xlua_private_accessible", s_privateAccessible);
            Register(L, "__zlua_xlua_get_generic_method", s_getGenericMethod);
            Register(L, "__zlua_xlua_metatable_operation", s_metatableOperation);
            Register(L, "__zlua_xlua_tofunction", s_toFunction);
            Register(L, "__zlua_xlua_release", s_release);
            Register(L, "__zlua_xlua_type", s_type);
            Register(L, "__zlua_xlua_uint64_tostring", s_uint64ToString);
            Register(L, "__zlua_xlua_uint64_compare", s_uint64Compare);
            Register(L, "__zlua_xlua_uint64_divide", s_uint64Divide);
            Register(L, "__zlua_xlua_uint64_remainder", s_uint64Remainder);
            Register(L, "__zlua_xlua_uint64_parse", s_uint64Parse);
        }

        internal static void Shutdown()
        {
            s_typeCache.Clear();
            s_aliasTypes.Clear();
        }

        internal static void RegisterTypeAlias(Type targetType, string aliasTypeName)
        {
            if (targetType == null || string.IsNullOrEmpty(aliasTypeName))
            {
                return;
            }

            s_aliasTypes[aliasTypeName] = targetType;
            s_typeCache[aliasTypeName] = targetType;
        }

        internal static Type FindTypeAcrossAssemblies(string className)
        {
            if (string.IsNullOrEmpty(className))
            {
                return null;
            }

            if (s_aliasTypes.TryGetValue(className, out Type aliased))
            {
                return aliased;
            }

            if (s_typeCache.TryGetValue(className, out Type cached))
            {
                return cached;
            }

            Type type = TypeRegistry.ResolveTypeFromName(className);
            if (type == null && className.IndexOf('.') >= 0)
            {
                // Support nested types written with dots: Outer.Inner -> Outer+Inner
                string[] parts = className.Split('.');
                for (int nestStart = parts.Length - 1; nestStart >= 1; nestStart--)
                {
                    string candidate = string.Join(".", parts, 0, nestStart)
                        + "+"
                        + string.Join("+", parts, nestStart, parts.Length - nestStart);
                    type = TypeRegistry.ResolveTypeFromName(candidate);
                    if (type != null)
                    {
                        break;
                    }
                }
            }

            // Support closed generic notation like System.Collections.Generic.List`1[System.Int32]
            if (type == null)
            {
                int bracket = className.IndexOf('[');
                if (bracket > 0 && className[className.Length - 1] == ']')
                {
                    string defName = className.Substring(0, bracket);
                    string argStr = className.Substring(bracket + 1, className.Length - bracket - 2);
                    Type genDef = FindTypeAcrossAssemblies(defName);
                    if (genDef != null && genDef.IsGenericTypeDefinition)
                    {
                        string[] argNames = SplitTopLevelComma(argStr);
                        var argTypes = new Type[argNames.Length];
                        bool ok = true;
                        for (int i = 0; i < argNames.Length; i++)
                        {
                            argTypes[i] = FindTypeAcrossAssemblies(argNames[i].Trim());
                            if (argTypes[i] == null)
                            {
                                ok = false;
                                break;
                            }
                        }

                        if (ok)
                        {
                            try
                            {
                                type = genDef.MakeGenericType(argTypes);
                            }
                            catch
                            {
                                type = null;
                            }
                        }
                    }
                }
            }

            if (type != null)
            {
                s_typeCache[className] = type;
            }

            return type;
        }

        private static string[] SplitTopLevelComma(string text)
        {
            var parts = new List<string>();
            int depth = 0;
            int start = 0;
            for (int i = 0; i < text.Length; i++)
            {
                char c = text[i];
                if (c == '[')
                {
                    depth++;
                }
                else if (c == ']')
                {
                    depth--;
                }
                else if (c == ',' && depth == 0)
                {
                    parts.Add(text.Substring(start, i - start));
                    start = i + 1;
                }
            }

            parts.Add(text.Substring(start));
            return parts.ToArray();
        }

        private static void Register(IntPtr L, string name, LuaCSFunction fn)
        {
            LuaCallbackGate.PushCFunction(L, Marshal.GetFunctionPointerForDelegate(fn));
            LuaDll.lua_setglobal(L, name);
        }

        private static LuaCSFunction Guard(LuaCSFunction inner)
        {
            return L =>
            {
                LuaCallbackBoundary.Enter();
                try
                {
                    try
                    {
                        int nrets = inner(L);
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

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int ImportType(IntPtr L)
        {
            if (LuaDll.lua_type(L, 1) != LuaDataType.String)
            {
                LuaDll.lua_pushnil(L);
                return 1;
            }

            string className = LuaDllExtension.tostring(L, 1);
            Type type = FindTypeAcrossAssemblies(className);
            if (type == null)
            {
                LuaDll.lua_pushnil(L);
                return 1;
            }

            TypeRegistry.PushInternedTypeTable(L, type);
            return 1;
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int ImportGenericType(IntPtr L)
        {
            int top = LuaDll.lua_gettop(L);
            if (top < 2)
            {
                LuaCallbackBoundary.Throw("xlua.import_generic_type needs at least 2 arguments");
            }

            string className = LuaDllExtension.tostring(L, 1);
            if (string.IsNullOrEmpty(className))
            {
                LuaDll.lua_pushnil(L);
                return 1;
            }

            if (className.EndsWith("<>", StringComparison.Ordinal))
            {
                className = className.Substring(0, className.Length - 2);
            }

            int argCount = top - 1;
            Type genericDef = FindTypeAcrossAssemblies(className + "`" + argCount);
            if (genericDef == null || !genericDef.IsGenericTypeDefinition)
            {
                LuaDll.lua_pushnil(L);
                return 1;
            }

            var typeArgs = new Type[argCount];
            for (int i = 0; i < argCount; i++)
            {
                Type argType = TypeRegistry.ResolveTypeArg(L, i + 2);
                if (argType == null)
                {
                    LuaCallbackBoundary.Throw($"xlua.import_generic_type: param #{i + 2} must be a type");
                }

                typeArgs[i] = argType;
            }

            Type closed = genericDef.MakeGenericType(typeArgs);
            TypeRegistry.PushInternedTypeTable(L, closed);
            return 1;
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int LoadAssembly(IntPtr L)
        {
            string assemblyName = LuaDllExtension.CheckString(L, 1);
            if (string.IsNullOrEmpty(assemblyName))
            {
                return 0;
            }

            try
            {
                Assembly.Load(assemblyName);
            }
            catch (BadImageFormatException)
            {
                Assembly.Load(AssemblyName.GetAssemblyName(assemblyName));
            }
            catch
            {
                Assembly.Load(AssemblyName.GetAssemblyName(assemblyName));
            }

            // Clear negative/stale cache entries so types from newly loaded assembly resolve.
            s_typeCache.Clear();
            return 0;
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int Cast(IntPtr L)
        {
            if (LuaDll.lua_isnil(L, 1))
            {
                LuaDll.lua_pushnil(L);
                return 1;
            }

            Type targetType = TypeRegistry.ResolveTypeArg(L, 2);
            if (targetType == null)
            {
                LuaCallbackBoundary.Throw("xlua.cast: #2 param is not a valid type indicator");
            }

            if (ObjectRegistry.CastInPlace(L, 1, targetType))
            {
                LuaDll.lua_pushvalue(L, 1);
                return 1;
            }

            // Fallback: ByVal struct cast to exact type (no boxing) or to interface / object
            unsafe
            {
                ByValUserDataHeader* byVal = StructMarshal.GetByValHeader(L, 1);
                if (byVal != null)
                {
                    Type structType = TypeHandleStore.GetType(byVal->TypeHandle);
                    if (structType == targetType)
                    {
                        LuaDll.lua_pushvalue(L, 1);
                        return 1;
                    }

                    if (structType != null && targetType.IsAssignableFrom(structType))
                    {
                        object boxed = StructMarshal.PopValue(L, 1, structType);
                        ObjectMarshal.Push(L, boxed, targetType);
                        return 1;
                    }
                }
            }

            LuaCallbackBoundary.Throw($"xlua.cast failed: cannot cast argument #1 to {targetType.FullName}");
            return 0;
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int StructClone(IntPtr L)
        {
            if (LuaDll.lua_isnil(L, 1))
            {
                LuaDll.lua_pushnil(L);
                return 1;
            }

            unsafe
            {
                ByValUserDataHeader* header = StructMarshal.GetByValHeader(L, 1);
                if (header == null)
                {
                    LuaCallbackBoundary.Throw("xlua.structclone: invalid c# struct!");
                }

                Type structType = TypeHandleStore.GetType(header->TypeHandle);
                object copy = StructMarshal.PopValue(L, 1, structType);
                StructMarshal.PushValue(L, copy, structType);
                return 1;
            }
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int Access(IntPtr L)
        {
            int top = LuaDll.lua_gettop(L);
            if (top < 2)
            {
                LuaCallbackBoundary.Throw("xlua.access expects (typeOrObj, memberName [, value])");
            }

            Type type = null;
            object obj = null;
            bool isByVal = false;

            LuaDataType firstType = LuaDll.lua_type(L, 1);
            if (firstType == LuaDataType.Table || firstType == LuaDataType.String)
            {
                type = TypeRegistry.ResolveTypeArg(L, 1);
            }
            else if (firstType == LuaDataType.UserData)
            {
                unsafe
                {
                    ByValUserDataHeader* byVal = StructMarshal.GetByValHeader(L, 1);
                    if (byVal != null)
                    {
                        type = TypeHandleStore.GetType(byVal->TypeHandle);
                        obj = StructMarshal.PopValue(L, 1, type);
                        isByVal = true;
                    }
                    else if (ObjectRegistry.TryGetObject(L, 1, out object inst) && inst != null)
                    {
                        if (inst is Type clrType)
                        {
                            type = clrType;
                        }
                        else
                        {
                            obj = inst;
                            type = inst.GetType();
                        }
                    }
                }
            }

            if (type == null)
            {
                LuaCallbackBoundary.Throw("xlua.access: can not find c# type");
            }

            string memberName = LuaDllExtension.CheckString(L, 2);
            const BindingFlags flags = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance | BindingFlags.Static | BindingFlags.FlattenHierarchy;

            FieldInfo field = FindFieldInHierarchy(type, memberName, flags);
            PropertyInfo prop = field == null ? FindPropertyInHierarchy(type, memberName, flags) : null;

            if (top > 2)
            {
                if (field != null)
                {
                    if (field.IsLiteral)
                    {
                        LuaCallbackBoundary.Throw("xlua.access: cannot modify const field " + memberName);
                    }

                    if (!field.IsStatic && obj == null)
                    {
                        LuaCallbackBoundary.Throw("xlua.access: instance target required for field " + memberName);
                    }

                    object val = TypedMarshal.PopObject(L, 3, field.FieldType);
                    field.SetValue(field.IsStatic ? null : obj, val);
                    if (isByVal && !field.IsStatic)
                    {
                        WriteBackByVal(L, 1, type, obj);
                    }

                    return 0;
                }

                if (prop != null)
                {
                    MethodInfo setter = prop.GetSetMethod(nonPublic: true);
                    if (setter == null)
                    {
                        LuaCallbackBoundary.Throw("xlua.access: property has no setter " + memberName);
                    }

                    if (!setter.IsStatic && obj == null)
                    {
                        LuaCallbackBoundary.Throw("xlua.access: instance target required for property " + memberName);
                    }

                    object val = TypedMarshal.PopObject(L, 3, prop.PropertyType);
                    setter.Invoke(setter.IsStatic ? null : obj, new[] { val });
                    if (isByVal && !setter.IsStatic)
                    {
                        WriteBackByVal(L, 1, type, obj);
                    }

                    return 0;
                }

                LuaCallbackBoundary.Throw("xlua.access: no field or property " + memberName);
                return 0;
            }

            if (field != null)
            {
                if (!field.IsStatic && obj == null)
                {
                    LuaCallbackBoundary.Throw("xlua.access: instance target required for field " + memberName);
                }

                object val = field.GetValue(field.IsStatic ? null : obj);
                TypedMarshal.PushObject(L, val, field.FieldType);
                return 1;
            }

            if (prop != null)
            {
                MethodInfo getter = prop.GetGetMethod(nonPublic: true);
                if (getter == null)
                {
                    LuaCallbackBoundary.Throw("xlua.access: property has no getter " + memberName);
                }

                if (!getter.IsStatic && obj == null)
                {
                    LuaCallbackBoundary.Throw("xlua.access: instance target required for property " + memberName);
                }

                object val = getter.Invoke(getter.IsStatic ? null : obj, null);
                TypedMarshal.PushObject(L, val, prop.PropertyType);
                return 1;
            }

            LuaCallbackBoundary.Throw("xlua.access: no field or property " + memberName);
            return 0;
        }

        private static unsafe void WriteBackByVal(IntPtr L, int index, Type structType, object boxed)
        {
            if (StructMarshal.IsBlittable(structType))
            {
                IntPtr ptr = StructMarshal.GetDataPointer(L, index, structType);
                StructMarshal.WriteBoxedToBlittablePtr(boxed, ptr, structType);
            }
            else
            {
                ByValUserDataHeader* header = StructMarshal.GetByValHeader(L, index);
                if (header != null)
                {
                    StructRegistry.RegisterBoxed((IntPtr)header, boxed);
                }
            }
        }

        private static FieldInfo FindFieldInHierarchy(Type type, string name, BindingFlags flags)
        {
            Type walk = type;
            while (walk != null)
            {
                FieldInfo f = walk.GetField(name, flags | BindingFlags.DeclaredOnly);
                if (f != null)
                {
                    return f;
                }

                walk = walk.BaseType;
            }

            return null;
        }

        private static PropertyInfo FindPropertyInHierarchy(Type type, string name, BindingFlags flags)
        {
            Type walk = type;
            while (walk != null)
            {
                PropertyInfo p = walk.GetProperty(name, flags | BindingFlags.DeclaredOnly);
                if (p != null)
                {
                    return p;
                }

                walk = walk.BaseType;
            }

            return null;
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int PrivateAccessible(IntPtr L)
        {
            Type type = TypeRegistry.ResolveTypeArg(L, 1);
            if (type == null)
            {
                LuaCallbackBoundary.Throw("xlua.private_accessible: can not find c# type");
            }

            MetaBinding.EnablePrivateAccessible(L, type);
            return 0;
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int GetGenericMethod(IntPtr L)
        {
            Type type = TypeRegistry.ResolveTypeArg(L, 1);
            if (type == null)
            {
                LuaCallbackBoundary.Throw("xlua.get_generic_method: can not find c# type");
            }

            string methodName = LuaDllExtension.tostring(L, 2);
            if (string.IsNullOrEmpty(methodName))
            {
                LuaCallbackBoundary.Throw("xlua.get_generic_method: #2 param needs a string");
            }

            MethodInfo[] allMethods = type.GetMethods(
                BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static | BindingFlags.Instance);
            var matches = new List<MethodInfo>();
            for (int i = 0; i < allMethods.Length; i++)
            {
                MethodInfo m = allMethods[i];
                if (m.Name == methodName && m.IsGenericMethodDefinition)
                {
                    matches.Add(m);
                }
            }

            if (matches.Count == 0)
            {
                LuaDll.lua_pushnil(L);
                return 1;
            }

            bool hasExplicitIndex = LuaDll.lua_gettop(L) >= 3 && LuaDll.lua_isinteger(L, 3) != 0;
            int explicitIndex = hasExplicitIndex ? (int)LuaDll.lua_tointeger(L, 3) : -1;

            LuaCSFunction factory = luaState =>
            {
                LuaCallbackBoundary.Enter();
                try
                {
                    try
                    {
                        int n = LuaDll.lua_gettop(luaState);
                        var typeArgs = new Type[n];
                        for (int i = 0; i < n; i++)
                        {
                            Type argType = TypeRegistry.ResolveTypeArg(luaState, i + 1);
                            if (argType == null)
                            {
                                LuaCallbackBoundary.Throw($"xlua.get_generic_method: param #{i + 1} is not a type");
                            }

                            typeArgs[i] = argType;
                        }

                        MethodInfo openMethod = null;
                        if (hasExplicitIndex)
                        {
                            if (explicitIndex < 0 || explicitIndex >= matches.Count)
                            {
                                LuaCallbackBoundary.Throw($"xlua.get_generic_method: index {explicitIndex} out of range");
                            }

                            openMethod = matches[explicitIndex];
                        }
                        else
                        {
                            for (int i = 0; i < matches.Count; i++)
                            {
                                if (matches[i].GetGenericArguments().Length == n)
                                {
                                    openMethod = matches[i];
                                    break;
                                }
                            }

                            if (openMethod == null)
                            {
                                openMethod = matches[0];
                            }
                        }

                        MethodInfo closed = openMethod.MakeGenericMethod(typeArgs);
                        bool isByVal = !closed.IsStatic && StructMarshal.IsStructType(type);
                        var tag = new MethodClosureTag
                        {
                            Method = openMethod,
                            OwnerType = type,
                            IsStatic = closed.IsStatic,
                            IsByVal = isByVal,
                        };
                        int closureRef = MethodEmitter.GetOrCreateClosedMethodClosureRef(luaState, closed, tag);
                        LuaDll.lua_rawgeti(luaState, LuaConsts.LuaRegistryIndex, closureRef);
                        return 1;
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

            ClosurePin.Push(L, factory);
            return 1;
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int MetatableOperation(IntPtr L)
        {
            Type type = TypeRegistry.ResolveTypeArg(L, 1);
            if (type == null)
            {
                LuaCallbackBoundary.Throw("xlua.metatable_operation: can not find c# type");
            }

            int top = LuaDll.lua_gettop(L);
            bool useByVal = StructMarshal.IsStructType(type);
            if (top == 1)
            {
                if (useByVal)
                {
                    MetaTableCache.PushByValMetatable(L, type);
                }
                else
                {
                    MetaTableCache.PushByObjMetatable(L, type);
                }

                return 1;
            }

            if (top == 2)
            {
                if (!LuaDll.lua_istable(L, 2))
                {
                    LuaCallbackBoundary.Throw("xlua.metatable_operation: argument #2 must be a table");
                }

                // Update metatable entries in-place on the interned metatable so existing & future instances see it.
                if (useByVal)
                {
                    MetaTableCache.PushByValMetatable(L, type);
                }
                else
                {
                    MetaTableCache.PushByObjMetatable(L, type);
                }

                int targetMt = LuaDll.lua_gettop(L);
                LuaDll.lua_pushnil(L);
                while (LuaDll.lua_next(L, 2) != 0)
                {
                    LuaDll.lua_pushvalue(L, -2);
                    LuaDll.lua_insert(L, -2);
                    LuaDll.lua_rawset(L, targetMt);
                }

                LuaDll.lua_pop(L, 1);
                return 0;
            }

            LuaCallbackBoundary.Throw("invalid argument num for xlua.metatable_operation: " + top);
            return 0;
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int ToFunction(IntPtr L)
        {
            object obj = ObjectRegistry.Pop(L, 1);
            if (!(obj is MethodInfo method))
            {
                LuaCallbackBoundary.Throw("xlua.tofunction: #1 argument must be a MethodInfo");
                return 0;
            }

            Type ownerType = method.DeclaringType ?? typeof(object);
            bool isByVal = !method.IsStatic && StructMarshal.IsStructType(ownerType);
            var tag = new MethodClosureTag
            {
                Method = method,
                OwnerType = ownerType,
                IsStatic = method.IsStatic,
                IsByVal = isByVal,
            };
            int closureRef = MethodEmitter.GetOrCreateClosedMethodClosureRef(L, method, tag);
            LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, closureRef);
            return 1;
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int Release(IntPtr L)
        {
            ObjectRegistry.ReleaseObject(L, 1);
            return 0;
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int XLuaType(IntPtr L)
        {
            LuaDataType t = LuaDll.lua_type(L, 1);
            if (t == LuaDataType.UserData)
            {
                unsafe
                {
                    ByValUserDataHeader* byVal = StructMarshal.GetByValHeader(L, 1);
                    if (byVal != null)
                    {
                        Type st = TypeHandleStore.GetType(byVal->TypeHandle);
                        PrimitiveMarshal.PushString(L, st?.FullName ?? "userdata");
                        return 1;
                    }
                }

                if (ObjectRegistry.TryGetObject(L, 1, out object obj) && obj != null)
                {
                    PrimitiveMarshal.PushString(L, obj.GetType().FullName);
                    return 1;
                }
            }
            else if (t == LuaDataType.Table)
            {
                Type tt = TypeRegistry.GetTypeFromTypeTable(L, 1);
                if (tt != null)
                {
                    PrimitiveMarshal.PushString(L, tt.FullName);
                    return 1;
                }
            }

            PrimitiveMarshal.PushString(L, t.ToString().ToLowerInvariant());
            return 1;
        }

        private static bool TryParseStrictUInt64(string text, out ulong value)
        {
            value = 0;
            if (text == null)
            {
                return false;
            }

            string s = text.Trim();
            if (s.Length == 0 || s[0] == '-')
            {
                return false;
            }

            if (s[0] == '+')
            {
                s = s.Substring(1);
                if (s.Length == 0)
                {
                    return false;
                }
            }

            if (s.StartsWith("0x", StringComparison.OrdinalIgnoreCase))
            {
                return ulong.TryParse(s.Substring(2), NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out value);
            }

            return ulong.TryParse(s, NumberStyles.None, CultureInfo.InvariantCulture, out value);
        }

        private static ulong ReadUInt64Arg(IntPtr L, int index)
        {
            LuaDataType t = LuaDll.lua_type(L, index);
            if (t == LuaDataType.UserData && ObjectRegistry.TryGetObject(L, index, out object udObj))
            {
                if (udObj is XLua.RawObject raw)
                {
                    udObj = raw.Target;
                }

                if (udObj is ulong u64)
                {
                    return u64;
                }

                if (udObj is long i64)
                {
                    return unchecked((ulong)i64);
                }
            }

            if (t == LuaDataType.Number)
            {
#if !(ZLUA_USE_LUAJIT || ZLUA_LUAJIT_2_0 || ZLUA_LUAJIT_2_1 || ZLUA_LUA_5_1 || ZLUA_LUA_5_2)
                if (LuaDll.lua_isinteger(L, index) != 0)
                {
                    return unchecked((ulong)LuaDll.lua_tointeger(L, index));
                }
#endif
                double dv = LuaDll.lua_tonumber(L, index);
                if (double.IsNaN(dv) || double.IsInfinity(dv))
                {
                    LuaCallbackBoundary.Throw($"uint64: non-finite number at arg #{index}");
                }

                if (dv >= 0.0 && dv < 18446744073709551616.0)
                {
                    return (ulong)dv;
                }

                if (dv < 0.0 && dv >= -9223372036854775808.0)
                {
                    return unchecked((ulong)(long)dv);
                }

                LuaCallbackBoundary.Throw($"uint64: number out of range at arg #{index}");
            }

            if (t == LuaDataType.String)
            {
                string s = LuaDllExtension.tostring(L, index);
                if (TryParseStrictUInt64(s, out ulong parsed))
                {
                    return parsed;
                }
            }

            LuaCallbackBoundary.Throw($"uint64: expected integer or numeric string at arg #{index}");
            return 0;
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int UInt64ToString(IntPtr L)
        {
            ulong val = ReadUInt64Arg(L, 1);
            PrimitiveMarshal.PushString(L, val.ToString(CultureInfo.InvariantCulture));
            return 1;
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int UInt64Compare(IntPtr L)
        {
            ulong lhs = ReadUInt64Arg(L, 1);
            ulong rhs = ReadUInt64Arg(L, 2);
            int cmp = lhs == rhs ? 0 : (lhs < rhs ? -1 : 1);
            LuaDll.lua_pushinteger(L, cmp);
            return 1;
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int UInt64Divide(IntPtr L)
        {
            ulong lhs = ReadUInt64Arg(L, 1);
            ulong rhs = ReadUInt64Arg(L, 2);
            if (rhs == 0)
            {
                LuaCallbackBoundary.Throw("div by zero");
            }

            PrimitiveMarshal.PushUInt64(L, lhs / rhs);
            return 1;
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int UInt64Remainder(IntPtr L)
        {
            ulong lhs = ReadUInt64Arg(L, 1);
            ulong rhs = ReadUInt64Arg(L, 2);
            if (rhs == 0)
            {
                LuaCallbackBoundary.Throw("div by zero");
            }

            PrimitiveMarshal.PushUInt64(L, lhs % rhs);
            return 1;
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int UInt64Parse(IntPtr L)
        {
            string s = LuaDllExtension.CheckString(L, 1);
            if (!TryParseStrictUInt64(s, out ulong value))
            {
                LuaCallbackBoundary.Throw($"uint64.parse: invalid uint64 string '{s ?? string.Empty}'");
            }

            PrimitiveMarshal.PushUInt64(L, value);
            return 1;
        }
    }
}
