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
using UnityEngine;
using ZLua.DelegateImpl;
using ZLua.Lvm;
using ZLua.Mt;
using ZLua.Utils;

namespace ZLua
{
    /// <summary>
    /// Editor Mono backend entry. Invoked by <see cref="LuaAppDomain"/> via reflective
    /// construction of nested <see cref="Runtime"/>.
    /// </summary>
    public static class LuaMonoAppDomain
    {
        private static LuaEnv _luaEnv;

        public static LuaEnv LuaEnv
        {
            get
            {
                if (_luaEnv == null)
                {
                    throw new InvalidOperationException("ZLua is not initialized. Call LuaAppDomain.Initialize first.");
                }

                return _luaEnv;
            }
        }

        public static void Initialize(Func<string, object> moduleLoader)
        {
            LuaMainThread.EnsureMainThread();
            if (_luaEnv != null)
            {
                throw new InvalidOperationException(
                    "ZLua is already initialized. Call LuaAppDomain.Reset to rebuild the Lua domain.");
            }

            CreateEnv(moduleLoader);
        }

        public static void Reset(Func<string, object> moduleLoader)
        {
            LuaMainThread.EnsureMainThread();
            ShutdownState();
            CreateEnv(moduleLoader);
            XLua.LuaEnv.OnDomainReset();
        }

        private static void CreateEnv(Func<string, object> moduleLoader)
        {
            try
            {
                _luaEnv = new LuaEnv();
                LuaAppDomain.ActiveDomainId = _luaEnv.DomainId;
                _luaEnv.SetModuleLoader(moduleLoader);
                _luaEnv.LoadBuiltinGlobals();
#if UNITY_EDITOR
                LoadMarshalAsXmlFromSettings();
                LoadLuaAliasXmlFromSettings();
                LoadLuaExtensionXmlFromSettings();
#endif
                AssemblyRegistry.EnsureCSharpRoot();
                ZLuaLib.RegisterGlobals(_luaEnv);
                XLuaCompatLib.RegisterGlobals(_luaEnv);
                _luaEnv.EnsureBuiltinZLuaLib();
                _luaEnv.LoadBuiltinXLuaCompat();
                DelegateBridges.Warmup();
#if UNITY_EDITOR
                TryStartEmmyDebuggerFromSettings();
#endif
            }
            catch
            {
                ShutdownState();
                throw;
            }
        }

        private static void ShutdownState()
        {
            try
            {
                if (_luaEnv == null)
                {
                    return;
                }

                ProcessPendingRefReleases();
                _luaEnv.Dispose();
                _luaEnv = null;
                // Clear after lua_close callbacks, before the new XML is loaded and bridges warm up.
                DynamicBridgeFactory.Shutdown();
                LuaCallbackBoundary.ResetDepth();
            }
            finally
            {
                LuaAppDomain.ActiveDomainId = 0;
            }
        }

#if UNITY_EDITOR
        private static void LoadMarshalAsXmlFromSettings()
        {
            try
            {
                if (!EditorSettingsAccess.TryGetInstance(out object settings, out Type settingsType))
                {
                    return;
                }

                EditorSettingsAccess.TryGetProperty(settings, settingsType, "MarshalAsXmlPaths", out string[] paths);
                string projectRoot = Path.GetDirectoryName(Application.dataPath);
                LuaMarshalAsXmlRegistry.LoadCurrent(paths, projectRoot);
            }
            catch (Exception ex)
            {
                Debug.LogError("[ZLua] MarshalAs XML load failed at Initialize:\n" + ex.Message);
                throw;
            }
        }

        private static void LoadLuaAliasXmlFromSettings()
        {
            try
            {
                if (!EditorSettingsAccess.TryGetInstance(out object settings, out Type settingsType))
                {
                    return;
                }

                EditorSettingsAccess.TryGetProperty(settings, settingsType, "LuaAliasXmlPaths", out string[] paths);
                string projectRoot = Path.GetDirectoryName(Application.dataPath);
                LuaAliasXmlRegistry.Current.Load(paths, projectRoot);
            }
            catch (Exception ex)
            {
                Debug.LogError("[ZLua] LuaAlias XML load failed at Initialize:\n" + ex.Message);
                throw;
            }
        }

