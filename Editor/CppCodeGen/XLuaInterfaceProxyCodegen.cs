// Copyright 2026 Code Philosophy (ZXLua compatibility extension)

using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Text;
using UnityEditor;
using UnityEngine;

namespace ZLua.CppCodeGen
{
    /// <summary>
    /// Generates AOT-safe C# proxy classes for <c>[XLua.CSharpCallLua]</c> interfaces so
    /// <see cref="XLua.LuaTable.Cast{T}"/> works on IL2CPP without <c>System.Reflection.Emit</c>.
    /// </summary>
    public static class XLuaInterfaceProxyCodegen
    {
        public const string DefaultOutputPath = "Assets/ZLuaGenerated/XLuaInterfaceProxies.g.cs";

        private static readonly HashSet<string> s_csharpKeywords = new HashSet<string>(StringComparer.Ordinal)
        {
            "abstract", "as", "base", "bool", "break", "byte", "case", "catch", "char", "checked",
            "class", "const", "continue", "decimal", "default", "delegate", "do", "double", "else",
            "enum", "event", "explicit", "extern", "false", "finally", "fixed", "float", "for",
            "foreach", "goto", "if", "implicit", "in", "int", "interface", "internal", "is", "lock",
            "long", "namespace", "new", "null", "object", "operator", "out", "override", "params",
            "private", "protected", "public", "readonly", "ref", "return", "sbyte", "sealed", "short",
            "sizeof", "stackalloc", "static", "string", "struct", "switch", "this", "throw", "true",
            "try", "typeof", "uint", "ulong", "unchecked", "unsafe", "ushort", "using", "virtual",
            "void", "volatile", "while",
        };

        [MenuItem("ZLua/Generate/XLua Interface Proxies (IL2CPP)")]
        public static void GenerateMenu()
        {
            int count = Generate(DefaultOutputPath);
            AssetDatabase.Refresh();
            Debug.Log($"[ZLua] Generated {count} AOT XLua interface proxy class(es) at '{DefaultOutputPath}'.");
        }

        public static int Generate(string outputPath = DefaultOutputPath)
        {
            List<Type> interfaces = CollectCSharpCallLuaInterfaces();
            string code = BuildSourceCode(interfaces);

            string dir = Path.GetDirectoryName(outputPath);
            if (!string.IsNullOrEmpty(dir))
            {
                Directory.CreateDirectory(dir);
            }

            File.WriteAllText(outputPath, code, new UTF8Encoding(encoderShouldEmitUTF8Identifier: false));
            return interfaces.Count;
        }

        private static bool ShouldSkipAssembly(Assembly asm)
        {
            if (asm == null || asm.IsDynamic)
            {
                return true;
            }

            string name = asm.GetName().Name;
            if (string.IsNullOrEmpty(name))
            {
                return true;
            }

            return name == "mscorlib"
                || name == "netstandard"
                || name == "System"
                || name.StartsWith("System.", StringComparison.Ordinal)
                || name.StartsWith("Microsoft.", StringComparison.Ordinal)
                || name.StartsWith("Mono.", StringComparison.Ordinal)
                || name == "UnityEngine"
                || name.StartsWith("UnityEngine.", StringComparison.Ordinal)
                || name == "UnityEditor"
                || name.StartsWith("UnityEditor.", StringComparison.Ordinal)
                || name.StartsWith("Unity.", StringComparison.Ordinal)
                || name.StartsWith("ZLua.", StringComparison.Ordinal)
                || name.StartsWith("dnlib", StringComparison.Ordinal)
                || name.StartsWith("nunit", StringComparison.OrdinalIgnoreCase);
        }

        private static bool IsPubliclyAccessible(Type t)
        {
            if (t == null)
            {
                return false;
            }

            if (t.IsByRef || t.IsArray || t.IsPointer)
            {
                return IsPubliclyAccessible(t.GetElementType());
            }

            if (t.IsGenericType)
            {
                if (!IsPubliclyAccessible(t.GetGenericTypeDefinition()))
                {
                    return false;
                }

                Type[] args = t.GetGenericArguments();
                for (int i = 0; i < args.Length; i++)
                {
                    if (!IsPubliclyAccessible(args[i]))
                    {
                        return false;
                    }
                }

                return true;
            }

            if (t.IsNested)
            {
                return t.IsNestedPublic && IsPubliclyAccessible(t.DeclaringType);
            }

            return t.IsPublic;
        }

