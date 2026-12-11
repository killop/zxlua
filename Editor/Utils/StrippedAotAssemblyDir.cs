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
using UnityEditor;
using UnityEngine;

namespace ZLua.Utils
{
    public enum StrippedAotAssemblySource
    {
        None = 0,
        LocalCache = 1,
        HybridCLRMirror = 2,
    }

    /// <summary>
    /// Makes sure ZLua's stripped-AOT dll directory is populated before codegen reads it.
    /// <para>
    /// ZLua normally fills <c>Library/ZLua/ManagedStripped/{target}</c> from two places:
    /// a MonoHook on <c>AssemblyStripper.StripAssembliesTo</c> (Unity 2022.3) and an
    /// <c>IPostprocessBuildWithReport</c> that reads Unity's
    /// <c>Library/Bee/artifacts/.../ManagedStripped</c>. With HybridCLR present the hook
    /// stands down (both packages patch the same native method), so on those Unity
    /// versions the directory can come up empty.
    /// </para>
    /// <para>
    /// HybridCLR collects the same dlls into its own directory, so mirror from there.
    /// This is a copy of the same upstream artifacts, not a second strip pass.
    /// </para>
    /// </summary>
    public static class StrippedAotAssemblyDir
    {
        /// <summary>
        /// Ensures ZLua's stripped-AOT directory for <paramref name="target"/> contains
        /// dlls, mirroring HybridCLR's output when required.
        /// </summary>
        /// <returns>True when the directory holds a verified, up-to-date set of dlls afterwards.</returns>
        public static bool EnsurePopulated(BuildTarget target)
        {
            return EnsurePopulated(target, out _);
        }

        /// <summary>
        /// Ensures ZLua's stripped-AOT directory for <paramref name="target"/> is populated
        /// and reports whether the resulting assemblies came from a fresh HybridCLR mirror
        /// or ZLua's own local stripped cache.
        /// </summary>
        public static bool EnsurePopulated(BuildTarget target, out StrippedAotAssemblySource source)
        {
            string zluaDir = CommonPaths.GetManagedStrippedDuplicatePath(target);
            string hybridclrDir = (HybridCLRIntegration.Enabled || HybridCLRIntegration.IsPackagePresent)
                ? HybridCLRIntegration.GetAssembliesPostIl2CppStripDir(target)
                : null;
            return EnsurePopulatedCore(
                zluaDir,
                hybridclrDir,
                HybridCLRIntegration.Enabled,
                HybridCLRIntegration.IsPackagePresent,
                out source);
        }

        internal static bool EnsurePopulatedCore(
            string zluaDir,
            string hybridclrDir,
            bool hybridClrEnabled,
            bool hybridClrPackagePresent,
            out StrippedAotAssemblySource source)
        {
            source = StrippedAotAssemblySource.None;

            // When HybridCLR is enabled, NEVER silently reuse a potentially stale zluaDir:
            // always mirror strictly from HybridCLR's latest stripped output.
            if (hybridClrEnabled)
            {
                if (string.IsNullOrEmpty(hybridclrDir) || !HasDlls(hybridclrDir))
                {
                    Debug.LogError(
                        $"[ZLua] HybridCLR is enabled, but no stripped AOT dlls were found in '{hybridclrDir ?? "<null>"}'. "
                        + "Refusing to reuse stale local cache.");
                    return false;
                }

                if (!MirrorDirectoryVerified(hybridclrDir, zluaDir))
                {
                    return false;
                }

                source = StrippedAotAssemblySource.HybridCLRMirror;
                return true;
            }

            // When HybridCLR is disabled, preserve ZLua's own freshly stripped local directory.
            if (HasDlls(zluaDir))
            {
                source = StrippedAotAssemblySource.LocalCache;
                return true;
            }

            // Fallback when HybridCLR package is installed (but disabled) and zluaDir is empty.
            if (hybridClrPackagePresent && !string.IsNullOrEmpty(hybridclrDir) && HasDlls(hybridclrDir))
            {
                if (!MirrorDirectoryVerified(hybridclrDir, zluaDir))
                {
                    return false;
                }

                source = StrippedAotAssemblySource.HybridCLRMirror;
                return true;
            }

            return false;
        }

