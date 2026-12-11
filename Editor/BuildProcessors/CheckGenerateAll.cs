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
using System.IO;
using System.Security.Cryptography;
using UnityEditor;
using UnityEditor.Build;
using UnityEditor.Build.Reporting;
using UnityEditor.PackageManager;
using UnityEngine;
using ZLua.Commands;
using ZLua.Utils;

namespace ZLua.BuildProcessors
{
    [Serializable]
    internal sealed class GenerateAllStampData
    {
        public string buildTarget;
        public string unityVersion;
        public bool development;
        public int assemblyCount;
        public string generatedUtc;
        public string linkXmlFingerprint;
    }

    /// <summary>
    /// Ensures <c>ZLua/Generate/All</c> has been run for the active target (generated stubs and stamp present under local libil2cpp).
    /// </summary>
    internal sealed class CheckGenerateAll : IPreprocessBuildWithReport
    {
        internal const string StampFileName = "ZLuaGenerateStamp.json";

        private static readonly string[] RequiredGeneratedFiles =
        {
            "ZLuaConf.inc",
            "BuiltinScripts.inc",
            "PropertyBridgeStub.h",
            "PropertyBridgeStub.cpp",
            "MethodBridgeStub.h",
            "MethodBridgeStub.cpp",
            "DelegateBridgeStub.h",
            "DelegateBridgeStub.cpp",
            "MarshalBindings.h",
            "MarshalBindings.cpp",
            "AliasBindings.h",
            "AliasBindings.cpp",
            "ExtensionBindings.h",
            "ExtensionBindings.cpp",
            "CompositeSpecializedBindings.h",
            "CompositeSpecializedBindings.cpp",
        };

        internal static string GetStampPath(string generatedDir = null)
        {
            return Path.Combine(generatedDir ?? CommonPaths.GeneratedZLuaPath, StampFileName);
        }

        private static bool HasUnityIgnoredDirectorySegment(string relPath)
        {
            if (string.IsNullOrEmpty(relPath))
            {
                return false;
            }

            string[] segments = relPath.Split('/');
            for (int i = 0; i < segments.Length - 1; i++)
            {
                string seg = segments[i];
                if (seg.Length > 0 && (seg[0] == '.' || seg[seg.Length - 1] == '~'))
                {
                    return true;
                }
            }

            return false;
        }

        private static void CollectLinkXmlUnderRoot(string rootDir, string logicalPrefix, List<(string LogicalName, string FullPath)> results)
        {
            if (string.IsNullOrEmpty(rootDir) || !Directory.Exists(rootDir))
            {
                return;
            }

            string normalizedRoot = Path.GetFullPath(rootDir).TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar);
            string[] files;
            try
            {
                files = Directory.GetFiles(normalizedRoot, "link.xml", SearchOption.AllDirectories);
            }
            catch
            {
                return;
            }

            for (int i = 0; i < files.Length; i++)
            {
                string full = files[i];
                if (full.Length <= normalizedRoot.Length + 1)
                {
                    continue;
                }

                string rel = full.Substring(normalizedRoot.Length + 1).Replace(Path.DirectorySeparatorChar, '/');
                if (HasUnityIgnoredDirectorySegment(rel))
                {
                    continue;
                }

                results.Add((logicalPrefix + rel, full));
            }
        }

        private static string GetLinkXmlFingerprint(BuildTarget target)
        {
            var rules = new List<(string LogicalName, string FullPath)>();
            CollectLinkXmlUnderRoot(Application.dataPath, "Assets/", rules);

            try
            {
                UnityEditor.PackageManager.PackageInfo[] registeredPackages = UnityEditor.PackageManager.PackageInfo.GetAllRegisteredPackages();
                if (registeredPackages != null)
                {
                    for (int i = 0; i < registeredPackages.Length; i++)
                    {
                        UnityEditor.PackageManager.PackageInfo pkg = registeredPackages[i];
                        if (pkg == null || string.IsNullOrEmpty(pkg.name) || string.IsNullOrEmpty(pkg.resolvedPath))
                        {
                            continue;
                        }

                        CollectLinkXmlUnderRoot(pkg.resolvedPath, "Packages/" + pkg.name + "/", rules);
                    }
                }
            }
            catch
            {
                // Non-Unity test host or package manager unavailable; Assets/ and ZLua~/link.xml are still hashed.
            }

            rules.Sort((a, b) => StringComparer.Ordinal.Compare(a.LogicalName, b.LogicalName));

            using (var sha = SHA256.Create())
            using (var manifest = new MemoryStream())
            using (var writer = new BinaryWriter(manifest))
            {
                void AddRule(string name, string path)
                {
                    writer.Write(name);
                    using (var file = File.OpenRead(path))
                    {
                        writer.Write(sha.ComputeHash(file));
                    }
                }

                for (int i = 0; i < rules.Count; i++)
                {
                    AddRule(rules[i].LogicalName, rules[i].FullPath);
                }

                string packageRule = LinkXmlProcess.GenerateAdditionalLinkXmlFile(target);
                if (File.Exists(packageRule))
                {
                    AddRule("ZLua~/link.xml", packageRule);
                }

                writer.Flush();
                manifest.Position = 0;
                return Convert.ToBase64String(sha.ComputeHash(manifest));
            }
        }

