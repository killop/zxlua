// xLua LuaBase & LuaUserData compatibility classes backed by ZLua.

using System;
using ZLua;

namespace XLua
{
    public abstract class LuaBase : IDisposable
    {
        protected bool disposed;
        protected readonly int luaReference;
        protected readonly LuaEnv luaEnv;
        private readonly IXLuaCompatRuntime _runtime;

        internal int LuaReference => luaReference;

        internal IXLuaCompatRuntime Runtime => _runtime;

        public LuaBase(int reference, LuaEnv luaenv)
        {
            luaReference = reference;
            luaEnv = luaenv;
            _runtime = luaenv != null ? luaenv.Runtime : LuaAppDomain.GetXLuaCompatRuntime();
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
            if (disposed)
            {
                return;
            }

            disposed = true;
            if (luaReference > 0 && _runtime != null && _runtime.IsInitialized)
            {
                _runtime.ReleaseRef(luaReference, fromFinalizer: !disposeManagedResources);
            }
        }

        protected void EnsureNotDisposed()
        {
            if (disposed)
            {
                throw new ObjectDisposedException(GetType().Name);
            }
        }

        public override bool Equals(object o)
        {
            if (o == null || GetType() != o.GetType())
            {
                return false;
            }

            LuaBase rhs = (LuaBase)o;
            if (disposed || rhs.disposed)
            {
                return false;
            }

            if (luaReference == rhs.luaReference && ReferenceEquals(_runtime, rhs._runtime))
            {
                return true;
            }

            return _runtime != null && _runtime.RefEquals(luaReference, rhs.luaReference);
        }

        public override int GetHashCode()
        {
            if (disposed || _runtime == null || !_runtime.IsInitialized)
            {
                return luaReference;
            }

            return _runtime.RefHashCode(luaReference);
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
