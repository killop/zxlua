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
using System.Collections.Generic;
using System.Linq.Expressions;
using System.Reflection;
using System.Reflection.Emit;
using System.Runtime.InteropServices;
using Unity.Collections.LowLevel.Unsafe;
using ZLua.Utils;

namespace ZLua.Marshaling
{
    internal static class StructMarshal
    {
        private static readonly Dictionary<Type, bool> s_blittableCache = new Dictionary<Type, bool>();
        private static readonly Dictionary<Type, Func<object, object>> s_copyCache =
            new Dictionary<Type, Func<object, object>>();
        private static readonly Dictionary<Type, Action<object, IntPtr>> s_writePtrCache =
            new Dictionary<Type, Action<object, IntPtr>>();
        private static readonly Dictionary<Type, Func<IntPtr, object>> s_readPtrCache =
            new Dictionary<Type, Func<IntPtr, object>>();
        private static readonly Dictionary<Type, int> s_sizeCache =
            new Dictionary<Type, int>();

        internal static bool IsStructType(Type type)
        {
            return type != null
                   && type.IsValueType
                   && !type.IsEnum
                   && !type.IsPrimitive
                   && type != typeof(decimal)
                   && !type.IsPointer
                   && !PointerMarshal.IsByRefLikeType(type)
                   && Nullable.GetUnderlyingType(type) == null;
        }

        internal static bool IsBlittable(Type type)
        {
            if (type == null)
            {
                return false;
            }

            lock (s_blittableCache)
            {
                if (s_blittableCache.TryGetValue(type, out bool cached))
                {
                    return cached;
                }

                bool blittable = UnsafeUtility.IsBlittable(type);
                s_blittableCache[type] = blittable;
                return blittable;
            }
        }

        internal static unsafe ByValUserDataHeader* GetByValHeader(IntPtr L, int index)
        {
            if (LuaDll.lua_type(L, index) != LuaDataType.UserData)
            {
                return null;
            }

            if ((ulong)LuaDll.lua_rawlen(L, index) < (ulong)sizeof(ByValUserDataHeader))
            {
                return null;
            }

            UserDataHeader* header = (UserDataHeader*)LuaDll.lua_touserdata(L, index);
            if (header == null || !header->IsByVal)
            {
                return null;
            }

            return (ByValUserDataHeader*)header;
        }

        internal static unsafe byte* PayloadOf(ByValUserDataHeader* header)
        {
            return (byte*)(header + 1);
        }

        /// <summary>
        /// Live data pointer for ByVal userdata: blittable payload, or unboxed companion interior.
        /// </summary>
        internal static unsafe IntPtr GetDataPointer(IntPtr L, int index, Type structType)
        {
            ByValUserDataHeader* header = GetByValHeader(L, index);
            if (header == null)
            {
                LuaCallbackBoundary.Throw("zlua internal error: GetDataPointer expects ByVal userdata");
            }

            Type headerType = TypeHandleStore.GetType(header->TypeHandle);
            if (headerType != structType)
            {
                LuaCallbackBoundary.Throw(
                    $"zlua argument mismatch: cannot convert userdata {headerType?.FullName} to struct: {structType.FullName}");
            }

            if (!IsBlittable(structType))
            {
                LuaCallbackBoundary.Throw(
                    $"zlua internal error: GetDataPointer is only valid for blittable structs (use GetCompanionBoxed for {structType.FullName})");
            }

            return (IntPtr)PayloadOf(header);
        }

        /// <summary>
        /// Non-blittable GC root box for ByVal userdata (null for blittable).
        /// </summary>
        internal static unsafe object GetCompanionBoxed(IntPtr L, int index, Type structType)
        {
            if (IsBlittable(structType))
            {
                return null;
            }

            ByValUserDataHeader* header = GetByValHeader(L, index);
            if (header == null)
            {
                LuaCallbackBoundary.Throw("zlua internal error: GetCompanionBoxed expects ByVal userdata");
            }

            Type headerType = TypeHandleStore.GetType(header->TypeHandle);
            if (headerType != structType)
            {
                LuaCallbackBoundary.Throw(
                    $"zlua argument mismatch: cannot convert userdata {headerType?.FullName} to struct: {structType.FullName}");
            }

            IntPtr udPtr = (IntPtr)header;
            if (!StructRegistry.TryGetBoxed(udPtr, out object boxed) || boxed == null)
            {
                LuaCallbackBoundary.Throw($"zlua internal error: missing boxed companion for {structType.FullName}");
            }

            return boxed;
        }

        /// <summary>Blittable ByVal payload as <c>ref T</c> (requires unmanaged / blittable T).</summary>
        internal static unsafe ref T AsRef<T>(IntPtr L, int index) where T : unmanaged
        {
            return ref *(T*)(void*)GetDataPointer(L, index, typeof(T));
        }