        private static void LoadLuaExtensionXmlFromSettings()
        {
            try
            {
                if (!EditorSettingsAccess.TryGetInstance(out object settings, out Type settingsType))
                {
                    return;
                }

                EditorSettingsAccess.TryGetField(settings, settingsType, "luaExtensionXmlPaths", out string[] paths);
                string projectRoot = Path.GetDirectoryName(Application.dataPath);
                LuaExtensionXmlRegistry.LoadCurrent(paths, projectRoot);
            }
            catch (Exception ex)
            {
                Debug.LogError("[ZLua] LuaExtension XML load failed at Initialize:\n" + ex.Message);
                throw;
            }
        }

        private static void TryStartEmmyDebuggerFromSettings()
        {
            try
            {
                if (!EditorSettingsAccess.TryGetInstance(out object settings, out Type settingsType))
                {
                    return;
                }

                if (!EditorSettingsAccess.TryGetField(settings, settingsType, "enableDebugger", out bool enable) || !enable)
                {
                    return;
                }

                int port = 9966;
                if (EditorSettingsAccess.TryGetField(settings, settingsType, "debuggerPort", out int configuredPort)
                    && configuredPort > 0
                    && configuredPort <= 65535)
                {
                    port = configuredPort;
                }

                EditorSettingsAccess.TryGetField(settings, settingsType, "debuggerWaitIDE", out bool waitIde);
                _luaEnv.StartDebugger(port, waitIde);
            }
            catch (Exception ex)
            {
                Debug.LogError("[ZLua] EmmyLua debugger settings read failed:\n" + ex.Message);
            }
        }
#endif

        private static void ProcessPendingRefReleases()
        {
            _luaEnv?.ProcessPendingRefReleases();
        }

        private static Delegate GetFunction(Type delegateType, string luaModule, string luaMethodName)
        {
            LuaMainThread.EnsureMainThread();
            if (delegateType == null)
            {
                throw new ArgumentNullException(nameof(delegateType));
            }

            if (!typeof(MulticastDelegate).IsAssignableFrom(delegateType))
            {
                throw new ArgumentException($"Type '{delegateType.FullName}' is not a MulticastDelegate.", nameof(delegateType));
            }

            LuaEnv env = LuaEnv;
            env.EnsureModuleLoaded(luaModule);
            int sharedRef = env.GetOrCreateModuleFunctionRef(luaModule, luaMethodName);

            // Own a duplicate registry ref so LuaMethod dispose cannot unref the module cache entry.
            IntPtr L = env.L;
            int oldTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, sharedRef);
                if (LuaDll.lua_type(L, -1) != LuaDataType.Function)
                {
                    throw new LuaScriptException($"Lua function '{luaModule}.{luaMethodName}' not found.");
                }

