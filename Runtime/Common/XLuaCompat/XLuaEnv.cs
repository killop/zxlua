// xLua LuaEnv compatibility facade backed by ZLua's Mono (Editor) and Il2Cpp (Player) runtimes.

using System;
using System.Collections.Generic;
using System.IO;
using System.Text;
using UnityEngine;
using ZLua;

namespace XLua
{
    public class LuaEnv : IDisposable
    {
        public const string CSHARP_NAMESPACE = "xlua_csharp_namespace";
        public const string MAIN_SHREAD = "xlua_main_thread";

        public delegate byte[] CustomLoader(ref string filepath);

        private static LuaEnv s_activeEnv;
        private static readonly List<LuaEnv> s_liveEnvs = new List<LuaEnv>();
        private static bool s_anyOwnsRuntimeLifecycle;
        private static Func<string, object> s_baseExternalModuleLoader;

        private readonly IXLuaCompatRuntime _runtime;
        private readonly List<CustomLoader> _customLoaders = new List<CustomLoader>();
        private readonly Func<string, object> _moduleLoaderDelegate;
        private Func<string, object> _previousModuleLoader;
        private long _domainId;
        private LuaTable _global;
        private bool _disposed;

        internal static LuaEnv ActiveEnv => s_activeEnv;

        internal long DomainId => _domainId;

        internal IXLuaCompatRuntime Runtime
        {
            get
            {
                EnsureNotDisposed();
                return _runtime;
            }
        }

        public LuaEnv()
        {
            _runtime = LuaAppDomain.GetXLuaCompatRuntime();
            _moduleLoaderDelegate = ResolveModule;
            _previousModuleLoader = ResolveResourceModule;
            bool startedRuntime = false;
            bool prevOwnsLifecycle = s_anyOwnsRuntimeLifecycle;
            Func<string, object> prevBaseLoader = s_baseExternalModuleLoader;
            Func<string, object> prevRuntimeLoader = null;
            bool installedLoader = false;
            bool addedToLive = false;
            LuaEnv prevActiveEnv = s_activeEnv;
            try
            {
                if (!_runtime.IsInitialized)
                {
                    s_baseExternalModuleLoader = null;
                    _runtime.EnsureInitialized(_moduleLoaderDelegate);
                    startedRuntime = true;
                    s_anyOwnsRuntimeLifecycle = true;
                    LuaAppDomain.EnsureFramePump();
                }
                else
                {
                    prevRuntimeLoader = _runtime.GetModuleLoader();
                    if (s_liveEnvs.Count == 0)
                    {
                        s_baseExternalModuleLoader = prevRuntimeLoader;
                    }
                    else
                    {
                        _previousModuleLoader = s_liveEnvs[s_liveEnvs.Count - 1]._moduleLoaderDelegate;
                    }
                    _runtime.SetModuleLoader(_moduleLoaderDelegate);
                    installedLoader = true;
                    LuaAppDomain.EnsureFramePump();
                }

                _domainId = _runtime.GetDomainId();
                s_liveEnvs.Add(this);
                addedToLive = true;
                s_activeEnv = this;
                _global = new LuaTable(_runtime.GetGlobalTableRef(), this);
            }
            catch
            {
                if (addedToLive)
                {
                    s_liveEnvs.Remove(this);
                    s_activeEnv = prevActiveEnv;
                }

                if (installedLoader && _runtime.IsInitialized)
                {
                    _runtime.SetModuleLoader(prevRuntimeLoader);
                }

                if (startedRuntime)
                {
                    s_anyOwnsRuntimeLifecycle = prevOwnsLifecycle;
                    if (_runtime.IsInitialized)
                    {
                        _runtime.ShutdownForXLua();
                    }
                }

                s_baseExternalModuleLoader = prevBaseLoader;
                throw;
            }
        }

