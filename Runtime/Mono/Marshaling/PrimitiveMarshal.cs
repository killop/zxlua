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

#if ZLUA_USE_LUAJIT || ZLUA_LUAJIT_2_0 || ZLUA_LUAJIT_2_1 || ZLUA_LUA_5_1 || ZLUA_LUA_5_2
#define ZLUA_MONO_LUA_PRE53
#endif

using System;
using System.Collections.Generic;
using System.Globalization;
using System.Runtime.CompilerServices;
using ZLua.Utils;

namespace ZLua.Marshaling
{
    internal static class PrimitiveMarshal
    {
        private const ulong MaxExactDoubleUInt64 = 1UL << 53;
        private const long MaxExactDoubleInt64 = 1L << 53;

        private const int BaseBoxedPruneThreshold = 4096;
        private static readonly Dictionary<long, WeakReference<object>> s_boxedInt64Cache =
            new Dictionary<long, WeakReference<object>>();
        private static readonly Dictionary<ulong, WeakReference<object>> s_boxedUInt64Cache =
            new Dictionary<ulong, WeakReference<object>>();
        private static int s_nextInt64PruneThreshold = BaseBoxedPruneThreshold;
        private static int s_nextUInt64PruneThreshold = BaseBoxedPruneThreshold;

        private static void PruneDeadWeakRefs<TKey>(Dictionary<TKey, WeakReference<object>> cache)
        {
            List<TKey> dead = null;
            foreach (KeyValuePair<TKey, WeakReference<object>> kv in cache)
            {
                if (!kv.Value.TryGetTarget(out _))
                {
                    (dead ?? (dead = new List<TKey>())).Add(kv.Key);
                }
            }

            if (dead != null)
            {
                for (int i = 0; i < dead.Count; i++)
                {
                    cache.Remove(dead[i]);
                }
            }
        }

        internal static object GetCanonicalBoxedInt64(long v)
        {
            if (s_boxedInt64Cache.TryGetValue(v, out WeakReference<object> wr) && wr.TryGetTarget(out object existing))
            {
                return existing;
            }

            if (s_boxedInt64Cache.Count >= s_nextInt64PruneThreshold)
            {
                PruneDeadWeakRefs(s_boxedInt64Cache);
                long doubled = (long)s_boxedInt64Cache.Count * 2L;
                s_nextInt64PruneThreshold = doubled > int.MaxValue
                    ? int.MaxValue
                    : Math.Max(BaseBoxedPruneThreshold, (int)doubled);
            }

            object boxed = v;
            s_boxedInt64Cache[v] = new WeakReference<object>(boxed);
            return boxed;
        }

        internal static object GetCanonicalBoxedUInt64(ulong v)
        {
            if (s_boxedUInt64Cache.TryGetValue(v, out WeakReference<object> wr) && wr.TryGetTarget(out object existing))
            {
                return existing;
            }

            if (s_boxedUInt64Cache.Count >= s_nextUInt64PruneThreshold)
            {
                PruneDeadWeakRefs(s_boxedUInt64Cache);
                long doubled = (long)s_boxedUInt64Cache.Count * 2L;
                s_nextUInt64PruneThreshold = doubled > int.MaxValue
                    ? int.MaxValue
                    : Math.Max(BaseBoxedPruneThreshold, (int)doubled);
            }

            object boxed = v;
            s_boxedUInt64Cache[v] = new WeakReference<object>(boxed);
            return boxed;
        }

        internal static void ResetBoxedNumericCaches()
        {
            s_boxedInt64Cache.Clear();
            s_boxedUInt64Cache.Clear();
            s_nextInt64PruneThreshold = BaseBoxedPruneThreshold;
            s_nextUInt64PruneThreshold = BaseBoxedPruneThreshold;
        }

        private static bool TryUnwrapRawObject(IntPtr L, int idx, out object target)
        {
            target = null;
            if (LuaDll.lua_type(L, idx) == LuaDataType.UserData
                && ObjectRegistry.TryGetObject(L, idx, out object obj)
                && obj is XLua.RawObject raw)
            {
                target = raw.Target;
                return target != null;
            }

            return false;
        }

