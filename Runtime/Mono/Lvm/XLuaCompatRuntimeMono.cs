// Mono backend implementation of IXLuaCompatRuntime for XLua.LuaEnv / LuaTable / LuaFunction.

using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using ZLua.DelegateImpl;
using ZLua.Marshaling;
using ZLua.Utils;

namespace ZLua.Lvm
{
    internal static class XLuaCompatRuntimeMono
    {
        private static readonly List<Delegate> s_pinnedBuiltinLoaders = new List<Delegate>();
        private static int s_pgetRef = LuaConsts.LuaNoRef;
        private static int s_psetRef = LuaConsts.LuaNoRef;
        private static int s_envHolderFactoryRef = LuaConsts.LuaNoRef;
        private static IntPtr s_helperState;

        internal static void Shutdown()
        {
            s_pinnedBuiltinLoaders.Clear();
            s_pgetRef = LuaConsts.LuaNoRef;
            s_psetRef = LuaConsts.LuaNoRef;
            s_envHolderFactoryRef = LuaConsts.LuaNoRef;
            s_helperState = IntPtr.Zero;
        }

        private static void EnsureTableAccessHelpers(IntPtr L)
        {
            if (s_helperState == L && s_pgetRef > 0 && s_psetRef > 0 && s_envHolderFactoryRef > 0)
            {
                return;
            }

            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                byte[] pgetCode = System.Text.Encoding.ASCII.GetBytes("return function(t, k) return t[k] end");
                if (LuaDllExtension.loadbuffer(L, pgetCode, "=zlua_pget") == 0 && LuaDll.lua_pcall(L, 0, 1, 0) == 0)
                {
                    s_pgetRef = LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex);
                }

                byte[] psetCode = System.Text.Encoding.ASCII.GetBytes("return function(t, k, v) t[k] = v end");
                if (LuaDllExtension.loadbuffer(L, psetCode, "=zlua_pset") == 0 && LuaDll.lua_pcall(L, 0, 1, 0) == 0)
                {
                    s_psetRef = LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex);
                }