        private static bool CanGenerateProxy(Type iface)
        {
            if (iface == null || !iface.IsInterface || iface.IsGenericTypeDefinition || iface.ContainsGenericParameters)
            {
                return false;
            }

            if (!IsPubliclyAccessible(iface))
            {
                return false;
            }

            foreach (Type cur in GetInterfaceHierarchy(iface))
            {
                if (!IsPubliclyAccessible(cur))
                {
                    return false;
                }

                foreach (MethodInfo m in cur.GetMethods(BindingFlags.Public | BindingFlags.Instance | BindingFlags.DeclaredOnly))
                {
                    if (m.IsGenericMethodDefinition || m.ContainsGenericParameters)
                    {
                        return false;
                    }

                    if (!IsPubliclyAccessible(m.ReturnType))
                    {
                        return false;
                    }

                    foreach (ParameterInfo p in m.GetParameters())
                    {
                        if (!IsPubliclyAccessible(p.ParameterType))
                        {
                            return false;
                        }
                    }
                }
            }

            return true;
        }

        private static List<Type> CollectCSharpCallLuaInterfaces()
        {
            var found = new HashSet<Type>();
            Type attrType = typeof(XLua.CSharpCallLuaAttribute);

            foreach (Assembly asm in AppDomain.CurrentDomain.GetAssemblies())
            {
                if (ShouldSkipAssembly(asm))
                {
                    continue;
                }

                Type[] types;
                try
                {
                    types = asm.GetTypes();
                }
                catch (ReflectionTypeLoadException rtle)
                {
                    types = rtle.Types;
                }
                catch
                {
                    continue;
                }

                if (types == null)
                {
                    continue;
                }

                for (int i = 0; i < types.Length; i++)
                {
                    Type t = types[i];
                    if (t == null)
                    {
                        continue;
                    }

                    if (t.IsInterface && t.IsDefined(attrType, inherit: false))
                    {
                        if (CanGenerateProxy(t))
                        {
                            found.Add(t);
                        }
                    }

                    // Also discover static [CSharpCallLua] List<Type> / IEnumerable<Type> config members.
                    if (!t.IsGenericTypeDefinition)
                    {
                        const BindingFlags staticFlags = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static | BindingFlags.DeclaredOnly;
                        foreach (FieldInfo f in t.GetFields(staticFlags))
                        {
                            if (!f.IsDefined(attrType, inherit: false))
                            {
                                continue;
                            }

                            try
                            {
                                CollectInterfacesFromEnumerable(f.GetValue(null), found);
                            }
                            catch
                            {
                                // Ignore types whose static ctor cannot run in Editor.
                            }
                        }

                        foreach (PropertyInfo p in t.GetProperties(staticFlags))
                        {
                            if (!p.CanRead || p.GetIndexParameters().Length != 0 || !p.IsDefined(attrType, inherit: false))
                            {
                                continue;
                            }

                            try
                            {
                                CollectInterfacesFromEnumerable(p.GetValue(null, null), found);
                            }
                            catch
                            {
                                // Ignore types whose static getter throws in Editor.
                            }
                        }
                    }
                }
            }

            var ordered = found.OrderBy(t => t.FullName, StringComparer.Ordinal).ToList();
            return ordered;
        }

        private static void CollectInterfacesFromEnumerable(object value, HashSet<Type> target)
        {
            if (value is IEnumerable enumerable)
            {
                foreach (object item in enumerable)
                {
                    if (item is Type t && t.IsInterface && CanGenerateProxy(t))
                    {
                        target.Add(t);
                    }
                }
            }
        }

        private static List<Type> GetInterfaceHierarchy(Type root)
        {
            var result = new List<Type>();
            var visited = new HashSet<Type>();
            void Visit(Type t)
            {
                if (t == null || !visited.Add(t))
                {
                    return;
                }

                result.Add(t);
                Type[] parents = t.GetInterfaces();
                for (int i = 0; i < parents.Length; i++)
                {
                    Visit(parents[i]);
                }
            }

            Visit(root);
            return result;
        }

