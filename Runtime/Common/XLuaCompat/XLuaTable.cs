// xLua LuaTable compatibility class backed by ZLua.

using System;
using System.Collections;
using System.Collections.Generic;
using System.Globalization;
using System.Reflection;
using System.Runtime.CompilerServices;
using ZLua;

namespace XLua
{
    public partial class LuaTable : LuaBase
    {
        private delegate bool TryGetByStringDelegate<TValue>(IXLuaCompatRuntime runtime, int tableRef, string key, out TValue value);
        private delegate bool TryGetByIntDelegate<TValue>(IXLuaCompatRuntime runtime, int tableRef, int key, out TValue value);

        public LuaTable(int reference, LuaEnv luaenv)
            : base(reference, luaenv)
        {
        }

        internal uint GetMutationVersion()
        {
            if (disposed || DomainId != LuaAppDomain.ActiveDomainId)
                return 0u;
            Func<int, uint> hook = XLuaCompatFastHooks.TableGetMutationVersion;
            return hook != null ? hook(luaReference) : 0u;
        }

        public void Get<TKey, TValue>(TKey key, out TValue value)
        {
            EnsureNotDisposed();
            try
            {
                if (key is string strKey)
                {
                    DirectTryGetByStringFn<TValue> directGet = TypedAccess<TValue>.DirectTryGetByString;
                    if (directGet != null)
                    {
                        if (directGet(luaReference, strKey, out value))
                            return;
                    }
                    else
                    {
                        TryGetByStringDelegate<TValue> fastGet = TypedAccess<TValue>.TryGetByString;
                        if (fastGet != null && fastGet(Runtime, luaReference, strKey, out value))
                            return;
                    }
                }
                else if (typeof(TKey) == typeof(int))
                {
                    TryGetByIntDelegate<TValue> fastGet = TypedAccess<TValue>.TryGetByInt;
                    if (fastGet != null && fastGet(Runtime, luaReference, KeyHelper<TKey>.AsInt32(key), out value))
                    {
                        return;
                    }
                }

                object raw = Runtime.TableGet(luaReference, key, typeof(TValue), out bool found);
                value = ConvertOrThrow<TValue>(raw, found);
            }
            catch (LuaScriptException ex)
            {
                throw WrapLuaException(ex);
            }
        }

        public TValue Get<TKey, TValue>(TKey key)
        {
            Get(key, out TValue ret);
            return ret;
        }

        public TValue Get<TValue>(string key)
        {
            EnsureNotDisposed();
            try
            {
                if (key != null)
                {
                    DirectTryGetByStringFn<TValue> directGet = TypedAccess<TValue>.DirectTryGetByString;
                    if (directGet != null)
                    {
                        if (directGet(luaReference, key, out TValue directVal))
                            return directVal;
                    }
                    else
                    {
                        TryGetByStringDelegate<TValue> fastGet = TypedAccess<TValue>.TryGetByString;
                        if (fastGet != null && fastGet(Runtime, luaReference, key, out TValue fastVal))
                            return fastVal;
                    }
                }

                object raw = Runtime.TableGet(luaReference, key, typeof(TValue), out bool found);
                return ConvertOrThrow<TValue>(raw, found);
            }
            catch (LuaScriptException ex)
            {
                throw WrapLuaException(ex);
            }
        }

        [Obsolete("use no boxing version: Get<TKey, TValue> !")]
        public T Get<T>(object key)
        {
            Get(key, out T ret);
            return ret;
        }

        public bool ContainsKey<TKey>(TKey key)
        {
            EnsureNotDisposed();
            try
            {
                return Runtime.TableContainsKey(luaReference, key);
            }
            catch (LuaScriptException ex)
            {
                throw WrapLuaException(ex);
            }
        }