        private static void RechainModuleLoaders(IXLuaCompatRuntime runtime, long currentDomainId)
        {
            if (runtime == null || !runtime.IsInitialized || runtime.GetDomainId() != currentDomainId)
            {
                return;
            }

            Func<string, object> prev = ResolveResourceModule;
            for (int i = 0; i < s_liveEnvs.Count; i++)
            {
                LuaEnv e = s_liveEnvs[i];
                e._previousModuleLoader = prev;
                prev = e._moduleLoaderDelegate;
            }

            runtime.SetModuleLoader(prev);
        }

        internal static void OnDomainReset()
        {
            if (s_liveEnvs.Count == 0)
            {
                return;
            }

            IXLuaCompatRuntime runtime = null;
            for (int i = s_liveEnvs.Count - 1; i >= 0; i--)
            {
                LuaEnv e = s_liveEnvs[i];
                if (e == null || e._disposed)
                {
                    s_liveEnvs.RemoveAt(i);
                }
                else if (runtime == null && e._runtime != null && e._runtime.IsInitialized)
                {
                    runtime = e._runtime;
                }
            }

            if (s_liveEnvs.Count == 0 || runtime == null || !runtime.IsInitialized)
            {
                s_activeEnv = null;
                return;
            }

            // Preserve the new Reset loader as fallback while re-attaching all live LuaEnv custom loaders on top.
            s_baseExternalModuleLoader = runtime.GetModuleLoader();
            long newDomainId = runtime.GetDomainId();
            for (int i = 0; i < s_liveEnvs.Count; i++)
            {
                LuaEnv e = s_liveEnvs[i];
                e._domainId = newDomainId;
                e._global = new LuaTable(runtime.GetGlobalTableRef(), e);
            }

            s_activeEnv = s_liveEnvs[s_liveEnvs.Count - 1];
            RechainModuleLoaders(runtime, newDomainId);
        }

        public LuaTable Global
        {
            get
            {
                EnsureNotDisposed();
                return _global;
            }
        }

        public void AddLoader(CustomLoader loader)
        {
            EnsureNotDisposed();
            if (loader == null)
            {
                throw new ArgumentNullException(nameof(loader));
            }

            _customLoaders.Add(loader);
        }

        public void AddBuildin(string name, LuaDLL.lua_CSFunction initer)
        {
            EnsureNotDisposed();
            if (string.IsNullOrEmpty(name))
            {
                throw new ArgumentException("Built-in module name must be non-empty.", nameof(name));
            }

            if (initer == null)
            {
                throw new ArgumentNullException(nameof(initer));
            }

            _runtime.AddBuiltinLoader(name, initer);
        }

        public object[] DoString(byte[] chunk, string chunkName = "chunk", LuaTable env = null)
        {
            EnsureNotDisposed();
            if (chunk == null)
            {
                throw new ArgumentNullException(nameof(chunk));
            }

            try
            {
                return _runtime.DoString(StripUtf8Bom(chunk), chunkName ?? "chunk", env != null ? env.GetValidatedLuaReference() : -1);
            }
            catch (LuaException)
            {
                throw;
            }
            catch (LuaScriptException ex)
            {
                throw new LuaException(ex.Message, ex);
            }
        }

        public object[] DoString(string chunk, string chunkName = "chunk", LuaTable env = null)
        {
            EnsureNotDisposed();
            if (chunk == null)
            {
                throw new ArgumentNullException(nameof(chunk));
            }

            return DoString(Encoding.UTF8.GetBytes(chunk), chunkName, env);
        }

        public T LoadString<T>(byte[] chunk, string chunkName = "chunk", LuaTable env = null)
        {
            EnsureNotDisposed();
            if (typeof(T) != typeof(LuaFunction) && (typeof(T).IsAbstract || !typeof(T).IsSubclassOf(typeof(MulticastDelegate))))
            {
                throw new InvalidOperationException(typeof(T).Name + " is not a delegate type nor LuaFunction");
            }

            if (chunk == null)
            {
                throw new ArgumentNullException(nameof(chunk));
            }

            try
            {
                object result = _runtime.LoadString(
                    StripUtf8Bom(chunk),
                    chunkName ?? "chunk",
                    env != null ? env.GetValidatedLuaReference() : -1,
                    typeof(T));
                return (T)result;
            }
            catch (LuaException)
            {
                throw;
            }
            catch (LuaScriptException ex)
            {
                throw new LuaException(ex.Message, ex);
            }
        }

