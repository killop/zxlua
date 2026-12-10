// Copyright 2026 Code Philosophy

using System.IO;
using System.Text;

namespace ZLua.CppCodeGen
{
    public class BuiltinScriptsCodegen
    {
        private readonly string _outputDir;

        public BuiltinScriptsCodegen(string outputDir)
        {
            _outputDir = outputDir;
        }

        public void Generate()
        {

            string globalsPath = CommonPaths.GetLuaLibScriptPath("globals.lua");
            string libPath = CommonPaths.GetLuaLibScriptPath("zlualib.lua");
            string xluaCompatPath = CommonPaths.GetLuaLibScriptPath("xluacompat.lua");

            var writer = new CodeWriter();
            writer.WriteLine(EmbedLua("kZLuaGlobalsLua", File.Exists(globalsPath) ? File.ReadAllText(globalsPath, Encoding.UTF8) : string.Empty));
            writer.WriteLine();
            writer.WriteLine(EmbedLua("kZLuaLibLua", File.Exists(libPath) ? File.ReadAllText(libPath, Encoding.UTF8) : string.Empty));
            writer.WriteLine();
            writer.WriteLine(EmbedLua("kZLuaXLuaCompatLua", File.Exists(xluaCompatPath) ? File.ReadAllText(xluaCompatPath, Encoding.UTF8) : string.Empty));
            writer.Save(Path.Combine(_outputDir, "BuiltinScripts.inc"));
        }

        private static string EmbedLua(string name, string content)
        {
            // Emit as a null-terminated char byte array instead of a raw string literal so
            // large scripts never hit MSVC error C2026 (16380-byte string literal limit) or delimiter collisions.
            byte[] bytes = Encoding.UTF8.GetBytes(content ?? string.Empty);
            var sb = new StringBuilder(bytes.Length * 6 + 64);
            sb.Append("static const char ").Append(name).Append("[] = {\n");
            for (int i = 0; i < bytes.Length; i++)
            {
                if ((i % 16) == 0)
                {
                    sb.Append("    ");
                }
                sb.Append("static_cast<char>(0x").Append(bytes[i].ToString("X2")).Append("),");
                if ((i % 16) == 15 || i == bytes.Length - 1)
                {
                    sb.Append('\n');
                }
                else
                {
                    sb.Append(' ');
                }
            }
            sb.Append("    '\\0'\n};");
            return sb.ToString();
        }
    }
}
