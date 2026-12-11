// Copyright 2026 Code Philosophy (ZXLua compatibility extension)

using System;

namespace ZLua
{
    /// <summary>
    /// Backend contract for the <c>XLua</c> compatibility layer (<see cref="XLua.LuaEnv"/>,
    /// <see cref="XLua.LuaTable"/>, <see cref="XLua.LuaFunction"/>).
    /// Implemented by both <c>LuaMonoAppDomain.Runtime</c> (Editor) and
    /// <c>LuaIl2CppAppDomain.Runtime</c> (Player).
    /// </summary>
    public interface IXLuaCompatRuntime
    {
        bool IsInitialized { get; }

        long GetDomainId();

        void EnsureInitialized(Func<string, object> moduleLoader);

        Func<string, object> GetModuleLoader();

        void SetModuleLoader(Func<string, object> moduleLoader);

        void ShutdownForXLua();

        object[] DoString(byte[] chunk, string chunkName, int envTableRef);

        object LoadString(byte[] chunk, string chunkName, int envTableRef, Type returnType);

        int GetGlobalTableRef();

        int NewTableRef();

        int CloneRef(int luaRef);

        void ReleaseRef(long domainId, int luaRef, bool fromFinalizer);

        bool RefEquals(int refA, int refB);

        int RefHashCode(int luaRef);

        object TableGet(int tableRef, object key, Type valueType, out bool found);

        void TableSet(int tableRef, object key, object value);

        bool TableTryGetIntByString(int tableRef, string key, out int value);

        bool TableTryGetLongByString(int tableRef, string key, out long value);

        bool TableTryGetFloatByString(int tableRef, string key, out float value);

        bool TableTryGetDoubleByString(int tableRef, string key, out double value);

        bool TableTryGetBoolByString(int tableRef, string key, out bool value);

        bool TableTryGetStringByString(int tableRef, string key, out string value);

        void TableSetIntByString(int tableRef, string key, int value);

        void TableSetLongByString(int tableRef, string key, long value);

        void TableSetFloatByString(int tableRef, string key, float value);

        void TableSetDoubleByString(int tableRef, string key, double value);

        void TableSetBoolByString(int tableRef, string key, bool value);

        void TableSetStringByString(int tableRef, string key, string value);

        bool TableTryGetIntByInt(int tableRef, int key, out int value);

        bool TableTryGetDoubleByInt(int tableRef, int key, out double value);

        bool TableTryGetStringByInt(int tableRef, int key, out string value);

        void TableSetIntByInt(int tableRef, int key, int value);

        void TableSetDoubleByInt(int tableRef, int key, double value);

        void TableSetStringByInt(int tableRef, int key, string value);

        bool TableContainsKey(int tableRef, object key);

        object TableGetInPath(int tableRef, string path, Type valueType, out bool found);

        void TableSetInPath(int tableRef, string path, object value);

        int TableLength(int tableRef);

        void TableSetMetaTable(int tableRef, int metaTableRef);

        object TableCast(int tableRef, Type targetType);

        object[] TableGetKeys(int tableRef, Type keyType);

        void TableGetEntries(int tableRef, Type keyType, Type valueType, out object[] keys, out object[] values);

        object[] FunctionCall(int funcRef, object[] args, Type[] returnTypes);

        Delegate FunctionCastDelegate(int funcRef, Type delegateType, bool allowNilValueReturn = false);

        void FunctionSetEnv(int funcRef, int envTableRef);

        void RegisterTypeAlias(Type targetType, string aliasTypeName);

        int LuaGc(int what, int data);

        void AddBuiltinLoader(string name, Delegate initer);
    }
}
