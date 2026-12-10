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

﻿using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading;

namespace ZLua.Utils
{
    public static class DirectoryUtil
    {
        private static string NormalizeLongPath(string path)
        {
            if (string.IsNullOrEmpty(path))
            {
                return path;
            }

            if (Path.DirectorySeparatorChar == '\\' && !path.StartsWith(@"\\?\", StringComparison.Ordinal))
            {
                string full = Path.GetFullPath(path);
                if (full.Length >= 248)
                {
                    if (full.StartsWith(@"\\", StringComparison.Ordinal))
                    {
                        return @"\\?\UNC\" + full.Substring(2);
                    }

                    return @"\\?\" + full;
                }
            }

            return path;
        }

        public static void RemoveDir(string dir, bool log = false)
        {
            if (log)
            {
                UnityEngine.Debug.Log($"RemoveDir dir:{dir}");
            }

            string targetDir = NormalizeLongPath(dir);
            const int maxTryCount = 5;
            Exception lastException = null;
            for (int i = 0; i < maxTryCount; ++i)
            {
                try
                {
                    if (!Directory.Exists(targetDir))
                    {
                        return;
                    }
                    foreach (var file in Directory.GetFiles(targetDir))
                    {
                        string filePath = NormalizeLongPath(file);
                        File.SetAttributes(filePath, FileAttributes.Normal);
                        File.Delete(filePath);
                    }
                    foreach (var subDir in Directory.GetDirectories(targetDir))
                    {
                        RemoveDir(subDir);
                    }
                    Directory.Delete(targetDir, true);
                    return;
                }
                catch (Exception e)
                {
                    lastException = e;
                    UnityEngine.Debug.LogError($"[DirectoryUtil] RemoveDir:{dir} with exception:{e}. try count:{i}");
                    Thread.Sleep(100);
                }
            }

            if (lastException != null)
            {
                throw new IOException($"Failed to remove directory '{dir}' after {maxTryCount} attempts.", lastException);
            }
        }

        public static void RecreateDir(string dir)
        {
            if(Directory.Exists(dir))
            {
                RemoveDir(dir, true);
            }
            Directory.CreateDirectory(dir);
        }
        public static void CopyDir(string src, string dst, bool log = false)
        {
            if (log)
            {
                UnityEngine.Debug.Log($"CopyDir {src} => {dst}");
            }
            if (Directory.Exists(dst))
            {
                RemoveDir(dst);
            }
            else
            {
                string parentDir = Path.GetDirectoryName(Path.GetFullPath(dst));
                Directory.CreateDirectory(parentDir);
            }

            UnityEditor.FileUtil.CopyFileOrDirectory(src, dst);
        }
    }
}