        public T LoadString<T>(string chunk, string chunkName = "chunk", LuaTable env = null)
        {
            EnsureNotDisposed();
            if (chunk == null)
            {
                throw new ArgumentNullException(nameof(chunk));
            }

            return LoadString<T>(Encoding.UTF8.GetBytes(chunk), chunkName, env);
        }

        public LuaFunction LoadString(string chunk, string chunkName = "chunk", LuaTable env = null)
        {
            return LoadString<LuaFunction>(chunk, chunkName, env);
        }

        public LuaTable NewTable()
        {
            EnsureNotDisposed();
            int tableRef = _runtime.NewTableRef();
            return new LuaTable(tableRef, this);
        }

        public void Alias(Type type, string alias)
        {
            EnsureNotDisposed();
            if (type == null)
            {
                throw new ArgumentNullException(nameof(type));
            }

            if (string.IsNullOrEmpty(alias))
            {
                throw new ArgumentException("Alias must be non-empty.", nameof(alias));
            }

            _runtime.RegisterTypeAlias(type, alias);
            // Clear any negative CS.* placeholder table AND any previously resolved CS.<alias> entry.
            using (LuaFunction clearFn = Global.Get<LuaFunction>("__zlua_xlua_clear_ns_cache"))
            {
                clearFn?.Call(alias);
            }
        }

        public void Tick()
        {
            EnsureNotDisposed();
            LuaAppDomain.ProcessPendingRefReleases();
        }

        public void GC()
        {
            Tick();
        }

        public int GcPause
        {
            get
            {
                EnsureNotDisposed();
                int val = _runtime.LuaGc((int)LuaGCOptions.LUA_GCSETPAUSE, 200);
                _runtime.LuaGc((int)LuaGCOptions.LUA_GCSETPAUSE, val);
                return val;
            }
            set
            {
                EnsureNotDisposed();
                _runtime.LuaGc((int)LuaGCOptions.LUA_GCSETPAUSE, value);
            }
        }

        public int GcStepmul
        {
            get
            {
                EnsureNotDisposed();
                int val = _runtime.LuaGc((int)LuaGCOptions.LUA_GCSETSTEPMUL, 200);
                _runtime.LuaGc((int)LuaGCOptions.LUA_GCSETSTEPMUL, val);
                return val;
            }
            set
            {
                EnsureNotDisposed();
                _runtime.LuaGc((int)LuaGCOptions.LUA_GCSETSTEPMUL, value);
            }
        }

        public void FullGc()
        {
            EnsureNotDisposed();
            _runtime.LuaGc((int)LuaGCOptions.LUA_GCCOLLECT, 0);
        }

        public void StopGc()
        {
            EnsureNotDisposed();
            _runtime.LuaGc((int)LuaGCOptions.LUA_GCSTOP, 0);
        }

        public void RestartGc()
        {
            EnsureNotDisposed();
            _runtime.LuaGc((int)LuaGCOptions.LUA_GCRESTART, 0);
        }

        public bool GcStep(int data)
        {
            EnsureNotDisposed();
            return _runtime.LuaGc((int)LuaGCOptions.LUA_GCSTEP, data) != 0;
        }

        /// <summary>Total Lua memory in KB (preserves xLua's original property spelling).</summary>
        public int Memroy
        {
            get
            {
                EnsureNotDisposed();
                return _runtime.LuaGc((int)LuaGCOptions.LUA_GCCOUNT, 0);
            }
        }

        /// <summary>Total Lua memory in KB (correctly spelled alias for <see cref="Memroy"/>).</summary>
        public int Memory => Memroy;

        public void Dispose()
        {
            Dispose(true);
            System.GC.SuppressFinalize(this);
        }

