// xLua LuaBase & LuaUserData compatibility classes backed by ZLua.

using System;
using System.Runtime.CompilerServices;
using System.Threading;
using ZLua;

namespace XLua
{
    public abstract class LuaBase : IDisposable
    {
        protected bool disposed;
        private int _disposedFlag;
        protected readonly int luaReference;
        protected readonly LuaEnv luaEnv;
        private readonly IXLuaCompatRuntime _runtime;
        private readonly long _domainId;
        private readonly int _cachedHashCode;

        internal int LuaReference => luaReference;

        internal long DomainId => _domainId;

        internal IXLuaCompatRuntime Runtime => _runtime;

        public LuaBase(int reference, LuaEnv luaenv)
        {
            luaReference = reference;
            luaEnv = luaenv;
            _runtime = luaenv != null ? luaenv.Runtime : LuaAppDomain.GetXLuaCompatRuntime();
            _domainId = luaenv != null ? luaenv.DomainId : (_runtime != null ? _runtime.GetDomainId() : 0);
            _cachedHashCode = (luaReference > 0 && _runtime != null && _runtime.IsInitialized)
                ? _runtime.RefHashCode(luaReference)
                : luaReference;
        }

        ~LuaBase()
        {
            Dispose(false);
        }

        public void Dispose()
        {
            Dispose(true);
            GC.SuppressFinalize(this);
        }

        public virtual void Dispose(bool disposeManagedResources)
        {
            if (disposeManagedResources)
            {
                LuaMainThread.EnsureMainThread();
            }

            if (Interlocked.Exchange(ref _disposedFlag, 1) != 0)
            {
                return;
            }

            disposed = true;
            if (luaReference > 0 && _domainId != 0 && _runtime != null)
            {
                _runtime.ReleaseRef(_domainId, luaReference, fromFinalizer: !disposeManagedResources);
            }
        }

        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        protected void EnsureNotDisposed()
        {
            if (_disposedFlag != 0 || disposed || (_domainId != 0 && _domainId != LuaAppDomain.ActiveDomainId))
            {
                ThrowDisposed();
            }
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        private void ThrowDisposed()
        {
            if (_disposedFlag != 0 || disposed)
            {
                throw new ObjectDisposedException(GetType().Name);
            }

            // Confirm against runtime in case domain was initialized/reset outside LuaAppDomain facade.
            if (_runtime != null)
            {
                long current = _runtime.GetDomainId();
                LuaAppDomain.ActiveDomainId = current;
                if (current == _domainId)
                {
                    return;
                }
            }

            throw new ObjectDisposedException(GetType().Name, "Associated LuaEnv has been disposed or reset.");
        }

        internal int GetValidatedLuaReference()
        {
            EnsureNotDisposed();
            return luaReference;
        }

        public override bool Equals(object o)
        {
            if (ReferenceEquals(this, o))
            {
                return true;
            }

            if (o == null || GetType() != o.GetType())
            {
                return false;
            }

            LuaBase rhs = (LuaBase)o;
            if (disposed || rhs.disposed || _domainId != rhs._domainId)
            {
                return false;
            }

            if (luaReference == rhs.luaReference && ReferenceEquals(_runtime, rhs._runtime))
            {
                return true;
            }

            if (_runtime == null || !_runtime.IsInitialized || (_domainId != 0 && _runtime.GetDomainId() != _domainId))
            {
                return false;
            }

            return _runtime.RefEquals(luaReference, rhs.luaReference);
        }

        public override int GetHashCode()
        {
            return _cachedHashCode;
        }

        internal static LuaTable CreateTable(int luaRef)
        {
            return new LuaTable(luaRef, LuaEnv.ActiveEnv);
        }

        internal static LuaFunction CreateFunction(int luaRef)
        {
            return new LuaFunction(luaRef, LuaEnv.ActiveEnv);
        }

        internal static LuaUserData CreateUserData(int luaRef)
        {
            return new LuaUserData(luaRef, LuaEnv.ActiveEnv);
        }
    }

    public class LuaUserData : LuaBase
    {
        public LuaUserData(int reference, LuaEnv luaenv)
            : base(reference, luaenv)
        {
        }

        public override string ToString()
        {
            return "userdata :" + luaReference;
        }
    }
}
