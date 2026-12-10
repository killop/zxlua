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


using System.Text.RegularExpressions;

namespace ZLua.Utils
{
    public class UnityVersion
    {
        public readonly int major;
        public readonly int minor1;
        public readonly int minor2;
        public readonly bool isTuanjieEngine;

        public override string ToString()
        {
            return $"{major}.{minor1}.{minor2}";
        }

        private static readonly Regex s_unityVersionPat = new Regex(@"(\d+)\.(\d+)\.(\d+)");

        public UnityVersion(string versionStr)
        {
            if (string.IsNullOrWhiteSpace(versionStr))
            {
                throw new System.ArgumentException("Unity version string is null or empty.", nameof(versionStr));
            }

            var matches = s_unityVersionPat.Matches(versionStr);
            if (matches.Count == 0)
            {
                throw new System.ArgumentException($"Unrecognized Unity version format: '{versionStr}'.", nameof(versionStr));
            }

            Match match = matches[matches.Count - 1];
            major = int.Parse(match.Groups[1].Value, System.Globalization.CultureInfo.InvariantCulture);
            minor1 = int.Parse(match.Groups[2].Value, System.Globalization.CultureInfo.InvariantCulture);
            minor2 = int.Parse(match.Groups[3].Value, System.Globalization.CultureInfo.InvariantCulture);
            string suffix = versionStr.Substring(match.Index + match.Length);
            isTuanjieEngine = suffix.StartsWith("t", System.StringComparison.OrdinalIgnoreCase)
                              || versionStr.IndexOf("tuanjie", System.StringComparison.OrdinalIgnoreCase) >= 0;
        }
    }
}
