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

#if UNITY_EDITOR
using System;
using UnityEditor;
using UnityEditor.Build;
using UnityEditor.Build.Reporting;

namespace ZLua.BuildProcessors
{

    public class MsvcStdextWorkaround : IPreprocessBuildWithReport, IPostprocessBuildWithReport
    {
        const string kWorkaroundFlag = "/D_SILENCE_STDEXT_HASH_DEPRECATION_WARNINGS";
        private static bool s_modifiedClEnv;
        private static string s_originalClEnv;

        public int callbackOrder => 0;

        public void OnPreprocessBuild(BuildReport report)
        {
            s_modifiedClEnv = false;
            if (!Settings.EnableForCurrentBuildTarget)
            {
                return;
            }

            if (report != null
                && report.summary.platform != BuildTarget.StandaloneWindows
                && report.summary.platform != BuildTarget.StandaloneWindows64)
            {
                return;
            }

            var clEnv = Environment.GetEnvironmentVariable("_CL_");
            if (string.IsNullOrEmpty(clEnv))
            {
                s_originalClEnv = clEnv;
                s_modifiedClEnv = true;
                Environment.SetEnvironmentVariable("_CL_", kWorkaroundFlag);
            }
            else if (!clEnv.Contains(kWorkaroundFlag))
            {
                s_originalClEnv = clEnv;
                s_modifiedClEnv = true;
                Environment.SetEnvironmentVariable("_CL_", clEnv + " " + kWorkaroundFlag);
            }
        }

        public void OnPostprocessBuild(BuildReport report)
        {
            if (s_modifiedClEnv)
            {
                Environment.SetEnvironmentVariable("_CL_", s_originalClEnv);
                s_originalClEnv = null;
                s_modifiedClEnv = false;
            }
        }
    }
}

#endif // UNITY_EDITOR
