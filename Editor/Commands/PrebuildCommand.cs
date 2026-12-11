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
using System.Linq;
using System.Text;
using System.Threading.Tasks;
using UnityEditor;
using UnityEditor.Build;
using ZLua.CppCodeGen;
using ZLua.Meta;
using ZLua.Utils;

namespace ZLua.Commands
{
    public static class PrebuildCommand
    {
        public static void GenerateAll()
        {
            var installer = new LocalInstaller();
            if (!installer.HasInstalledToLocal())
            {
                throw new BuildFailedException($"You have not initialized ZLua, please install it via menu 'ZLua/Installer'");
            }

            string finalOutputDir = CommonPaths.GeneratedZLuaPath;
            // A failed refresh or stripped-assembly build must also invalidate the last generation.
            ZLua.BuildProcessors.CheckGenerateAll.DeleteStamp(finalOutputDir);

            // Spec §12: refresh conf from Settings / Editor version; never keep a stale file.
            ZLua.Utils.ZLuaConfWriter.WriteOrRefreshLocalFromSettings();

            BuildTarget target = EditorUserBuildSettings.activeBuildTarget;

            if (HybridCLRIntegration.Enabled)
            {
                UnityEngine.Debug.Log("[PrebuildCommand] HybridCLR build detected, skipping StrippedAotAssemblyGenrator.Generate of ZLua");
            }
            else
            {
                StrippedAotAssemblyGenrator.Generate(target);
            }

            string strippedAotAssemblyDir = CommonPaths.GetManagedStrippedDuplicatePath(target);

            // With HybridCLR present ZLua's StripAssembliesTo hook stands down (both
            // packages patch the same native method), so on Unity 2022.3 this
            // directory can come up empty. Mirror HybridCLR's copy of the same artifacts.
            if (!ZLua.Utils.StrippedAotAssemblyDir.EnsurePopulated(target, out StrippedAotAssemblySource assemblySource)
                || (HybridCLRIntegration.Enabled && assemblySource != StrippedAotAssemblySource.HybridCLRMirror))
            {
                string detail = HybridCLRIntegration.Enabled
                    ? "HybridCLR is enabled, so ZLua requires a fresh verified mirror from HybridCLR's stripped AOT output (ensure HybridCLR Generate/All ran and no stale dlls are locked)."
                    : "Run a player build once so Unity produces them, then re-run Generate/All.";
                throw new BuildFailedException(
                    $"[ZLua] Failed to prepare stripped AOT assemblies under '{strippedAotAssemblyDir}'. {detail}");
            }

            UnityEngine.Debug.Log($"[PrebuildCommand] Using stripped AOT assemblies from {assemblySource} ('{strippedAotAssemblyDir}').");

            var assemblyNames = Directory.GetFiles(strippedAotAssemblyDir, "*.dll", SearchOption.TopDirectoryOnly)
                .Select(Path.GetFileNameWithoutExtension)
                .ToList();
            // sort assembly names to ensure deterministic output
            assemblyNames.Sort((a, b) => a.CompareTo(b));

            string stagingDir = Path.Combine(
                Path.GetDirectoryName(finalOutputDir.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar)),
                "generated_staging_" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(stagingDir);
            try
            {
                var optons = new CodeGenerator.Options()
                {
                    AssemblyCache = new AssemblyCache(new PathAssemblyResolver(strippedAotAssemblyDir)),
                    AssemblyNames = assemblyNames,
                    Development = EditorUserBuildSettings.development,
                    OutputDir = stagingDir,
                };

                var generator = new CodeGenerator(optons);
                generator.Generate();

                // All generators succeeded in staging; commit all produced artifacts into finalOutputDir.
                Directory.CreateDirectory(finalOutputDir);
                foreach (string srcFile in Directory.GetFiles(stagingDir, "*", SearchOption.TopDirectoryOnly))
                {
                    string dstFile = Path.Combine(finalOutputDir, Path.GetFileName(srcFile));
                    File.Copy(srcFile, dstFile, overwrite: true);
                }
            }
            finally
            {
                DirectoryUtil.RemoveDir(stagingDir);
            }

            ZLua.BuildProcessors.CheckGenerateAll.WriteStamp(
                target,
                EditorUserBuildSettings.development,
                assemblyNames.Count,
                finalOutputDir);
            UnityEngine.Debug.Log("[PrebuildCommand] GenerateAll finished");
        }
    }
}
