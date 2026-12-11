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
            string globalsContent = ReadRequiredScript("globals.lua");
            string libContent = ReadRequiredScript("zlualib.lua");
            string xluaCompatContent = ReadRequiredScript("xluacompat.lua");

            var writer = new CodeWriter();
            writer.WriteLine(EmbedLua("kZLuaGlobalsLua", globalsContent));
            writer.WriteLine();
            writer.WriteLine(EmbedLua("kZLuaLibLua", libContent));
            writer.WriteLine();
            writer.WriteLine(EmbedLua("kZLuaXLuaCompatLua", xluaCompatContent));
            writer.Save(Path.Combine(_outputDir, "BuiltinScripts.inc"));
        }

        private static string ReadRequiredScript(string scriptName)
        {
            string path = CommonPaths.GetLuaLibScriptPath(scriptName);
            if (string.IsNullOrEmpty(path) || !File.Exists(path))
            {
                throw new FileNotFoundException(
                    $"[ZLua] BuiltinScriptsCodegen: required built-in Lua script '{scriptName}' not found at '{path}'.",
                    path);
            }

            string content = File.ReadAllText(path, Encoding.UTF8);
            if (string.IsNullOrWhiteSpace(content))
            {
                throw new InvalidDataException(
                    $"[ZLua] BuiltinScriptsCodegen: required built-in Lua script '{scriptName}' at '{path}' is empty.");
            }

            return content;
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
