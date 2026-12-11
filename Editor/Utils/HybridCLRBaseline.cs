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
using System.IO;
using System.Text;
using UnityEngine;

namespace ZLua.Utils
{
    /// <summary>
    /// Keeps a pristine snapshot of HybridCLR's <c>libil2cpp</c> so ZLua's overlay
    /// install is idempotent.
    /// <para>
    /// ZLua patches HybridCLR's tree in place (it is the only tree — see
    /// <see cref="HybridCLRIntegration"/>). Without a baseline, a second Install
    /// would try to patch an already-patched tree: GNU patch would skip the hunks
    /// as reversed and the Lua sources would be re-copied over themselves. So the
    /// first Install snapshots the clean tree, and every later Install restores
    /// from it to get a known-clean starting point.
    /// </para>
    /// <para>
    /// The snapshot is keyed on HybridCLR's installed package version. Re-running
    /// <c>HybridCLR/Installer</c> rewrites libil2cpp from scratch (dropping ZLua's
    /// overlay); when that changes the version, the stale baseline is discarded and
    /// re-taken.
    /// </para>
    /// </summary>
    public static class HybridCLRBaseline
    {
        /// <summary>Marker proving a tree carries ZLua's overlay.</summary>
        private const string ZLuaMarker = "LuaAppDomain::Initialize";

        private static string RuntimeCppPath(string libil2cppDir) =>
            Path.Combine(libil2cppDir, "vm", "Runtime.cpp");

        /// <summary>True when this libil2cpp tree already has the ZLua overlay applied.</summary>
        public static bool LooksOverlaid(string libil2cppDir)
        {
            string runtimeCpp = RuntimeCppPath(libil2cppDir);
            if (!File.Exists(runtimeCpp))
            {
                return false;
            }

            return File.ReadAllText(runtimeCpp, Encoding.UTF8).Contains(ZLuaMarker);
        }

        private static string BuildExpectedStamp(string hybridclrVersion)
        {
            return $"{hybridclrVersion}|{Application.unityVersion}";
        }

        /// <summary>
        /// Leaves HybridCLR's <c>libil2cpp</c> in a pristine, un-overlaid state and
        /// returns its path. When the live tree is confirmed clean (no ZLua overlay),
        /// refreshes the baseline snapshot so updated upstream sources (e.g. Unity patch
        /// upgrades or same-version HybridCLR reinstalls) are never overwritten by an
        /// older snapshot. When the live tree already has ZLua's overlay, restores from
        /// the matching baseline (keyed by HybridCLR version + Unity version).
        /// </summary>
        public static string EnsurePristineTree()
        {
            string libil2cpp = HybridCLRIntegration.LocalLibil2cppDir;
            string currentVersion = HybridCLRIntegration.ReadInstalledVersion() ?? "unknown";
            return EnsurePristineTree(
                libil2cpp,
                currentVersion,
                CommonPaths.HybridCLRBaselineDir,
                CommonPaths.HybridCLRBaselineLibil2cppDir,
                CommonPaths.HybridCLRBaselineStampPath);
        }

        internal static string EnsurePristineTree(
            string libil2cpp,
            string currentVersion,
            string baselineDir,
            string baselineLibil2cppDir,
            string baselineStampPath)
        {
            if (string.IsNullOrEmpty(libil2cpp) || !Directory.Exists(libil2cpp))
            {
                throw new InvalidOperationException(
                    $"[ZLua] HybridCLR libil2cpp not found at '{libil2cpp}'. "
                    + "Run 'HybridCLR/Installer' before 'ZLua/Install...'.");
            }

            string expectedStamp = BuildExpectedStamp(currentVersion ?? "unknown");
            string baselineStamp = null;
            if (File.Exists(baselineStampPath))
            {
                try
                {
                    baselineStamp = File.ReadAllText(baselineStampPath, Encoding.UTF8).Trim();
                }
                catch (Exception)
                {
                    baselineStamp = null;
                }
            }

            bool haveBaseline = Directory.Exists(baselineLibil2cppDir)
                                && File.Exists(RuntimeCppPath(baselineLibil2cppDir))
                                && Directory.Exists(Path.Combine(baselineLibil2cppDir, "hybridclr"));
            bool stampMatches = haveBaseline
                                && string.Equals(baselineStamp, expectedStamp, StringComparison.Ordinal);

            // If the live tree does NOT carry ZLua's overlay, it is a confirmed clean upstream
            // tree (initial install, Unity patch upgrade, or fresh HybridCLR/Installer run).
            // Never overwrite a clean upstream tree with a cached baseline — refresh the snapshot instead!
            if (!LooksOverlaid(libil2cpp))
            {
                Debug.Log(
                    $"[ZLua] Snapshotting pristine HybridCLR libil2cpp ({expectedStamp}) to {baselineDir}");
                DirectoryUtil.RemoveDir(baselineDir, true);
                Directory.CreateDirectory(baselineDir);
                DirectoryUtil.CopyDir(libil2cpp, baselineLibil2cppDir, true);
                File.WriteAllText(
                    baselineStampPath,
                    expectedStamp,
                    new UTF8Encoding(encoderShouldEmitUTF8Identifier: false));
                return libil2cpp;
            }

            // Live tree already carries a ZLua overlay: we MUST restore from a matching baseline.
            if (haveBaseline && !stampMatches)
            {
                Debug.Log(
                    $"[ZLua] HybridCLR baseline is stale (baseline='{baselineStamp}', "
                    + $"expected='{expectedStamp}'); discarding.");
                DirectoryUtil.RemoveDir(baselineDir, true);
                haveBaseline = false;
            }

            if (haveBaseline)
            {
                Debug.Log($"[ZLua] Restoring HybridCLR libil2cpp from baseline ({expectedStamp}).");
                DirectoryUtil.CopyDir(baselineLibil2cppDir, libil2cpp, true);
                return libil2cpp;
            }

            throw new InvalidOperationException(
                "[ZLua] HybridCLR's libil2cpp already contains a ZLua overlay, but ZLua has no "
                + "matching pristine baseline to restore from (baseline missing, or Unity/HybridCLR "
                + "version changed).\n"
                + "Fix: re-run 'HybridCLR/Installer' to restore a clean libil2cpp, then re-run "
                + "'ZLua/Install...'.");
        }

        /// <summary>
        /// Drops the snapshot. Used when leaving HybridCLR mode so a later re-enable
        /// snapshots afresh rather than restoring a tree from an older HybridCLR.
        /// </summary>
        public static void Clear()
        {
            if (Directory.Exists(CommonPaths.HybridCLRBaselineDir))
            {
                DirectoryUtil.RemoveDir(CommonPaths.HybridCLRBaselineDir, true);
                Debug.Log("[ZLua] Cleared HybridCLR baseline snapshot.");
            }
        }
    }
}