        private static string FormatTypeName(Type type)
        {
            if (type == typeof(void)) return "void";
            if (type == typeof(bool)) return "bool";
            if (type == typeof(byte)) return "byte";
            if (type == typeof(sbyte)) return "sbyte";
            if (type == typeof(short)) return "short";
            if (type == typeof(ushort)) return "ushort";
            if (type == typeof(int)) return "int";
            if (type == typeof(uint)) return "uint";
            if (type == typeof(long)) return "long";
            if (type == typeof(ulong)) return "ulong";
            if (type == typeof(float)) return "float";
            if (type == typeof(double)) return "double";
            if (type == typeof(decimal)) return "decimal";
            if (type == typeof(char)) return "char";
            if (type == typeof(string)) return "string";
            if (type == typeof(object)) return "object";

            if (type.IsByRef)
            {
                return FormatTypeName(type.GetElementType());
            }

            if (type.IsArray)
            {
                int rank = type.GetArrayRank();
                string commas = rank > 1 ? new string(',', rank - 1) : string.Empty;
                return FormatTypeName(type.GetElementType()) + "[" + commas + "]";
            }

            if (type.IsGenericType)
            {
                Type genDef = type.GetGenericTypeDefinition();
                string baseName = FormatNonGenericFullName(genDef);
                int tick = baseName.IndexOf('`');
                if (tick >= 0)
                {
                    baseName = baseName.Substring(0, tick);
                }

                Type[] args = type.GetGenericArguments();
                return baseName + "<" + string.Join(", ", args.Select(FormatTypeName)) + ">";
            }

            return FormatNonGenericFullName(type);
        }

        private static string FormatNonGenericFullName(Type type)
        {
            if (type.IsNested)
            {
                return FormatNonGenericFullName(type.DeclaringType) + "." + type.Name;
            }

            if (string.IsNullOrEmpty(type.Namespace))
            {
                return "global::" + type.Name;
            }

            return "global::" + type.Namespace + "." + type.Name;
        }

        private static string EscapeIdentifier(string name, int fallbackIndex)
        {
            if (string.IsNullOrEmpty(name))
            {
                return "p" + fallbackIndex;
            }

            return s_csharpKeywords.Contains(name) ? ("@" + name) : name;
        }

        private static string MakeSafeClassName(Type iface, int index)
        {
            string raw = iface.FullName ?? iface.Name;
            var sb = new StringBuilder(raw.Length + 16);
            sb.Append("Proxy_");
            sb.Append(index);
            sb.Append('_');
            for (int i = 0; i < raw.Length; i++)
            {
                char c = raw[i];
                sb.Append(char.IsLetterOrDigit(c) || c == '_' ? c : '_');
            }

            return sb.ToString();
        }

        private static string EscapeStringLiteral(string s)
        {
            return (s ?? string.Empty).Replace("\\", "\\\\").Replace("\"", "\\\"");
        }

        private static bool IsReadOnlyInParam(ParameterInfo p)
        {
            return p.ParameterType.IsByRef
                && p.IsIn
                && !p.IsOut
                && p.IsDefined(typeof(IsReadOnlyAttribute), inherit: false);
        }

        private static string BuildSourceCode(List<Type> interfaces)
        {
            var sb = new StringBuilder(4096);
            sb.AppendLine("// <auto-generated>");
            sb.AppendLine("// Generated by ZLua.CppCodeGen.XLuaInterfaceProxyCodegen for IL2CPP AOT [CSharpCallLua] interfaces.");
            sb.AppendLine("// </auto-generated>");
            sb.AppendLine("#pragma warning disable 0108, 0114, 0219, 0618, 1591");
            sb.AppendLine("using System;");
            sb.AppendLine();
            sb.AppendLine("namespace ZLua.Generated");
            sb.AppendLine("{");
            sb.AppendLine("    [global::UnityEngine.Scripting.Preserve]");
            sb.AppendLine("    public static class XLuaAotInterfaceProxyRegistrar");
            sb.AppendLine("    {");
            sb.AppendLine("        [global::UnityEngine.RuntimeInitializeOnLoadMethod(global::UnityEngine.RuntimeInitializeLoadType.BeforeSceneLoad)]");
            sb.AppendLine("        public static void RegisterAll()");
            sb.AppendLine("        {");
            for (int i = 0; i < interfaces.Count; i++)
            {
                string ifaceType = FormatTypeName(interfaces[i]);
                string proxyName = MakeSafeClassName(interfaces[i], i);
                sb.AppendLine($"            global::XLua.XLuaInterfaceProxyRegistry.Register(typeof({ifaceType}), table => new {proxyName}(table));");
            }
            sb.AppendLine("        }");
            sb.AppendLine("    }");
            sb.AppendLine();

            for (int i = 0; i < interfaces.Count; i++)
            {
                EmitProxyClass(sb, interfaces[i], MakeSafeClassName(interfaces[i], i));
            }

            sb.AppendLine("}");
            return sb.ToString();
        }