                byte[] envFactoryCode = System.Text.Encoding.ASCII.GetBytes("return function(e) return function() return e end end");
                if (LuaDllExtension.loadbuffer(L, envFactoryCode, "=zlua_envholder") == 0 && LuaDll.lua_pcall(L, 0, 1, 0) == 0)
                {
                    s_envHolderFactoryRef = LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex);
                }

                s_helperState = L;
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        /// <summary>
        /// Expects [table, key] on top of stack; pops key and pushes table[key].
        /// Uses lua_rawget directly when table has no metatable; otherwise runs inside lua_pcall.
        /// </summary>
        private static LuaDataType ProtectedGetTable(IntPtr L)
        {
            if (LuaDll.lua_istable(L, -2))
            {
                if (LuaDll.lua_getmetatable(L, -2) == 0)
                {
                    LuaDll.lua_rawget(L, -2);
                    return LuaDll.lua_type(L, -1);
                }

                LuaDll.lua_pop(L, 1);
            }

            EnsureTableAccessHelpers(L);
            // Stack: [..., tbl, key]
            int keyIdx = LuaDll.lua_gettop(L);
            int tblIdx = keyIdx - 1;
            LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, s_pgetRef);
            LuaDll.lua_pushvalue(L, tblIdx);
            LuaDll.lua_pushvalue(L, keyIdx);
            if (LuaDll.lua_pcall(L, 2, 1, 0) != 0)
            {
                string err = LuaDllExtension.FormatErrorObject(L, -1);
                LuaDll.lua_pop(L, 2); // pop err & key
                throw new XLua.LuaException(err);
            }

            // Stack: [..., tbl, key, val] -> remove key so stack is [..., tbl, val]
            LuaDll.lua_remove(L, keyIdx);
            return LuaDll.lua_type(L, -1);
        }

        /// <summary>
        /// Expects [table, key, val] on top of stack; pops key and val, leaving table on top.
        /// Validates null/NaN keys, uses lua_rawset directly when table has no metatable, otherwise lua_pcall.
        /// </summary>
        private static void ProtectedSetTable(IntPtr L)
        {
            LuaDataType keyType = LuaDll.lua_type(L, -2);
            if (keyType == LuaDataType.Nil)
            {
                LuaDll.lua_pop(L, 2);
                throw new ArgumentNullException("key", "Lua table key cannot be nil.");
            }

            if (keyType == LuaDataType.Number && double.IsNaN(LuaDll.lua_tonumber(L, -2)))
            {
                LuaDll.lua_pop(L, 2);
                throw new ArgumentException("Lua table key cannot be NaN.", "key");
            }

            if (LuaDll.lua_istable(L, -3))
            {
                if (LuaDll.lua_getmetatable(L, -3) == 0)
                {
                    LuaDll.lua_rawset(L, -3);
                    return;
                }

                LuaDll.lua_pop(L, 1);
            }

            EnsureTableAccessHelpers(L);
            int valIdx = LuaDll.lua_gettop(L);
            int keyIdx = valIdx - 1;
            int tblIdx = valIdx - 2;
            LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, s_psetRef);
            LuaDll.lua_pushvalue(L, tblIdx);
            LuaDll.lua_pushvalue(L, keyIdx);
            LuaDll.lua_pushvalue(L, valIdx);
            if (LuaDll.lua_pcall(L, 3, 0, 0) != 0)
            {
                string err = LuaDllExtension.FormatErrorObject(L, -1);
                LuaDll.lua_pop(L, 3); // pop err, val, key
                throw new XLua.LuaException(err);
            }

            LuaDll.lua_pop(L, 2); // pop val, key; leave tbl
        }

        internal static object[] DoString(LuaEnv env, byte[] chunk, string chunkName, int envTableRef)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            LuaPrintBuffer.EnterManagedPcall();
            try
            {
                env.PushErrorHandler(L);
                int errFunc = oldTop + 1;

                if (LuaDllExtension.loadbuffer(L, chunk, chunkName ?? "chunk") != 0)
                {
                    string loadErr = LuaDllExtension.FormatErrorObject(L, -1);
                    throw new XLua.LuaException(loadErr);
                }

                if (envTableRef > 0)
                {
                    SetChunkEnv(L, -1, envTableRef, isLoadedChunk: true);
                }

                if (LuaDll.lua_pcall(L, 0, LuaConsts.LuaMultiRet, errFunc) != 0)
                {
                    string runErr = LuaDllExtension.FormatErrorObject(L, -1);
                    throw new XLua.LuaException(runErr);
                }

                LuaDll.lua_remove(L, errFunc);
                return PopResults(L, oldTop, null);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
                LuaPrintBuffer.LeaveManagedPcall();
            }
        }

        internal static object LoadString(LuaEnv env, byte[] chunk, string chunkName, int envTableRef, Type returnType)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                if (LuaDllExtension.loadbuffer(L, chunk, chunkName ?? "chunk") != 0)
                {
                    string loadErr = LuaDllExtension.FormatErrorObject(L, -1);
                    throw new XLua.LuaException(loadErr);
                }

                if (envTableRef > 0)
                {
                    SetChunkEnv(L, -1, envTableRef, isLoadedChunk: true);
                }

                if (returnType == typeof(XLua.LuaFunction))
                {
                    int funcRef = LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex);
                    return XLua.LuaBase.CreateFunction(funcRef);
                }

                if (typeof(Delegate).IsAssignableFrom(returnType))
                {
                    return DelegateMarshal.Pop(L, -1, returnType);
                }

                throw new InvalidOperationException(returnType.Name + " is not a delegate type nor LuaFunction");
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static int GetGlobalTableRef(LuaEnv env)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_getglobal(L, "_G");
                return LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static int NewTableRef(LuaEnv env)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_createtable(L, 0, 0);
                return LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static int CloneRef(LuaEnv env, int luaRef)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, luaRef);
                return LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static void ReleaseRef(LuaEnv env, long domainId, int luaRef, bool fromFinalizer)
        {
            if (env == null || !env.IsAlive || domainId == 0 || env.DomainId != domainId || luaRef <= 0)
            {
                return;
            }

            if (fromFinalizer)
            {
                env.AddPendingRef(luaRef);
            }
            else
            {
                LuaMainThread.EnsureMainThread();
                if (env.IsAlive && env.DomainId == domainId)
                {
                    LuaDll.luaL_unref(env.L, LuaConsts.LuaRegistryIndex, luaRef);
                }
            }
        }

        internal static bool RefEquals(LuaEnv env, int refA, int refB)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, refA);
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, refB);
                return LuaDll.lua_rawequal(L, -1, -2) != 0;
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static int RefHashCode(LuaEnv env, int luaRef)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, luaRef);
                IntPtr ptr = LuaDll.lua_topointer(L, -1);
                return ptr.GetHashCode();
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static object TableGet(LuaEnv env, int tableRef, object key, Type valueType, out bool found)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                PushAny(L, key);
                LuaDataType vt = ProtectedGetTable(L);
                if (vt == LuaDataType.Nil)
                {
                    found = false;
                    return null;
                }

                found = true;
                return PopTypedValue(L, -1, valueType);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static void TableSet(LuaEnv env, int tableRef, object key, object value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                PushAny(L, key);
                PushAny(L, value);
                ProtectedSetTable(L);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        private const int AsciiKeyStackCap = 128;

        private static unsafe bool TryEncodeAsciiZ(string key, byte* buf)
        {
            int len = key.Length;
            for (int i = 0; i < len; i++)
            {
                char c = key[i];
                if (c == '\0' || c > 0x7F)
                {
                    return false;
                }

                buf[i] = (byte)c;
            }

            buf[len] = 0;
            return true;
        }

        /// <summary>
        /// Raw-only fast field lookup (never invokes __index, preventing double __index invocation
        /// when fast TryGet returns false and LuaTable.Get falls back to TableGet).
        /// </summary>
        private static unsafe LuaDataType PushTableAndRawGetField(IntPtr L, int tableRef, string key)
        {
            LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
            if (key == null)
            {
                LuaDll.lua_pushnil(L);
                return LuaDataType.Nil;
            }

            BytesMarshal.PushStringAsOctets(L, key);
            LuaDll.lua_rawget(L, -2);
            return LuaDll.lua_type(L, -1);
        }

        internal static bool TableTryGetIntByString(LuaEnv env, int tableRef, string key, out int value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            if (LuaDll.lua_checkstack(L, 4) == 0)
            {
                throw new XLua.LuaException("zlua: Lua stack overflow");
            }

            try
            {
                LuaDataType vt = PushTableAndRawGetField(L, tableRef, key);
                if (vt == LuaDataType.Number)
                {
                    if (LuaDll.lua_try_tointeger(L, -1, out long lv))
                    {
                        if (lv >= int.MinValue && lv <= int.MaxValue)
                        {
                            value = (int)lv;
                            return true;
                        }
                    }
                    else
                    {
                        double dv = LuaDll.lua_tonumber(L, -1);
                        if (!double.IsNaN(dv) && !double.IsInfinity(dv) && dv >= int.MinValue && dv <= int.MaxValue)
                        {
                            value = (int)dv;
                            return true;
                        }
                    }
                }

                value = 0;
                return false;
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static bool TableTryGetLongByString(LuaEnv env, int tableRef, string key, out long value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            if (LuaDll.lua_checkstack(L, 4) == 0)
            {
                throw new XLua.LuaException("zlua: Lua stack overflow");
            }

            try
            {
                LuaDataType vt = PushTableAndRawGetField(L, tableRef, key);
                if (vt == LuaDataType.Number)
                {
                    if (LuaDll.lua_try_tointeger(L, -1, out long lv))
                    {
                        value = lv;
                        return true;
                    }

                    double dv = LuaDll.lua_tonumber(L, -1);
                    if (!double.IsNaN(dv) && !double.IsInfinity(dv) && dv >= -9223372036854775808.0 && dv < 9223372036854775808.0)
                    {
                        value = (long)dv;
                        return true;
                    }
                }
                else if (vt == LuaDataType.UserData && ObjectRegistry.TryGetObject(L, -1, out object boxed))
                {
                    if (boxed is long bl)
                    {
                        value = bl;
                        return true;
                    }
                    if (boxed is ulong bul && bul <= (ulong)long.MaxValue)
                    {
                        value = (long)bul;
                        return true;
                    }
                }

                value = 0;
                return false;
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static bool TableTryGetFloatByString(LuaEnv env, int tableRef, string key, out float value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            if (LuaDll.lua_checkstack(L, 4) == 0)
            {
                throw new XLua.LuaException("zlua: Lua stack overflow");
            }

            try
            {
                LuaDataType vt = PushTableAndRawGetField(L, tableRef, key);
                if (vt == LuaDataType.Number)
                {
                    value = (float)LuaDll.lua_tonumber(L, -1);
                    return true;
                }

                value = 0f;
                return false;
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static bool TableTryGetDoubleByString(LuaEnv env, int tableRef, string key, out double value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            if (LuaDll.lua_checkstack(L, 4) == 0)
            {
                throw new XLua.LuaException("zlua: Lua stack overflow");
            }

            try
            {
                LuaDataType vt = PushTableAndRawGetField(L, tableRef, key);
                if (vt == LuaDataType.Number)
                {
                    value = LuaDll.lua_tonumber(L, -1);
                    return true;
                }

                value = 0.0;
                return false;
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static bool TableTryGetBoolByString(LuaEnv env, int tableRef, string key, out bool value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            if (LuaDll.lua_checkstack(L, 4) == 0)
            {
                throw new XLua.LuaException("zlua: Lua stack overflow");
            }

            try
            {
                LuaDataType vt = PushTableAndRawGetField(L, tableRef, key);
                if (vt == LuaDataType.Boolean)
                {
                    value = LuaDll.lua_toboolean(L, -1) != 0;
                    return true;
                }

                value = false;
                return false;
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static bool TableTryGetStringByString(LuaEnv env, int tableRef, string key, out string value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            if (LuaDll.lua_checkstack(L, 4) == 0)
            {
                throw new XLua.LuaException("zlua: Lua stack overflow");
            }

            try
            {
                LuaDataType vt = PushTableAndRawGetField(L, tableRef, key);
                if (vt == LuaDataType.String)
                {
                    value = LuaDllExtension.tostring(L, -1);
                    return true;
                }

                if (vt == LuaDataType.Nil)
                {
                    if (LuaDll.lua_getmetatable(L, -2) == 0)
                    {
                        value = null;
                        return true;
                    }

                    LuaDll.lua_pop(L, 1);
                }

                value = null;
                return false;
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static unsafe void TableSetIntByString(LuaEnv env, int tableRef, string key, int value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                BytesMarshal.PushStringAsOctets(L, key);
                LuaDll.lua_pushinteger(L, value);
                ProtectedSetTable(L);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static unsafe void TableSetLongByString(LuaEnv env, int tableRef, string key, long value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                BytesMarshal.PushStringAsOctets(L, key);
                PrimitiveMarshal.PushInt64(L, value);
                ProtectedSetTable(L);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static unsafe void TableSetFloatByString(LuaEnv env, int tableRef, string key, float value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                BytesMarshal.PushStringAsOctets(L, key);
                LuaDll.lua_pushnumber(L, value);
                ProtectedSetTable(L);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static unsafe void TableSetDoubleByString(LuaEnv env, int tableRef, string key, double value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                BytesMarshal.PushStringAsOctets(L, key);
                LuaDll.lua_pushnumber(L, value);
                ProtectedSetTable(L);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static unsafe void TableSetBoolByString(LuaEnv env, int tableRef, string key, bool value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                BytesMarshal.PushStringAsOctets(L, key);
                LuaDll.lua_pushboolean(L, value ? 1 : 0);
                ProtectedSetTable(L);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static unsafe void TableSetStringByString(LuaEnv env, int tableRef, string key, string value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                BytesMarshal.PushStringAsOctets(L, key);
                PrimitiveMarshal.PushString(L, value);
                ProtectedSetTable(L);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static bool TableTryGetIntByInt(LuaEnv env, int tableRef, int key, out int value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            if (LuaDll.lua_checkstack(L, 4) == 0)
            {
                throw new XLua.LuaException("zlua: Lua stack overflow");
            }

            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                LuaDll.lua_pushinteger(L, key);
                LuaDll.lua_rawget(L, -2);
                LuaDataType vt = LuaDll.lua_type(L, -1);
                if (vt == LuaDataType.Number)
                {
                    if (LuaDll.lua_try_tointeger(L, -1, out long lv))
                    {
                        if (lv >= int.MinValue && lv <= int.MaxValue)
                        {
                            value = (int)lv;
                            return true;
                        }
                    }
                    else
                    {
                        double dv = LuaDll.lua_tonumber(L, -1);
                        if (!double.IsNaN(dv) && !double.IsInfinity(dv) && dv >= int.MinValue && dv <= int.MaxValue)
                        {
                            value = (int)dv;
                            return true;
                        }
                    }
                }

                value = 0;
                return false;
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static bool TableTryGetDoubleByInt(LuaEnv env, int tableRef, int key, out double value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            if (LuaDll.lua_checkstack(L, 4) == 0)
            {
                throw new XLua.LuaException("zlua: Lua stack overflow");
            }

            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                LuaDll.lua_pushinteger(L, key);
                LuaDll.lua_rawget(L, -2);
                LuaDataType vt = LuaDll.lua_type(L, -1);
                if (vt == LuaDataType.Number)
                {
                    value = LuaDll.lua_tonumber(L, -1);
                    return true;
                }

                value = 0.0;
                return false;
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static bool TableTryGetStringByInt(LuaEnv env, int tableRef, int key, out string value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            if (LuaDll.lua_checkstack(L, 4) == 0)
            {
                throw new XLua.LuaException("zlua: Lua stack overflow");
            }

            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                LuaDll.lua_pushinteger(L, key);
                LuaDll.lua_rawget(L, -2);
                LuaDataType vt = LuaDll.lua_type(L, -1);
                if (vt == LuaDataType.String)
                {
                    value = LuaDllExtension.tostring(L, -1);
                    return true;
                }

                if (vt == LuaDataType.Nil)
                {
                    if (LuaDll.lua_getmetatable(L, -2) == 0)
                    {
                        value = null;
                        return true;
                    }

                    LuaDll.lua_pop(L, 1);
                }

                value = null;
                return false;
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static void TableSetIntByInt(LuaEnv env, int tableRef, int key, int value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                LuaDll.lua_pushinteger(L, key);
                LuaDll.lua_pushinteger(L, value);
                ProtectedSetTable(L);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static void TableSetDoubleByInt(LuaEnv env, int tableRef, int key, double value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                LuaDll.lua_pushinteger(L, key);
                LuaDll.lua_pushnumber(L, value);
                ProtectedSetTable(L);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static void TableSetStringByInt(LuaEnv env, int tableRef, int key, string value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                LuaDll.lua_pushinteger(L, key);
                PrimitiveMarshal.PushString(L, value);
                ProtectedSetTable(L);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static bool TableContainsKey(LuaEnv env, int tableRef, object key)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                PushAny(L, key);
                return ProtectedGetTable(L) != LuaDataType.Nil;
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static object TableGetInPath(LuaEnv env, int tableRef, string path, Type valueType, out bool found)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                if (string.IsNullOrEmpty(path))
                {
                    found = false;
                    return null;
                }

                string[] parts = path.Split('.');
                for (int i = 0; i < parts.Length; i++)
                {
                    LuaDataType curType = LuaDll.lua_type(L, -1);
                    if (curType != LuaDataType.Table && curType != LuaDataType.UserData)
                    {
                        found = false;
                        return null;
                    }

                    BytesMarshal.PushStringAsOctets(L, parts[i]);
                    LuaDataType vt = ProtectedGetTable(L);
                    LuaDll.lua_remove(L, -2);
                    if (vt == LuaDataType.Nil)
                    {
                        found = false;
                        return null;
                    }
                }

                found = true;
                return PopTypedValue(L, -1, valueType);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static void TableSetInPath(LuaEnv env, int tableRef, string path, object value)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                if (string.IsNullOrEmpty(path))
                {
                    throw new ArgumentException("path must be non-empty", nameof(path));
                }

                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                string[] parts = path.Split('.');
                for (int i = 0; i < parts.Length - 1; i++)
                {
                    BytesMarshal.PushStringAsOctets(L, parts[i]);
                    LuaDataType vt = ProtectedGetTable(L);
                    if (vt != LuaDataType.Table && vt != LuaDataType.UserData)
                    {
                        throw new XLua.LuaException($"SetInPath failed: '{parts[i]}' in '{path}' is not indexable");
                    }

                    LuaDll.lua_remove(L, -2);
                }

                BytesMarshal.PushStringAsOctets(L, parts[parts.Length - 1]);
                PushAny(L, value);
                ProtectedSetTable(L);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static int TableLength(LuaEnv env, int tableRef)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                return (int)LuaDll.lua_rawlen(L, -1);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static void TableSetMetaTable(LuaEnv env, int tableRef, int metaTableRef)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                if (metaTableRef > 0)
                {
                    LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, metaTableRef);
                }
                else
                {
                    LuaDll.lua_pushnil(L);
                }

                LuaDll.lua_setmetatable(L, -2);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static object TableCast(LuaEnv env, int tableRef, Type targetType)
        {
            LuaMainThread.EnsureMainThread();
            if (targetType.IsInterface)
            {
                IntPtr L = env.L;
                int oldTop = LuaDll.lua_gettop(L);
                try
                {
                    LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                    if (!LuaDll.lua_istable(L, -1))
                    {
                        return null;
                    }

                    int ownedRef = LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex);
                    XLua.LuaTable ownedTable = XLua.LuaBase.CreateTable(ownedRef);
                    object proxy = LuaTableInterfaceProxyFactory.Create(targetType, ownedTable);
                    if (proxy == null)
                    {
                        ownedTable.Dispose();
                    }

                    return proxy;
                }
                finally
                {
                    LuaDll.lua_settop(L, oldTop);
                }
            }

            if (targetType.IsArray && targetType.GetArrayRank() == 1)
            {
                IntPtr L = env.L;
                int oldTop = LuaDll.lua_gettop(L);
                try
                {
                    LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                    return ArrayMarshal.PopSzArray(L, -1, targetType);
                }
                finally
                {
                    LuaDll.lua_settop(L, oldTop);
                }
            }

            return null;
        }

        internal static object[] TableGetKeys(LuaEnv env, int tableRef, Type keyType)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            var keys = new List<object>();
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                int tblIdx = LuaDll.lua_gettop(L);
                LuaDll.lua_pushnil(L);
                while (LuaDll.lua_next(L, tblIdx) != 0)
                {
                    if (TryPopValue(L, -2, keyType, out object keyVal))
                    {
                        keys.Add(keyVal);
                    }

                    LuaDll.lua_pop(L, 1);
                }

                return keys.ToArray();
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static void TableGetEntries(
            LuaEnv env,
            int tableRef,
            Type keyType,
            Type valueType,
            out object[] keys,
            out object[] values)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            var keyList = new List<object>();
            var valList = new List<object>();
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, tableRef);
                int tblIdx = LuaDll.lua_gettop(L);
                LuaDll.lua_pushnil(L);
                while (LuaDll.lua_next(L, tblIdx) != 0)
                {
                    if (TryPopValue(L, -2, keyType, out object k) && TryPopValue(L, -1, valueType, out object v))
                    {
                        keyList.Add(k);
                        valList.Add(v);
                    }

                    LuaDll.lua_pop(L, 1);
                }

                keys = keyList.ToArray();
                values = valList.ToArray();
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static object[] FunctionCall(LuaEnv env, int funcRef, object[] args, Type[] returnTypes)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            int nArgs = args != null ? args.Length : 0;
            int nResults = returnTypes != null ? returnTypes.Length : LuaConsts.LuaMultiRet;
            int neededSlots = nArgs + (nResults > 0 ? nResults : 0) + 4;
            if (LuaDll.lua_checkstack(L, neededSlots) == 0)
            {
                throw new XLua.LuaException("zlua: Lua stack overflow");
            }

            LuaPrintBuffer.EnterManagedPcall();
            try
            {
                env.PushErrorHandler(L);
                int errFunc = oldTop + 1;

                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, funcRef);
                if (args != null)
                {
                    for (int i = 0; i < nArgs; i++)
                    {
                        PushAny(L, args[i]);
                    }
                }

                if (LuaDll.lua_pcall(L, nArgs, nResults, errFunc) != 0)
                {
                    string err = LuaDllExtension.FormatErrorObject(L, -1);
                    throw new XLua.LuaException(err);
                }

                LuaDll.lua_remove(L, errFunc);
                return PopResults(L, oldTop, returnTypes);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
                LuaPrintBuffer.LeaveManagedPcall();
            }
        }

        internal static Delegate FunctionCastDelegate(LuaEnv env, int funcRef, Type delegateType, bool allowNilValueReturn = false)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, funcRef);
                if (LuaDll.lua_type(L, -1) != LuaDataType.Function)
                {
                    throw new InvalidCastException("Lua reference is not a function");
                }

                if (!allowNilValueReturn)
                {
                    return DelegateMarshal.Pop(L, -1, delegateType);
                }

                int ownedRef = LuaDelegateBinder.CreateFunctionRef(L, -1);
                try
                {
                    return LuaDelegateBinder.Create(env, delegateType, ownedRef, allowNilValueReturn: true);
                }
                catch
                {
                    if (ownedRef != LuaConsts.LuaNoRef)
                    {
                        LuaDll.luaL_unref(L, LuaConsts.LuaRegistryIndex, ownedRef);
                    }

                    throw;
                }
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static void FunctionSetEnv(LuaEnv env, int funcRef, int envTableRef)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, funcRef);
                SetChunkEnv(L, -1, envTableRef, isLoadedChunk: false);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static int LuaGc(LuaEnv env, int what, int data)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                if (LuaDll.lua_getglobal(L, "collectgarbage") != LuaDataType.Function)
                {
                    return 0;
                }

                switch ((XLua.LuaGCOptions)what)
                {
                    case XLua.LuaGCOptions.LUA_GCSTOP:
                        LuaDll.lua_pushstring(L, "stop");
                        LuaDll.lua_pcall(L, 1, 1, 0);
                        return 0;

                    case XLua.LuaGCOptions.LUA_GCRESTART:
                        LuaDll.lua_pushstring(L, "restart");
                        LuaDll.lua_pcall(L, 1, 1, 0);
                        return 0;

                    case XLua.LuaGCOptions.LUA_GCCOLLECT:
                        LuaDll.lua_pushstring(L, "collect");
                        LuaDll.lua_pcall(L, 1, 1, 0);
                        return 0;

                    case XLua.LuaGCOptions.LUA_GCCOUNT:
                        LuaDll.lua_pushstring(L, "count");
                        if (LuaDll.lua_pcall(L, 1, 1, 0) == 0 && LuaDll.lua_type(L, -1) == LuaDataType.Number)
                        {
                            return (int)LuaDll.lua_tonumber(L, -1);
                        }

                        return 0;

                    case XLua.LuaGCOptions.LUA_GCCOUNTB:
                        LuaDll.lua_pushstring(L, "count");
                        if (LuaDll.lua_pcall(L, 1, 1, 0) == 0 && LuaDll.lua_type(L, -1) == LuaDataType.Number)
                        {
                            double kb = LuaDll.lua_tonumber(L, -1);
                            return (int)((kb - Math.Floor(kb)) * 1024.0);
                        }

                        return 0;

                    case XLua.LuaGCOptions.LUA_GCSTEP:
                        LuaDll.lua_pushstring(L, "step");
                        LuaDll.lua_pushinteger(L, data);
                        if (LuaDll.lua_pcall(L, 2, 1, 0) == 0)
                        {
                            return LuaDll.lua_toboolean(L, -1) != 0 ? 1 : 0;
                        }

                        return 0;

                    case XLua.LuaGCOptions.LUA_GCSETPAUSE:
                        if (LuaDll.IsLua55)
                        {
                            LuaDll.lua_pushstring(L, "param");
                            LuaDll.lua_pushstring(L, "pause");
                            LuaDll.lua_pushinteger(L, data);
                            if (LuaDll.lua_pcall(L, 3, 1, 0) == 0 && LuaDll.lua_type(L, -1) == LuaDataType.Number)
                            {
                                return (int)LuaDll.lua_tointeger(L, -1);
                            }

                            throw new XLua.LuaException(LuaDllExtension.FormatErrorObject(L, -1));
                        }

                        LuaDll.lua_pushstring(L, "setpause");
                        LuaDll.lua_pushinteger(L, data);
                        if (LuaDll.lua_pcall(L, 2, 1, 0) == 0 && LuaDll.lua_type(L, -1) == LuaDataType.Number)
                        {
                            return (int)LuaDll.lua_tointeger(L, -1);
                        }

                        return 200;

                    case XLua.LuaGCOptions.LUA_GCSETSTEPMUL:
                        if (LuaDll.IsLua55)
                        {
                            LuaDll.lua_pushstring(L, "param");
                            LuaDll.lua_pushstring(L, "stepmul");
                            LuaDll.lua_pushinteger(L, data);
                            if (LuaDll.lua_pcall(L, 3, 1, 0) == 0 && LuaDll.lua_type(L, -1) == LuaDataType.Number)
                            {
                                return (int)LuaDll.lua_tointeger(L, -1);
                            }

                            throw new XLua.LuaException(LuaDllExtension.FormatErrorObject(L, -1));
                        }

                        LuaDll.lua_pushstring(L, "setstepmul");
                        LuaDll.lua_pushinteger(L, data);
                        if (LuaDll.lua_pcall(L, 2, 1, 0) == 0 && LuaDll.lua_type(L, -1) == LuaDataType.Number)
                        {
                            return (int)LuaDll.lua_tointeger(L, -1);
                        }

                        return 200;

                    default:
                        return 0;
                }
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        internal static void AddBuiltinLoader(LuaEnv env, string name, Delegate initer)
        {
            LuaMainThread.EnsureMainThread();
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                s_pinnedBuiltinLoaders.Add(initer);
                if (LuaDll.lua_getglobal(L, "package") != LuaDataType.Table)
                {
                    return;
                }

                if (LuaDll.lua_getfield(L, -1, "preload") != LuaDataType.Table)
                {
                    return;
                }

                LuaCSFunction guarded;
                if (initer is XLua.LuaDLL.lua_CSFunction csFn)
                {
                    guarded = state =>
                    {
                        LuaCallbackBoundary.Enter();
                        try
                        {
                            try
                            {
                                return csFn(state);
                            }
                            catch (Exception ex)
                            {
                                return LuaCallbackBoundary.ToLuaError(state, ex);
                            }
                        }
                        finally
                        {
                            LuaCallbackBoundary.Leave();
                        }
                    };
                }
                else
                {
                    guarded = state =>
                    {
                        LuaCallbackBoundary.Enter();
                        try
                        {
                            try
                            {
                                object ret = initer.DynamicInvoke(state);
                                return ret is int count ? count : 0;
                            }
                            catch (Exception ex)
                            {
                                return LuaCallbackBoundary.ToLuaError(state, ex);
                            }
                        }
                        finally
                        {
                            LuaCallbackBoundary.Leave();
                        }
                    };
                }

                s_pinnedBuiltinLoaders.Add(guarded);
                IntPtr fnPtr = Marshal.GetFunctionPointerForDelegate(guarded);
                LuaCallbackGate.PushCFunction(L, fnPtr);
                BytesMarshal.PushStringAsOctets(L, name);
                LuaDll.lua_insert(L, -2);
                ProtectedSetTable(L);
            }
            finally
            {
                LuaDll.lua_settop(L, oldTop);
            }
        }

        private static void SetChunkEnv(IntPtr L, int funcIdx, int envTableRef, bool isLoadedChunk)
        {
            if (envTableRef <= 0)
            {
                return;
            }

            int absFunc = LuaDll.lua_absindex(L, funcIdx);
            LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, envTableRef);
            if (!LuaDll.lua_istable(L, -1))
            {
                LuaDll.lua_pop(L, 1);
                throw new ArgumentException("Environment must be a Lua table.", nameof(envTableRef));
            }
#if ZLUA_LUA_5_1 || ZLUA_USE_LUAJIT || ZLUA_LUAJIT_2_0 || ZLUA_LUAJIT_2_1
            LuaDll.lua_setfenv(L, absFunc);
#else
            // Lua 5.2+: search strictly for "_ENV"; only fall back to upvalue 1 on stripped loaded chunks.
            int upIdx = 1;
            int envUpIdx = 0;
            while (true)
            {
                IntPtr namePtr = LuaDll.lua_getupvalue(L, absFunc, upIdx);
                if (namePtr == IntPtr.Zero)
                {
                    break;
                }

                LuaDll.lua_pop(L, 1);
                string upName = Marshal.PtrToStringAnsi(namePtr);
                if (upName == "_ENV")
                {
                    envUpIdx = upIdx;
                    break;
                }

                if (isLoadedChunk && upIdx == 1 && string.IsNullOrEmpty(upName))
                {
                    envUpIdx = 1;
                }

                upIdx++;
            }

            if (envUpIdx == 0)
            {
                // Closure does not capture _ENV: preserve all captured locals untouched.
                LuaDll.lua_pop(L, 1);
                return;
            }

            if (isLoadedChunk)
            {
                if (LuaDll.lua_setupvalue(L, absFunc, envUpIdx) == IntPtr.Zero)
                {
                    LuaDll.lua_pop(L, 1);
                }

                return;
            }

            // Existing closure may share its _ENV UpVal with sibling closures: detach via lua_upvaluejoin.
            EnsureTableAccessHelpers(L);
            int envIdx = LuaDll.lua_gettop(L);
            LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, s_envHolderFactoryRef);
            LuaDll.lua_pushvalue(L, envIdx);
            if (LuaDll.lua_pcall(L, 1, 1, 0) != 0)
            {
                string err = LuaDllExtension.FormatErrorObject(L, -1);
                LuaDll.lua_pop(L, 2);
                throw new XLua.LuaException(err);
            }

            int holderIdx = LuaDll.lua_gettop(L);
            LuaDll.lua_upvaluejoin(L, absFunc, envUpIdx, holderIdx, 1);
            LuaDll.lua_pop(L, 2); // pop holder and env
#endif
        }

        private static void PushAny(IntPtr L, object value)
        {
            if (value == null)
            {
                LuaDll.lua_pushnil(L);
                return;
            }

            if (value is byte[] bytes)
            {
                BytesMarshal.PushByteArray(L, bytes);
                return;
            }

            TypedMarshal.PushObject(L, value, value.GetType());
        }

        internal static object PopDelegateValue(IntPtr L, int idx, Type targetType)
        {
            int absIdx = LuaDll.lua_absindex(L, idx);
            LuaDataType luaType = LuaDll.lua_type(L, absIdx);
            if (luaType == LuaDataType.Nil)
            {
                return targetType != null && targetType.IsValueType ? Activator.CreateInstance(targetType) : null;
            }

            return PopTypedValue(L, absIdx, targetType);
        }

        private static object PopTypedValue(IntPtr L, int idx, Type targetType)
        {
            LuaDataType luaType = LuaDll.lua_type(L, idx);
            if (luaType == LuaDataType.Nil)
            {
                return null;
            }

            if (targetType == null || targetType == typeof(object))
            {
                return PopUntypedValue(L, idx);
            }

            if (targetType == typeof(XLua.LuaTable))
            {
                if (luaType != LuaDataType.Table)
                {
                    return null;
                }

                LuaDll.lua_pushvalue(L, idx);
                return XLua.LuaBase.CreateTable(LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex));
            }

            if (targetType == typeof(XLua.LuaFunction))
            {
                if (luaType != LuaDataType.Function)
                {
                    return null;
                }

                LuaDll.lua_pushvalue(L, idx);
                return XLua.LuaBase.CreateFunction(LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex));
            }

            if (targetType == typeof(byte[]) && luaType == LuaDataType.String)
            {
                return BytesMarshal.ReadByteArray(L, idx);
            }

            if (targetType == typeof(decimal) && luaType == LuaDataType.Number)
            {
                return (decimal)LuaDll.lua_tonumber(L, idx);
            }

            if (luaType == LuaDataType.Table
                && !targetType.IsArray
                && !StructMarshal.IsStructType(targetType)
                && targetType != typeof(XLua.LuaBase))
            {
                // Delegate generic Dictionary / List / POCO casting to LuaTable.CastToType
                LuaDll.lua_pushvalue(L, idx);
                XLua.LuaTable tbl = XLua.LuaBase.CreateTable(LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex));
                try
                {
                    return tbl.CastToType(targetType);
                }
                finally
                {
                    tbl.Dispose();
                }
            }

            return TypedMarshal.PopObject(L, idx, targetType);
        }

        private static bool TryPopValue(IntPtr L, int idx, Type targetType, out object value)
        {
            value = null;
            LuaDataType luaType = LuaDll.lua_type(L, idx);
            if (targetType == typeof(object))
            {
                value = PopUntypedValue(L, idx);
                return true;
            }

            if (targetType == typeof(string))
            {
                if (luaType != LuaDataType.String)
                {
                    return false;
                }

                value = LuaDllExtension.tostring(L, idx);
                return true;
            }

            if (targetType == typeof(XLua.LuaTable))
            {
                if (luaType != LuaDataType.Table)
                {
                    return false;
                }

                LuaDll.lua_pushvalue(L, idx);
                value = XLua.LuaBase.CreateTable(LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex));
                return true;
            }

            if (targetType == typeof(XLua.LuaFunction))
            {
                if (luaType != LuaDataType.Function)
                {
                    return false;
                }

                LuaDll.lua_pushvalue(L, idx);
                value = XLua.LuaBase.CreateFunction(LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex));
                return true;
            }

            if (targetType == typeof(XLua.LuaUserData))
            {
                if (luaType != LuaDataType.UserData)
                {
                    return false;
                }

                LuaDll.lua_pushvalue(L, idx);
                value = XLua.LuaBase.CreateUserData(LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex));
                return true;
            }

            if (targetType.IsPrimitive && targetType != typeof(bool))
            {
                if (luaType != LuaDataType.Number)
                {
                    return false;
                }

                try
                {
                    value = TypedMarshal.PopObject(L, idx, targetType);
                    return true;
                }
                catch
                {
                    value = null;
                    return false;
                }
            }

            if (targetType == typeof(bool))
            {
                if (luaType != LuaDataType.Boolean)
                {
                    return false;
                }

                value = LuaDll.lua_toboolean(L, idx) != 0;
                return true;
            }

            try
            {
                value = PopTypedValue(L, idx, targetType);
                return value != null;
            }
            catch
            {
                value = null;
                return false;
            }
        }

        private static object PopUntypedValue(IntPtr L, int idx)
        {
            LuaDataType t = LuaDll.lua_type(L, idx);
            switch (t)
            {
                case LuaDataType.Nil:
                    return null;
                case LuaDataType.Boolean:
                    return LuaDll.lua_toboolean(L, idx) != 0;
                case LuaDataType.Number:
                    if (LuaDll.lua_isinteger(L, idx) != 0)
                    {
                        return LuaDll.lua_tointeger(L, idx);
                    }

                    return LuaDll.lua_tonumber(L, idx);
                case LuaDataType.String:
                    return LuaDllExtension.tostring(L, idx);
                case LuaDataType.Table:
                    LuaDll.lua_pushvalue(L, idx);
                    return XLua.LuaBase.CreateTable(LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex));
                case LuaDataType.Function:
                    LuaDll.lua_pushvalue(L, idx);
                    return XLua.LuaBase.CreateFunction(LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex));
                case LuaDataType.UserData:
                    try
                    {
                        return ObjectMarshal.Pop(L, idx, typeof(object));
                    }
                    catch
                    {
                        LuaDll.lua_pushvalue(L, idx);
                        return XLua.LuaBase.CreateUserData(LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex));
                    }
                case LuaDataType.LightUserData:
                    return LuaDll.lua_touserdata(L, idx);
                default:
                    return null;
            }
        }

        private static object[] PopResults(IntPtr L, int oldTop, Type[] returnTypes)
        {
            int newTop = LuaDll.lua_gettop(L);
            if (newTop <= oldTop)
            {
                return null;
            }

            int count = newTop - oldTop;
            var results = new object[count];
            for (int i = 0; i < count; i++)
            {
                Type desired = (returnTypes != null && i < returnTypes.Length)
                    ? returnTypes[i]
                    : typeof(object);
                results[i] = desired == typeof(void)
                    ? null
                    : PopTypedValue(L, oldTop + 1 + i, desired);
            }

            return results;
        }
    }
}
