// Copyright 2026 Code Philosophy (ZXLua compatibility extension)

using System;
using System.Collections;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Text;
using System.Text.RegularExpressions;
using dnlib.DotNet;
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
            ResolvePlayerAssemblyFilter(
                outputPath,
                out HashSet<string> scanAssemblies,
                out HashSet<string> accessibleAssemblies,
                out Dictionary<string, string> compiledRefPaths);

            string code;
            int count;

            if (scanAssemblies != null && accessibleAssemblies != null)
            {
                using (PlayerMetadataContext playerMeta = TryBuildPlayerMetadataContext(outputPath, scanAssemblies, compiledRefPaths))
                {
                    if (playerMeta != null)
                    {
                        List<TypeSig> playerInterfaces = CollectPlayerInterfacesFromMetadata(
                            playerMeta, scanAssemblies, accessibleAssemblies);
                        code = BuildSourceCodeFromMetadata(playerInterfaces);
                        count = playerInterfaces.Count;
                    }
                    else
                    {
                        List<Type> interfaces = CollectCSharpCallLuaInterfacesReflection(scanAssemblies, accessibleAssemblies);
                        code = BuildSourceCode(interfaces);
                        count = interfaces.Count;
                    }
                }
            }
            else
            {
                List<Type> interfaces = CollectCSharpCallLuaInterfacesReflection(null, null);
                code = BuildSourceCode(interfaces);
                count = interfaces.Count;
            }

            string dir = Path.GetDirectoryName(outputPath);
            if (!string.IsNullOrEmpty(dir))
            {
                Directory.CreateDirectory(dir);
            }

            File.WriteAllText(outputPath, code, new UTF8Encoding(encoderShouldEmitUTF8Identifier: false));
            return count;
        }

        private static bool IsUnityEditorAssemblyName(string name)
        {
            return string.IsNullOrEmpty(name)
                || name == "UnityEditor"
                || name.StartsWith("UnityEditor.", StringComparison.Ordinal);
        }

        private static bool IsEditorOnlyAssemblyFallback(Assembly asm)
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

            if (IsUnityEditorAssemblyName(name)
                || name == "Assembly-CSharp-Editor"
                || name == "Assembly-CSharp-Editor-firstpass"
                || name.EndsWith(".Editor", StringComparison.Ordinal)
                || name.EndsWith("-Editor", StringComparison.Ordinal)
                || name.EndsWith(".Tests", StringComparison.Ordinal)
                || name.EndsWith(".EditorTests", StringComparison.Ordinal))
            {
                return true;
            }

            try
            {
                AssemblyName[] refs = asm.GetReferencedAssemblies();
                for (int i = 0; i < refs.Length; i++)
                {
                    string rn = refs[i].Name;
                    if (IsUnityEditorAssemblyName(rn))
                    {
                        return true;
                    }
                }
            }
            catch
            {
                // Ignore reflection-only lookup failures.
            }

            return false;
        }

        private static bool IsStandardRuntimeAssemblyName(string name)
        {
            return name == "mscorlib"
                || name == "netstandard"
                || name == "System"
                || name.StartsWith("System.", StringComparison.Ordinal)
                || name == "UnityEngine"
                || name.StartsWith("UnityEngine.", StringComparison.Ordinal);
        }

        private static bool IsFrameworkOrEngineAssemblyName(string name)
        {
            if (string.IsNullOrEmpty(name))
            {
                return true;
            }

            return IsStandardRuntimeAssemblyName(name)
                || name.StartsWith("Microsoft.", StringComparison.Ordinal)
                || name.StartsWith("Mono.", StringComparison.Ordinal)
                || IsUnityEditorAssemblyName(name)
                || name.StartsWith("Unity.", StringComparison.Ordinal)
                || name.StartsWith("ZLua.", StringComparison.Ordinal)
                || name.StartsWith("dnlib", StringComparison.Ordinal)
                || name.StartsWith("nunit", StringComparison.OrdinalIgnoreCase)
                || name.StartsWith("Bee.", StringComparison.Ordinal)
                || name.StartsWith("ExCSS.", StringComparison.Ordinal)
                || name.StartsWith("NiceIO", StringComparison.Ordinal);
        }

        private static bool ShouldSkipFrameworkAssembly(Assembly asm)
        {
            if (asm == null || asm.IsDynamic)
            {
                return true;
            }

            return IsFrameworkOrEngineAssemblyName(asm.GetName().Name);
        }

        private static bool IsAutoReferencedFalseAsmdef(string asmName)
        {
            try
            {
                string asmdefPath = UnityEditor.Compilation.CompilationPipeline.GetAssemblyDefinitionFilePathFromAssemblyName(asmName);
                if (string.IsNullOrEmpty(asmdefPath) || !File.Exists(asmdefPath))
                {
                    return false;
                }

                string json = File.ReadAllText(asmdefPath);
                return Regex.IsMatch(json, "\"autoReferenced\"\\s*:\\s*false\\b");
            }
            catch
            {
                return false;
            }
        }

        private static void ResolvePlayerAssemblyFilter(
            string outputPath,
            out HashSet<string> scanAssemblies,
            out HashSet<string> accessibleAssemblies,
            out Dictionary<string, string> compiledRefPaths)
        {
            scanAssemblies = null;
            accessibleAssemblies = null;
            compiledRefPaths = null;
            UnityEditor.Compilation.Assembly[] playerAsms;
            try
            {
                playerAsms = UnityEditor.Compilation.CompilationPipeline.GetAssemblies(UnityEditor.Compilation.AssembliesType.PlayerWithoutTestAssemblies);
            }
            catch
            {
                // Running outside Unity Editor runtime (e.g. standalone unit test harness).
                return;
            }

            if (playerAsms == null || playerAsms.Length == 0)
            {
                return;
            }

            string targetAsmName = null;
            try
            {
                if (!string.IsNullOrEmpty(outputPath))
                {
                    targetAsmName = UnityEditor.Compilation.CompilationPipeline.GetAssemblyNameFromScriptPath(outputPath);
                    if (!string.IsNullOrEmpty(targetAsmName) && targetAsmName.EndsWith(".dll", StringComparison.OrdinalIgnoreCase))
                    {
                        targetAsmName = targetAsmName.Substring(0, targetAsmName.Length - 4);
                    }
                }
            }
            catch
            {
                targetAsmName = null;
            }

            if (string.IsNullOrEmpty(targetAsmName))
            {
                targetAsmName = "Assembly-CSharp";
            }

            UnityEditor.Compilation.Assembly targetAsm = null;
            for (int i = 0; i < playerAsms.Length; i++)
            {
                if (string.Equals(playerAsms[i].name, targetAsmName, StringComparison.Ordinal))
                {
                    targetAsm = playerAsms[i];
                    break;
                }
            }

            var scan = new HashSet<string>(StringComparer.Ordinal);
            var accessible = new HashSet<string>(StringComparer.Ordinal);
            var refPaths = new Dictionary<string, string>(StringComparer.Ordinal);

            void CollectReachable(UnityEditor.Compilation.Assembly a, HashSet<string> visited)
            {
                if (a == null || string.IsNullOrEmpty(a.name) || !visited.Add(a.name))
                {
                    return;
                }

                if (!IsFrameworkOrEngineAssemblyName(a.name))
                {
                    scan.Add(a.name);
                }

                accessible.Add(a.name);

                if (a.compiledAssemblyReferences != null)
                {
                    for (int r = 0; r < a.compiledAssemblyReferences.Length; r++)
                    {
                        string refPath = a.compiledAssemblyReferences[r];
                        string refName = Path.GetFileNameWithoutExtension(refPath);
                        if (string.IsNullOrEmpty(refName) || IsUnityEditorAssemblyName(refName))
                        {
                            continue;
                        }

                        accessible.Add(refName);
                        if (!string.IsNullOrEmpty(refPath) && File.Exists(refPath) && !refPaths.ContainsKey(refName))
                        {
                            refPaths[refName] = Path.GetFullPath(refPath);
                        }

                        if (!IsFrameworkOrEngineAssemblyName(refName))
                        {
                            scan.Add(refName);
                        }
                    }
                }

                if (a.assemblyReferences != null)
                {
                    for (int r = 0; r < a.assemblyReferences.Length; r++)
                    {
                        CollectReachable(a.assemblyReferences[r], visited);
                    }
                }
            }

            var visitedAsms = new HashSet<string>(StringComparer.Ordinal);
            if (targetAsm != null)
            {
                CollectReachable(targetAsm, visitedAsms);
            }
            else
            {
                // Target assembly (typically Assembly-CSharp) not yet materialized; include all auto-referenced Player assemblies.
                for (int i = 0; i < playerAsms.Length; i++)
                {
                    UnityEditor.Compilation.Assembly a = playerAsms[i];
                    if (a == null || string.IsNullOrEmpty(a.name) || IsAutoReferencedFalseAsmdef(a.name))
                    {
                        continue;
                    }

                    CollectReachable(a, visitedAsms);
                }
            }

            scanAssemblies = scan;
            accessibleAssemblies = accessible;
            compiledRefPaths = refPaths;
        }

        private static bool IsPlayerAssemblyNameAccessible(string name, HashSet<string> accessibleAssemblies)
        {
            if (string.IsNullOrEmpty(name) || IsUnityEditorAssemblyName(name))
            {
                return false;
            }

            if (accessibleAssemblies == null)
            {
                return true;
            }

            return IsStandardRuntimeAssemblyName(name) || accessibleAssemblies.Contains(name);
        }

        private static bool IsAssemblyAccessibleReflection(Assembly asm, HashSet<string> accessibleAssemblies)
        {
            if (asm == null || asm.IsDynamic)
            {
                return false;
            }

            string name = asm.GetName().Name;
            if (string.IsNullOrEmpty(name))
            {
                return false;
            }

            // When Unity's Player CompilationPipeline filter is available, trust it directly instead of
            // inspecting Editor-compiled references (a Player asmdef with #if UNITY_EDITOR calls still
            // references UnityEditor in Editor domain but is a genuine Player assembly).
            if (accessibleAssemblies != null)
            {
                return IsPlayerAssemblyNameAccessible(name, accessibleAssemblies);
            }

            return !IsEditorOnlyAssemblyFallback(asm);
        }

        private sealed class PlayerMetadataContext : IDisposable
        {
            public readonly string TempDir;
            public readonly ModuleContext ModuleCtx;
            public readonly Dictionary<string, ModuleDefMD> ModulesByAssemblyName = new Dictionary<string, ModuleDefMD>(StringComparer.Ordinal);
            public readonly Dictionary<string, string> DllPathsByAssemblyName = new Dictionary<string, string>(StringComparer.Ordinal);

            public PlayerMetadataContext(string tempDir, ModuleContext moduleCtx)
            {
                TempDir = tempDir;
                ModuleCtx = moduleCtx;
            }

            public ModuleDefMD TryGetModule(string assemblyName)
            {
                if (string.IsNullOrEmpty(assemblyName))
                {
                    return null;
                }

                if (ModulesByAssemblyName.TryGetValue(assemblyName, out ModuleDefMD existing))
                {
                    return existing;
                }

                if (DllPathsByAssemblyName.TryGetValue(assemblyName, out string dllPath) && File.Exists(dllPath))
                {
                    try
                    {
                        byte[] bytes = File.ReadAllBytes(dllPath);
                        ModuleDefMD mod = ModuleDefMD.Load(bytes, ModuleCtx);
                        ModulesByAssemblyName[assemblyName] = mod;
                        return mod;
                    }
                    catch
                    {
                        return null;
                    }
                }

                return null;
            }

            public void Dispose()
            {
                foreach (ModuleDefMD mod in ModulesByAssemblyName.Values)
                {
                    try { mod?.Dispose(); } catch { }
                }

                ModulesByAssemblyName.Clear();
                if (!string.IsNullOrEmpty(TempDir) && Directory.Exists(TempDir))
                {
                    try { Directory.Delete(TempDir, recursive: true); } catch { }
                }
            }
        }

        private sealed class PlayerDirAssemblyResolver : IAssemblyResolver
        {
            private readonly Dictionary<string, string> _dllPaths;
            private readonly List<string> _searchDirs;
            private readonly Dictionary<string, AssemblyDef> _cache = new Dictionary<string, AssemblyDef>(StringComparer.Ordinal);
            private ModuleContext _ctx;

            public PlayerDirAssemblyResolver(Dictionary<string, string> dllPaths, List<string> searchDirs)
            {
                _dllPaths = dllPaths;
                _searchDirs = searchDirs;
            }

            public void SetModuleContext(ModuleContext ctx)
            {
                _ctx = ctx;
            }

            public AssemblyDef Resolve(IAssembly assembly, ModuleDef sourceModule)
            {
                if (assembly == null)
                {
                    return null;
                }

                string simpleName = assembly.Name.String;
                if (string.IsNullOrEmpty(simpleName))
                {
                    return null;
                }

                if (_cache.TryGetValue(simpleName, out AssemblyDef cached))
                {
                    return cached;
                }

                string path = null;
                if (_dllPaths.TryGetValue(simpleName, out string mapped) && File.Exists(mapped))
                {
                    path = mapped;
                }
                else
                {
                    for (int i = 0; i < _searchDirs.Count; i++)
                    {
                        string candidate = Path.Combine(_searchDirs[i], simpleName + ".dll");
                        if (File.Exists(candidate))
                        {
                            path = candidate;
                            break;
                        }
                    }
                }

                if (path == null)
                {
                    _cache[simpleName] = null;
                    return null;
                }

                try
                {
                    byte[] bytes = File.ReadAllBytes(path);
                    ModuleDefMD mod = ModuleDefMD.Load(bytes, _ctx);
                    AssemblyDef asmDef = mod.Assembly;
                    _cache[simpleName] = asmDef;
                    return asmDef;
                }
                catch
                {
                    _cache[simpleName] = null;
                    return null;
                }
            }
        }

        private static string BuildEmptyStubSourceCode()
        {
            var sb = new StringBuilder(512);
            sb.AppendLine("// <auto-generated>");
            sb.AppendLine("// Temporary stub while compiling target Player scripts for metadata inspection.");
            sb.AppendLine("// </auto-generated>");
            sb.AppendLine("namespace ZLua.Generated");
            sb.AppendLine("{");
            sb.AppendLine("    [global::UnityEngine.Scripting.Preserve]");
            sb.AppendLine("    public static class XLuaAotInterfaceProxyRegistrar");
            sb.AppendLine("    {");
            sb.AppendLine("        [global::UnityEngine.RuntimeInitializeOnLoadMethod(global::UnityEngine.RuntimeInitializeLoadType.SubsystemRegistration)]");
            sb.AppendLine("        public static void RegisterAll() { }");
            sb.AppendLine("    }");
            sb.AppendLine("}");
            return sb.ToString();
        }

        private static bool IsPathUnderAssets(string path)
        {
            if (string.IsNullOrEmpty(path))
            {
                return false;
            }

            try
            {
                string assetsFull = Path.GetFullPath(Application.dataPath).TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar) + Path.DirectorySeparatorChar;
                string targetFull = Path.GetFullPath(path);
                return targetFull.StartsWith(assetsFull, StringComparison.OrdinalIgnoreCase);
            }
            catch
            {
                return false;
            }
        }

        private static PlayerMetadataContext TryBuildPlayerMetadataContext(
            string outputPath,
            HashSet<string> scanAssemblies,
            Dictionary<string, string> compiledRefPaths)
        {
            string tempDir = Path.Combine(Path.GetTempPath(), "ZLuaPlayerProxyMeta_" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(tempDir);

            bool stubbedExistingOutput = false;
            byte[] originalOutputBytes = null;
            string fullOutputPath = null;

            try
            {
                if (!string.IsNullOrEmpty(outputPath) && File.Exists(outputPath) && IsPathUnderAssets(outputPath))
                {
                    fullOutputPath = Path.GetFullPath(outputPath);
                    originalOutputBytes = File.ReadAllBytes(fullOutputPath);
                    File.WriteAllText(fullOutputPath, BuildEmptyStubSourceCode(), new UTF8Encoding(false));
                    stubbedExistingOutput = true;
                }

                BuildTarget target = EditorUserBuildSettings.activeBuildTarget;
                var settings = new UnityEditor.Build.Player.ScriptCompilationSettings
                {
                    target = target,
                    group = BuildPipeline.GetBuildTargetGroup(target),
                    options = EditorUserBuildSettings.development
                        ? UnityEditor.Build.Player.ScriptCompilationOptions.DevelopmentBuild
                        : UnityEditor.Build.Player.ScriptCompilationOptions.None,
                };

                UnityEditor.Build.Player.ScriptCompilationResult result =
                    UnityEditor.Build.Player.PlayerBuildInterface.CompilePlayerScripts(settings, tempDir);

                string[] builtDlls = Directory.Exists(tempDir)
                    ? Directory.GetFiles(tempDir, "*.dll", SearchOption.TopDirectoryOnly)
                    : Array.Empty<string>();

                if (result.assemblies == null || result.assemblies.Count == 0 || builtDlls.Length == 0)
                {
                    try { Directory.Delete(tempDir, recursive: true); } catch { }
                    Debug.LogWarning("[ZLua] PlayerBuildInterface.CompilePlayerScripts returned no assemblies; falling back to Editor reflection for XLuaInterfaceProxyCodegen.");
                    return null;
                }

                var dllPaths = new Dictionary<string, string>(StringComparer.Ordinal);
                var searchDirs = new List<string> { tempDir };
                var seenDirs = new HashSet<string>(StringComparer.OrdinalIgnoreCase) { tempDir };

                void AddSearchDir(string filePath)
                {
                    string d = Path.GetDirectoryName(filePath);
                    if (!string.IsNullOrEmpty(d) && seenDirs.Add(d))
                    {
                        searchDirs.Add(d);
                    }
                }

                // Player-compiled script assemblies take highest precedence.
                for (int i = 0; i < builtDlls.Length; i++)
                {
                    string name = Path.GetFileNameWithoutExtension(builtDlls[i]);
                    if (!string.IsNullOrEmpty(name))
                    {
                        dllPaths[name] = builtDlls[i];
                    }
                }

                // Add Player-reachable precompiled DLLs (plugins, UnityEngine, BCL).
                if (compiledRefPaths != null)
                {
                    foreach (KeyValuePair<string, string> kv in compiledRefPaths)
                    {
                        if (!dllPaths.ContainsKey(kv.Key))
                        {
                            dllPaths[kv.Key] = kv.Value;
                        }
                        AddSearchDir(kv.Value);
                    }
                }

                // Fallback search dirs for standard runtime/corlib DLLs.
                foreach (Assembly loaded in AppDomain.CurrentDomain.GetAssemblies())
                {
                    if (loaded == null || loaded.IsDynamic)
                    {
                        continue;
                    }

                    string loadedName = loaded.GetName().Name;
                    if (!IsStandardRuntimeAssemblyName(loadedName))
                    {
                        continue;
                    }

                    try
                    {
                        if (!string.IsNullOrEmpty(loaded.Location) && File.Exists(loaded.Location))
                        {
                            if (!dllPaths.ContainsKey(loadedName))
                            {
                                dllPaths[loadedName] = loaded.Location;
                            }
                            AddSearchDir(loaded.Location);
                        }
                    }
                    catch
                    {
                        // Ignore assemblies without a file location.
                    }
                }

                var resolver = new PlayerDirAssemblyResolver(dllPaths, searchDirs);
                var moduleCtx = new ModuleContext(resolver);
                resolver.SetModuleContext(moduleCtx);

                var ctx = new PlayerMetadataContext(tempDir, moduleCtx);
                foreach (KeyValuePair<string, string> kv in dllPaths)
                {
                    ctx.DllPathsByAssemblyName[kv.Key] = kv.Value;
                }

                foreach (string asmName in scanAssemblies)
                {
                    ctx.TryGetModule(asmName);
                }

                return ctx;
            }
            catch (Exception ex)
            {
                try { if (Directory.Exists(tempDir)) Directory.Delete(tempDir, recursive: true); } catch { }
                Debug.LogWarning("[ZLua] Failed to inspect Player script metadata via CompilePlayerScripts (" + ex.Message + "); falling back to Editor reflection.");
                return null;
            }
            finally
            {
                if (stubbedExistingOutput && originalOutputBytes != null)
                {
                    try { File.WriteAllBytes(fullOutputPath, originalOutputBytes); } catch { }
                }
            }
        }

        private static bool HasCustomAttribute(IHasCustomAttribute target, string fullName)
        {
            if (target == null || !target.HasCustomAttributes)
            {
                return false;
            }

            foreach (CustomAttribute ca in target.CustomAttributes)
            {
                if (ca?.AttributeType != null && string.Equals(ca.AttributeType.FullName, fullName, StringComparison.Ordinal))
                {
                    return true;
                }
            }

            return false;
        }

        private static TypeSig StripModifiers(TypeSig sig)
        {
            while (sig is ModifierSig || sig is PinnedSig)
            {
                sig = sig.Next;
            }
            return sig;
        }

        private static bool IsByRefLikeTypeDef(TypeDef td)
        {
            if (td == null || !td.IsValueType)
            {
                return false;
            }

            return HasCustomAttribute(td, "System.Runtime.CompilerServices.IsByRefLikeAttribute")
                || HasCustomAttribute(td, "System.Runtime.CompilerServices.ObsoleteAttribute") && td.FullName == "System.TypedReference"
                || td.FullName == "System.TypedReference"
                || td.FullName == "System.ArgIterator"
                || td.FullName == "System.RuntimeArgumentHandle";
        }

        private static bool IsUnsupportedProxyTypeSig(TypeSig sig)
        {
            sig = StripModifiers(sig);
            if (sig == null)
            {
                return true;
            }

            if (sig is PtrSig || sig is FnPtrSig || sig is GenericSig)
            {
                return true;
            }

            if (sig is ByRefSig || sig is ArraySigBase)
            {
                return IsUnsupportedProxyTypeSig(sig.Next);
            }

            if (sig is GenericInstSig gi)
            {
                if (IsUnsupportedProxyTypeSig(gi.GenericType))
                {
                    return true;
                }

                for (int i = 0; i < gi.GenericArguments.Count; i++)
                {
                    if (IsUnsupportedProxyTypeSig(gi.GenericArguments[i]))
                    {
                        return true;
                    }
                }

                return false;
            }

            if (sig.ElementType == ElementType.TypedByRef)
            {
                return true;
            }

            TypeDef td = sig.TryGetTypeDefOrRef()?.ResolveTypeDef();
            if (td != null && IsByRefLikeTypeDef(td))
            {
                return true;
            }

            return false;
        }

        private static bool IsTypeDefPubliclyAccessible(TypeDef td, HashSet<string> accessibleAssemblies)
        {
            if (td == null)
            {
                return false;
            }

            string asmName = td.DefinitionAssembly?.Name.String;
            if (!IsPlayerAssemblyNameAccessible(asmName, accessibleAssemblies))
            {
                return false;
            }

            if (td.IsNested)
            {
                return td.IsNestedPublic && IsTypeDefPubliclyAccessible(td.DeclaringType, accessibleAssemblies);
            }

            return td.IsPublic;
        }

        private static bool IsPubliclyAccessibleSig(TypeSig sig, HashSet<string> accessibleAssemblies)
        {
            sig = StripModifiers(sig);
            if (sig == null)
            {
                return false;
            }

            switch (sig.ElementType)
            {
                case ElementType.Void:
                case ElementType.Boolean:
                case ElementType.Char:
                case ElementType.I1:
                case ElementType.U1:
                case ElementType.I2:
                case ElementType.U2:
                case ElementType.I4:
                case ElementType.U4:
                case ElementType.I8:
                case ElementType.U8:
                case ElementType.R4:
                case ElementType.R8:
                case ElementType.String:
                case ElementType.Object:
                case ElementType.I:
                case ElementType.U:
                    return true;
            }

            if (sig is ByRefSig || sig is ArraySigBase || sig is PtrSig)
            {
                return IsPubliclyAccessibleSig(sig.Next, accessibleAssemblies);
            }

            if (sig is GenericInstSig gi)
            {
                if (!IsPubliclyAccessibleSig(gi.GenericType, accessibleAssemblies))
                {
                    return false;
                }

                for (int i = 0; i < gi.GenericArguments.Count; i++)
                {
                    if (!IsPubliclyAccessibleSig(gi.GenericArguments[i], accessibleAssemblies))
                    {
                        return false;
                    }
                }

                return true;
            }

            TypeDef td = sig.TryGetTypeDefOrRef()?.ResolveTypeDef();
            return td != null && IsTypeDefPubliclyAccessible(td, accessibleAssemblies);
        }

        private static TypeSig ResolveSystemTypeToPlayerSig(Type t, PlayerMetadataContext ctx, HashSet<string> accessibleAssemblies)
        {
            if (t == null || t.IsGenericParameter || t.IsPointer || t.IsByRef || t.IsByRefLike)
            {
                return null;
            }

            if (t.IsArray)
            {
                TypeSig elem = ResolveSystemTypeToPlayerSig(t.GetElementType(), ctx, accessibleAssemblies);
                if (elem == null)
                {
                    return null;
                }

                int rank = t.GetArrayRank();
                return rank == 1 && t == t.GetElementType().MakeArrayType()
                    ? (TypeSig)new SZArraySig(elem)
                    : new ArraySig(elem, (uint)rank);
            }

            if (t.IsGenericType && !t.IsGenericTypeDefinition)
            {
                TypeSig defSig = ResolveSystemTypeToPlayerSig(t.GetGenericTypeDefinition(), ctx, accessibleAssemblies);
                if (!(defSig is ClassOrValueTypeSig cvDef))
                {
                    return null;
                }

                Type[] args = t.GetGenericArguments();
                var argSigs = new List<TypeSig>(args.Length);
                for (int i = 0; i < args.Length; i++)
                {
                    TypeSig aSig = ResolveSystemTypeToPlayerSig(args[i], ctx, accessibleAssemblies);
                    if (aSig == null)
                    {
                        return null;
                    }

                    argSigs.Add(aSig);
                }

                return new GenericInstSig(cvDef, argSigs);
            }

            string asmName = t.Assembly?.GetName().Name;
            if (!IsPlayerAssemblyNameAccessible(asmName, accessibleAssemblies))
            {
                return null;
            }

            TypeDef FindInModuleOrExports(ModuleDefMD m, string fullName)
            {
                if (m == null || string.IsNullOrEmpty(fullName))
                {
                    return null;
                }

                TypeDef direct = m.FindReflection(fullName);
                if (direct != null)
                {
                    return direct;
                }

                if (m.HasExportedTypes)
                {
                    string dnName = fullName.Replace('+', '/');
                    for (int ei = 0; ei < m.ExportedTypes.Count; ei++)
                    {
                        ExportedType et = m.ExportedTypes[ei];
                        if (string.Equals(et.FullName, dnName, StringComparison.Ordinal))
                        {
                            return et.Resolve();
                        }
                    }
                }

                return null;
            }

            ModuleDefMD anyMod = ctx.ModulesByAssemblyName.Values.FirstOrDefault();
            if (anyMod != null)
            {
                ICorLibTypes cl = anyMod.CorLibTypes;
                if (t == typeof(void)) return cl.Void;
                if (t == typeof(bool)) return cl.Boolean;
                if (t == typeof(byte)) return cl.Byte;
                if (t == typeof(sbyte)) return cl.SByte;
                if (t == typeof(short)) return cl.Int16;
                if (t == typeof(ushort)) return cl.UInt16;
                if (t == typeof(int)) return cl.Int32;
                if (t == typeof(uint)) return cl.UInt32;
                if (t == typeof(long)) return cl.Int64;
                if (t == typeof(ulong)) return cl.UInt64;
                if (t == typeof(float)) return cl.Single;
                if (t == typeof(double)) return cl.Double;
                if (t == typeof(char)) return cl.Char;
                if (t == typeof(string)) return cl.String;
                if (t == typeof(object)) return cl.Object;
            }

            ModuleDefMD mod = ctx.TryGetModule(asmName);
            TypeDef td = FindInModuleOrExports(mod, t.FullName);
            if (td != null)
            {
                return td.ToTypeSig();
            }

            if (IsStandardRuntimeAssemblyName(asmName))
            {
                // Standard types in netstandard/System.* may forward to mscorlib or another runtime DLL.
                foreach (KeyValuePair<string, string> kv in ctx.DllPathsByAssemblyName)
                {
                    if (!IsStandardRuntimeAssemblyName(kv.Key))
                    {
                        continue;
                    }

                    ModuleDefMD stdMod = ctx.TryGetModule(kv.Key);
                    TypeDef foundStd = FindInModuleOrExports(stdMod, t.FullName);
                    if (foundStd != null)
                    {
                        return foundStd.ToTypeSig();
                    }
                }
            }

            return null;
        }

        private static TypeDef ResolveInterfaceDefinition(TypeSig sig)
        {
            // A constructed interface carries its definition and its substituted arguments separately.
            TypeSig definition = sig is GenericInstSig instance ? instance.GenericType : sig;
            return definition?.TryGetTypeDefOrRef()?.ResolveTypeDef();
        }

        private static List<(TypeSig Sig, TypeDef Def, IList<TypeSig> GenArgs)> GetInterfaceHierarchyMetadata(TypeSig rootSig)
        {
            var result = new List<(TypeSig, TypeDef, IList<TypeSig>)>();
            var visited = new HashSet<string>(StringComparer.Ordinal);

            void Visit(TypeSig sig)
            {
                sig = StripModifiers(sig);
                if (sig == null)
                {
                    return;
                }

                TypeDef td = ResolveInterfaceDefinition(sig);
                if (td == null || !td.IsInterface)
                {
                    return;
                }

                string key = FormatTypeSig(sig);
                if (!visited.Add(key))
                {
                    return;
                }

                IList<TypeSig> ga = sig is GenericInstSig gi ? gi.GenericArguments : null;
                result.Add((sig, td, ga));

                if (td.HasInterfaces)
                {
                    for (int i = 0; i < td.Interfaces.Count; i++)
                    {
                        TypeSig baseSig = td.Interfaces[i].Interface.ToTypeSig();
                        if (ga != null)
                        {
                            baseSig = ResolveInContext(baseSig, ga);
                        }
                        Visit(baseSig);
                    }
                }
            }

            Visit(rootSig);
            return result;
        }

        private static TypeSig ResolveInContext(TypeSig sig, IList<TypeSig> typeArgs)
        {
            if (sig == null || typeArgs == null || typeArgs.Count == 0)
            {
                return sig;
            }

            switch (sig)
            {
                case GenericVar gv:
                    return gv.Number < (uint)typeArgs.Count ? typeArgs[(int)gv.Number] : sig;
                case ByRefSig br:
                    return new ByRefSig(ResolveInContext(br.Next, typeArgs));
                case SZArraySig sz:
                    return new SZArraySig(ResolveInContext(sz.Next, typeArgs));
                case ArraySig arr:
                    return new ArraySig(ResolveInContext(arr.Next, typeArgs), arr.Rank, arr.Sizes, arr.LowerBounds);
                case PtrSig ptr:
                    return new PtrSig(ResolveInContext(ptr.Next, typeArgs));
                case PinnedSig pin:
                    return new PinnedSig(ResolveInContext(pin.Next, typeArgs));
                case CModReqdSig req:
                    return new CModReqdSig(req.Modifier, ResolveInContext(req.Next, typeArgs));
                case CModOptSig opt:
                    return new CModOptSig(opt.Modifier, ResolveInContext(opt.Next, typeArgs));
                case GenericInstSig gi:
                {
                    var newArgs = new List<TypeSig>(gi.GenericArguments.Count);
                    for (int i = 0; i < gi.GenericArguments.Count; i++)
                    {
                        newArgs.Add(ResolveInContext(gi.GenericArguments[i], typeArgs));
                    }
                    return new GenericInstSig(gi.GenericType, newArgs);
                }
                default:
                    return sig;
            }
        }

        private static bool CanGenerateProxyMetadata(TypeSig ifaceSig, HashSet<string> accessibleAssemblies)
        {
            ifaceSig = StripModifiers(ifaceSig);
            if (ifaceSig == null || IsUnsupportedProxyTypeSig(ifaceSig))
            {
                return false;
            }

            TypeDef rootDef = ResolveInterfaceDefinition(ifaceSig);
            if (rootDef == null || !rootDef.IsInterface)
            {
                return false;
            }

            if (rootDef.HasGenericParameters && !(ifaceSig is GenericInstSig))
            {
                return false;
            }

            if (ifaceSig.ContainsGenericParameter)
            {
                return false;
            }

            if (!IsPubliclyAccessibleSig(ifaceSig, accessibleAssemblies))
            {
                return false;
            }

            List<(TypeSig Sig, TypeDef Def, IList<TypeSig> GenArgs)> hierarchy = GetInterfaceHierarchyMetadata(ifaceSig);
            if (hierarchy.Count == 0)
            {
                return false;
            }

            for (int h = 0; h < hierarchy.Count; h++)
            {
                var cur = hierarchy[h];
                if (!IsPubliclyAccessibleSig(cur.Sig, accessibleAssemblies) || IsUnsupportedProxyTypeSig(cur.Sig))
                {
                    return false;
                }

                // Ensure all base interfaces actually resolved (if any failed to resolve, abort).
                if (cur.Def.HasInterfaces)
                {
                    for (int bi = 0; bi < cur.Def.Interfaces.Count; bi++)
                    {
                        TypeSig baseSig = ResolveInContext(cur.Def.Interfaces[bi].Interface.ToTypeSig(), cur.GenArgs);
                        if (ResolveInterfaceDefinition(baseSig) == null)
                        {
                            return false;
                        }
                    }
                }

                foreach (PropertyDef prop in cur.Def.Properties)
                {
                    MethodDef getter = prop.GetMethod;
                    MethodDef setter = prop.SetMethod;
                    bool hasPublicGet = getter != null && getter.IsPublic && !getter.IsStatic;
                    bool hasPublicSet = setter != null && setter.IsPublic && !setter.IsStatic;
                    if (!hasPublicGet && !hasPublicSet)
                    {
                        continue;
                    }

                    if (prop.PropertySig == null || prop.PropertySig.Params.Count > 1)
                    {
                        return false;
                    }

                    TypeSig propType = ResolveInContext(prop.PropertySig.RetType, cur.GenArgs);
                    if (!IsPubliclyAccessibleSig(propType, accessibleAssemblies) || IsUnsupportedProxyTypeSig(propType))
                    {
                        return false;
                    }

                    if (prop.PropertySig.Params.Count == 1)
                    {
                        TypeSig keyType = ResolveInContext(prop.PropertySig.Params[0], cur.GenArgs);
                        if (!IsPubliclyAccessibleSig(keyType, accessibleAssemblies) || IsUnsupportedProxyTypeSig(keyType))
                        {
                            return false;
                        }
                    }
                }

                foreach (EventDef ev in cur.Def.Events)
                {
                    MethodDef addM = ev.AddMethod;
                    MethodDef remM = ev.RemoveMethod;
                    bool hasPublicAdd = addM != null && addM.IsPublic && !addM.IsStatic;
                    bool hasPublicRem = remM != null && remM.IsPublic && !remM.IsStatic;
                    if (!hasPublicAdd && !hasPublicRem)
                    {
                        continue;
                    }

                    TypeSig handlerSig = ResolveInContext(ev.EventType?.ToTypeSig(), cur.GenArgs);
                    if (!IsPubliclyAccessibleSig(handlerSig, accessibleAssemblies) || IsUnsupportedProxyTypeSig(handlerSig))
                    {
                        return false;
                    }
                }

                foreach (MethodDef m in cur.Def.Methods)
                {
                    if (m.IsStatic)
                    {
                        continue;
                    }

                    if (!m.IsPublic)
                    {
                        // A non-public abstract interface member (C# 8+ internal/protected abstract) cannot be implemented by the generated proxy.
                        if (m.IsAbstract)
                        {
                            return false;
                        }

                        continue;
                    }

                    if (m.HasGenericParameters || m.MethodSig == null)
                    {
                        return false;
                    }

                    TypeSig retSig = ResolveInContext(m.ReturnType, cur.GenArgs);
                    TypeSig retStripped = StripModifiers(retSig);
                    if (retStripped == null || retStripped.IsByRef || !IsPubliclyAccessibleSig(retSig, accessibleAssemblies) || IsUnsupportedProxyTypeSig(retSig))
                    {
                        return false;
                    }

                    for (int pi = 0; pi < m.MethodSig.Params.Count; pi++)
                    {
                        TypeSig pSig = ResolveInContext(m.MethodSig.Params[pi], cur.GenArgs);
                        if (!IsPubliclyAccessibleSig(pSig, accessibleAssemblies) || IsUnsupportedProxyTypeSig(pSig))
                        {
                            return false;
                        }
                    }
                }
            }

            return true;
        }

        private static List<TypeSig> CollectPlayerInterfacesFromMetadata(
            PlayerMetadataContext playerMeta,
            HashSet<string> scanAssemblies,
            HashSet<string> accessibleAssemblies)
        {
            var foundByKey = new Dictionary<string, TypeSig>(StringComparer.Ordinal);

            void TryAdd(TypeSig sig)
            {
                if (sig == null || !CanGenerateProxyMetadata(sig, accessibleAssemblies))
                {
                    return;
                }

                string key = FormatTypeSig(sig);
                if (!foundByKey.ContainsKey(key))
                {
                    foundByKey[key] = sig;
                }
            }

            // 1. Scan all reachable Player script assemblies & Player precompiled plugin DLLs for [CSharpCallLua] interfaces.
            foreach (string asmName in scanAssemblies)
            {
                ModuleDefMD mod = playerMeta.TryGetModule(asmName);
                if (mod == null)
                {
                    continue;
                }

                foreach (TypeDef td in mod.GetTypes())
                {
                    if (td == null || !td.IsInterface || td.HasGenericParameters)
                    {
                        continue;
                    }

                    if (HasCustomAttribute(td, "XLua.CSharpCallLuaAttribute"))
                    {
                        TryAdd(td.ToTypeSig());
                    }
                }
            }

            // 2. Scan ALL non-framework loaded Editor AppDomain assemblies (including Editor assemblies!)
            // for static [CSharpCallLua] List<Type> / IEnumerable<Type> config lists, then resolve each listed
            // interface against the Player metadata context.
            Type attrType = typeof(XLua.CSharpCallLuaAttribute);
            foreach (Assembly asm in AppDomain.CurrentDomain.GetAssemblies())
            {
                if (ShouldSkipFrameworkAssembly(asm))
                {
                    continue;
                }

                foreach (Type listed in CollectStaticConfigInterfacesFromAssembly(asm, attrType))
                {
                    TypeSig playerSig = ResolveSystemTypeToPlayerSig(listed, playerMeta, accessibleAssemblies);
                    TryAdd(playerSig);
                }
            }

            return foundByKey
                .OrderBy(kv => kv.Key, StringComparer.Ordinal)
                .Select(kv => kv.Value)
                .ToList();
        }

        private static IEnumerable<Type> CollectStaticConfigInterfacesFromAssembly(Assembly asm, Type attrType)
        {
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
                yield break;
            }

            if (types == null)
            {
                yield break;
            }

            const BindingFlags staticFlags = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static | BindingFlags.DeclaredOnly;

            for (int i = 0; i < types.Length; i++)
            {
                Type t = types[i];
                if (t == null || t.IsGenericTypeDefinition)
                {
                    continue;
                }

                FieldInfo[] fields;
                try { fields = t.GetFields(staticFlags); } catch { fields = Array.Empty<FieldInfo>(); }
                for (int fi = 0; fi < fields.Length; fi++)
                {
                    FieldInfo f = fields[fi];
                    if (!f.IsDefined(attrType, inherit: false))
                    {
                        continue;
                    }

                    object val;
                    try { val = f.GetValue(null); } catch { continue; }
                    if (val is IEnumerable enumerable && !(val is string))
                    {
                        foreach (object item in enumerable)
                        {
                            if (item is Type iface && iface.IsInterface)
                            {
                                yield return iface;
                            }
                        }
                    }
                }

                PropertyInfo[] props;
                try { props = t.GetProperties(staticFlags); } catch { props = Array.Empty<PropertyInfo>(); }
                for (int pi = 0; pi < props.Length; pi++)
                {
                    PropertyInfo p = props[pi];
                    if (!p.CanRead || p.GetIndexParameters().Length != 0 || !p.IsDefined(attrType, inherit: false))
                    {
                        continue;
                    }

                    object val;
                    try { val = p.GetValue(null, null); } catch { continue; }
                    if (val is IEnumerable enumerable && !(val is string))
                    {
                        foreach (object item in enumerable)
                        {
                            if (item is Type iface && iface.IsInterface)
                            {
                                yield return iface;
                            }
                        }
                    }
                }
            }
        }

        private static string FormatEscapedNamespace(string ns)
        {
            if (string.IsNullOrEmpty(ns))
            {
                return string.Empty;
            }

            string[] parts = ns.Split('.');
            var sb = new StringBuilder(ns.Length + 8);
            for (int i = 0; i < parts.Length; i++)
            {
                if (i > 0)
                {
                    sb.Append('.');
                }
                sb.Append(EscapeIdentifier(parts[i], 0));
            }
            return sb.ToString();
        }

        private static string FormatTypeSig(TypeSig sig)
        {
            sig = StripModifiers(sig);
            if (sig == null)
            {
                return "object";
            }

            switch (sig.ElementType)
            {
                case ElementType.Void: return "void";
                case ElementType.Boolean: return "bool";
                case ElementType.U1: return "byte";
                case ElementType.I1: return "sbyte";
                case ElementType.I2: return "short";
                case ElementType.U2: return "ushort";
                case ElementType.I4: return "int";
                case ElementType.U4: return "uint";
                case ElementType.I8: return "long";
                case ElementType.U8: return "ulong";
                case ElementType.R4: return "float";
                case ElementType.R8: return "double";
                case ElementType.Char: return "char";
                case ElementType.String: return "string";
                case ElementType.Object: return "object";
            }

            if (sig is ByRefSig byRef)
            {
                return FormatTypeSig(byRef.Next);
            }

            if (sig is ArraySigBase)
            {
                var ranks = new List<int>();
                TypeSig cur = sig;
                while (cur is ArraySigBase arr)
                {
                    ranks.Add(arr is SZArraySig ? 1 : (int)((ArraySig)arr).Rank);
                    cur = StripModifiers(arr.Next);
                }

                var sb = new StringBuilder(FormatTypeSig(cur));
                for (int i = 0; i < ranks.Count; i++)
                {
                    sb.Append('[');
                    if (ranks[i] > 1)
                    {
                        sb.Append(',', ranks[i] - 1);
                    }
                    sb.Append(']');
                }

                return sb.ToString();
            }

            IList<TypeSig> allArgs = null;
            TypeSig baseSig = sig;
            if (sig is GenericInstSig gi)
            {
                allArgs = gi.GenericArguments;
                baseSig = gi.GenericType;
            }

            TypeDef td = baseSig.TryGetTypeDefOrRef()?.ResolveTypeDef();
            if (td != null)
            {
                if (td.FullName == "System.Decimal")
                {
                    return "decimal";
                }

                var chain = new List<TypeDef>();
                for (TypeDef cur = td; cur != null; cur = cur.DeclaringType)
                {
                    chain.Add(cur);
                }
                chain.Reverse();

                int argOffset = 0;
                var fullSb = new StringBuilder();
                for (int i = 0; i < chain.Count; i++)
                {
                    TypeDef seg = chain[i];
                    if (i == 0)
                    {
                        fullSb.Append("global::");
                        string ns = seg.Namespace.String;
                        if (!string.IsNullOrEmpty(ns))
                        {
                            fullSb.Append(FormatEscapedNamespace(ns));
                            fullSb.Append('.');
                        }
                    }
                    else
                    {
                        fullSb.Append('.');
                    }

                    string segName = seg.Name.String;
                    int ownArity = 0;
                    int tick = segName.IndexOf('`');
                    if (tick >= 0)
                    {
                        int.TryParse(segName.Substring(tick + 1), out ownArity);
                        segName = segName.Substring(0, tick);
                    }

                    fullSb.Append(EscapeIdentifier(segName, 0));
                    if (ownArity > 0 && allArgs != null && argOffset + ownArity <= allArgs.Count)
                    {
                        fullSb.Append('<');
                        for (int a = 0; a < ownArity; a++)
                        {
                            if (a > 0)
                            {
                                fullSb.Append(", ");
                            }
                            fullSb.Append(FormatTypeSig(allArgs[argOffset + a]));
                        }
                        fullSb.Append('>');
                        argOffset += ownArity;
                    }
                }

                return fullSb.ToString();
            }

            return "global::" + sig.FullName.Replace('/', '.');
        }

        private static string GetRuntimeFullNameMetadata(TypeSig sig)
        {
            sig = StripModifiers(sig);
            if (sig is GenericInstSig gi)
            {
                TypeDef td = gi.GenericType.TryGetTypeDefOrRef()?.ResolveTypeDef();
                return td != null ? td.ReflectionFullName : sig.FullName.Replace('/', '+');
            }

            TypeDef def = sig?.TryGetTypeDefOrRef()?.ResolveTypeDef();
            return def != null ? def.ReflectionFullName : (sig?.FullName?.Replace('/', '+') ?? string.Empty);
        }

        private static bool IsSubclassOfFullName(TypeDef td, string baseFullName)
        {
            for (TypeDef cur = td; cur != null; cur = cur.BaseType?.ResolveTypeDef())
            {
                if (cur.FullName == baseFullName)
                {
                    return true;
                }
            }
            return false;
        }

        private static bool IsPrimitiveOrBuiltinScalarSig(TypeSig sig)
        {
            sig = StripModifiers(sig);
            if (sig == null)
            {
                return false;
            }

            switch (sig.ElementType)
            {
                case ElementType.Boolean:
                case ElementType.Char:
                case ElementType.I1:
                case ElementType.U1:
                case ElementType.I2:
                case ElementType.U2:
                case ElementType.I4:
                case ElementType.U4:
                case ElementType.I8:
                case ElementType.U8:
                case ElementType.R4:
                case ElementType.R8:
                case ElementType.I:
                case ElementType.U:
                    return true;
            }

            return false;
        }

        private static bool IsNullableSig(TypeSig sig, out TypeSig underlying)
        {
            sig = StripModifiers(sig);
            if (sig is GenericInstSig gi && gi.GenericArguments.Count == 1)
            {
                TypeDef td = gi.GenericType?.TryGetTypeDefOrRef()?.ResolveTypeDef();
                if (td != null && td.FullName == "System.Nullable`1")
                {
                    underlying = gi.GenericArguments[0];
                    return true;
                }
            }

            underlying = null;
            return false;
        }

        private static bool IsByteArraySig(TypeSig sig)
        {
            sig = StripModifiers(sig);
            return sig is SZArraySig arr && StripModifiers(arr.Next)?.ElementType == ElementType.U1;
        }

        private static bool IsDecimalSig(TypeSig sig)
        {
            sig = StripModifiers(sig);
            TypeDef td = sig?.TryGetTypeDefOrRef()?.ResolveTypeDef();
            return td != null && td.FullName == "System.Decimal";
        }

        private static ITypeDefOrRef TryGetDefinitionRef(TypeSig sig)
        {
            sig = StripModifiers(sig);
            TypeSig defSig = sig is GenericInstSig gi ? gi.GenericType : sig;
            return defSig?.TryGetTypeDefOrRef();
        }

        private static bool IsCollectionSig(TypeSig sig)
        {
            ITypeDefOrRef tdr = TryGetDefinitionRef(sig);
            if (tdr == null)
            {
                return false;
            }

            string rootFn = tdr.FullName;
            if (rootFn == "System.Collections.Generic.List`1" || rootFn == "System.Collections.Generic.Dictionary`2")
            {
                return true;
            }

            TypeDef td = tdr.ResolveTypeDef();
            if (td == null || td.IsInterface || td.IsAbstract)
            {
                return false;
            }

            bool hasDict = false;
            bool hasGenDict = false;
            bool hasList = false;
            bool hasGenList = false;
            var visitedTypes = new HashSet<TypeDef>();
            for (TypeDef walk = td; walk != null && walk.FullName != "System.Object" && visitedTypes.Add(walk); )
            {
                if (walk.FullName == "System.Collections.Generic.List`1" || walk.FullName == "System.Collections.Generic.Dictionary`2")
                {
                    return true;
                }

                if (walk.HasInterfaces)
                {
                    for (int i = 0; i < walk.Interfaces.Count; i++)
                    {
                        ITypeDefOrRef ifaceRef = TryGetDefinitionRef(walk.Interfaces[i].Interface?.ToTypeSig());
                        if (ifaceRef == null) continue;
                        string fn = ifaceRef.FullName;
                        if (fn == "System.Collections.IDictionary") hasDict = true;
                        else if (fn == "System.Collections.Generic.IDictionary`2") hasGenDict = true;
                        else if (fn == "System.Collections.IList") hasList = true;
                        else if (fn == "System.Collections.Generic.IList`1") hasGenList = true;
                    }
                }

                ITypeDefOrRef baseRef = TryGetDefinitionRef(walk.BaseType?.ToTypeSig());
                if (baseRef == null)
                {
                    break;
                }

                string baseFn = baseRef.FullName;
                if (baseFn == "System.Collections.Generic.List`1" || baseFn == "System.Collections.Generic.Dictionary`2")
                {
                    return true;
                }

                walk = baseRef.ResolveTypeDef();
            }

            return (hasDict && hasGenDict) || (hasList && hasGenList);
        }

        private static bool HasIneligibleNestedReturnMemberMetadata(TypeSig sig, HashSet<string> visited)
        {
            sig = StripModifiers(sig);
            if (sig == null || IsPrimitiveOrBuiltinScalarSig(sig) || sig.ElementType == ElementType.String
                || sig.ElementType == ElementType.Object || IsDecimalSig(sig))
            {
                return false;
            }

            if (IsNullableSig(sig, out TypeSig underlying))
            {
                return IsIneligibleCachedReturnTypeMetadata(underlying, visited);
            }

            if (sig is ArraySigBase arr)
            {
                return IsIneligibleCachedReturnTypeMetadata(arr.Next, visited);
            }

            TypeDef td = TryGetDefinitionRef(sig)?.ResolveTypeDef();
            if (td == null || td.IsEnum || IsSubclassOfFullName(td, "XLua.LuaBase") || IsSubclassOfFullName(td, "System.Delegate"))
            {
                return false;
            }

            string key = FormatTypeSig(sig);
            if (!visited.Add(key))
            {
                return false;
            }

            TypeSig curSig = sig;
            for (TypeDef cur = td; cur != null && cur.FullName != "System.Object" && cur.FullName != "System.ValueType"; )
            {
                IList<TypeSig> curGa = curSig is GenericInstSig cgi ? cgi.GenericArguments : null;
                foreach (FieldDef f in cur.Fields)
                {
                    if (!f.IsPublic || f.IsStatic)
                    {
                        continue;
                    }

                    TypeSig fSig = ResolveInContext(f.FieldType, curGa);
                    if (IsIneligibleCachedReturnTypeMetadata(fSig, visited))
                    {
                        return true;
                    }
                }

                foreach (PropertyDef p in cur.Properties)
                {
                    if (p.SetMethod == null || !p.SetMethod.IsPublic || p.SetMethod.IsStatic || p.PropertySig == null)
                    {
                        continue;
                    }

                    TypeSig pSig = ResolveInContext(p.PropertySig.RetType, curGa);
                    if (IsIneligibleCachedReturnTypeMetadata(pSig, visited))
                    {
                        return true;
                    }
                }

                if (cur.BaseType == null)
                {
                    break;
                }

                curSig = ResolveInContext(cur.BaseType.ToTypeSig(), curGa);
                cur = TryGetDefinitionRef(curSig)?.ResolveTypeDef();
            }

            return false;
        }

        private static bool IsIneligibleCachedReturnTypeMetadata(TypeSig sig, HashSet<string> visited)
        {
            sig = StripModifiers(sig);
            if (sig == null || sig.ElementType == ElementType.Void)
            {
                return false;
            }

            if (sig.ElementType == ElementType.Object || sig.ElementType == ElementType.I
                || IsByteArraySig(sig) || IsDecimalSig(sig) || IsNullableSig(sig, out _))
            {
                return true;
            }

            if (IsCollectionSig(sig))
            {
                return true;
            }

            if (sig is ArraySigBase arr)
            {
                return IsIneligibleCachedReturnTypeMetadata(arr.Next, visited);
            }

            if (IsPrimitiveOrBuiltinScalarSig(sig) || sig.ElementType == ElementType.String)
            {
                return false;
            }

            TypeDef td = TryGetDefinitionRef(sig)?.ResolveTypeDef();
            if (td == null)
            {
                return true;
            }

            if (td.IsInterface || td.IsAbstract)
            {
                return true;
            }

            if (td.IsEnum || IsSubclassOfFullName(td, "XLua.LuaBase") || IsSubclassOfFullName(td, "System.Delegate"))
            {
                return false;
            }

            if (!td.IsValueType)
            {
                bool hasPublicParamlessCtor = false;
                foreach (MethodDef m in td.Methods)
                {
                    if (m.IsInstanceConstructor && m.IsPublic && m.MethodSig != null && m.MethodSig.Params.Count == 0)
                    {
                        hasPublicParamlessCtor = true;
                        break;
                    }
                }

                if (!hasPublicParamlessCtor)
                {
                    return true;
                }
            }

            return HasIneligibleNestedReturnMemberMetadata(sig, visited);
        }

        private static bool CanUseCachedDelegateMetadata(MethodDef method, IList<TypeSig> ga)
        {
            if (method.HasGenericParameters || method.MethodSig == null || method.MethodSig.Params.Count > 15)
            {
                return false;
            }

            TypeSig ret = StripModifiers(ResolveInContext(method.ReturnType, ga));
            if (ret == null || ret.IsByRef || IsUnsupportedProxyTypeSig(ret))
            {
                return false;
            }

            if (ret.ElementType != ElementType.Void && IsIneligibleCachedReturnTypeMetadata(ret, new HashSet<string>(StringComparer.Ordinal)))
            {
                return false;
            }

            for (int i = 0; i < method.MethodSig.Params.Count; i++)
            {
                TypeSig pt = StripModifiers(ResolveInContext(method.MethodSig.Params[i], ga));
                if (pt == null || pt.IsByRef || IsUnsupportedProxyTypeSig(pt)
                    || IsByteArraySig(pt) || pt.ElementType == ElementType.Object || pt.ElementType == ElementType.I
                    || IsDecimalSig(pt) || IsNullableSig(pt, out _))
                {
                    return false;
                }
            }

            return true;
        }

        private static ParamDef FindParamDef(MethodDef method, int zeroBasedParamIndex)
        {
            if (method == null || !method.HasParamDefs)
            {
                return null;
            }

            ushort seq = (ushort)(zeroBasedParamIndex + 1);
            for (int i = 0; i < method.ParamDefs.Count; i++)
            {
                if (method.ParamDefs[i].Sequence == seq)
                {
                    return method.ParamDefs[i];
                }
            }

            return null;
        }

        private static bool HasIsExternalInitModReq(TypeSig sig)
        {
            while (sig is ModifierSig mod)
            {
                if (mod is CModReqdSig req && req.Modifier?.FullName == "System.Runtime.CompilerServices.IsExternalInit")
                {
                    return true;
                }
                sig = mod.Next;
            }
            return false;
        }

        private static bool IsReadOnlyInParamMetadata(TypeSig paramSig, ParamDef paramDef)
        {
            TypeSig stripped = StripModifiers(paramSig);
            if (stripped == null || !stripped.IsByRef)
            {
                return false;
            }

            if (paramDef != null && paramDef.IsIn && !paramDef.IsOut
                && HasCustomAttribute(paramDef, "System.Runtime.CompilerServices.IsReadOnlyAttribute"))
            {
                return true;
            }

            // Also detect C# 'in' via modreq(System.Runtime.InteropServices.InAttribute).
            TypeSig cur = paramSig;
            while (cur is ModifierSig mod)
            {
                if (mod is CModReqdSig req && req.Modifier?.FullName == "System.Runtime.InteropServices.InAttribute")
                {
                    return true;
                }
                cur = mod.Next;
            }

            return false;
        }

        private static string BuildSourceCodeFromMetadata(List<TypeSig> interfaces)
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
            sb.AppendLine("        [global::UnityEngine.RuntimeInitializeOnLoadMethod(global::UnityEngine.RuntimeInitializeLoadType.SubsystemRegistration)]");
            sb.AppendLine("        public static void RegisterAll()");
            sb.AppendLine("        {");
            sb.AppendLine("#if !UNITY_EDITOR");
            for (int i = 0; i < interfaces.Count; i++)
            {
                string ifaceType = FormatTypeSig(interfaces[i]);
                string proxyName = MakeSafeClassName(FormatTypeSig(interfaces[i]), i);
                sb.AppendLine($"            global::XLua.XLuaInterfaceProxyRegistry.Register(typeof({ifaceType}), table => new {proxyName}(table));");
            }
            sb.AppendLine("#endif");
            sb.AppendLine("        }");
            sb.AppendLine("    }");
            sb.AppendLine();
            sb.AppendLine("#if !UNITY_EDITOR");

            for (int i = 0; i < interfaces.Count; i++)
            {
                EmitProxyClassMetadata(sb, interfaces[i], MakeSafeClassName(FormatTypeSig(interfaces[i]), i));
            }

            sb.AppendLine("#endif");
            sb.AppendLine("}");
            return sb.ToString();
        }

        private static void EmitProxyClassMetadata(StringBuilder sb, TypeSig rootSig, string proxyName)
        {
            string rootTypeName = FormatTypeSig(rootSig);
            sb.AppendLine("    [global::UnityEngine.Scripting.Preserve]");
            sb.AppendLine($"    internal sealed class {proxyName} : global::XLua.XLuaAotInterfaceProxyBase, {rootTypeName}");
            sb.AppendLine("    {");
            sb.AppendLine($"        public {proxyName}(global::XLua.LuaTable table) : base(table) {{ }}");

            List<(TypeSig Sig, TypeDef Def, IList<TypeSig> GenArgs)> hierarchy = GetInterfaceHierarchyMetadata(rootSig);
            int methodCacheIndex = 0;
            for (int h = 0; h < hierarchy.Count; h++)
            {
                var cur = hierarchy[h];
                string ifaceName = FormatTypeSig(cur.Sig);
                string ifaceRuntimeName = GetRuntimeFullNameMetadata(cur.Sig);
                var accessorMethods = new HashSet<MethodDef>();

                foreach (PropertyDef prop in cur.Def.Properties)
                {
                    MethodDef getter = prop.GetMethod;
                    MethodDef setter = prop.SetMethod;
                    if (getter != null) accessorMethods.Add(getter);
                    if (setter != null) accessorMethods.Add(setter);

                    bool canRead = getter != null && getter.IsPublic && !getter.IsStatic;
                    bool canWrite = setter != null && setter.IsPublic && !setter.IsStatic;
                    if ((!canRead && !canWrite) || prop.PropertySig == null)
                    {
                        continue;
                    }

                    TypeSig propTypeSig = ResolveInContext(prop.PropertySig.RetType, cur.GenArgs);
                    string propType = FormatTypeSig(propTypeSig);
                    bool isInitOnly = canWrite && HasIsExternalInitModReq(setter.ReturnType);
                    string setterKeyword = isInitOnly ? "init" : "set";

                    if (prop.PropertySig.Params.Count == 0)
                    {
                        string propIdent = EscapeIdentifier(prop.Name.String, 0);
                        sb.AppendLine($"        {propType} {ifaceName}.{propIdent}");
                        sb.AppendLine("        {");
                        if (canRead)
                        {
                            sb.AppendLine($"            get => GetProp<{propType}>(\"{EscapeStringLiteral(prop.Name.String)}\");");
                        }
                        if (canWrite)
                        {
                            sb.AppendLine($"            {setterKeyword} => SetProp<{propType}>(\"{EscapeStringLiteral(prop.Name.String)}\", value);");
                        }
                        sb.AppendLine("        }");
                    }
                    else if (prop.PropertySig.Params.Count == 1)
                    {
                        TypeSig keySig = ResolveInContext(prop.PropertySig.Params[0], cur.GenArgs);
                        ParamDef keyParamDef = FindParamDef(getter ?? setter, 0);
                        string keyType = FormatTypeSig(keySig);
                        string keyMod = IsReadOnlyInParamMetadata(keySig, keyParamDef) ? "in " : string.Empty;
                        sb.AppendLine($"        {propType} {ifaceName}.this[{keyMod}{keyType} __zlua_key]");
                        sb.AppendLine("        {");
                        if (canRead)
                        {
                            sb.AppendLine($"            get => GetIndexer<{keyType}, {propType}>(__zlua_key);");
                        }
                        if (canWrite)
                        {
                            sb.AppendLine($"            {setterKeyword} => SetIndexer<{keyType}, {propType}>(__zlua_key, value);");
                        }
                        sb.AppendLine("        }");
                    }
                }

                foreach (EventDef ev in cur.Def.Events)
                {
                    if (ev.AddMethod != null) accessorMethods.Add(ev.AddMethod);
                    if (ev.RemoveMethod != null) accessorMethods.Add(ev.RemoveMethod);
                    MethodDef anyAccessor = ev.AddMethod ?? ev.RemoveMethod;
                    if (anyAccessor == null || !anyAccessor.IsPublic || anyAccessor.IsStatic)
                    {
                        continue;
                    }

                    TypeSig handlerSig = ResolveInContext(ev.EventType?.ToTypeSig(), cur.GenArgs);
                    string handlerType = FormatTypeSig(handlerSig);
                    string evIdent = EscapeIdentifier(ev.Name.String, 0);
                    sb.AppendLine($"        event {handlerType} {ifaceName}.{evIdent}");
                    sb.AppendLine("        {");
                    sb.AppendLine($"            add => AddEvent<{handlerType}>(\"{EscapeStringLiteral(ev.Name.String)}\", value);");
                    sb.AppendLine($"            remove => RemoveEvent<{handlerType}>(\"{EscapeStringLiteral(ev.Name.String)}\", value);");
                    sb.AppendLine("        }");
                }

                foreach (MethodDef method in cur.Def.Methods)
                {
                    if (!method.IsPublic || method.IsStatic || accessorMethods.Contains(method))
                    {
                        continue;
                    }

                    EmitMethodMetadata(sb, ifaceRuntimeName, ifaceName, method, cur.GenArgs, ref methodCacheIndex);
                }
            }

            sb.AppendLine("    }");
            sb.AppendLine();
        }

        private static void EmitMethodMetadata(
            StringBuilder sb,
            string ifaceRuntimeName,
            string ifaceName,
            MethodDef method,
            IList<TypeSig> ga,
            ref int methodCacheIndex)
        {
            TypeSig retSig = StripModifiers(ResolveInContext(method.ReturnType, ga));
            string retType = FormatTypeSig(retSig);
            bool isVoid = retSig.ElementType == ElementType.Void;
            int paramCount = method.MethodSig.Params.Count;
            string methodIdent = EscapeIdentifier(method.Name.String, 0);

            if (CanUseCachedDelegateMetadata(method, ga))
            {
                int slot = methodCacheIndex++;
                var sigPartsFast = new List<string>(paramCount);
                var callArgNames = new List<string>(paramCount + 1) { "this.UnderlyingTable" };
                var delegateTypeArgs = new List<string>(paramCount + 2) { "global::XLua.LuaTable" };

                for (int i = 0; i < paramCount; i++)
                {
                    string pName = "__zlua_p" + i;
                    string pType = FormatTypeSig(ResolveInContext(method.MethodSig.Params[i], ga));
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

                string escapedIface = EscapeStringLiteral(ifaceRuntimeName);
                string escapedMethod = EscapeStringLiteral(method.Name.String);
                string fallbackArgsExpr = $"new object[] {{ {string.Join(", ", callArgNames)} }}";
                string fallbackRetTypesExpr = isVoid ? "null" : $"new global::System.Type[] {{ typeof({retType}) }}";

                sb.AppendLine($"        private {delegateType} _d_{slot};");
                sb.AppendLine($"        private uint _v_{slot};");
                sb.AppendLine($"        private bool _u_{slot};");
                sb.AppendLine($"        {retType} {ifaceName}.{methodIdent}({string.Join(", ", sigPartsFast)})");
                sb.AppendLine("        {");
                sb.AppendLine($"            {delegateType} __zlua_d = base.TryGetCachedMethod(\"{escapedIface}\", \"{escapedMethod}\", ref this._d_{slot}, ref this._v_{slot}, ref this._u_{slot});");
                sb.AppendLine("            if (__zlua_d != null)");
                sb.AppendLine("            {");
                sb.AppendLine("                try");
                sb.AppendLine("                {");
                if (isVoid)
                {
                    sb.AppendLine($"                    __zlua_d({string.Join(", ", callArgNames)});");
                    sb.AppendLine("                    return;");
                }
                else
                {
                    sb.AppendLine($"                    return __zlua_d({string.Join(", ", callArgNames)});");
                }
                sb.AppendLine("                }");
                sb.AppendLine("                catch (global::ZLua.LuaScriptException __zlua_ex)");
                sb.AppendLine("                {");
                sb.AppendLine("                    throw global::XLua.XLuaAotInterfaceProxyBase.WrapLuaException(__zlua_ex);");
                sb.AppendLine("                }");
                sb.AppendLine("            }");
                if (isVoid)
                {
                    sb.AppendLine($"            base.CallMethod(\"{escapedIface}\", \"{escapedMethod}\", {fallbackArgsExpr}, null);");
                }
                else
                {
                    sb.AppendLine($"            object[] __zlua_res = base.CallMethod(\"{escapedIface}\", \"{escapedMethod}\", {fallbackArgsExpr}, {fallbackRetTypesExpr});");
                    sb.AppendLine($"            return global::XLua.XLuaAotInterfaceProxyBase.Coerce<{retType}>(__zlua_res, 0);");
                }
                sb.AppendLine("        }");
                return;
            }

            var sigParts = new List<string>(paramCount);
            var inArgNames = new List<string>(paramCount + 1) { "this.UnderlyingTable" };
            var retTypeExprs = new List<string>();
            var outParamInfos = new List<(string paramName, string elemTypeName, int resultIndex)>();

            if (!isVoid)
            {
                retTypeExprs.Add($"typeof({retType})");
            }

            for (int i = 0; i < paramCount; i++)
            {
                ParamDef pd = FindParamDef(method, i);
                string pName = "__zlua_p" + i;

                TypeSig rawParamSig = ResolveInContext(method.MethodSig.Params[i], ga);
                TypeSig strippedParamSig = StripModifiers(rawParamSig);
                bool isByRef = strippedParamSig != null && strippedParamSig.IsByRef;
                TypeSig elemSig = isByRef ? strippedParamSig.Next : strippedParamSig;
                string elemTypeName = FormatTypeSig(elemSig);

                if (isByRef && pd != null && pd.IsOut && !pd.IsIn)
                {
                    sigParts.Add($"out {elemTypeName} {pName}");
                    outParamInfos.Add((pName, elemTypeName, retTypeExprs.Count));
                    retTypeExprs.Add($"typeof({elemTypeName})");
                }
                else if (isByRef && IsReadOnlyInParamMetadata(rawParamSig, pd))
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

            sb.AppendLine($"        {retType} {ifaceName}.{methodIdent}({string.Join(", ", sigParts)})");
            sb.AppendLine("        {");
            string argsExpr = $"new object[] {{ {string.Join(", ", inArgNames)} }}";
            string retTypesExpr = retTypeExprs.Count > 0
                ? $"new global::System.Type[] {{ {string.Join(", ", retTypeExprs)} }}"
                : "null";
            sb.AppendLine($"            object[] __zlua_res = base.CallMethod(\"{EscapeStringLiteral(ifaceRuntimeName)}\", \"{EscapeStringLiteral(method.Name.String)}\", {argsExpr}, {retTypesExpr});");
            for (int oi = 0; oi < outParamInfos.Count; oi++)
            {
                var info = outParamInfos[oi];
                sb.AppendLine($"            {info.paramName} = global::XLua.XLuaAotInterfaceProxyBase.Coerce<{info.elemTypeName}>(__zlua_res, {info.resultIndex});");
            }
            if (!isVoid)
            {
                sb.AppendLine($"            return global::XLua.XLuaAotInterfaceProxyBase.Coerce<{retType}>(__zlua_res, 0);");
            }
            sb.AppendLine("        }");
        }

        // ======================== Reflection fallback (non-Unity / standalone tests) ========================

        private static bool IsPubliclyAccessible(Type t, HashSet<string> accessibleAssemblies = null)
        {
            if (t == null)
            {
                return false;
            }

            if (t.IsByRef || t.IsArray || t.IsPointer)
            {
                return IsPubliclyAccessible(t.GetElementType(), accessibleAssemblies);
            }

            if (t.IsGenericType && !t.IsGenericTypeDefinition)
            {
                if (!IsPubliclyAccessible(t.GetGenericTypeDefinition(), accessibleAssemblies))
                {
                    return false;
                }

                Type[] args = t.GetGenericArguments();
                for (int i = 0; i < args.Length; i++)
                {
                    if (!IsPubliclyAccessible(args[i], accessibleAssemblies))
                    {
                        return false;
                    }
                }

                return true;
            }

            if (!IsAssemblyAccessibleReflection(t.Assembly, accessibleAssemblies))
            {
                return false;
            }

            if (t.IsNested)
            {
                return t.IsNestedPublic && IsPubliclyAccessible(t.DeclaringType, accessibleAssemblies);
            }

            return t.IsPublic;
        }

        private static bool IsUnsupportedProxyType(Type t)
        {
            if (t == null)
            {
                return true;
            }

            if (t.IsPointer || t.IsByRefLike)
            {
                return true;
            }

            if (t.IsByRef || t.IsArray)
            {
                return IsUnsupportedProxyType(t.GetElementType());
            }

            if (t.IsGenericType && !t.IsGenericTypeDefinition)
            {
                Type[] args = t.GetGenericArguments();
                for (int i = 0; i < args.Length; i++)
                {
                    if (IsUnsupportedProxyType(args[i]))
                    {
                        return true;
                    }
                }
            }

            return false;
        }

        private static bool CanGenerateProxy(Type iface)
        {
            return CanGenerateProxy(iface, null);
        }

        private static bool CanGenerateProxy(Type iface, HashSet<string> accessibleAssemblies)
        {
            if (iface == null || !iface.IsInterface || iface.IsGenericTypeDefinition || iface.ContainsGenericParameters)
            {
                return false;
            }

            if (!IsPubliclyAccessible(iface, accessibleAssemblies) || IsUnsupportedProxyType(iface))
            {
                return false;
            }

            foreach (Type cur in GetInterfaceHierarchy(iface))
            {
                if (!IsPubliclyAccessible(cur, accessibleAssemblies) || IsUnsupportedProxyType(cur))
                {
                    return false;
                }

                foreach (PropertyInfo prop in cur.GetProperties(BindingFlags.Public | BindingFlags.Instance | BindingFlags.DeclaredOnly))
                {
                    if (prop.GetIndexParameters().Length > 1)
                    {
                        return false;
                    }

                    if (!IsPubliclyAccessible(prop.PropertyType, accessibleAssemblies) || IsUnsupportedProxyType(prop.PropertyType))
                    {
                        return false;
                    }
                }

                foreach (EventInfo ev in cur.GetEvents(BindingFlags.Public | BindingFlags.Instance | BindingFlags.DeclaredOnly))
                {
                    if (!IsPubliclyAccessible(ev.EventHandlerType, accessibleAssemblies) || IsUnsupportedProxyType(ev.EventHandlerType))
                    {
                        return false;
                    }
                }

                foreach (MethodInfo nm in cur.GetMethods(BindingFlags.NonPublic | BindingFlags.Instance | BindingFlags.DeclaredOnly))
                {
                    if (nm.IsAbstract)
                    {
                        return false;
                    }
                }

                foreach (MethodInfo m in cur.GetMethods(BindingFlags.Public | BindingFlags.Instance | BindingFlags.DeclaredOnly))
                {
                    if (m.IsGenericMethodDefinition || m.ContainsGenericParameters)
                    {
                        return false;
                    }

                    if (m.ReturnType.IsByRef || !IsPubliclyAccessible(m.ReturnType, accessibleAssemblies) || IsUnsupportedProxyType(m.ReturnType))
                    {
                        return false;
                    }

                    foreach (ParameterInfo p in m.GetParameters())
                    {
                        if (!IsPubliclyAccessible(p.ParameterType, accessibleAssemblies) || IsUnsupportedProxyType(p.ParameterType))
                        {
                            return false;
                        }
                    }
                }
            }

            return true;
        }

        private static List<Type> CollectCSharpCallLuaInterfacesReflection(
            HashSet<string> scanAssemblies,
            HashSet<string> accessibleAssemblies)
        {
            var found = new HashSet<Type>();
            Type attrType = typeof(XLua.CSharpCallLuaAttribute);

            foreach (Assembly asm in AppDomain.CurrentDomain.GetAssemblies())
            {
                if (ShouldSkipFrameworkAssembly(asm))
                {
                    continue;
                }

                string asmName = asm.GetName().Name;
                bool scanDirectInterfaces = scanAssemblies != null
                    ? scanAssemblies.Contains(asmName)
                    : !IsEditorOnlyAssemblyFallback(asm);

                if (scanDirectInterfaces)
                {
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
                        types = null;
                    }

                    if (types != null)
                    {
                        for (int i = 0; i < types.Length; i++)
                        {
                            Type t = types[i];
                            if (t != null && t.IsInterface && t.IsDefined(attrType, inherit: false))
                            {
                                if (CanGenerateProxy(t, accessibleAssemblies))
                                {
                                    found.Add(t);
                                }
                            }
                        }
                    }
                }

                // Always scan static [CSharpCallLua] config lists across non-framework assemblies (including Editor config assemblies),
                // then validate every returned interface against Player accessibility.
                foreach (Type listed in CollectStaticConfigInterfacesFromAssembly(asm, attrType))
                {
                    if (CanGenerateProxy(listed, accessibleAssemblies))
                    {
                        found.Add(listed);
                    }
                }
            }

            return found.OrderBy(t => t.FullName, StringComparer.Ordinal).ToList();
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
                var ranks = new List<int>();
                Type cur = type;
                while (cur.IsArray)
                {
                    ranks.Add(cur.GetArrayRank());
                    cur = cur.GetElementType();
                }

                var sb = new StringBuilder(FormatTypeName(cur));
                for (int i = 0; i < ranks.Count; i++)
                {
                    sb.Append('[');
                    if (ranks[i] > 1)
                    {
                        sb.Append(',', ranks[i] - 1);
                    }
                    sb.Append(']');
                }

                return sb.ToString();
            }

            var chain = new List<Type>();
            for (Type cur = type; cur != null; cur = cur.DeclaringType)
            {
                chain.Add(cur);
            }
            chain.Reverse();

            Type[] allArgs = type.IsGenericType ? type.GetGenericArguments() : Array.Empty<Type>();
            int argOffset = 0;
            var fullSb = new StringBuilder();
            for (int i = 0; i < chain.Count; i++)
            {
                Type seg = chain[i];
                if (i == 0)
                {
                    fullSb.Append("global::");
                    if (!string.IsNullOrEmpty(seg.Namespace))
                    {
                        fullSb.Append(FormatEscapedNamespace(seg.Namespace));
                        fullSb.Append('.');
                    }
                }
                else
                {
                    fullSb.Append('.');
                }

                string segName = seg.Name;
                int ownArity = 0;
                int tick = segName.IndexOf('`');
                if (tick >= 0)
                {
                    int.TryParse(segName.Substring(tick + 1), out ownArity);
                    segName = segName.Substring(0, tick);
                }

                fullSb.Append(EscapeIdentifier(segName, 0));
                if (ownArity > 0 && argOffset + ownArity <= allArgs.Length)
                {
                    fullSb.Append('<');
                    for (int a = 0; a < ownArity; a++)
                    {
                        if (a > 0)
                        {
                            fullSb.Append(", ");
                        }
                        fullSb.Append(FormatTypeName(allArgs[argOffset + a]));
                    }
                    fullSb.Append('>');
                    argOffset += ownArity;
                }
            }

            return fullSb.ToString();
        }

        private static string EscapeIdentifier(string name, int fallbackIndex)
        {
            if (string.IsNullOrEmpty(name))
            {
                return "p" + fallbackIndex;
            }

            return s_csharpKeywords.Contains(name) ? ("@" + name) : name;
        }

        private static string MakeSafeClassName(string raw, int index)
        {
            raw = raw ?? ("Iface_" + index);
            var sb = new StringBuilder(Math.Min(raw.Length, 160) + 32);
            sb.Append("Proxy_");
            sb.Append(index);
            sb.Append('_');
            int limit = Math.Min(raw.Length, 120);
            for (int i = 0; i < limit; i++)
            {
                char c = raw[i];
                sb.Append(char.IsLetterOrDigit(c) || c == '_' ? c : '_');
            }

            if (raw.Length > limit)
            {
                uint hash = 2166136261u;
                for (int i = 0; i < raw.Length; i++)
                {
                    hash ^= raw[i];
                    hash *= 16777619u;
                }
                sb.Append('_');
                sb.Append(hash.ToString("x8"));
            }

            return sb.ToString();
        }

        private static string MakeSafeClassName(Type iface, int index)
        {
            return MakeSafeClassName(iface.FullName ?? iface.Name, index);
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

        private static bool IsInitOnlySetter(MethodInfo setter)
        {
            if (setter == null)
            {
                return false;
            }

            Type[] mods = setter.ReturnParameter.GetRequiredCustomModifiers();
            for (int i = 0; i < mods.Length; i++)
            {
                if (mods[i].FullName == "System.Runtime.CompilerServices.IsExternalInit")
                {
                    return true;
                }
            }

            return false;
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
            sb.AppendLine("        [global::UnityEngine.RuntimeInitializeOnLoadMethod(global::UnityEngine.RuntimeInitializeLoadType.SubsystemRegistration)]");
            sb.AppendLine("        public static void RegisterAll()");
            sb.AppendLine("        {");
            sb.AppendLine("#if !UNITY_EDITOR");
            for (int i = 0; i < interfaces.Count; i++)
            {
                string ifaceType = FormatTypeName(interfaces[i]);
                string proxyName = MakeSafeClassName(interfaces[i], i);
                sb.AppendLine($"            global::XLua.XLuaInterfaceProxyRegistry.Register(typeof({ifaceType}), table => new {proxyName}(table));");
            }
            sb.AppendLine("#endif");
            sb.AppendLine("        }");
            sb.AppendLine("    }");
            sb.AppendLine();
            sb.AppendLine("#if !UNITY_EDITOR");

            for (int i = 0; i < interfaces.Count; i++)
            {
                EmitProxyClass(sb, interfaces[i], MakeSafeClassName(interfaces[i], i));
            }

            sb.AppendLine("#endif");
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
                    bool canRead = prop.GetMethod != null && prop.GetMethod.IsPublic && !prop.GetMethod.IsStatic;
                    bool canWrite = prop.SetMethod != null && prop.SetMethod.IsPublic && !prop.SetMethod.IsStatic;
                    if (!canRead && !canWrite)
                    {
                        continue;
                    }

                    string setterKeyword = canWrite && IsInitOnlySetter(prop.SetMethod) ? "init" : "set";
                    if (indexParams.Length == 0)
                    {
                        string propIdent = EscapeIdentifier(prop.Name, 0);
                        sb.AppendLine($"        {propType} {ifaceName}.{propIdent}");
                        sb.AppendLine("        {");
                        if (canRead)
                        {
                            sb.AppendLine($"            get => GetProp<{propType}>(\"{EscapeStringLiteral(prop.Name)}\");");
                        }
                        if (canWrite)
                        {
                            sb.AppendLine($"            {setterKeyword} => SetProp<{propType}>(\"{EscapeStringLiteral(prop.Name)}\", value);");
                        }
                        sb.AppendLine("        }");
                    }
                    else if (indexParams.Length == 1)
                    {
                        ParameterInfo kp = indexParams[0];
                        string keyType = FormatTypeName(kp.ParameterType);
                        string keyMod = IsReadOnlyInParam(kp) ? "in " : string.Empty;
                        sb.AppendLine($"        {propType} {ifaceName}.this[{keyMod}{keyType} __zlua_key]");
                        sb.AppendLine("        {");
                        if (canRead)
                        {
                            sb.AppendLine($"            get => GetIndexer<{keyType}, {propType}>(__zlua_key);");
                        }
                        if (canWrite)
                        {
                            sb.AppendLine($"            {setterKeyword} => SetIndexer<{keyType}, {propType}>(__zlua_key, value);");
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
                    string evIdent = EscapeIdentifier(ev.Name, 0);
                    sb.AppendLine($"        event {handlerType} {ifaceName}.{evIdent}");
                    sb.AppendLine("        {");
                    sb.AppendLine($"            add => AddEvent<{handlerType}>(\"{EscapeStringLiteral(ev.Name)}\", value);");
                    sb.AppendLine($"            remove => RemoveEvent<{handlerType}>(\"{EscapeStringLiteral(ev.Name)}\", value);");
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

        private static bool IsCollectionType(Type t)
        {
            if (t == null || t.IsInterface || t.IsAbstract)
            {
                return false;
            }

            if (t.IsGenericType)
            {
                Type def = t.GetGenericTypeDefinition();
                if (def == typeof(Dictionary<,>) || def == typeof(List<>))
                {
                    return true;
                }
            }

            bool isDict = typeof(IDictionary).IsAssignableFrom(t);
            if (!isDict && !typeof(IList).IsAssignableFrom(t))
            {
                return false;
            }

            Type contract = isDict ? typeof(IDictionary<,>) : typeof(IList<>);
            Type[] ifaces = t.GetInterfaces();
            for (int i = 0; i < ifaces.Length; i++)
            {
                if (ifaces[i].IsGenericType && ifaces[i].GetGenericTypeDefinition() == contract)
                {
                    return true;
                }
            }

            return false;
        }

        private static bool HasIneligibleNestedReturnMember(Type t, HashSet<Type> visited)
        {
            if (t == null || t.IsPrimitive || t.IsEnum || t == typeof(string) || t == typeof(decimal)
                || t == typeof(object) || typeof(XLua.LuaBase).IsAssignableFrom(t) || typeof(Delegate).IsAssignableFrom(t))
            {
                return false;
            }

            Type nullableUnderlying = Nullable.GetUnderlyingType(t);
            if (nullableUnderlying != null)
            {
                return IsIneligibleCachedReturnType(nullableUnderlying, visited);
            }

            if (t.IsArray)
            {
                return IsIneligibleCachedReturnType(t.GetElementType(), visited);
            }

            if (!visited.Add(t))
            {
                return false;
            }

            FieldInfo[] fields = t.GetFields(BindingFlags.Public | BindingFlags.Instance);
            for (int i = 0; i < fields.Length; i++)
            {
                if (IsIneligibleCachedReturnType(fields[i].FieldType, visited))
                {
                    return true;
                }
            }

            PropertyInfo[] props = t.GetProperties(BindingFlags.Public | BindingFlags.Instance);
            for (int i = 0; i < props.Length; i++)
            {
                if (props[i].CanWrite && IsIneligibleCachedReturnType(props[i].PropertyType, visited))
                {
                    return true;
                }
            }

            return false;
        }

        private static bool IsIneligibleCachedReturnType(Type t, HashSet<Type> visited)
        {
            if (t == null || t == typeof(void))
            {
                return false;
            }

            if (t == typeof(object) || t == typeof(IntPtr) || t == typeof(byte[]) || t == typeof(decimal) || Nullable.GetUnderlyingType(t) != null)
            {
                return true;
            }

            if (t.IsInterface || t.IsAbstract || IsCollectionType(t))
            {
                return true;
            }

            if (t.IsArray)
            {
                return IsIneligibleCachedReturnType(t.GetElementType(), visited);
            }

            if (!t.IsPrimitive && !t.IsEnum && t != typeof(string) && !typeof(XLua.LuaBase).IsAssignableFrom(t) && !typeof(Delegate).IsAssignableFrom(t))
            {
                if (t.IsClass && t.GetConstructor(Type.EmptyTypes) == null)
                {
                    return true;
                }

                return HasIneligibleNestedReturnMember(t, visited);
            }

            return false;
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

            if (ret != typeof(void) && IsIneligibleCachedReturnType(ret, new HashSet<Type>()))
            {
                return false;
            }

            for (int i = 0; i < parameters.Length; i++)
            {
                Type pt = parameters[i].ParameterType;
                if (pt.IsByRef || pt.IsPointer || pt.IsByRefLike || pt == typeof(byte[]) || pt == typeof(object) || pt == typeof(IntPtr) || pt == typeof(decimal) || Nullable.GetUnderlyingType(pt) != null)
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
            string methodIdent = EscapeIdentifier(method.Name, 0);

            if (CanUseCachedDelegate(method, parameters))
            {
                int slot = methodCacheIndex++;
                var sigPartsFast = new List<string>(parameters.Length);
                var callArgNames = new List<string>(parameters.Length + 1) { "this.UnderlyingTable" };
                var delegateTypeArgs = new List<string>(parameters.Length + 2) { "global::XLua.LuaTable" };

                for (int i = 0; i < parameters.Length; i++)
                {
                    ParameterInfo p = parameters[i];
                    string pName = "__zlua_p" + i;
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

                string escapedIface = EscapeStringLiteral(iface.FullName);
                string escapedMethod = EscapeStringLiteral(method.Name);
                string fallbackArgsExpr = $"new object[] {{ {string.Join(", ", callArgNames)} }}";
                string fallbackRetTypesExpr = isVoid ? "null" : $"new global::System.Type[] {{ typeof({retType}) }}";

                sb.AppendLine($"        private {delegateType} _d_{slot};");
                sb.AppendLine($"        private uint _v_{slot};");
                sb.AppendLine($"        private bool _u_{slot};");
                sb.AppendLine($"        {retType} {ifaceName}.{methodIdent}({string.Join(", ", sigPartsFast)})");
                sb.AppendLine("        {");
                sb.AppendLine($"            {delegateType} __zlua_d = base.TryGetCachedMethod(\"{escapedIface}\", \"{escapedMethod}\", ref this._d_{slot}, ref this._v_{slot}, ref this._u_{slot});");
                sb.AppendLine("            if (__zlua_d != null)");
                sb.AppendLine("            {");
                sb.AppendLine("                try");
                sb.AppendLine("                {");
                if (isVoid)
                {
                    sb.AppendLine($"                    __zlua_d({string.Join(", ", callArgNames)});");
                    sb.AppendLine("                    return;");
                }
                else
                {
                    sb.AppendLine($"                    return __zlua_d({string.Join(", ", callArgNames)});");
                }
                sb.AppendLine("                }");
                sb.AppendLine("                catch (global::ZLua.LuaScriptException __zlua_ex)");
                sb.AppendLine("                {");
                sb.AppendLine("                    throw global::XLua.XLuaAotInterfaceProxyBase.WrapLuaException(__zlua_ex);");
                sb.AppendLine("                }");
                sb.AppendLine("            }");
                if (isVoid)
                {
                    sb.AppendLine($"            base.CallMethod(\"{escapedIface}\", \"{escapedMethod}\", {fallbackArgsExpr}, null);");
                }
                else
                {
                    sb.AppendLine($"            object[] __zlua_res = base.CallMethod(\"{escapedIface}\", \"{escapedMethod}\", {fallbackArgsExpr}, {fallbackRetTypesExpr});");
                    sb.AppendLine($"            return global::XLua.XLuaAotInterfaceProxyBase.Coerce<{retType}>(__zlua_res, 0);");
                }
                sb.AppendLine("        }");
                return;
            }

            var sigParts = new List<string>(parameters.Length);
            var inArgNames = new List<string>(parameters.Length + 1) { "this.UnderlyingTable" };
            var retTypeExprs = new List<string>();
            var outParamInfos = new List<(string paramName, string elemTypeName, int resultIndex)>();

            if (!isVoid)
            {
                retTypeExprs.Add($"typeof({retType})");
            }

            for (int i = 0; i < parameters.Length; i++)
            {
                ParameterInfo p = parameters[i];
                string pName = "__zlua_p" + i;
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

            sb.AppendLine($"        {retType} {ifaceName}.{methodIdent}({string.Join(", ", sigParts)})");
            sb.AppendLine("        {");
            string argsExpr = $"new object[] {{ {string.Join(", ", inArgNames)} }}";
            string retTypesExpr = retTypeExprs.Count > 0
                ? $"new global::System.Type[] {{ {string.Join(", ", retTypeExprs)} }}"
                : "null";
            sb.AppendLine($"            object[] __zlua_res = base.CallMethod(\"{EscapeStringLiteral(iface.FullName)}\", \"{EscapeStringLiteral(method.Name)}\", {argsExpr}, {retTypesExpr});");
            for (int oi = 0; oi < outParamInfos.Count; oi++)
            {
                var info = outParamInfos[oi];
                sb.AppendLine($"            {info.paramName} = global::XLua.XLuaAotInterfaceProxyBase.Coerce<{info.elemTypeName}>(__zlua_res, {info.resultIndex});");
            }
            if (!isVoid)
            {
                sb.AppendLine($"            return global::XLua.XLuaAotInterfaceProxyBase.Coerce<{retType}>(__zlua_res, 0);");
            }
            sb.AppendLine("        }");
        }
    }
}
