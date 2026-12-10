// xLua compatibility attributes and enums for ZLua.
// Allows existing xLua C# code and GenConfig files to compile without modification.

using System;
using System.Runtime.InteropServices;

namespace XLua
{
    public enum GenFlag
    {
        No = 0,
        [Obsolete("use GCOptimizeAttribute instead")]
        GCOptimize = 1,
    }

    public class LuaCallCSharpAttribute : Attribute
    {
        private readonly GenFlag _flag;

        public GenFlag Flag => _flag;

        public LuaCallCSharpAttribute(GenFlag flag = GenFlag.No)
        {
            _flag = flag;
        }
    }

    public class CSharpCallLuaAttribute : Attribute
    {
    }

    public class BlackListAttribute : Attribute
    {
    }

    [Flags]
    public enum OptimizeFlag
    {
        Default = 0,
        PackAsTable = 1,
    }

    public class GCOptimizeAttribute : Attribute
    {
        private readonly OptimizeFlag _flag;

        public OptimizeFlag Flag => _flag;

        public GCOptimizeAttribute(OptimizeFlag flag = OptimizeFlag.Default)
        {
            _flag = flag;
        }
    }

    public class ReflectionUseAttribute : Attribute
    {
    }

    public class DoNotGenAttribute : Attribute
    {
    }

    public class AdditionalPropertiesAttribute : Attribute
    {
    }

    [Flags]
    public enum HotfixFlag
    {
        Stateless = 0,
        [Obsolete("use xlua.util.state instead!", true)]
        Stateful = 1,
        ValueTypeBoxing = 2,
        IgnoreProperty = 4,
        IgnoreNotPublic = 8,
        Inline = 16,
        IntKey = 32,
        AdaptByDelegate = 64,
        IgnoreCompilerGenerated = 128,
        NoBaseProxy = 256,
    }

    public class HotfixAttribute : Attribute
    {
        private readonly HotfixFlag _flag;

        public HotfixFlag Flag => _flag;

        public HotfixAttribute(HotfixFlag e = HotfixFlag.Stateless)
        {
            _flag = e;
        }
    }

    [AttributeUsage(AttributeTargets.Delegate)]
    internal class HotfixDelegateAttribute : Attribute
    {
    }

#pragma warning disable 414
    public class MonoPInvokeCallbackAttribute : Attribute
    {
        private readonly Type _type;

        public MonoPInvokeCallbackAttribute(Type t)
        {
            _type = t;
        }
    }
#pragma warning restore 414

    public enum LuaTypes
    {
        LUA_TNONE = -1,
        LUA_TNIL = 0,
        LUA_TBOOLEAN = 1,
        LUA_TLIGHTUSERDATA = 2,
        LUA_TNUMBER = 3,
        LUA_TSTRING = 4,
        LUA_TTABLE = 5,
        LUA_TFUNCTION = 6,
        LUA_TUSERDATA = 7,
        LUA_TTHREAD = 8,
    }

    public enum LuaGCOptions
    {
        LUA_GCSTOP = 0,
        LUA_GCRESTART = 1,
        LUA_GCCOLLECT = 2,
        LUA_GCCOUNT = 3,
        LUA_GCCOUNTB = 4,
        LUA_GCSTEP = 5,
        LUA_GCSETPAUSE = 6,
        LUA_GCSETSTEPMUL = 7,
    }

    public enum LuaThreadStatus
    {
        LUA_RESUME_ERROR = -1,
        LUA_OK = 0,
        LUA_YIELD = 1,
        LUA_ERRRUN = 2,
        LUA_ERRSYNTAX = 3,
        LUA_ERRMEM = 4,
        LUA_ERRERR = 5,
    }
}

namespace XLua.LuaDLL
{
    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    public delegate int lua_CSFunction(IntPtr L);
}
