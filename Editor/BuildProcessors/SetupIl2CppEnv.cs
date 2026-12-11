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
using UnityEditor;
using UnityEditor.Build;
using UnityEditor.Build.Reporting;
using UnityEngine;

namespace ZLua.BuildProcessors
{

    internal class SetupIl2CppEnv : IPreprocessBuildWithReport
    {
        private const string AppliedPathKey = "ZLua.SetupIl2CppEnv.AppliedPath";
        private const string PreviousPathKey = "ZLua.SetupIl2CppEnv.PreviousPath";
        private const string HasOverrideKey = "ZLua.SetupIl2CppEnv.HasOverride";

        public int callbackOrder => 2;

        private static bool GetSessionBool(string key)
        {
            try { return SessionState.GetBool(key, false); } catch { return s_hasOverrideFallback; }
        }

        private static string GetSessionString(string key, string fallback)
        {
            try { return SessionState.GetString(key, string.Empty); } catch { return fallback ?? string.Empty; }
        }

        private static void SetSessionState(bool hasOverride, string appliedPath, string previousPath)
        {
            s_hasOverrideFallback = hasOverride;
            s_appliedPathFallback = appliedPath ?? string.Empty;
            s_previousPathFallback = previousPath ?? string.Empty;
            try
            {
                SessionState.SetBool(HasOverrideKey, hasOverride);
                SessionState.SetString(AppliedPathKey, s_appliedPathFallback);
                SessionState.SetString(PreviousPathKey, s_previousPathFallback);
            }
            catch
            {
                // Standalone test harness outside Unity Editor runtime.
            }
        }

        private static bool s_hasOverrideFallback;
        private static string s_appliedPathFallback = string.Empty;
        private static string s_previousPathFallback = string.Empty;

        public void OnPreprocessBuild(BuildReport report)
        {
            string currentEnv = Environment.GetEnvironmentVariable("UNITY_IL2CPP_PATH") ?? string.Empty;

            if (!Settings.EnableForCurrentBuildTarget)
            {
                // callbackOrder 2 runs after HybridCLR's CheckSettings (order 0), so
                // blanking the path here would silently undo its setup and make the
                // build use the stock Editor il2cpp. Leave its value alone.
                if (ZLua.Utils.HybridCLRIntegration.IsPackagePresent)
                {
                    Debug.Log(
                        "[SetupIl2CppEnv] ZLua disabled; leaving UNITY_IL2CPP_PATH as set by HybridCLR "
                        + $"('{currentEnv}').");
                    return;
                }

                // Only undo an override that ZLua itself previously installed; never clear
                // a custom project/CI UNITY_IL2CPP_PATH that ZLua did not set.
                bool hasOverride = GetSessionBool(HasOverrideKey);
                string appliedPath = GetSessionString(AppliedPathKey, s_appliedPathFallback);
                string previousPath = GetSessionString(PreviousPathKey, s_previousPathFallback);
                if (hasOverride && string.Equals(currentEnv, appliedPath, StringComparison.OrdinalIgnoreCase))
                {
                    Environment.SetEnvironmentVariable("UNITY_IL2CPP_PATH", previousPath);
                    SetSessionState(false, string.Empty, string.Empty);
                    Debug.Log($"[SetupIl2CppEnv] ZLua disabled; restored previous UNITY_IL2CPP_PATH='{previousPath}'.");
                }
                else
                {
                    Debug.Log($"[SetupIl2CppEnv] ZLua disabled; preserving existing UNITY_IL2CPP_PATH='{currentEnv}'.");
                }
                return;
            }
            var installerController = new LocalInstaller();
            if (!installerController.HasInstalledToLocal())
            {
                throw new BuildFailedException(
                    "[ZLua] Please install ZLua first via menu 'ZLua/Install...'.");
            }

            // In HybridCLR mode CommonPaths.LocalIl2CppPath already resolves to
            // HybridCLR's tree (the single shared tree carrying both overlays), so
            // setting it here is what both packages need.
            string runtimeDir = CommonPaths.LocalIl2CppPath;
            bool alreadyApplied = GetSessionBool(HasOverrideKey)
                && string.Equals(currentEnv, GetSessionString(AppliedPathKey, s_appliedPathFallback), StringComparison.OrdinalIgnoreCase);
            string savedPrevious = alreadyApplied
                ? GetSessionString(PreviousPathKey, s_previousPathFallback)
                : currentEnv;
            Environment.SetEnvironmentVariable("UNITY_IL2CPP_PATH", runtimeDir);
            SetSessionState(true, runtimeDir, savedPrevious);
            Debug.Log(
                $"[SetupIl2CppEnv] set UNITY_IL2CPP_PATH='{runtimeDir}'"
                + (ZLua.Utils.HybridCLRIntegration.Enabled ? " (shared with HybridCLR)" : string.Empty));
        }
    }
}
