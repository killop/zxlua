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
using System.Linq;
using System.Text;
using System.Threading.Tasks;

namespace ZLua.CppCodeGen
{
    public class CodeWriter
    {
        private readonly List<string> _lines = new List<string>();

        private int _indentLevel = 0;

        private string _indent = string.Empty;
        
        public void IncreaseIndent()
        {
            _indentLevel++;
            _indent = new string(' ', _indentLevel * 4);
        }
        
        public void DecreaseIndent()
        {
            _indentLevel--;
            _indent = new string(' ', _indentLevel * 4);
        }

        public void ResetIndent()
        {
            _indentLevel = 0;
            _indent = string.Empty;
        }

        public void WriteLine(string line)
        {
            _lines.Add($"{_indent}{line}");
        }

        public void WriteLine()
        {
            _lines.Add($"{_indent}");
        }

        /// <summary>
        /// Encodes a C# string as a C++ narrow UTF-8 string literal using fixed 3-digit octal escapes
        /// for non-printable/non-ASCII bytes (avoids C++ greedy \x hex escapes and MSVC C7744).
        /// </summary>
        public static string ToCStringLiteral(string value)
        {
            if (value == null)
            {
                return "\"\"";
            }

            byte[] utf8 = Encoding.UTF8.GetBytes(value);
            var sb = new StringBuilder(utf8.Length + 2);
            sb.Append('"');
            for (int i = 0; i < utf8.Length; i++)
            {
                byte b = utf8[i];
                switch (b)
                {
                case (byte)'\\':
                    sb.Append("\\\\");
                    break;
                case (byte)'"':
                    sb.Append("\\\"");
                    break;
                case (byte)'\n':
                    sb.Append("\\n");
                    break;
                case (byte)'\r':
                    sb.Append("\\r");
                    break;
                case (byte)'\t':
                    sb.Append("\\t");
                    break;
                default:
                    if (b < 32 || b > 126)
                    {
                        sb.Append('\\');
                        sb.Append(Convert.ToString(b, 8).PadLeft(3, '0'));
                    }
                    else
                    {
                        sb.Append((char)b);
                    }

                    break;
                }
            }

            sb.Append('"');
            return sb.ToString();
        }

        public void Save(string filePath)
        {
            var output = new List<string>
            {
                "// Copyright 2026 Code Philosophy",
                "//",
                "// Permission is hereby granted, free of charge, to any person obtaining a copy",
                "// of this software and associated documentation files (the \"Software\"), to deal",
                "// in the Software without restriction, including without limitation the rights",
                "// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell",
                "// copies of the Software, and to permit persons to whom the Software is",
                "// furnished to do so, subject to the following conditions:",
                "//",
                "// The above copyright notice and this permission notice shall be included in all",
                "// copies or substantial portions of the Software.",
                "//",
                "// THE SOFTWARE IS PROVIDED \"AS IS\", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR",
                "// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,",
                "// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE",
                "// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER",
                "// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,",
                "// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE",
                "// SOFTWARE.",
                string.Empty,
            };
            output.AddRange(_lines);
            System.IO.File.WriteAllLines(filePath, output, new UTF8Encoding(false));
            UnityEngine.Debug.Log($"write file to {filePath}");
        }
    }
}
