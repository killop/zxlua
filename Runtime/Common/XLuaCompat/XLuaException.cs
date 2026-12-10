// xLua compatibility exception for ZLua.
// Inherits ZLua.LuaScriptException so both catch(XLua.LuaException) and catch(ZLua.LuaScriptException) work.

using System;
using ZLua;

namespace XLua
{
    [Serializable]
    public class LuaException : LuaScriptException
    {
        public LuaException(string message)
            : base(message)
        {
        }

        public LuaException(string message, Exception innerException)
            : base(message, innerException)
        {
        }
    }
}