        private static bool MirrorDirectoryVerified(string srcDir, string dstDir)
        {
            string[] srcFiles = Directory.GetFiles(srcDir, "*.dll", SearchOption.TopDirectoryOnly);
            if (srcFiles.Length == 0)
            {
                Debug.LogError($"[ZLua] Source stripped AOT directory '{srcDir}' contains no dlls.");
                return false;
            }

            var expectedNames = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            for (int i = 0; i < srcFiles.Length; i++)
            {
                expectedNames.Add(Path.GetFileName(srcFiles[i]));
            }

            string parentDir = Path.GetDirectoryName(dstDir.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar));
            if (!string.IsNullOrEmpty(parentDir))
            {
                Directory.CreateDirectory(parentDir);
            }

            string stagingDir = dstDir.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar)
                + ".staging." + Guid.NewGuid().ToString("N");

            try
            {
                Directory.CreateDirectory(stagingDir);

                // Phase 1: copy all source DLLs into an isolated staging directory first.
                foreach (string src in srcFiles)
                {
                    string fileName = Path.GetFileName(src);
                    string stagedDst = Path.Combine(stagingDir, fileName);
                    try
                    {
                        File.Copy(src, stagedDst, overwrite: true);
                    }
                    catch (Exception ex)
                    {
                        Debug.LogError($"[ZLua] Could not stage stripped AOT dll '{src}': {ex.Message}");
                        return false;
                    }
                }

                // Verify staged manifest matches source manifest before touching dstDir.
                if (!VerifyDllManifest(stagingDir, expectedNames))
                {
                    Debug.LogError($"[ZLua] Staged stripped AOT manifest mismatch for '{srcDir}'.");
                    return false;
                }

                // Phase 2: remove ALL existing DLLs in dstDir. Never swallow delete errors,
                // otherwise locked stale DLLs would leak into CodeGenerator.
                if (Directory.Exists(dstDir))
                {
                    foreach (string oldDll in Directory.GetFiles(dstDir, "*.dll", SearchOption.TopDirectoryOnly))
                    {
                        try
                        {
                            File.Delete(oldDll);
                        }
                        catch (Exception ex)
                        {
                            Debug.LogError(
                                $"[ZLua] Could not remove stale stripped AOT dll '{oldDll}' before mirroring: {ex.Message}");
                            return false;
                        }
                    }
                }
                else
                {
                    Directory.CreateDirectory(dstDir);
                }

                // Phase 3: move staged DLLs into dstDir.
                foreach (string staged in Directory.GetFiles(stagingDir, "*.dll", SearchOption.TopDirectoryOnly))
                {
                    string finalDst = Path.Combine(dstDir, Path.GetFileName(staged));
                    try
                    {
                        File.Move(staged, finalDst);
                    }
                    catch (Exception ex)
                    {
                        Debug.LogError(
                            $"[ZLua] Could not commit mirrored stripped AOT dll '{finalDst}': {ex.Message}");
                        return false;
                    }
                }

                // Phase 4: verify final dstDir manifest matches source manifest exactly.
                if (!VerifyDllManifest(dstDir, expectedNames))
                {
                    Debug.LogError(
                        $"[ZLua] Final stripped AOT dll manifest in '{dstDir}' does not match '{srcDir}'.");
                    return false;
                }

                Debug.Log(
                    $"[ZLua] Mirrored {expectedNames.Count} stripped AOT dll(s) from HybridCLR "
                    + $"('{srcDir}' -> '{dstDir}').");
                return true;
            }
            finally
            {
                try
                {
                    if (Directory.Exists(stagingDir))
                    {
                        Directory.Delete(stagingDir, recursive: true);
                    }
                }
                catch
                {
                    // Best-effort cleanup of temp staging dir.
                }
            }
        }

        private static bool VerifyDllManifest(string dir, HashSet<string> expectedNames)
        {
            if (!Directory.Exists(dir))
            {
                return false;
            }

            string[] actualFiles = Directory.GetFiles(dir, "*.dll", SearchOption.TopDirectoryOnly);
            if (actualFiles.Length != expectedNames.Count)
            {
                return false;
            }

            for (int i = 0; i < actualFiles.Length; i++)
            {
                if (!expectedNames.Contains(Path.GetFileName(actualFiles[i])))
                {
                    return false;
                }
            }

            return true;
        }

        private static bool HasDlls(string dir)
        {
            return !string.IsNullOrEmpty(dir)
                   && Directory.Exists(dir)
                   && Directory.EnumerateFiles(dir, "*.dll", SearchOption.TopDirectoryOnly).Any();
        }
    }
}