        public void Set<TKey, TValue>(TKey key, TValue value)
        {
            EnsureNotDisposed();
            try
            {
                if (key is string strKey)
                {
                    Action<int, string, TValue> directSet = TypedAccess<TValue>.DirectSetByString;
                    if (directSet != null)
                    {
                        directSet(luaReference, strKey, value);
                        return;
                    }
                    Action<IXLuaCompatRuntime, int, string, TValue> fastSet = TypedAccess<TValue>.SetByString;
                    if (fastSet != null)
                    {
                        fastSet(Runtime, luaReference, strKey, value);
                        return;
                    }
                }
                else
                {
                    if (key == null)
                    {
                        throw new ArgumentNullException(nameof(key), "Lua table key cannot be null.");
                    }

                    if (key is double dk && double.IsNaN(dk))
                    {
                        throw new ArgumentException("Lua table key cannot be NaN.", nameof(key));
                    }

                    if (key is float fk && float.IsNaN(fk))
                    {
                        throw new ArgumentException("Lua table key cannot be NaN.", nameof(key));
                    }

                    if (typeof(TKey) == typeof(int))
                    {
                        Action<IXLuaCompatRuntime, int, int, TValue> fastSet = TypedAccess<TValue>.SetByInt;
                        if (fastSet != null)
                        {
                            fastSet(Runtime, luaReference, KeyHelper<TKey>.AsInt32(key), value);
                            return;
                        }
                    }
                }

                Runtime.TableSet(luaReference, key, value);
            }
            catch (LuaScriptException ex)
            {
                throw WrapLuaException(ex);
            }
        }

        public T GetInPath<T>(string path)
        {
            EnsureNotDisposed();
            if (path == null)
            {
                throw new ArgumentNullException(nameof(path));
            }

            try
            {
                object raw = Runtime.TableGetInPath(luaReference, path, typeof(T), out bool found);
                return ConvertOrThrow<T>(raw, found);
            }
            catch (LuaScriptException ex)
            {
                throw WrapLuaException(ex);
            }
        }

        public void SetInPath<T>(string path, T val)
        {
            EnsureNotDisposed();
            if (path == null)
            {
                throw new ArgumentNullException(nameof(path));
            }

            try
            {
                Runtime.TableSetInPath(luaReference, path, val);
            }
            catch (LuaScriptException ex)
            {
                throw WrapLuaException(ex);
            }
        }

        [Obsolete("use no boxing version: GetInPath/SetInPath Get/Set instead!")]
        public object this[string field]
        {
            get => GetInPath<object>(field);
            set => SetInPath(field, value);
        }

        [Obsolete("use no boxing version: GetInPath/SetInPath Get/Set instead!")]
        public object this[object field]
        {
            get => Get<object, object>(field);
            set => Set(field, value);
        }

        public void ForEach<TKey, TValue>(Action<TKey, TValue> action)
        {
            EnsureNotDisposed();
            if (action == null)
            {
                throw new ArgumentNullException(nameof(action));
            }

            object[] keys;
            object[] values;
            try
            {
                Runtime.TableGetEntries(luaReference, typeof(TKey), typeof(TValue), out keys, out values);
            }
            catch (LuaScriptException ex)
            {
                throw WrapLuaException(ex);
            }
            if (keys == null || values == null)
            {
                return;
            }

            int count = Math.Min(keys.Length, values.Length);
            for (int i = 0; i < count; i++)
            {
                TKey k = ConvertEntry<TKey>(keys[i]);
                TValue v = ConvertEntry<TValue>(values[i]);
                action(k, v);
            }
        }