                int ownedRef = LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex);
                try
                {
                    return LuaDelegateBinder.Create(env, delegateType, ownedRef);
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

        private sealed class Runtime : ILuaRuntime, IXLuaCompatRuntime, IXLuaTableReader
        {
            public bool IsInitialized => _luaEnv != null && _luaEnv.IsAlive;

            public long GetDomainId()
            {
                LuaEnv env = _luaEnv;
                return env != null && env.IsAlive ? env.DomainId : 0;
            }

            public void Initialize(Func<string, object> moduleLoader)
            {
                LuaMonoAppDomain.Initialize(moduleLoader);
            }

            public void EnsureInitialized(Func<string, object> moduleLoader)
            {
                LuaMainThread.EnsureMainThread();
                if (_luaEnv == null || !_luaEnv.IsAlive)
                {
                    CreateEnv(moduleLoader);
                }
                else if (moduleLoader != null)
                {
                    _luaEnv.SetModuleLoader(moduleLoader);
                }
            }

            public Func<string, object> GetModuleLoader()
            {
                LuaMainThread.EnsureMainThread();
                return _luaEnv != null && _luaEnv.IsAlive ? _luaEnv.ModuleLoader : null;
            }

            public void SetModuleLoader(Func<string, object> moduleLoader)
            {
                LuaMainThread.EnsureMainThread();
                if (_luaEnv != null && _luaEnv.IsAlive)
                {
                    _luaEnv.SetModuleLoader(moduleLoader);
                }
            }

            public void ShutdownForXLua()
            {
                LuaMainThread.EnsureMainThread();
                ShutdownState();
            }

            public void Reset(Func<string, object> moduleLoader)
            {
                LuaMonoAppDomain.Reset(moduleLoader);
            }

            public void ProcessPendingRefReleases()
            {
                LuaMonoAppDomain.ProcessPendingRefReleases();
            }

            public Delegate GetFunction(Type delegateType, string luaModule, string luaMethodName)
            {
                return LuaMonoAppDomain.GetFunction(delegateType, luaModule, luaMethodName);
            }

            public object[] DoString(byte[] chunk, string chunkName, int envTableRef) =>
                XLuaCompatRuntimeMono.DoString(LuaEnv, chunk, chunkName, envTableRef);

            public object LoadString(byte[] chunk, string chunkName, int envTableRef, Type returnType) =>
                XLuaCompatRuntimeMono.LoadString(LuaEnv, chunk, chunkName, envTableRef, returnType);

            public int GetGlobalTableRef() => XLuaCompatRuntimeMono.GetGlobalTableRef(LuaEnv);

            public int NewTableRef() => XLuaCompatRuntimeMono.NewTableRef(LuaEnv);

            public int CloneRef(int luaRef) => XLuaCompatRuntimeMono.CloneRef(LuaEnv, luaRef);

            public void ReleaseRef(long domainId, int luaRef, bool fromFinalizer) =>
                XLuaCompatRuntimeMono.ReleaseRef(_luaEnv, domainId, luaRef, fromFinalizer);

            public bool RefEquals(int refA, int refB) => XLuaCompatRuntimeMono.RefEquals(LuaEnv, refA, refB);

            public int RefHashCode(int luaRef) => XLuaCompatRuntimeMono.RefHashCode(LuaEnv, luaRef);

            public object TableGet(int tableRef, object key, Type valueType, out bool found) =>
                XLuaCompatRuntimeMono.TableGet(LuaEnv, tableRef, key, valueType, out found);

            public object GetMember(int tableRef, string key, Type valueType, bool ownOnly, out bool found) =>
                XLuaCompatRuntimeMono.TableGet(LuaEnv, tableRef, key, valueType, out found, ownOnly);

            public bool TryGetListElement(int tableRef, int index, Type valueType, bool convertTables, out object value) =>
                XLuaCompatRuntimeMono.TryGetListElement(LuaEnv, tableRef, index, valueType, convertTables, out value);

            public bool CanProxyInterface(Type interfaceType) =>
                LuaTableInterfaceProxyFactory.CanCreateProxy(interfaceType);

            public void TableSet(int tableRef, object key, object value) =>
                XLuaCompatRuntimeMono.TableSet(LuaEnv, tableRef, key, value);

            public bool TableTryGetIntByString(int tableRef, string key, out int value) =>
                XLuaCompatRuntimeMono.TableTryGetIntByString(LuaEnv, tableRef, key, out value);

            public bool TableTryGetLongByString(int tableRef, string key, out long value) =>
                XLuaCompatRuntimeMono.TableTryGetLongByString(LuaEnv, tableRef, key, out value);

            public bool TableTryGetFloatByString(int tableRef, string key, out float value) =>
                XLuaCompatRuntimeMono.TableTryGetFloatByString(LuaEnv, tableRef, key, out value);

            public bool TableTryGetDoubleByString(int tableRef, string key, out double value) =>
                XLuaCompatRuntimeMono.TableTryGetDoubleByString(LuaEnv, tableRef, key, out value);

            public bool TableTryGetBoolByString(int tableRef, string key, out bool value) =>
                XLuaCompatRuntimeMono.TableTryGetBoolByString(LuaEnv, tableRef, key, out value);

            public bool TableTryGetStringByString(int tableRef, string key, out string value) =>
                XLuaCompatRuntimeMono.TableTryGetStringByString(LuaEnv, tableRef, key, out value);

            public void TableSetIntByString(int tableRef, string key, int value) =>
                XLuaCompatRuntimeMono.TableSetIntByString(LuaEnv, tableRef, key, value);

            public void TableSetLongByString(int tableRef, string key, long value) =>
                XLuaCompatRuntimeMono.TableSetLongByString(LuaEnv, tableRef, key, value);

            public void TableSetFloatByString(int tableRef, string key, float value) =>
                XLuaCompatRuntimeMono.TableSetFloatByString(LuaEnv, tableRef, key, value);

            public void TableSetDoubleByString(int tableRef, string key, double value) =>
                XLuaCompatRuntimeMono.TableSetDoubleByString(LuaEnv, tableRef, key, value);

            public void TableSetBoolByString(int tableRef, string key, bool value) =>
                XLuaCompatRuntimeMono.TableSetBoolByString(LuaEnv, tableRef, key, value);

            public void TableSetStringByString(int tableRef, string key, string value) =>
                XLuaCompatRuntimeMono.TableSetStringByString(LuaEnv, tableRef, key, value);

            public bool TableTryGetIntByInt(int tableRef, int key, out int value) =>
                XLuaCompatRuntimeMono.TableTryGetIntByInt(LuaEnv, tableRef, key, out value);

            public bool TableTryGetDoubleByInt(int tableRef, int key, out double value) =>
                XLuaCompatRuntimeMono.TableTryGetDoubleByInt(LuaEnv, tableRef, key, out value);

            public bool TableTryGetStringByInt(int tableRef, int key, out string value) =>
                XLuaCompatRuntimeMono.TableTryGetStringByInt(LuaEnv, tableRef, key, out value);

            public void TableSetIntByInt(int tableRef, int key, int value) =>
                XLuaCompatRuntimeMono.TableSetIntByInt(LuaEnv, tableRef, key, value);

            public void TableSetDoubleByInt(int tableRef, int key, double value) =>
                XLuaCompatRuntimeMono.TableSetDoubleByInt(LuaEnv, tableRef, key, value);

            public void TableSetStringByInt(int tableRef, int key, string value) =>
                XLuaCompatRuntimeMono.TableSetStringByInt(LuaEnv, tableRef, key, value);

            public bool TableContainsKey(int tableRef, object key) =>
                XLuaCompatRuntimeMono.TableContainsKey(LuaEnv, tableRef, key);

            public object TableGetInPath(int tableRef, string path, Type valueType, out bool found) =>
                XLuaCompatRuntimeMono.TableGetInPath(LuaEnv, tableRef, path, valueType, out found);

            public void TableSetInPath(int tableRef, string path, object value) =>
                XLuaCompatRuntimeMono.TableSetInPath(LuaEnv, tableRef, path, value);

            public int TableLength(int tableRef) => XLuaCompatRuntimeMono.TableLength(LuaEnv, tableRef);

            public void TableSetMetaTable(int tableRef, int metaTableRef) =>
                XLuaCompatRuntimeMono.TableSetMetaTable(LuaEnv, tableRef, metaTableRef);

            public object TableCast(int tableRef, Type targetType) =>
                XLuaCompatRuntimeMono.TableCast(LuaEnv, tableRef, targetType);

            public object[] TableGetKeys(int tableRef, Type keyType) =>
                XLuaCompatRuntimeMono.TableGetKeys(LuaEnv, tableRef, keyType);

            public void TableGetEntries(int tableRef, Type keyType, Type valueType, out object[] keys, out object[] values) =>
                XLuaCompatRuntimeMono.TableGetEntries(LuaEnv, tableRef, keyType, valueType, out keys, out values);

            public object[] FunctionCall(int funcRef, object[] args, Type[] returnTypes) =>
                XLuaCompatRuntimeMono.FunctionCall(LuaEnv, funcRef, args, returnTypes);

            public Delegate FunctionCastDelegate(int funcRef, Type delegateType, bool allowNilValueReturn = false) =>
                XLuaCompatRuntimeMono.FunctionCastDelegate(LuaEnv, funcRef, delegateType, allowNilValueReturn);

            public void FunctionSetEnv(int funcRef, int envTableRef) =>
                XLuaCompatRuntimeMono.FunctionSetEnv(LuaEnv, funcRef, envTableRef);

            public void RegisterTypeAlias(Type targetType, string aliasTypeName) =>
                XLuaCompatLib.RegisterTypeAlias(targetType, aliasTypeName);

            public int LuaGc(int what, int data) => XLuaCompatRuntimeMono.LuaGc(LuaEnv, what, data);

            public void AddBuiltinLoader(string name, Delegate initer) =>
                XLuaCompatRuntimeMono.AddBuiltinLoader(LuaEnv, name, initer);
        }
    }
}