        private static void EmitProxyClass(StringBuilder sb, Type rootIface, string proxyName)
        {
            string rootTypeName = FormatTypeName(rootIface);
            sb.AppendLine("    [global::UnityEngine.Scripting.Preserve]");
            sb.AppendLine($"    internal sealed class {proxyName} : global::XLua.XLuaAotInterfaceProxyBase, {rootTypeName}");
            sb.AppendLine("    {");
            sb.AppendLine($"        public {proxyName}(global::XLua.LuaTable table) : base(table) {{ }}");

            List<Type> hierarchy = GetInterfaceHierarchy(rootIface);
            int methodCacheIndex = 0;
            for (int h = 0; h < hierarchy.Count; h++)
            {
                Type iface = hierarchy[h];
                string ifaceName = FormatTypeName(iface);
                var accessorMethods = new HashSet<MethodInfo>();

                PropertyInfo[] props = iface.GetProperties(BindingFlags.Public | BindingFlags.Instance | BindingFlags.DeclaredOnly);
                for (int pi = 0; pi < props.Length; pi++)
                {
                    PropertyInfo prop = props[pi];
                    if (prop.GetMethod != null) accessorMethods.Add(prop.GetMethod);
                    if (prop.SetMethod != null) accessorMethods.Add(prop.SetMethod);

                    ParameterInfo[] indexParams = prop.GetIndexParameters();
                    string propType = FormatTypeName(prop.PropertyType);
                    if (indexParams.Length == 0)
                    {
                        sb.AppendLine($"        {propType} {ifaceName}.{prop.Name}");
                        sb.AppendLine("        {");
                        if (prop.CanRead)
                        {
                            sb.AppendLine($"            get => GetProp<{propType}>(\"{EscapeStringLiteral(prop.Name)}\");");
                        }
                        if (prop.CanWrite)
                        {
                            sb.AppendLine($"            set => SetProp<{propType}>(\"{EscapeStringLiteral(prop.Name)}\", value);");
                        }
                        sb.AppendLine("        }");
                    }
                    else if (indexParams.Length == 1)
                    {
                        string keyType = FormatTypeName(indexParams[0].ParameterType);
                        string keyName = EscapeIdentifier(indexParams[0].Name, 0);
                        sb.AppendLine($"        {propType} {ifaceName}.this[{keyType} {keyName}]");
                        sb.AppendLine("        {");
                        if (prop.CanRead)
                        {
                            sb.AppendLine($"            get => GetIndexer<{keyType}, {propType}>({keyName});");
                        }
                        if (prop.CanWrite)
                        {
                            sb.AppendLine($"            set => SetIndexer<{keyType}, {propType}>({keyName}, value);");
                        }
                        sb.AppendLine("        }");
                    }
                }

                EventInfo[] events = iface.GetEvents(BindingFlags.Public | BindingFlags.Instance | BindingFlags.DeclaredOnly);
                for (int ei = 0; ei < events.Length; ei++)
                {
                    EventInfo ev = events[ei];
                    if (ev.AddMethod != null) accessorMethods.Add(ev.AddMethod);
                    if (ev.RemoveMethod != null) accessorMethods.Add(ev.RemoveMethod);
                    string handlerType = FormatTypeName(ev.EventHandlerType);
                    sb.AppendLine($"        event {handlerType} {ifaceName}.{ev.Name}");
                    sb.AppendLine("        {");
                    sb.AppendLine($"            add => AddEvent(\"{EscapeStringLiteral(ev.Name)}\", value);");
                    sb.AppendLine($"            remove => RemoveEvent(\"{EscapeStringLiteral(ev.Name)}\", value);");
                    sb.AppendLine("        }");
                }

                MethodInfo[] methods = iface.GetMethods(BindingFlags.Public | BindingFlags.Instance | BindingFlags.DeclaredOnly);
                for (int mi = 0; mi < methods.Length; mi++)
                {
                    MethodInfo method = methods[mi];
                    if (accessorMethods.Contains(method))
                    {
                        continue;
                    }

                    EmitMethod(sb, iface, ifaceName, method, ref methodCacheIndex);
                }
            }

            sb.AppendLine("    }");
            sb.AppendLine();
        }

        private static bool CanUseCachedDelegate(MethodInfo method, ParameterInfo[] parameters)
        {
            if (method.IsGenericMethod || parameters.Length > 15)
            {
                return false;
            }

            Type ret = method.ReturnType;
            if (ret.IsByRef || ret.IsPointer || ret.IsByRefLike)
            {
                return false;
            }

            for (int i = 0; i < parameters.Length; i++)
            {
                Type pt = parameters[i].ParameterType;
                if (pt.IsByRef || pt.IsPointer || pt.IsByRefLike)
                {
                    return false;
                }
            }

            return true;
        }