        public int Length
        {
            get
            {
                EnsureNotDisposed();
                try
                {
                    return Runtime.TableLength(luaReference);
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
            }
        }

        public IEnumerable GetKeys()
        {
            EnsureNotDisposed();
            object[] keys;
            try
            {
                keys = Runtime.TableGetKeys(luaReference, typeof(object));
            }
            catch (LuaScriptException ex)
            {
                throw WrapLuaException(ex);
            }
            if (keys == null)
            {
                yield break;
            }

            for (int i = 0; i < keys.Length; i++)
            {
                yield return keys[i];
            }
        }

        public IEnumerable<T> GetKeys<T>()
        {
            EnsureNotDisposed();
            object[] keys;
            try
            {
                keys = Runtime.TableGetKeys(luaReference, typeof(T));
            }
            catch (LuaScriptException ex)
            {
                throw WrapLuaException(ex);
            }
            if (keys == null)
            {
                yield break;
            }

            for (int i = 0; i < keys.Length; i++)
            {
                yield return ConvertEntry<T>(keys[i]);
            }
        }

        public void SetMetaTable(LuaTable metaTable)
        {
            EnsureNotDisposed();
            try
            {
                Runtime.TableSetMetaTable(luaReference, metaTable != null ? metaTable.GetValidatedLuaReference() : -1);
            }
            catch (LuaScriptException ex)
            {
                throw WrapLuaException(ex);
            }
        }

        public T Cast<T>()
        {
            EnsureNotDisposed();
            Type targetType = typeof(T);
            if (targetType == typeof(LuaTable) || targetType == typeof(LuaBase) || targetType == typeof(object))
            {
                return (T)(object)this;
            }

            object result = CastToType(targetType);
            return (T)result;
        }

        internal static Type GetCollectionContract(Type type, out bool dictionary)
        {
            dictionary = typeof(IDictionary).IsAssignableFrom(type);
            if ((!dictionary && !typeof(IList).IsAssignableFrom(type)) || type.IsAbstract)
                return null;
            if (type.IsGenericType)
            {
                Type definition = type.GetGenericTypeDefinition();
                if (definition == typeof(List<>) || definition == typeof(Dictionary<,>))
                    return type;
            }
            if (type.GetConstructor(Type.EmptyTypes) == null)
                return null;

            // The concrete type may bind, reorder or omit the collection's type parameters.
            Type contract = dictionary ? typeof(IDictionary<,>) : typeof(IList<>);
            foreach (Type iface in type.GetInterfaces())
            {
                if (iface.IsGenericType && iface.GetGenericTypeDefinition() == contract)
                    return iface;
            }
            return null;
        }

        private const int MaxCastDepth = 32;
        [ThreadStatic]
        private static int s_castDepth;

        internal object CastToType(Type targetType)
        {
            if (s_castDepth >= MaxCastDepth)
            {
                throw new LuaException($"zlua: maximum LuaTable.Cast<{targetType.Name}> nesting depth ({MaxCastDepth}) exceeded; possible cyclic table");
            }

            s_castDepth++;
            try
            {
                return CastToTypeCore(targetType);
            }
            finally
            {
                s_castDepth--;
            }
        }

        private object CastToTypeCore(Type targetType)
        {
            if (targetType == typeof(LuaTable) || targetType == typeof(LuaBase) || targetType == typeof(object))
            {
                return this;
            }

            if (targetType.IsInterface && XLuaInterfaceProxyRegistry.IsRegistered(targetType))
            {
                int clonedRef = Runtime.CloneRef(luaReference);
                LuaTable ownedTable = LuaBase.CreateTable(clonedRef);
                try
                {
                    if (XLuaInterfaceProxyRegistry.TryCreate(targetType, ownedTable, out object proxy))
                    {
                        return proxy;
                    }

                    ownedTable.Dispose();
                }
                catch
                {
                    ownedTable.Dispose();
                    throw;
                }
            }

            // Try backend native cast first (handles arrays / special types).
            object nativeResult;
            try
            {
                nativeResult = Runtime.TableCast(luaReference, targetType);
            }
            catch (LuaScriptException ex)
            {
                throw WrapLuaException(ex);
            }
            if (nativeResult != null)
            {
                return nativeResult;
            }

            // Generic Dictionary<TKey, TValue>
            Type collection = GetCollectionContract(targetType, out bool dictionary);
            if (collection != null && dictionary)
            {
                Type[] args = collection.GetGenericArguments();
                Type keyType = args[0];
                Type valType = args[1];
                IDictionary dict = (IDictionary)Activator.CreateInstance(targetType);
                object[] keys;
                object[] values;
                try
                {
                    Runtime.TableGetEntries(luaReference, keyType, valType, out keys, out values);
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }
                if (keys != null && values != null)
                {
                    int count = Math.Min(keys.Length, values.Length);
                    for (int i = 0; i < count; i++)
                    {
                        if (keys[i] != null)
                        {
                            dict[CoerceValue(keys[i], keyType)] = CoerceValue(values[i], valType);
                        }
                    }
                }

                return dict;
            }

            // Generic List<TElement>
            if (collection != null)
            {
                Type elemType = collection.GetGenericArguments()[0];
                IList list = (IList)Activator.CreateInstance(targetType);
                var reader = (IXLuaTableReader)Runtime;
                Type valueType = Nullable.GetUnderlyingType(elemType) ?? elemType;
                bool acceptsNil = !elemType.IsValueType || valueType != elemType;
                // For a structurally assignable table, surface errors from the actual
                // conversion (including exceptions in user constructors and setters).
                bool convertTables = (valueType.IsArray && valueType.GetArrayRank() == 1)
                    || (valueType.IsInterface && reader.CanProxyInterface(valueType))
                    || (valueType.IsValueType && !valueType.IsPrimitive && !valueType.IsEnum && valueType != typeof(decimal))
                    || (!valueType.IsAbstract && valueType.GetConstructor(Type.EmptyTypes) != null);
                try
                {
                    int length = Runtime.TableLength(luaReference);
                    for (int offset = 0; offset < length; offset++)
                    {
                        if (reader.TryGetListElement(luaReference, offset + 1, valueType, convertTables, out object elem)
                            && (elem != null || acceptsNil))
                        {
                            list.Add(CoerceValue(elem, elemType));
                        }
                    }
                }
                catch (LuaScriptException ex)
                {
                    throw WrapLuaException(ex);
                }

                return list;
            }

            // Reject primitives, enums, Nullable<T>, decimal, strings, delegates, abstract types, and interfaces.
            if (targetType.IsPrimitive
                || targetType.IsEnum
                || targetType == typeof(decimal)
                || targetType == typeof(string)
                || targetType.IsAbstract
                || targetType.IsInterface
                || Nullable.GetUnderlyingType(targetType) != null
                || typeof(Delegate).IsAssignableFrom(targetType))
            {
                throw new InvalidCastException($"Cannot cast LuaTable to {targetType.FullName}");
            }

            // Plain class or struct with default constructor: copy matching public fields/properties.
            if (targetType.IsValueType || targetType.GetConstructor(Type.EmptyTypes) != null)
            {
                object instance = Activator.CreateInstance(targetType);
                var reader = (IXLuaTableReader)Runtime;
                bool ownOnly = targetType.IsClass;
                FieldInfo[] fields = targetType.GetFields(BindingFlags.Public | BindingFlags.Instance);
                for (int i = 0; i < fields.Length; i++)
                {
                    FieldInfo field = fields[i];
                    if (field.IsInitOnly || field.IsLiteral)
                    {
                        continue;
                    }

                    object val;
                    bool found;
                    try
                    {
                        val = reader.GetMember(luaReference, field.Name, field.FieldType, ownOnly, out found);
                    }
                    catch (LuaScriptException ex)
                    {
                        throw WrapLuaException(ex);
                    }
                    if (found)
                    {
                        field.SetValue(instance, CoerceValue(val, field.FieldType));
                    }
                }

                PropertyInfo[] props = targetType.GetProperties(BindingFlags.Public | BindingFlags.Instance);
                for (int i = 0; i < props.Length; i++)
                {
                    PropertyInfo prop = props[i];
                    if (!prop.CanWrite || prop.SetMethod == null || !prop.SetMethod.IsPublic || prop.GetIndexParameters().Length != 0)
                    {
                        continue;
                    }

                    object val;
                    bool found;
                    try
                    {
                        val = reader.GetMember(luaReference, prop.Name, prop.PropertyType, ownOnly, out found);
                    }
                    catch (LuaScriptException ex)
                    {
                        throw WrapLuaException(ex);
                    }
                    if (found)
                    {
                        prop.SetValue(instance, CoerceValue(val, prop.PropertyType), null);
                    }
                }

                return instance;
            }

            // Reference class with no parameterless constructor: xLua v2.1.3+ returns null instead of throwing.
            if (targetType.IsClass)
            {
                return null;
            }

            throw new InvalidCastException($"Cannot cast LuaTable to {targetType.FullName}");
        }

        private static TValue ConvertOrThrow<TValue>(object raw, bool found)
        {
            Type targetType = typeof(TValue);
            if (!found || raw == null)
            {
                if (targetType.IsValueType && Nullable.GetUnderlyingType(targetType) == null)
                {
                    throw new InvalidCastException("can not assign nil to " + targetType.FullName);
                }

                return default;
            }

            if (raw is TValue typed)
            {
                return typed;
            }

            return (TValue)CoerceValue(raw, targetType);
        }

        private static T ConvertEntry<T>(object raw)
        {
            if (raw == null)
            {
                return default;
            }

            if (raw is T typed)
            {
                return typed;
            }

            return (T)CoerceValue(raw, typeof(T));
        }

        internal static object CoerceValue(object raw, Type targetType)
        {
            if (raw == null)
            {
                return targetType.IsValueType && Nullable.GetUnderlyingType(targetType) == null
                    ? Activator.CreateInstance(targetType)
                    : null;
            }

            if (targetType.IsInstanceOfType(raw))
            {
                return raw;
            }

            if (raw is LuaTable nestedTable && targetType != typeof(LuaTable))
            {
                try
                {
                    return nestedTable.CastToType(targetType);
                }
                finally
                {
                    nestedTable.Dispose();
                }
            }

            Type underlying = Nullable.GetUnderlyingType(targetType) ?? targetType;
            if (underlying.IsEnum)
            {
                if (raw is string s)
                {
                    return Enum.Parse(underlying, s);
                }

                return Enum.ToObject(underlying, Convert.ChangeType(raw, Enum.GetUnderlyingType(underlying), CultureInfo.InvariantCulture));
            }

            if (underlying.IsPrimitive || underlying == typeof(decimal))
            {
                return Convert.ChangeType(raw, underlying, CultureInfo.InvariantCulture);
            }

            return raw;
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        private static Exception WrapLuaException(LuaScriptException ex)
        {
            return ex is LuaException ? ex : new LuaException(ex.Message, ex);
        }

        public override string ToString()
        {
            return "table :" + luaReference;
        }

        private static int IdentityInt32(int value) => value;

        private static bool TryGetIntByString(IXLuaCompatRuntime rt, int tableRef, string key, out int value) =>
            rt.TableTryGetIntByString(tableRef, key, out value);

        private static bool TryGetLongByString(IXLuaCompatRuntime rt, int tableRef, string key, out long value) =>
            rt.TableTryGetLongByString(tableRef, key, out value);

        private static bool TryGetFloatByString(IXLuaCompatRuntime rt, int tableRef, string key, out float value) =>
            rt.TableTryGetFloatByString(tableRef, key, out value);

        private static bool TryGetDoubleByString(IXLuaCompatRuntime rt, int tableRef, string key, out double value) =>
            rt.TableTryGetDoubleByString(tableRef, key, out value);

        private static bool TryGetBoolByString(IXLuaCompatRuntime rt, int tableRef, string key, out bool value) =>
            rt.TableTryGetBoolByString(tableRef, key, out value);

        private static bool TryGetStringByString(IXLuaCompatRuntime rt, int tableRef, string key, out string value) =>
            rt.TableTryGetStringByString(tableRef, key, out value);

        private static void SetIntByString(IXLuaCompatRuntime rt, int tableRef, string key, int value) =>
            rt.TableSetIntByString(tableRef, key, value);

        private static void SetLongByString(IXLuaCompatRuntime rt, int tableRef, string key, long value) =>
            rt.TableSetLongByString(tableRef, key, value);

        private static void SetFloatByString(IXLuaCompatRuntime rt, int tableRef, string key, float value) =>
            rt.TableSetFloatByString(tableRef, key, value);

        private static void SetDoubleByString(IXLuaCompatRuntime rt, int tableRef, string key, double value) =>
            rt.TableSetDoubleByString(tableRef, key, value);

        private static void SetBoolByString(IXLuaCompatRuntime rt, int tableRef, string key, bool value) =>
            rt.TableSetBoolByString(tableRef, key, value);

        private static void SetStringByString(IXLuaCompatRuntime rt, int tableRef, string key, string value) =>
            rt.TableSetStringByString(tableRef, key, value);

        private static bool TryGetIntByInt(IXLuaCompatRuntime rt, int tableRef, int key, out int value) =>
            rt.TableTryGetIntByInt(tableRef, key, out value);

        private static bool TryGetDoubleByInt(IXLuaCompatRuntime rt, int tableRef, int key, out double value) =>
            rt.TableTryGetDoubleByInt(tableRef, key, out value);

        private static bool TryGetStringByInt(IXLuaCompatRuntime rt, int tableRef, int key, out string value) =>
            rt.TableTryGetStringByInt(tableRef, key, out value);

        private static void SetIntByInt(IXLuaCompatRuntime rt, int tableRef, int key, int value) =>
            rt.TableSetIntByInt(tableRef, key, value);

        private static void SetDoubleByInt(IXLuaCompatRuntime rt, int tableRef, int key, double value) =>
            rt.TableSetDoubleByInt(tableRef, key, value);

        private static void SetStringByInt(IXLuaCompatRuntime rt, int tableRef, int key, string value) =>
            rt.TableSetStringByInt(tableRef, key, value);

        private static class KeyHelper<TKey>
        {
            internal static readonly Func<TKey, int> AsInt32 =
                typeof(TKey) == typeof(int)
                    ? (Func<TKey, int>)(object)(Func<int, int>)IdentityInt32
                    : null;
        }

        private static class TypedAccess<TValue>
        {
            internal static readonly DirectTryGetByStringFn<TValue> DirectTryGetByString;
            internal static readonly Action<int, string, TValue> DirectSetByString;
            internal static readonly TryGetByStringDelegate<TValue> TryGetByString;
            internal static readonly Action<IXLuaCompatRuntime, int, string, TValue> SetByString;
            internal static readonly TryGetByIntDelegate<TValue> TryGetByInt;
            internal static readonly Action<IXLuaCompatRuntime, int, int, TValue> SetByInt;

            static TypedAccess()
            {
                // Ensure backend runtime static constructor has installed XLuaCompatFastHooks.
                try
                {
                    LuaAppDomain.GetXLuaCompatRuntime();
                }
                catch
                {
                    // Ignore when invoked outside initialized Unity runtime (e.g. reflection warmup).
                }

                Type t = typeof(TValue);
                if (t == typeof(int))
                {
                    if (XLuaCompatFastHooks.TableTryGetIntByString != null)
                        DirectTryGetByString = (DirectTryGetByStringFn<TValue>)(object)XLuaCompatFastHooks.TableTryGetIntByString;
                    if (XLuaCompatFastHooks.TableSetIntByString != null)
                        DirectSetByString = (Action<int, string, TValue>)(object)XLuaCompatFastHooks.TableSetIntByString;
                    TryGetByString = (TryGetByStringDelegate<TValue>)(object)(TryGetByStringDelegate<int>)TryGetIntByString;
                    SetByString = (Action<IXLuaCompatRuntime, int, string, TValue>)(object)(Action<IXLuaCompatRuntime, int, string, int>)SetIntByString;
                    TryGetByInt = (TryGetByIntDelegate<TValue>)(object)(TryGetByIntDelegate<int>)TryGetIntByInt;
                    SetByInt = (Action<IXLuaCompatRuntime, int, int, TValue>)(object)(Action<IXLuaCompatRuntime, int, int, int>)SetIntByInt;
                }
                else if (t == typeof(long))
                {
                    if (XLuaCompatFastHooks.TableTryGetLongByString != null)
                        DirectTryGetByString = (DirectTryGetByStringFn<TValue>)(object)XLuaCompatFastHooks.TableTryGetLongByString;
                    if (XLuaCompatFastHooks.TableSetLongByString != null)
                        DirectSetByString = (Action<int, string, TValue>)(object)XLuaCompatFastHooks.TableSetLongByString;
                    TryGetByString = (TryGetByStringDelegate<TValue>)(object)(TryGetByStringDelegate<long>)TryGetLongByString;
                    SetByString = (Action<IXLuaCompatRuntime, int, string, TValue>)(object)(Action<IXLuaCompatRuntime, int, string, long>)SetLongByString;
                }
                else if (t == typeof(float))
                {
                    if (XLuaCompatFastHooks.TableTryGetFloatByString != null)
                        DirectTryGetByString = (DirectTryGetByStringFn<TValue>)(object)XLuaCompatFastHooks.TableTryGetFloatByString;
                    if (XLuaCompatFastHooks.TableSetFloatByString != null)
                        DirectSetByString = (Action<int, string, TValue>)(object)XLuaCompatFastHooks.TableSetFloatByString;
                    TryGetByString = (TryGetByStringDelegate<TValue>)(object)(TryGetByStringDelegate<float>)TryGetFloatByString;
                    SetByString = (Action<IXLuaCompatRuntime, int, string, TValue>)(object)(Action<IXLuaCompatRuntime, int, string, float>)SetFloatByString;
                }
                else if (t == typeof(double))
                {
                    if (XLuaCompatFastHooks.TableTryGetDoubleByString != null)
                        DirectTryGetByString = (DirectTryGetByStringFn<TValue>)(object)XLuaCompatFastHooks.TableTryGetDoubleByString;
                    if (XLuaCompatFastHooks.TableSetDoubleByString != null)
                        DirectSetByString = (Action<int, string, TValue>)(object)XLuaCompatFastHooks.TableSetDoubleByString;
                    TryGetByString = (TryGetByStringDelegate<TValue>)(object)(TryGetByStringDelegate<double>)TryGetDoubleByString;
                    SetByString = (Action<IXLuaCompatRuntime, int, string, TValue>)(object)(Action<IXLuaCompatRuntime, int, string, double>)SetDoubleByString;
                    TryGetByInt = (TryGetByIntDelegate<TValue>)(object)(TryGetByIntDelegate<double>)TryGetDoubleByInt;
                    SetByInt = (Action<IXLuaCompatRuntime, int, int, TValue>)(object)(Action<IXLuaCompatRuntime, int, int, double>)SetDoubleByInt;
                }
                else if (t == typeof(bool))
                {
                    if (XLuaCompatFastHooks.TableTryGetBoolByString != null)
                        DirectTryGetByString = (DirectTryGetByStringFn<TValue>)(object)XLuaCompatFastHooks.TableTryGetBoolByString;
                    if (XLuaCompatFastHooks.TableSetBoolByString != null)
                        DirectSetByString = (Action<int, string, TValue>)(object)XLuaCompatFastHooks.TableSetBoolByString;
                    TryGetByString = (TryGetByStringDelegate<TValue>)(object)(TryGetByStringDelegate<bool>)TryGetBoolByString;
                    SetByString = (Action<IXLuaCompatRuntime, int, string, TValue>)(object)(Action<IXLuaCompatRuntime, int, string, bool>)SetBoolByString;
                }
                else if (t == typeof(string))
                {
                    if (XLuaCompatFastHooks.TableTryGetStringByString != null)
                        DirectTryGetByString = (DirectTryGetByStringFn<TValue>)(object)XLuaCompatFastHooks.TableTryGetStringByString;
                    if (XLuaCompatFastHooks.TableSetStringByString != null)
                        DirectSetByString = (Action<int, string, TValue>)(object)XLuaCompatFastHooks.TableSetStringByString;
                    TryGetByString = (TryGetByStringDelegate<TValue>)(object)(TryGetByStringDelegate<string>)TryGetStringByString;
                    SetByString = (Action<IXLuaCompatRuntime, int, string, TValue>)(object)(Action<IXLuaCompatRuntime, int, string, string>)SetStringByString;
                    TryGetByInt = (TryGetByIntDelegate<TValue>)(object)(TryGetByIntDelegate<string>)TryGetStringByInt;
                    SetByInt = (Action<IXLuaCompatRuntime, int, int, TValue>)(object)(Action<IXLuaCompatRuntime, int, int, string>)SetStringByInt;
                }
            }
        }
    }
}

namespace ZLua
{
    internal interface IXLuaTableReader
    {
        object GetMember(int tableRef, string key, Type valueType, bool ownOnly, out bool found);

        bool TryGetListElement(int tableRef, int index, Type valueType, bool convertTables, out object value);

        bool CanProxyInterface(Type interfaceType);
    }

    internal delegate bool DirectTryGetByStringFn<TValue>(int tableRef, string key, out TValue value);

    internal static class XLuaCompatFastHooks
    {
        internal static DirectTryGetByStringFn<int> TableTryGetIntByString;
        internal static DirectTryGetByStringFn<long> TableTryGetLongByString;
        internal static DirectTryGetByStringFn<float> TableTryGetFloatByString;
        internal static DirectTryGetByStringFn<double> TableTryGetDoubleByString;
        internal static DirectTryGetByStringFn<bool> TableTryGetBoolByString;
        internal static DirectTryGetByStringFn<string> TableTryGetStringByString;
        internal static Action<int, string, int> TableSetIntByString;
        internal static Action<int, string, long> TableSetLongByString;
        internal static Action<int, string, float> TableSetFloatByString;
        internal static Action<int, string, double> TableSetDoubleByString;
        internal static Action<int, string, bool> TableSetBoolByString;
        internal static Action<int, string, string> TableSetStringByString;
        internal static Func<int, uint> TableGetMutationVersion;
    }
}