        internal static void WriteStamp(BuildTarget target, bool development, int assemblyCount, string generatedDir = null)
        {
            string stampPath = GetStampPath(generatedDir);
            string dir = Path.GetDirectoryName(stampPath);
            if (!string.IsNullOrEmpty(dir))
            {
                Directory.CreateDirectory(dir);
            }

            var data = new GenerateAllStampData
            {
                buildTarget = target.ToString(),
                unityVersion = Application.unityVersion,
                development = development,
                assemblyCount = assemblyCount,
                generatedUtc = DateTime.UtcNow.ToString("O"),
                linkXmlFingerprint = GetLinkXmlFingerprint(target),
            };
            File.WriteAllText(stampPath, JsonUtility.ToJson(data, prettyPrint: true));
        }

        internal static void DeleteStamp(string generatedDir = null)
        {
            string stampPath = GetStampPath(generatedDir);
            if (File.Exists(stampPath))
            {
                File.Delete(stampPath);
            }
        }

        public int callbackOrder => 1;

        public void OnPreprocessBuild(BuildReport report)
        {
            if (!Settings.EnableForCurrentBuildTarget)
            {
                return;
            }

            // Allow ZLua/Generate/All's own bootstrap scripts-only build (and HybridCLR's
            // stripped-AOT scripts-only build when HybridCLR mode is active) to harvest AOT DLLs.
            if (StrippedAotAssemblyGenrator.IsRunningStrippedAotBootstrapBuild)
            {
                return;
            }

            if (HybridCLRIntegration.Enabled && EditorUserBuildSettings.buildScriptsOnly)
            {
                return;
            }

            string generatedDir = CommonPaths.GeneratedZLuaPath;
            if (!Directory.Exists(generatedDir))
            {
                throw new BuildFailedException(
                    "[ZLua] Generated code not found at '" + generatedDir + "'. "
                    + "Run menu 'ZLua/Generate/All' before building.");
            }

            for (int i = 0; i < RequiredGeneratedFiles.Length; i++)
            {
                string path = Path.Combine(generatedDir, RequiredGeneratedFiles[i]);
                if (!File.Exists(path))
                {
                    throw new BuildFailedException(
                        "[ZLua] Missing generated file '" + RequiredGeneratedFiles[i] + "' under '"
                        + generatedDir + "'. Run menu 'ZLua/Generate/All' before building.");
                }
            }

            string stampPath = GetStampPath(generatedDir);
            if (!File.Exists(stampPath))
            {
                throw new BuildFailedException(
                    "[ZLua] 'ZLua/Generate/All' has not been run since installation (only empty template stubs exist under '"
                    + generatedDir + "'). Run menu 'ZLua/Generate/All' before building.");
            }

            GenerateAllStampData stamp = null;
            try
            {
                stamp = JsonUtility.FromJson<GenerateAllStampData>(File.ReadAllText(stampPath));
            }
            catch (Exception ex)
            {
                throw new BuildFailedException(
                    "[ZLua] Failed to read generation stamp '" + stampPath + "': " + ex.Message
                    + ". Re-run menu 'ZLua/Generate/All' before building.");
            }

            if (stamp == null || stamp.assemblyCount <= 0)
            {
                throw new BuildFailedException(
                    "[ZLua] Invalid or empty 'ZLua/Generate/All' stamp (assemblyCount="
                    + (stamp?.assemblyCount ?? 0) + "). Re-run menu 'ZLua/Generate/All' before building.");
            }

            BuildTarget activeTarget = report != null ? report.summary.platform : EditorUserBuildSettings.activeBuildTarget;
            if (!string.Equals(stamp.buildTarget, activeTarget.ToString(), StringComparison.Ordinal))
            {
                throw new BuildFailedException(
                    "[ZLua] Generated stubs were built for target '" + stamp.buildTarget
                    + "', but current build target is '" + activeTarget
                    + "'. Run menu 'ZLua/Generate/All' for the active build target.");
            }

            bool development = report != null
                ? (report.summary.options & BuildOptions.Development) != 0
                : EditorUserBuildSettings.development;
            if (stamp.development != development)
            {
                throw new BuildFailedException(
                    "[ZLua] Generated stubs have Development Build=" + stamp.development
                    + ", but the current build uses Development Build=" + development
                    + ". Run menu 'ZLua/Generate/All' with the current build mode.");
            }

            if (!string.Equals(stamp.unityVersion, Application.unityVersion, StringComparison.Ordinal))
            {
                throw new BuildFailedException(
                    "[ZLua] Generated stubs were built with Unity '" + stamp.unityVersion
                    + "', but current Editor is '" + Application.unityVersion
                    + "'. Re-run 'ZLua/Install...' and 'ZLua/Generate/All' before building.");
            }

            if (!string.Equals(stamp.linkXmlFingerprint, GetLinkXmlFingerprint(activeTarget), StringComparison.Ordinal))
            {
                throw new BuildFailedException(
                    "[ZLua] The generation stamp does not match the current link.xml preservation rules. "
                    + "Run 'ZLua/Generate/All' before building.");
            }
        }
    }
}