        private static bool TryReadBoxedOrRawNumeric(IntPtr L, int idx, out long intVal, out ulong uintVal, out double doubleVal, out bool isUnsigned, out bool isFloat)
        {
            intVal = 0;
            uintVal = 0;
            doubleVal = 0;
            isUnsigned = false;
            isFloat = false;
            if (LuaDll.lua_type(L, idx) != LuaDataType.UserData
                || !ObjectRegistry.TryGetObject(L, idx, out object target)
                || target == null)
            {
                return false;
            }

            if (target is XLua.RawObject raw)
            {
                target = raw.Target;
                if (target == null)
                {
                    return false;
                }
            }

            switch (target)
            {
                case sbyte sb: intVal = sb; return true;
                case byte ub: intVal = ub; uintVal = ub; return true;
                case short s: intVal = s; return true;
                case ushort us: intVal = us; uintVal = us; return true;
                case char c: intVal = c; uintVal = c; return true;
                case int i: intVal = i; return true;
                case uint ui: intVal = ui; uintVal = ui; return true;
                case long l: intVal = l; return true;
                case ulong ul: uintVal = ul; isUnsigned = true; return true;
                case float f: doubleVal = f; isFloat = true; return true;
                case double d: doubleVal = d; isFloat = true; return true;
                case decimal dec: doubleVal = (double)dec; isFloat = true; return true;
                default: return false;
            }
        }