        /// <summary>
        /// Push unmanaged struct without boxing through <see cref="object"/> / <see cref="CopyValue"/>.
        /// </summary>
        internal static unsafe void PushValue<T>(IntPtr L, T value) where T : unmanaged
        {
            Type structType = typeof(T);
            int payloadSize = UnsafeUtility.SizeOf<T>();
            ByValUserDataHeader* header = CreateByValUserDataHeader(
                L, structType, payloadSize, LuaConsts.LuaNoRef);
            if (payloadSize > 0)
            {
                *(T*)PayloadOf(header) = value;
            }
        }

        /// <summary>
        /// Copy blittable ByVal userdata out as <typeparamref name="T"/> (Lua → C# by-value arg).
        /// </summary>
        internal static unsafe T PopValue<T>(IntPtr L, int index) where T : unmanaged
        {
            LuaDataType luaType = LuaDll.lua_type(L, index);
            if (luaType == LuaDataType.Table)
            {
                return (T)PopFromLuaTable(L, index, typeof(T));
            }

            if (luaType == LuaDataType.UserData
                && ObjectRegistry.TryGetObject(L, index, out object obj)
                && obj is XLua.RawObject raw
                && raw.Target is T rawVal)
            {
                return rawVal;
            }

            return AsRef<T>(L, index);
        }

        internal static void PushValue(IntPtr L, object boxedOrValue, Type structType, int metatableRefIndex)
        {
            if (structType == null)
            {
                LuaCallbackBoundary.Throw("zlua internal error: structType is null");
            }

            object boxed = boxedOrValue ?? Activator.CreateInstance(structType);
            if (!structType.IsInstanceOfType(boxed))
            {
                LuaCallbackBoundary.Throw(
                    $"zlua argument mismatch: cannot convert {boxed.GetType().FullName} to {structType.FullName}");
            }

            int payloadSize = GetPayloadSize(structType);
            unsafe
            {
                ByValUserDataHeader* header = CreateByValUserDataHeader(L, structType, payloadSize, metatableRefIndex);
                IntPtr udPtr = (IntPtr)header;
                if (IsBlittable(structType) && payloadSize > 0)
                {
                    // Copy via IL stobj (supports generic and AutoLayout blittable structs that Marshal.StructureToPtr rejects).
                    WriteBoxedToBlittablePtr(boxed, (IntPtr)PayloadOf(header), structType);
                }
                else if (!IsBlittable(structType))
                {
                    object owned = CopyValue(boxed, structType);
                    StructRegistry.RegisterBoxed(udPtr, owned);
                }
            }
        }

        internal static void PushValue(IntPtr L, object boxedOrValue, Type structType)
        {
            PushValue(L, boxedOrValue, structType, LuaConsts.LuaNoRef);
        }

        internal static object PushZeroedValue(IntPtr L, Type structType)
        {
            object zero = Activator.CreateInstance(structType);
            PushValue(L, zero, structType, LuaConsts.LuaNoRef);
            return zero;
        }

        /// <summary>
        /// By-val ownership copy out of userdata (Lua → C# argument).
        /// </summary>
        internal static object PopValue(IntPtr L, int index, Type structType)
        {
            if (LuaDll.lua_type(L, index) == LuaDataType.Table)
            {
                return PopFromLuaTable(L, index, structType);
            }

            unsafe
            {
                ByValUserDataHeader* header = GetByValHeader(L, index);
                if (header == null)
                {
                    LuaCallbackBoundary.Throw(
                        $"zlua argument mismatch: cannot convert non-by-val userdata to struct: {structType.FullName}");
                }

                Type headerType = TypeHandleStore.GetType(header->TypeHandle);
                if (headerType != structType)
                {
                    LuaCallbackBoundary.Throw(
                        $"zlua argument mismatch: cannot convert userdata {headerType?.FullName} to struct: {structType.FullName}");
                }

                if (IsBlittable(structType))
                {
                    return ReadBlittablePtrToBoxed((IntPtr)PayloadOf(header), structType);
                }

                IntPtr udPtr = (IntPtr)header;
                if (!StructRegistry.TryGetBoxed(udPtr, out object boxed) || boxed == null)
                {
                    LuaCallbackBoundary.Throw($"zlua internal error: missing boxed companion for {structType.FullName}");
                }

                return CopyValue(boxed, structType);
            }
        }

        private const int MaxTablePopDepth = 32;
        [ThreadStatic]
        private static HashSet<IntPtr> s_activePopTables;
        [ThreadStatic]
        private static int s_popTableDepth;