        private static void EmitMethod(StringBuilder sb, Type iface, string ifaceName, MethodInfo method, ref int methodCacheIndex)
        {
            ParameterInfo[] parameters = method.GetParameters();
            string retType = FormatTypeName(method.ReturnType);
            bool isVoid = method.ReturnType == typeof(void);

            if (CanUseCachedDelegate(method, parameters))
            {
                int slot = methodCacheIndex++;
                var sigPartsFast = new List<string>(parameters.Length);
                var callArgNames = new List<string>(parameters.Length + 1) { "UnderlyingTable" };
                var delegateTypeArgs = new List<string>(parameters.Length + 2) { "global::XLua.LuaTable" };

                for (int i = 0; i < parameters.Length; i++)
                {
                    ParameterInfo p = parameters[i];
                    string pName = EscapeIdentifier(p.Name, i);
                    string pType = FormatTypeName(p.ParameterType);
                    sigPartsFast.Add($"{pType} {pName}");
                    callArgNames.Add(pName);
                    delegateTypeArgs.Add(pType);
                }

                string delegateType;
                if (isVoid)
                {
                    delegateType = $"global::System.Action<{string.Join(", ", delegateTypeArgs)}>";
                }
                else
                {
                    delegateTypeArgs.Add(retType);
                    delegateType = $"global::System.Func<{string.Join(", ", delegateTypeArgs)}>";
                }

                sb.AppendLine($"        private {delegateType} _d_{slot};");
                sb.AppendLine($"        private uint _v_{slot};");
                sb.AppendLine($"        {retType} {ifaceName}.{method.Name}({string.Join(", ", sigPartsFast)})");
                sb.AppendLine("        {");
                string invokeExpr = $"GetCachedMethod(\"{EscapeStringLiteral(iface.FullName)}\", \"{EscapeStringLiteral(method.Name)}\", ref _d_{slot}, ref _v_{slot})({string.Join(", ", callArgNames)})";
                if (isVoid)
                {
                    sb.AppendLine($"            {invokeExpr};");
                }
                else
                {
                    sb.AppendLine($"            return {invokeExpr};");
                }
                sb.AppendLine("        }");
                return;
            }

            var sigParts = new List<string>(parameters.Length);
            var inArgNames = new List<string>(parameters.Length + 1) { "UnderlyingTable" };
            var retTypeExprs = new List<string>();
            var outParamInfos = new List<(string paramName, string elemTypeName, int resultIndex)>();

            if (!isVoid)
            {
                retTypeExprs.Add($"typeof({retType})");
            }

            for (int i = 0; i < parameters.Length; i++)
            {
                ParameterInfo p = parameters[i];
                string pName = EscapeIdentifier(p.Name, i);
                bool isByRef = p.ParameterType.IsByRef;
                Type elemType = isByRef ? p.ParameterType.GetElementType() : p.ParameterType;
                string elemTypeName = FormatTypeName(elemType);

                if (isByRef && p.IsOut && !p.IsIn)
                {
                    sigParts.Add($"out {elemTypeName} {pName}");
                    outParamInfos.Add((pName, elemTypeName, retTypeExprs.Count));
                    retTypeExprs.Add($"typeof({elemTypeName})");
                }
                else if (isByRef && IsReadOnlyInParam(p))
                {
                    sigParts.Add($"in {elemTypeName} {pName}");
                    inArgNames.Add(pName);
                }
                else if (isByRef)
                {
                    sigParts.Add($"ref {elemTypeName} {pName}");
                    inArgNames.Add(pName);
                    outParamInfos.Add((pName, elemTypeName, retTypeExprs.Count));
                    retTypeExprs.Add($"typeof({elemTypeName})");
                }
                else
                {
                    sigParts.Add($"{elemTypeName} {pName}");
                    inArgNames.Add(pName);
                }
            }

            sb.AppendLine($"        {retType} {ifaceName}.{method.Name}({string.Join(", ", sigParts)})");
            sb.AppendLine("        {");
            string argsExpr = $"new object[] {{ {string.Join(", ", inArgNames)} }}";
            string retTypesExpr = retTypeExprs.Count > 0
                ? $"new Type[] {{ {string.Join(", ", retTypeExprs)} }}"
                : "null";
            sb.AppendLine($"            object[] _res = CallMethod(\"{EscapeStringLiteral(iface.FullName)}\", \"{EscapeStringLiteral(method.Name)}\", {argsExpr}, {retTypesExpr});");
            for (int oi = 0; oi < outParamInfos.Count; oi++)
            {
                var info = outParamInfos[oi];
                sb.AppendLine($"            {info.paramName} = Coerce<{info.elemTypeName}>(_res, {info.resultIndex});");
            }
            if (!isVoid)
            {
                sb.AppendLine($"            return Coerce<{retType}>(_res, 0);");
            }
            sb.AppendLine("        }");
        }
    }
}
