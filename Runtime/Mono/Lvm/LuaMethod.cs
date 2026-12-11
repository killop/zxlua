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
using System.Threading;
using ZLua.Lvm;

namespace ZLua
{
    public sealed class LuaMethod : IDisposable
    {
        private int _disposed;
        private readonly LuaEnv _env;

        public IntPtr LuaState
        {
            get
            {
                LuaMainThread.EnsureMainThread();
                if (_env == null || !_env.IsAlive)
                {
                    throw new InvalidOperationException(
                        "ZLua domain was Reset; discard old GetFunction delegates and re-bind.");
                }

                return _env.L;
            }
        }

        public int RefIndex
        {
            get;
        }

        internal LuaEnv Env => _env;

        internal bool NilReturnAsDefault { get; }

        internal void PushErrorHandlerToStack()
        {
            _env.PushErrorHandler(LuaState);
        }

        internal LuaMethod(LuaEnv env, int refIndex, bool nilReturnAsDefault = false)
        {
            _env = env;
            RefIndex = refIndex;
            NilReturnAsDefault = nilReturnAsDefault;
        }

        internal void SuppressUnrefOnInitFailure()
        {
            Interlocked.Exchange(ref _disposed, 1);
            GC.SuppressFinalize(this);
        }

        public void Dispose()
        {
            Dispose(true);
            GC.SuppressFinalize(this);
        }

        ~LuaMethod()
        {
            Dispose(false);
        }

        private void Dispose(bool disposing)
        {
            if (Interlocked.Exchange(ref _disposed, 1) != 0)
            {
                return;
            }

            if (_env != null && _env.IsAlive)
            {
                _env.AddPendingRef(RefIndex);
            }
        }
    }
}
