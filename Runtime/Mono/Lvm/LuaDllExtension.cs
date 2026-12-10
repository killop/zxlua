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

#if ZLUA_USE_LUAJIT || ZLUA_LUAJIT_2_0 || ZLUA_LUAJIT_2_1 || ZLUA_LUA_5_1
#define ZLUA_MONO_LUA51_API
#endif

using System;
using System.Buffers;
using System.Runtime.InteropServices;
using System.Text;
using ZLua.Lvm;
using ZLua.Utils;

namespace ZLua
{
    public static class LuaDllExtension
    {
#if ZLUA_MONO_LUA51_API
        // luaL_loadbufferx is Lua 5.2+ (LuaJIT keeps luaL_loadbuffer).
        [DllImport(LuaDll.LUA_DLL, EntryPoint = "luaL_loadbuffer", CallingConvention = LuaDll.CALLING_CONVENTION)]
        private static unsafe extern int luaL_loadbuffer_utf8(IntPtr luaState, byte* buff, UIntPtr sz, byte* name);
#else
        [DllImport(LuaDll.LUA_DLL, EntryPoint = "luaL_loadbufferx", CallingConvention = LuaDll.CALLING_CONVENTION)]
        private static unsafe extern int luaL_loadbufferx_utf8(IntPtr luaState, byte* buff, UIntPtr sz, byte* name, IntPtr mode);
#endif

        public static int loadstring(IntPtr luaState, string chunk)
        {
            if (chunk == null)
            {
                LuaDll.lua_pushstring(luaState, "chunk is null");
                return LUA_ERRSYNTAX;
            }

            byte[] utf8 = Encoding.UTF8.GetBytes(chunk);
            return loadbuffer(luaState, utf8, chunk);
        }

        public static unsafe int loadbuffer(IntPtr luaState, byte[] buffer, string chunkName)
        {
            if (buffer == null)
            {
                LuaDll.lua_pushstring(luaState, "buffer is null");
                return LUA_ERRSYNTAX;
            }

            byte emptyBuf = 0;
            fixed (byte* pinnedBuf = buffer)
            {
                byte* src = buffer.Length == 0 ? &emptyBuf : pinnedBuf;
                UIntPtr sz = (UIntPtr)buffer.Length;

                if (chunkName == null)
                {
#if ZLUA_MONO_LUA51_API
                    return luaL_loadbuffer_utf8(luaState, src, sz, null);
#else
                    return luaL_loadbufferx_utf8(luaState, src, sz, null, IntPtr.Zero);
#endif
                }

                int nameBytes = Encoding.UTF8.GetByteCount(chunkName);
                if (nameBytes < 256)
                {
                    byte* nameBuf = stackalloc byte[nameBytes + 1];
                    fixed (char* chars = chunkName)
                    {
                        int written = Encoding.UTF8.GetBytes(chars, chunkName.Length, nameBuf, nameBytes);
                        nameBuf[written] = 0;
                    }
#if ZLUA_MONO_LUA51_API
                    return luaL_loadbuffer_utf8(luaState, src, sz, nameBuf);
#else
                    return luaL_loadbufferx_utf8(luaState, src, sz, nameBuf, IntPtr.Zero);
#endif
                }

                byte[] rented = ArrayPool<byte>.Shared.Rent(nameBytes + 1);
                try
                {
                    fixed (byte* nameBuf = rented)
                    {
                        fixed (char* chars = chunkName)
                        {
                            int written = Encoding.UTF8.GetBytes(chars, chunkName.Length, nameBuf, nameBytes);
                            nameBuf[written] = 0;
                        }
#if ZLUA_MONO_LUA51_API
                        return luaL_loadbuffer_utf8(luaState, src, sz, nameBuf);
#else
                        return luaL_loadbufferx_utf8(luaState, src, sz, nameBuf, IntPtr.Zero);
#endif
                    }
                }
                finally
                {
                    ArrayPool<byte>.Shared.Return(rented);
                }
            }
        }

        private const int LUA_ERRSYNTAX = 3;

        public static int dostring(IntPtr luaState, string chunk)
        {
            int result = loadstring(luaState, chunk);
            if (result != 0)
            {
                return result;
            }

            return LuaDll.lua_pcall(luaState, 0, LuaConsts.LuaMultiRet, 0);
        }

        public static unsafe string tostring(IntPtr luaState, int index)
        {
            IntPtr strPtr = LuaDll.lua_tolstring(luaState, index, out UIntPtr len);
            if (strPtr == IntPtr.Zero)
            {
                return null;
            }

            return Encoding.UTF8.GetString((byte*)strPtr, (int)len);
        }