        private static LuaDataType SafeGetTableField(IntPtr L, int absIndex, string fieldName, bool ownOnly)
        {
            if (LuaDll.lua_checkstack(L, 6) == 0)
            {
                LuaCallbackBoundary.Throw("zlua: Lua stack overflow while reading table fields");
            }

            if (ownOnly)
            {
                BytesMarshal.PushStringAsOctets(L, fieldName);
                return LuaDll.lua_rawget(L, absIndex);
            }

            int savedTop = LuaDll.lua_gettop(L);
            try
            {
                LuaDll.lua_pushvalue(L, absIndex);
                BytesMarshal.PushStringAsOctets(L, fieldName);
                LuaDataType vt = ZLua.Lvm.XLuaCompatRuntimeMono.ProtectedGetTable(L);
                // ProtectedGetTable leaves [..., tblCopy, val]; remove tblCopy so caller pops 1 slot.
                LuaDll.lua_remove(L, -2);
                return vt;
            }
            catch
            {
                LuaDll.lua_settop(L, savedTop);
                throw;
            }
        }

        internal static object PopFromLuaTable(IntPtr L, int index, Type targetType)
        {
            int absIndex = LuaDll.lua_absindex(L, index);
            if (s_popTableDepth >= MaxTablePopDepth)
            {
                LuaCallbackBoundary.Throw($"zlua: table-to-{targetType.Name} conversion exceeded max depth ({MaxTablePopDepth}); possible cyclic table");
            }

            IntPtr tblPtr = LuaDll.lua_topointer(L, absIndex);
            HashSet<IntPtr> active = s_activePopTables ?? (s_activePopTables = new HashSet<IntPtr>());
            if (tblPtr != IntPtr.Zero && !active.Add(tblPtr))
            {
                LuaCallbackBoundary.Throw($"zlua: cyclic Lua table detected while converting to {targetType.Name}");
            }

            s_popTableDepth++;
            try
            {
                object instance = Activator.CreateInstance(targetType);
                FieldInfo[] fields = targetType.GetFields(BindingFlags.Public | BindingFlags.Instance);
                for (int i = 0; i < fields.Length; i++)
                {
                    FieldInfo field = fields[i];
                    if (field.IsInitOnly || field.IsLiteral)
                    {
                        continue;
                    }

                    LuaDataType fieldLuaType = SafeGetTableField(L, absIndex, field.Name, targetType.IsClass);
                    try
                    {
                        if (fieldLuaType != LuaDataType.Nil)
                        {
                            object val = TypedMarshal.PopObject(L, -1, field.FieldType);
                            field.SetValue(instance, val);
                        }
                    }
                    finally
                    {
                        LuaDll.lua_pop(L, 1);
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

                    LuaDataType propLuaType = SafeGetTableField(L, absIndex, prop.Name, targetType.IsClass);
                    try
                    {
                        if (propLuaType != LuaDataType.Nil)
                        {
                            object val = TypedMarshal.PopObject(L, -1, prop.PropertyType);
                            prop.SetValue(instance, val, null);
                        }
                    }
                    finally
                    {
                        LuaDll.lua_pop(L, 1);
                    }
                }

                return instance;
            }
            finally
            {
                s_popTableDepth--;
                if (tblPtr != IntPtr.Zero)
                {
                    active.Remove(tblPtr);
                }
            }
        }

        internal static unsafe void TryWriteBackByVal(IntPtr L, int index, Type structType, object updatedValue)
        {
            if (index <= 0 || updatedValue == null || !IsStructType(structType) || !structType.IsInstanceOfType(updatedValue))
            {
                return;
            }

            ByValUserDataHeader* header = GetByValHeader(L, index);
            if (header == null || TypeHandleStore.GetType(header->TypeHandle) != structType)
            {
                return;
            }

            if (IsBlittable(structType))
            {
                int payloadSize = GetPayloadSize(structType);
                if (payloadSize > 0)
                {
                    WriteBoxedToBlittablePtr(updatedValue, (IntPtr)PayloadOf(header), structType);
                }
            }
            else
            {
                StructRegistry.RegisterBoxed((IntPtr)header, CopyValue(updatedValue, structType));
            }
        }

        internal static void WriteBoxedToBlittablePtr(object boxed, IntPtr dstPtr, Type valueType)
        {
            Action<object, IntPtr> writer;
            lock (s_writePtrCache)
            {
                if (!s_writePtrCache.TryGetValue(valueType, out writer))
                {
                    writer = BuildWriteToPtr(valueType);
                    s_writePtrCache[valueType] = writer;
                }
            }

            writer(boxed, dstPtr);
        }