        public virtual void Dispose(bool dispose)
        {
            if (dispose)
            {
                LuaMainThread.EnsureMainThread();
            }

            if (_disposed)
            {
                return;
            }

            _disposed = true;
            s_liveEnvs.Remove(this);
            s_activeEnv = s_liveEnvs.Count > 0 ? s_liveEnvs[s_liveEnvs.Count - 1] : null;

            if (dispose)
            {
                if (_global != null)
                {
                    _global.Dispose();
                    _global = null;
                }

                if (s_liveEnvs.Count == 0)
                {
                    if (s_anyOwnsRuntimeLifecycle)
                    {
                        s_anyOwnsRuntimeLifecycle = false;
                        s_baseExternalModuleLoader = null;
                        if (_runtime != null && _runtime.IsInitialized && _runtime.GetDomainId() == _domainId)
                        {
                            _runtime.ShutdownForXLua();
                        }
                    }
                    else if (_runtime != null && _runtime.IsInitialized && _runtime.GetDomainId() == _domainId)
                    {
                        _runtime.SetModuleLoader(s_baseExternalModuleLoader);
                        s_baseExternalModuleLoader = null;
                    }
                }
                else
                {
                    RechainModuleLoaders(_runtime, _domainId);
                }
            }
        }

        private object ResolveModule(string moduleName)
        {
            if (string.IsNullOrEmpty(moduleName))
            {
                return null;
            }

            for (int i = 0; i < _customLoaders.Count; i++)
            {
                string filepath = moduleName;
                byte[] bytes = _customLoaders[i](ref filepath);
                if (bytes != null)
                {
                    byte[] stripped = StripUtf8Bom(bytes);
                    if (string.Equals(filepath, moduleName, StringComparison.Ordinal))
                    {
                        return new LuaModuleSource(stripped, "@" + moduleName);
                    }
                    if (!string.IsNullOrEmpty(filepath))
                    {
                        string chunkName = filepath.StartsWith("@", StringComparison.Ordinal) || filepath.StartsWith("=", StringComparison.Ordinal)
                            ? filepath
                            : "@" + filepath;
                        return new LuaModuleSource(stripped, chunkName);
                    }

                    return stripped;
                }
            }

            return _previousModuleLoader(moduleName);
        }

        // All live facades share one Lua state. Try every explicit loader before its resources.
        private static object ResolveResourceModule(string moduleName)
        {
            string resourcePath = moduleName.Replace('.', '/') + ".lua";
            try
            {
                TextAsset asset = Resources.Load<TextAsset>(resourcePath);
                if (asset != null)
                {
                    return StripUtf8Bom(asset.bytes);
                }
            }
            catch
            {
                // Ignore if running outside Unity runtime context (e.g. standalone test runner).
            }

            // The host loader is a fallback for XLua's packaged sources. When a streaming
            // file exists, leave it to the final searcher so package.path can override it.
            if (s_baseExternalModuleLoader == null || FindStreamingModule(moduleName) != null)
            {
                return null;
            }

            return s_baseExternalModuleLoader(moduleName);
        }

        private static string FindStreamingModule(string moduleName)
        {
            try
            {
                string path = Path.Combine(Application.streamingAssetsPath, moduleName.Replace('.', '/') + ".lua");
                return File.Exists(path) ? path : null;
            }
            catch
            {
                return null;
            }
        }

#if ENABLE_IL2CPP
        [UnityEngine.Scripting.Preserve]
#endif
        internal static object LoadStreamingModule(string moduleName)
        {
            if (s_activeEnv == null || string.IsNullOrEmpty(moduleName))
            {
                return null;
            }

            string path = FindStreamingModule(moduleName);
            if (path == null)
            {
                return null;
            }

            try
            {
                return StripUtf8Bom(File.ReadAllBytes(path));
            }
            catch
            {
                return s_baseExternalModuleLoader?.Invoke(moduleName);
            }
        }

        private static byte[] StripUtf8Bom(byte[] data)
        {
            if (data != null && data.Length >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF)
            {
                byte[] stripped = new byte[data.Length - 3];
                Buffer.BlockCopy(data, 3, stripped, 0, stripped.Length);
                return stripped;
            }

            return data;
        }

        private void EnsureNotDisposed()
        {
            if (_disposed)
            {
                throw new InvalidOperationException("this lua env had disposed!");
            }
        }
    }
}