        private static void Expect(IntPtr L, int idx, LuaDataType expected, string name)
        {
            if (LuaDll.lua_type(L, idx) != expected)
            {
                LuaCallbackBoundary.Throw($"zlua argument mismatch: expected {name} at index {idx}");
            }
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        private static void ThrowIntegerOutOfRange(int idx, long value, long minV, long maxV, string typeName)
        {
            LuaCallbackBoundary.Throw(
                $"zlua argument mismatch: integer {value} out of {typeName} range [{minV}, {maxV}] at index {idx}");
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        private static void ThrowNumberOutOfRange(int idx, double value, string typeName)
        {
            LuaCallbackBoundary.Throw(
                $"zlua argument mismatch: number {value} out of {typeName} range at index {idx}");
        }

        private static long ReadCheckedInt64(IntPtr L, int idx, string typeName)
        {
            if (LuaDll.lua_type(L, idx) != LuaDataType.Number)
            {
                if (TryReadBoxedOrRawNumeric(L, idx, out long rawInt, out ulong rawUint, out double rawDouble, out bool isUnsigned, out bool isFloat))
                {
                    if (isUnsigned)
                    {
                        if (rawUint > (ulong)long.MaxValue)
                        {
                            ThrowNumberOutOfRange(idx, rawUint, typeName);
                        }

                        return (long)rawUint;
                    }

                    if (isFloat)
                    {
                        if (double.IsNaN(rawDouble) || double.IsInfinity(rawDouble) || rawDouble < -9223372036854775808.0 || rawDouble >= 9223372036854775808.0)
                        {
                            ThrowNumberOutOfRange(idx, rawDouble, typeName);
                        }

                        return (long)rawDouble;
                    }

                    return rawInt;
                }

                LuaCallbackBoundary.Throw($"zlua argument mismatch: expected number at index {idx}");
            }

            if (LuaDll.lua_isinteger(L, idx) != 0)
            {
                return LuaDll.lua_tointeger(L, idx);
            }

            double n = LuaDll.lua_tonumber(L, idx);
            if (double.IsNaN(n) || double.IsInfinity(n) || n < -9223372036854775808.0 || n >= 9223372036854775808.0)
            {
                ThrowNumberOutOfRange(idx, n, typeName);
            }

            return (long)n;
        }

        internal static void PushBool(IntPtr L, bool v) => LuaDll.lua_pushboolean(L, v ? 1 : 0);
        internal static bool PopBool(IntPtr L, int idx)
        {
            if (LuaDll.lua_type(L, idx) != LuaDataType.Boolean)
            {
                if (TryUnwrapRawObject(L, idx, out object raw) && raw is bool b)
                {
                    return b;
                }

                if (LuaDll.lua_type(L, idx) == LuaDataType.UserData
                    && ObjectRegistry.TryGetObject(L, idx, out object udObj)
                    && udObj is bool udBool)
                {
                    return udBool;
                }

                LuaCallbackBoundary.Throw($"zlua argument mismatch: expected boolean at index {idx}");
            }

            return LuaDll.lua_toboolean(L, idx) != 0;
        }

        internal static object PopEnumObject(IntPtr L, int idx, Type enumType)
        {
            if (LuaDll.lua_type(L, idx) == LuaDataType.UserData && ObjectRegistry.TryGetObject(L, idx, out object udObj))
            {
                if (udObj is XLua.RawObject raw)
                {
                    udObj = raw.Target;
                }

                if (udObj != null && enumType.IsInstanceOfType(udObj))
                {
                    return udObj;
                }
            }

            Type underlying = Enum.GetUnderlyingType(enumType);
            object rawNum = TypedMarshal.PopPrimitive(L, idx, underlying);
            return Enum.ToObject(enumType, rawNum);
        }

        internal static void PushInt8(IntPtr L, sbyte v) => LuaDll.lua_pushinteger(L, v);
        internal static sbyte PopInt8(IntPtr L, int idx)
        {
            long value = ReadCheckedInt64(L, idx, "System.SByte");
            if (value < sbyte.MinValue || value > sbyte.MaxValue)
                ThrowIntegerOutOfRange(idx, value, sbyte.MinValue, sbyte.MaxValue, "System.SByte");
            return (sbyte)value;
        }

        internal static void PushUInt8(IntPtr L, byte v) => LuaDll.lua_pushinteger(L, v);
        internal static byte PopUInt8(IntPtr L, int idx)
        {
            long value = ReadCheckedInt64(L, idx, "System.Byte");
            if (value < byte.MinValue || value > byte.MaxValue)
                ThrowIntegerOutOfRange(idx, value, byte.MinValue, byte.MaxValue, "System.Byte");
            return (byte)value;
        }

        internal static void PushInt16(IntPtr L, short v) => LuaDll.lua_pushinteger(L, v);
        internal static short PopInt16(IntPtr L, int idx)
        {
            long value = ReadCheckedInt64(L, idx, "System.Int16");
            if (value < short.MinValue || value > short.MaxValue)
                ThrowIntegerOutOfRange(idx, value, short.MinValue, short.MaxValue, "System.Int16");
            return (short)value;
        }

        internal static void PushUInt16(IntPtr L, ushort v) => LuaDll.lua_pushinteger(L, v);
        internal static ushort PopUInt16(IntPtr L, int idx)
        {
            long value = ReadCheckedInt64(L, idx, "System.UInt16");
            if (value < ushort.MinValue || value > ushort.MaxValue)
                ThrowIntegerOutOfRange(idx, value, ushort.MinValue, ushort.MaxValue, "System.UInt16");
            return (ushort)value;
        }

        internal static void PushInt32(IntPtr L, int v) => LuaDll.lua_pushinteger(L, v);
        internal static int PopInt32(IntPtr L, int idx)
        {
            long value = ReadCheckedInt64(L, idx, "System.Int32");
            if (value < int.MinValue || value > int.MaxValue)
                ThrowIntegerOutOfRange(idx, value, int.MinValue, int.MaxValue, "System.Int32");
            return (int)value;
        }

        internal static void PushUInt32(IntPtr L, uint v) => LuaDll.lua_pushinteger(L, v);
        internal static uint PopUInt32(IntPtr L, int idx)
        {
            long value = ReadCheckedInt64(L, idx, "System.UInt32");
            if (value < uint.MinValue || value > uint.MaxValue)
                ThrowIntegerOutOfRange(idx, value, uint.MinValue, uint.MaxValue, "System.UInt32");
            return (uint)value;
        }

        internal static void PushInt64(IntPtr L, long v)
        {
#if ZLUA_MONO_LUA_PRE53
            // Lua 5.1 / 5.2 / LuaJIT numbers are IEEE-754 double (53-bit integer precision):
            // box values outside [-2^53, 2^53] so 64-bit signed precision survives round-trips intact.
            if (v >= -MaxExactDoubleInt64 && v <= MaxExactDoubleInt64)
            {
                LuaDll.lua_pushnumber(L, (double)v);
            }
            else
            {
                ObjectMarshal.Push(L, GetCanonicalBoxedInt64(v), typeof(long));
            }
#else
            LuaDll.lua_pushinteger(L, v);
#endif
        }
        internal static long PopInt64(IntPtr L, int idx)
        {
            return ReadCheckedInt64(L, idx, "System.Int64");
        }

        internal static void PushUInt64(IntPtr L, ulong v)
        {
#if ZLUA_MONO_LUA_PRE53
            // Lua 5.1 / 5.2 / LuaJIT numbers are IEEE-754 double (53-bit integer precision):
            // box values above 2^53 so 64-bit precision survives round-trips intact.
            if (v <= MaxExactDoubleUInt64)
            {
                LuaDll.lua_pushnumber(L, (double)v);
            }
            else
            {
                ObjectMarshal.Push(L, GetCanonicalBoxedUInt64(v), typeof(ulong));
            }
#else
            // Lua 5.3+: lua_Integer is 64-bit signed; store full 64-bit unsigned bit-pattern losslessly.
            LuaDll.lua_pushinteger(L, unchecked((long)v));
#endif
        }

        internal static ulong PopUInt64(IntPtr L, int idx)
        {
            LuaDataType luaType = LuaDll.lua_type(L, idx);
            if (luaType == LuaDataType.UserData && ObjectRegistry.TryGetObject(L, idx, out object udObj))
            {
                if (udObj is XLua.RawObject raw)
                {
                    udObj = raw.Target;
                }

                if (udObj is ulong boxedU64)
                {
                    return boxedU64;
                }

                if (udObj is long boxedI64)
                {
                    return unchecked((ulong)boxedI64);
                }

                if (udObj != null && TryReadBoxedOrRawNumeric(L, idx, out long ri, out ulong ru, out double rd, out bool isU, out bool isF))
                {
                    if (isU) return ru;
                    if (isF)
                    {
                        if (double.IsNaN(rd) || double.IsInfinity(rd) || rd < 0.0 || rd >= 18446744073709551616.0)
                            ThrowNumberOutOfRange(idx, rd, "System.UInt64");
                        return (ulong)rd;
                    }

                    return unchecked((ulong)ri);
                }
            }

            Expect(L, idx, LuaDataType.Number, "number");
            if (LuaDll.lua_isinteger(L, idx) != 0)
            {
                // Preserve full 64-bit unsigned bit pattern (matches PushUInt64 and uint64.parse on Lua 5.3+).
                return unchecked((ulong)LuaDll.lua_tointeger(L, idx));
            }

            double number = LuaDll.lua_tonumber(L, idx);
            if (double.IsNaN(number) || double.IsInfinity(number) || number < 0.0 || number >= 18446744073709551616.0)
                ThrowNumberOutOfRange(idx, number, "System.UInt64");
            return (ulong)number;
        }

        internal static void PushFloat(IntPtr L, float v) => LuaDll.lua_pushnumber(L, v);
        internal static float PopFloat(IntPtr L, int idx)
        {
            if (LuaDll.lua_type(L, idx) != LuaDataType.Number)
            {
                if (TryReadBoxedOrRawNumeric(L, idx, out long ri, out ulong ru, out double rd, out bool isU, out bool isF))
                {
                    if (isF) return (float)rd;
                    if (isU) return (float)ru;
                    return (float)ri;
                }

                LuaCallbackBoundary.Throw($"zlua argument mismatch: expected number at index {idx}");
            }

            return (float)LuaDll.lua_tonumber(L, idx);
        }

        internal static void PushDouble(IntPtr L, double v) => LuaDll.lua_pushnumber(L, v);
        internal static double PopDouble(IntPtr L, int idx)
        {
            if (LuaDll.lua_type(L, idx) != LuaDataType.Number)
            {
                if (TryReadBoxedOrRawNumeric(L, idx, out long ri, out ulong ru, out double rd, out bool isU, out bool isF))
                {
                    if (isF) return rd;
                    if (isU) return (double)ru;
                    return (double)ri;
                }

                LuaCallbackBoundary.Throw($"zlua argument mismatch: expected number at index {idx}");
            }

            return LuaDll.lua_tonumber(L, idx);
        }

        internal static void PushDecimal(IntPtr L, decimal v) => LuaDll.lua_pushnumber(L, (double)v);
        internal static decimal PopDecimal(IntPtr L, int idx)
        {
            LuaDataType luaType = LuaDll.lua_type(L, idx);
            if (luaType == LuaDataType.Number)
            {
                if (LuaDll.lua_isinteger(L, idx) != 0)
                {
                    return (decimal)LuaDll.lua_tointeger(L, idx);
                }

                double d = LuaDll.lua_tonumber(L, idx);
                if (double.IsNaN(d) || double.IsInfinity(d) || d <= (double)decimal.MinValue || d >= (double)decimal.MaxValue)
                {
                    ThrowNumberOutOfRange(idx, d, "System.Decimal");
                }

                return (decimal)d;
            }

            if (luaType == LuaDataType.UserData && ObjectRegistry.TryGetObject(L, idx, out object udObj))
            {
                if (udObj is XLua.RawObject raw)
                {
                    udObj = raw.Target;
                }

                if (udObj is decimal decVal)
                {
                    return decVal;
                }

                if (TryReadBoxedOrRawNumeric(L, idx, out long ri, out ulong ru, out double rd, out bool isU, out bool isF))
                {
                    if (isU) return (decimal)ru;
                    if (isF)
                    {
                        if (double.IsNaN(rd) || double.IsInfinity(rd) || rd <= (double)decimal.MinValue || rd >= (double)decimal.MaxValue)
                        {
                            ThrowNumberOutOfRange(idx, rd, "System.Decimal");
                        }

                        return (decimal)rd;
                    }

                    return (decimal)ri;
                }
            }

            LuaCallbackBoundary.Throw($"zlua argument mismatch: expected number at index {idx}");
            return 0m;
        }

        internal static void PushIntPtr(IntPtr L, IntPtr v) => PushInt64(L, v.ToInt64());
        internal static IntPtr PopIntPtr(IntPtr L, int idx)
        {
            long value = ReadCheckedInt64(L, idx, "System.IntPtr");
            if (IntPtr.Size == 4 && (value < int.MinValue || value > int.MaxValue))
                ThrowIntegerOutOfRange(idx, value, int.MinValue, int.MaxValue, "System.IntPtr");
            return new IntPtr(value);
        }

        internal static void PushUIntPtr(IntPtr L, UIntPtr v) => PushUInt64(L, v.ToUInt64());
        internal static UIntPtr PopUIntPtr(IntPtr L, int idx)
        {
            ulong value = PopUInt64(L, idx);
            if (UIntPtr.Size == 4 && value > uint.MaxValue)
                ThrowNumberOutOfRange(idx, value, "System.UIntPtr");
            return new UIntPtr(value);
        }

        internal static void PushString(IntPtr L, string v)
        {
            if (v == null)
            {
                LuaDll.lua_pushnil(L);
                return;
            }

            BytesMarshal.PushStringAsOctets(L, v);
        }

        internal static string PopString(IntPtr L, int idx)
        {
            if (LuaDll.lua_isnil(L, idx))
            {
                return null;
            }

            if (LuaDll.lua_type(L, idx) != LuaDataType.String)
            {
                if (TryUnwrapRawObject(L, idx, out object raw) && raw is string s)
                {
                    return s;
                }

                if (LuaDll.lua_type(L, idx) == LuaDataType.UserData
                    && ObjectRegistry.TryGetObject(L, idx, out object udObj)
                    && udObj is string udStr)
                {
                    return udStr;
                }

                LuaCallbackBoundary.Throw($"zlua argument mismatch: expected string at index {idx}");
            }

            return LuaDllExtension.tostring(L, idx);
        }
    }
}