        /// <summary>
        /// Safe managed replacement for <c>luaL_checkstring</c> inside managed callbacks:
        /// validates the argument type and throws via <see cref="LuaCallbackBoundary"/>
        /// instead of unwinding managed frames with native <c>longjmp</c>.
        /// </summary>
        internal static string CheckString(IntPtr luaState, int arg)
        {
            LuaDataType type = LuaDll.lua_type(luaState, arg);
            if (type != LuaDataType.String && type != LuaDataType.Number)
            {
                LuaCallbackBoundary.Throw($"bad argument #{arg} (string expected, got {type.ToString().ToLowerInvariant()})");
            }

            return tostring(luaState, arg) ?? string.Empty;
        }

        /// <summary>
        /// Convert through the captured native <c>tostring</c> under <c>lua_pcall</c>.
        /// Leave either the converted string or the original Lua error object on top.
        /// </summary>
        internal static bool TryPushDisplayString(IntPtr luaState, int index)
        {
            index = LuaDll.lua_absindex(luaState, index);
            LuaEnv env = LuaEnv.Active;
            if (env == null)
            {
                throw new InvalidOperationException("Lua environment is not initialized.");
            }

            env.PushDisplayStringFunction(luaState);
            LuaDll.lua_pushvalue(luaState, index);
            if (LuaDll.lua_pcall(luaState, 1, 1, 0) != 0)
            {
                return false;
            }

            // Lua 5.1/JIT tostring may return the metamethod result without checking it.
            // As with luaL_tolstring, numeric results can be converted to strings.
            LuaDataType type = LuaDll.lua_type(luaState, -1);
            if (type != LuaDataType.String && type != LuaDataType.Number)
            {
                LuaDll.lua_pop(luaState, 1);
                LuaDll.lua_pushstring(luaState, "'__tostring' must return a string");
                return false;
            }
            return true;
        }

        /// <summary>Convert a display string without allowing metamethod errors to unwind managed frames.</summary>
        public static string ToDisplayString(IntPtr luaState, int index)
        {
            int top = LuaDll.lua_gettop(luaState);
            try
            {
                if (!TryPushDisplayString(luaState, index))
                {
                    throw new LuaScriptException(tostring(luaState, -1) ?? "Lua value conversion failed.");
                }
                return tostring(luaState, -1) ?? string.Empty;
            }
            finally
            {
                LuaDll.lua_settop(luaState, top);
            }
        }

        /// <summary>
        /// Convert a Lua error object to a non-empty string (never null/empty for pcall failures).
        /// </summary>
        public static string FormatErrorObject(IntPtr luaState, int index)
        {
            int top = LuaDll.lua_gettop(luaState);
            if (index < 0 && index > LuaConsts.LuaRegistryIndex)
            {
                index = top + index + 1;
            }

            try
            {
                // Error objects can themselves have a throwing __tostring. Do not
                // let error reporting introduce another unprotected Lua unwind.
                if (TryPushDisplayString(luaState, index))
                {
                    string message = tostring(luaState, -1);
                    if (!string.IsNullOrEmpty(message))
                    {
                        return message;
                    }
                }
            }
            finally
            {
                LuaDll.lua_settop(luaState, top);
            }

            LuaDataType type = LuaDll.lua_type(luaState, index);
            return "lua pcall failed (error object is " + TypeName(type) + ")";
        }

        private static string TypeName(LuaDataType type)
        {
            switch (type)
            {
            case LuaDataType.Nil:
                return "nil";
            case LuaDataType.Boolean:
                return "boolean";
            case LuaDataType.LightUserData:
                return "userdata";
            case LuaDataType.Number:
                return "number";
            case LuaDataType.String:
                return "string";
            case LuaDataType.Table:
                return "table";
            case LuaDataType.Function:
                return "function";
            case LuaDataType.UserData:
                return "userdata";
            case LuaDataType.Thread:
                return "thread";
            default:
                return "no value";
            }
        }

        public static int error(IntPtr luaState, string msg)
        {
            LuaDll.lua_pushstring(luaState, msg);
            // Editor Mono: native gate calls lua_error after managed returns (all Lua series).
            return LuaCallbackGate.ErrorSentinel;
        }

        public static void RegisterCallback(IntPtr luaState, string globalName, LuaCSFunction func)
        {
            IntPtr function = global::System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(func);
            LuaCallbackGate.PushCFunction(luaState, function);
            LuaDll.lua_setglobal(luaState, globalName);
        }
    }
}
