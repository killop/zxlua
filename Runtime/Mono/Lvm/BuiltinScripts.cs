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

namespace ZLua.Lvm
{
    internal static class BuiltinScripts
    {
        public const string PackageName = "com.code-philosophy.zlua";

        /// <summary>Optional directory override (useful for standalone tests or non-UPM layouts).</summary>
        public static string OverrideLuaLibDirectory { get; set; }

        public static string LuaLibDirectoryInPackage =>
            !string.IsNullOrEmpty(OverrideLuaLibDirectory)
                ? OverrideLuaLibDirectory
                : ResolvePackageLuaLibDir();

        internal static string ResolvePackageRoot()
        {
            // 1. UnityEditor PackageManager API (handles file:, git, tarball, embedded, and PackageCache installs).
            try
            {
                Type pkgInfoType = Type.GetType("UnityEditor.PackageManager.PackageInfo, UnityEditor");
                var findMethod = pkgInfoType?.GetMethod(
                    "FindForAssembly",
                    System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.Static,
                    null,
                    new[] { typeof(System.Reflection.Assembly) },
                    null);
                if (findMethod != null)
                {
                    object pkgInfo = findMethod.Invoke(null, new object[] { typeof(BuiltinScripts).Assembly });
                    string resolved = pkgInfoType.GetProperty("resolvedPath")?.GetValue(pkgInfo) as string;
                    if (!string.IsNullOrEmpty(resolved) && Directory.Exists(resolved))
                    {
                        return Path.GetFullPath(resolved);
                    }
                }
            }
            catch
            {
                // Non-Editor or reflection unavailable; fall back to filesystem probing.
            }

            string dataPath = Application.dataPath;
            if (!string.IsNullOrEmpty(dataPath))
            {
                string projectRoot = Path.GetFullPath(Path.Combine(dataPath, ".."));
                string upmPath = Path.Combine(projectRoot, "Packages", PackageName);
                if (Directory.Exists(upmPath))
                {
                    return upmPath;
                }

                string pkgCacheDir = Path.Combine(projectRoot, "Library", "PackageCache");
                if (Directory.Exists(pkgCacheDir))
                {
                    string[] cached = Directory.GetDirectories(pkgCacheDir, PackageName + "@*");
                    if (cached.Length > 0)
                    {
                        Array.Sort(cached, StringComparer.OrdinalIgnoreCase);
                        return cached[cached.Length - 1];
                    }
                }

                string assetsPath = Path.Combine(dataPath, "ZLua");
                if (Directory.Exists(assetsPath))
                {
                    return assetsPath;
                }

                return upmPath;
            }

            return Path.GetFullPath(AppDomain.CurrentDomain.BaseDirectory);
        }

        private static string ResolvePackageLuaLibDir()
        {
            return Path.Combine(ResolvePackageRoot(), "ZLua~", "lualib");
        }

        public static string Load(string fileName)
        {
            if (string.IsNullOrWhiteSpace(fileName))
            {
                throw new ArgumentException("Built-in script file name is required.", nameof(fileName));
            }

            string path = ResolveScriptPath(fileName);
            if (!File.Exists(path))
            {
                throw new FileNotFoundException(
                    $"ZLua built-in script '{fileName}' was not found at: {path}",
                    path);
            }

            return File.ReadAllText(path, Encoding.UTF8);
        }

        private static string ResolveScriptPath(string fileName)
        {
            if (!string.IsNullOrEmpty(OverrideLuaLibDirectory))
            {
                return Path.Combine(OverrideLuaLibDirectory, fileName);
            }
#if UNITY_EDITOR
            return Path.Combine(LuaLibDirectoryInPackage, fileName);
#else
            return Path.Combine(Application.streamingAssetsPath, "ZLua", "lualib", fileName);
#endif
        }
    }
}