        internal static object ReadBlittablePtrToBoxed(IntPtr srcPtr, Type valueType)
        {
            Func<IntPtr, object> reader;
            lock (s_readPtrCache)
            {
                if (!s_readPtrCache.TryGetValue(valueType, out reader))
                {
                    reader = BuildReadFromPtr(valueType);
                    s_readPtrCache[valueType] = reader;
                }
            }

            return reader(srcPtr);
        }

        private static Action<object, IntPtr> BuildWriteToPtr(Type valueType)
        {
            var dm = new DynamicMethod(
                $"zlua_write_ptr_{valueType.Name}",
                typeof(void),
                new[] { typeof(object), typeof(IntPtr) },
                typeof(StructMarshal).Module,
                skipVisibility: true);
            ILGenerator il = dm.GetILGenerator();
            il.Emit(OpCodes.Ldarg_1);
            il.Emit(OpCodes.Ldarg_0);
            il.Emit(OpCodes.Unbox_Any, valueType);
            il.Emit(OpCodes.Stobj, valueType);
            il.Emit(OpCodes.Ret);
            return (Action<object, IntPtr>)dm.CreateDelegate(typeof(Action<object, IntPtr>));
        }

        private static Func<IntPtr, object> BuildReadFromPtr(Type valueType)
        {
            var dm = new DynamicMethod(
                $"zlua_read_ptr_{valueType.Name}",
                typeof(object),
                new[] { typeof(IntPtr) },
                typeof(StructMarshal).Module,
                skipVisibility: true);
            ILGenerator il = dm.GetILGenerator();
            il.Emit(OpCodes.Ldarg_0);
            il.Emit(OpCodes.Ldobj, valueType);
            il.Emit(OpCodes.Box, valueType);
            il.Emit(OpCodes.Ret);
            return (Func<IntPtr, object>)dm.CreateDelegate(typeof(Func<IntPtr, object>));
        }

        private static unsafe ByValUserDataHeader* CreateByValUserDataHeader(IntPtr L, Type klass, int payloadSize, int metatableRefIndex)
        {
            UIntPtr totalSize = (UIntPtr)(sizeof(ByValUserDataHeader) + Math.Max(payloadSize, 0));
            ByValUserDataHeader* header = (ByValUserDataHeader*)LuaDll.lua_newuserdatauv(L, totalSize, 0);
            header->Header.Init(UserDataKind.ByVal);
            header->TypeHandle = TypeHandleStore.GetHandle(klass);

            if (metatableRefIndex != LuaConsts.LuaNoRef)
            {
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, metatableRefIndex);
                LuaDll.lua_setmetatable(L, -2);
            }
            else
            {
                Action<IntPtr, Type> push = MetatableHooks.PushByValMetatable;
                if (push == null)
                {
                    LuaCallbackBoundary.Throw("zlua internal error: ByVal metatable hook not registered");
                }

                push(L, klass);
                LuaDll.lua_setmetatable(L, -2);
            }

            return header;
        }

        private static int GetPayloadSize(Type structType)
        {
            if (!IsBlittable(structType))
            {
                return 0;
            }

            return GetValueTypeSize(structType);
        }

        internal static int GetValueTypeSize(Type valueType)
        {
            lock (s_sizeCache)
            {
                if (s_sizeCache.TryGetValue(valueType, out int cached))
                {
                    return cached;
                }

                // IL sizeof works for ALL CLR value types including generic & AutoLayout structs.
                var dm = new DynamicMethod(
                    $"zlua_sizeof_{valueType.Name}",
                    typeof(int),
                    Type.EmptyTypes,
                    typeof(StructMarshal).Module,
                    skipVisibility: true);
                ILGenerator il = dm.GetILGenerator();
                il.Emit(OpCodes.Sizeof, valueType);
                il.Emit(OpCodes.Ret);
                int size = ((Func<int>)dm.CreateDelegate(typeof(Func<int>)))();
                s_sizeCache[valueType] = size;
                return size;
            }
        }

        private static object CopyValue(object value, Type structType)
        {
            if (value == null)
            {
                return Activator.CreateInstance(structType);
            }

            Func<object, object> copy;
            lock (s_copyCache)
            {
                if (!s_copyCache.TryGetValue(structType, out copy))
                {
                    copy = BuildCopy(structType);
                    s_copyCache[structType] = copy;
                }
            }

            return copy(value);
        }

        private static Func<object, object> BuildCopy(Type structType)
        {
            ParameterExpression valueParam = Expression.Parameter(typeof(object), "value");
            Expression body = Expression.Convert(Expression.Convert(valueParam, structType), typeof(object));
            return Expression.Lambda<Func<object, object>>(body, valueParam).Compile();
        }
    }
}
