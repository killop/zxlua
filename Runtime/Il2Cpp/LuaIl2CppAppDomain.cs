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
using System.Runtime.CompilerServices;

namespace ZLua
{
    /// <summary>
    /// Player Il2Cpp backend entry. Invoked by <see cref="LuaAppDomain"/> via reflective
    /// construction of nested <see cref="Runtime"/> (Editor uses Mono instead).
    /// </summary>
    public static class LuaIl2CppAppDomain
    {
        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void InitializeInternal(Func<string, object> moduleLoader);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void ResetInternal(Func<string, object> moduleLoader);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void ProcessPendingRefReleases();

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern Delegate GetFunctionInternal(Type delegateType, string luaModule, string luaMethodName);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern bool IsInitializedInternal();

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern long GetDomainIdInternal();

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void EnsureInitializedInternal(Func<string, object> moduleLoader);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern Func<string, object> GetModuleLoaderInternal();

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void SetModuleLoaderInternal(Func<string, object> moduleLoader);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void ShutdownForXLuaInternal();

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern object[] DoStringInternal(byte[] chunk, string chunkName, int envTableRef);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern object LoadStringInternal(byte[] chunk, string chunkName, int envTableRef, Type returnType);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern int GetGlobalTableRefInternal();

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern int NewTableRefInternal();

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern int CloneRefInternal(int luaRef);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void ReleaseRefInternal(long domainId, int luaRef, bool fromFinalizer);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern bool RefEqualsInternal(int refA, int refB);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern int RefHashCodeInternal(int luaRef);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern object TableGetInternal(int tableRef, object key, Type valueType, bool ownOnly, out bool found);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern object ListElementInternal(int tableRef, int index, Type valueType, bool convertTables, out bool accepted);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void TableSetInternal(int tableRef, object key, object value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern bool TableTryGetIntByStringInternal(int tableRef, string key, out int value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern bool TableTryGetLongByStringInternal(int tableRef, string key, out long value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern bool TableTryGetFloatByStringInternal(int tableRef, string key, out float value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern bool TableTryGetDoubleByStringInternal(int tableRef, string key, out double value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern bool TableTryGetBoolByStringInternal(int tableRef, string key, out bool value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern bool TableTryGetStringByStringInternal(int tableRef, string key, out string value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void TableSetIntByStringInternal(int tableRef, string key, int value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void TableSetLongByStringInternal(int tableRef, string key, long value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void TableSetFloatByStringInternal(int tableRef, string key, float value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void TableSetDoubleByStringInternal(int tableRef, string key, double value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void TableSetBoolByStringInternal(int tableRef, string key, bool value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void TableSetStringByStringInternal(int tableRef, string key, string value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern bool TableTryGetIntByIntInternal(int tableRef, int key, out int value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern bool TableTryGetDoubleByIntInternal(int tableRef, int key, out double value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern bool TableTryGetStringByIntInternal(int tableRef, int key, out string value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void TableSetIntByIntInternal(int tableRef, int key, int value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void TableSetDoubleByIntInternal(int tableRef, int key, double value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void TableSetStringByIntInternal(int tableRef, int key, string value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern uint TableGetMutationVersionInternal(int tableRef);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern bool TableContainsKeyInternal(int tableRef, object key);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern object TableGetInPathInternal(int tableRef, string path, Type valueType, out bool found);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void TableSetInPathInternal(int tableRef, string path, object value);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern int TableLengthInternal(int tableRef);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void TableSetMetaTableInternal(int tableRef, int metaTableRef);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern object TableCastInternal(int tableRef, Type targetType);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern object[] TableGetKeysInternal(int tableRef, Type keyType);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void TableGetEntriesInternal(int tableRef, Type keyType, Type valueType, out object[] keys, out object[] values);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern object[] FunctionCallInternal(int funcRef, object[] args, Type[] returnTypes);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern Delegate FunctionCastDelegateInternal(int funcRef, Type delegateType, bool allowNilValueReturn);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void FunctionSetEnvInternal(int funcRef, int envTableRef);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void RegisterTypeAliasInternal(Type targetType, string aliasTypeName);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern int LuaGcInternal(int what, int data);

        [MethodImpl(MethodImplOptions.InternalCall)]
        private static extern void AddBuiltinLoaderInternal(string name, Delegate initer);

        public static void Initialize(Func<string, object> moduleLoader)
        {
            InitializeInternal(moduleLoader);
            LuaAppDomain.ActiveDomainId = GetDomainIdInternal();
        }

        public static void Reset(Func<string, object> moduleLoader)
        {
            ResetInternal(moduleLoader);
            LuaAppDomain.ActiveDomainId = GetDomainIdInternal();
            XLua.LuaEnv.OnDomainReset();
        }

        private static Delegate GetFunction(Type delegateType, string luaModule, string luaMethodName)
        {
            if (delegateType == null)
            {
                throw new ArgumentNullException(nameof(delegateType));
            }

            if (delegateType.IsAbstract || !typeof(MulticastDelegate).IsAssignableFrom(delegateType))
            {
                throw new ArgumentException($"Type '{delegateType.FullName}' is not a concrete MulticastDelegate.", nameof(delegateType));
            }

            return GetFunctionInternal(delegateType, luaModule, luaMethodName);
        }

        private sealed class Runtime : ILuaRuntime, IXLuaCompatRuntime, IXLuaTableReader
        {
            static Runtime()
            {
                XLuaCompatFastHooks.TableTryGetIntByString = TableTryGetIntByStringInternal;
                XLuaCompatFastHooks.TableTryGetLongByString = TableTryGetLongByStringInternal;
                XLuaCompatFastHooks.TableTryGetFloatByString = TableTryGetFloatByStringInternal;
                XLuaCompatFastHooks.TableTryGetDoubleByString = TableTryGetDoubleByStringInternal;
                XLuaCompatFastHooks.TableTryGetBoolByString = TableTryGetBoolByStringInternal;
                XLuaCompatFastHooks.TableTryGetStringByString = TableTryGetStringByStringInternal;
                XLuaCompatFastHooks.TableSetIntByString = TableSetIntByStringInternal;
                XLuaCompatFastHooks.TableSetLongByString = TableSetLongByStringInternal;
                XLuaCompatFastHooks.TableSetFloatByString = TableSetFloatByStringInternal;
                XLuaCompatFastHooks.TableSetDoubleByString = TableSetDoubleByStringInternal;
                XLuaCompatFastHooks.TableSetBoolByString = TableSetBoolByStringInternal;
                XLuaCompatFastHooks.TableSetStringByString = TableSetStringByStringInternal;
                XLuaCompatFastHooks.TableGetMutationVersion = TableGetMutationVersionInternal;
            }

            public void Initialize(Func<string, object> moduleLoader)
            {
                LuaIl2CppAppDomain.Initialize(moduleLoader);
            }

            public void Reset(Func<string, object> moduleLoader)
            {
                LuaIl2CppAppDomain.Reset(moduleLoader);
            }

            public void ProcessPendingRefReleases()
            {
                LuaIl2CppAppDomain.ProcessPendingRefReleases();
            }

            public Delegate GetFunction(Type delegateType, string luaModule, string luaMethodName)
            {
                return LuaIl2CppAppDomain.GetFunction(delegateType, luaModule, luaMethodName);
            }

            public bool IsInitialized => IsInitializedInternal();

            public long GetDomainId() => GetDomainIdInternal();

            public void EnsureInitialized(Func<string, object> moduleLoader)
            {
                EnsureInitializedInternal(moduleLoader);
                LuaAppDomain.ActiveDomainId = GetDomainIdInternal();
            }

            public Func<string, object> GetModuleLoader() => GetModuleLoaderInternal();

            public void SetModuleLoader(Func<string, object> moduleLoader) => SetModuleLoaderInternal(moduleLoader);

            public void ShutdownForXLua()
            {
                try
                {
                    ShutdownForXLuaInternal();
                }
                finally
                {
                    LuaAppDomain.ActiveDomainId = 0;
                }
            }

            public object[] DoString(byte[] chunk, string chunkName, int envTableRef) => DoStringInternal(chunk, chunkName, envTableRef);

            public object LoadString(byte[] chunk, string chunkName, int envTableRef, Type returnType) => LoadStringInternal(chunk, chunkName, envTableRef, returnType);

            public int GetGlobalTableRef() => GetGlobalTableRefInternal();

            public int NewTableRef() => NewTableRefInternal();

            public int CloneRef(int luaRef) => CloneRefInternal(luaRef);

            public void ReleaseRef(long domainId, int luaRef, bool fromFinalizer) => ReleaseRefInternal(domainId, luaRef, fromFinalizer);

            public bool RefEquals(int refA, int refB) => RefEqualsInternal(refA, refB);

            public int RefHashCode(int luaRef) => RefHashCodeInternal(luaRef);

            public object TableGet(int tableRef, object key, Type valueType, out bool found) => TableGetInternal(tableRef, key, valueType, false, out found);
            public object GetMember(int tableRef, string key, Type valueType, bool ownOnly, out bool found) =>
                TableGetInternal(tableRef, key, valueType, ownOnly, out found);

            public bool TryGetListElement(int tableRef, int index, Type valueType, bool convertTables, out object value)
            {
                value = ListElementInternal(tableRef, index, valueType, convertTables, out bool accepted);
                return accepted;
            }

            public bool CanProxyInterface(Type interfaceType) =>
                XLua.XLuaInterfaceProxyRegistry.IsRegistered(interfaceType);

            public void TableSet(int tableRef, object key, object value) => TableSetInternal(tableRef, key, value);

            public bool TableTryGetIntByString(int tableRef, string key, out int value) => TableTryGetIntByStringInternal(tableRef, key, out value);

            public bool TableTryGetLongByString(int tableRef, string key, out long value) => TableTryGetLongByStringInternal(tableRef, key, out value);

            public bool TableTryGetFloatByString(int tableRef, string key, out float value) => TableTryGetFloatByStringInternal(tableRef, key, out value);

            public bool TableTryGetDoubleByString(int tableRef, string key, out double value) => TableTryGetDoubleByStringInternal(tableRef, key, out value);

            public bool TableTryGetBoolByString(int tableRef, string key, out bool value) => TableTryGetBoolByStringInternal(tableRef, key, out value);

            public bool TableTryGetStringByString(int tableRef, string key, out string value) => TableTryGetStringByStringInternal(tableRef, key, out value);

            public void TableSetIntByString(int tableRef, string key, int value) => TableSetIntByStringInternal(tableRef, key, value);

            public void TableSetLongByString(int tableRef, string key, long value) => TableSetLongByStringInternal(tableRef, key, value);

            public void TableSetFloatByString(int tableRef, string key, float value) => TableSetFloatByStringInternal(tableRef, key, value);

            public void TableSetDoubleByString(int tableRef, string key, double value) => TableSetDoubleByStringInternal(tableRef, key, value);

            public void TableSetBoolByString(int tableRef, string key, bool value) => TableSetBoolByStringInternal(tableRef, key, value);

            public void TableSetStringByString(int tableRef, string key, string value) => TableSetStringByStringInternal(tableRef, key, value);

            public bool TableTryGetIntByInt(int tableRef, int key, out int value) => TableTryGetIntByIntInternal(tableRef, key, out value);

            public bool TableTryGetDoubleByInt(int tableRef, int key, out double value) => TableTryGetDoubleByIntInternal(tableRef, key, out value);

            public bool TableTryGetStringByInt(int tableRef, int key, out string value) => TableTryGetStringByIntInternal(tableRef, key, out value);

            public void TableSetIntByInt(int tableRef, int key, int value) => TableSetIntByIntInternal(tableRef, key, value);

            public void TableSetDoubleByInt(int tableRef, int key, double value) => TableSetDoubleByIntInternal(tableRef, key, value);

            public void TableSetStringByInt(int tableRef, int key, string value) => TableSetStringByIntInternal(tableRef, key, value);

            public bool TableContainsKey(int tableRef, object key) => TableContainsKeyInternal(tableRef, key);

            public object TableGetInPath(int tableRef, string path, Type valueType, out bool found) => TableGetInPathInternal(tableRef, path, valueType, out found);

            public void TableSetInPath(int tableRef, string path, object value) => TableSetInPathInternal(tableRef, path, value);

            public int TableLength(int tableRef) => TableLengthInternal(tableRef);

            public void TableSetMetaTable(int tableRef, int metaTableRef) => TableSetMetaTableInternal(tableRef, metaTableRef);

            public object TableCast(int tableRef, Type targetType) => TableCastInternal(tableRef, targetType);

            public object[] TableGetKeys(int tableRef, Type keyType) => TableGetKeysInternal(tableRef, keyType);

            public void TableGetEntries(int tableRef, Type keyType, Type valueType, out object[] keys, out object[] values) =>
                TableGetEntriesInternal(tableRef, keyType, valueType, out keys, out values);

            public object[] FunctionCall(int funcRef, object[] args, Type[] returnTypes) => FunctionCallInternal(funcRef, args, returnTypes);

            public Delegate FunctionCastDelegate(int funcRef, Type delegateType, bool allowNilValueReturn = false) =>
                FunctionCastDelegateInternal(funcRef, delegateType, allowNilValueReturn);

            public void FunctionSetEnv(int funcRef, int envTableRef) => FunctionSetEnvInternal(funcRef, envTableRef);

            public void RegisterTypeAlias(Type targetType, string aliasTypeName) => RegisterTypeAliasInternal(targetType, aliasTypeName);

            public int LuaGc(int what, int data) => LuaGcInternal(what, data);

            public void AddBuiltinLoader(string name, Delegate initer) => AddBuiltinLoaderInternal(name, initer);
        }
    }
}
