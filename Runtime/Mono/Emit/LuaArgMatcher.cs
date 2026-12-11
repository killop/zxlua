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
using System.Reflection;
using ZLua.Marshaling;
using ZLua.Mt;
using ZLua.Utils;

namespace ZLua.Emit
{
    internal enum LuaOverloadMatch
    {
        None = 0,
        BestMatch = 1,
        Ambiguous = 2,
    }

    /// <summary>
    /// Non-throwing Lua→C# argument shape checks for same-arity overload selection.
    /// Scoring reads bind-time <see cref="LuaArgMatchCandidate"/> snapshots only.
    /// </summary>
    internal static class LuaArgMatcher
    {
        internal static LuaOverloadMatch Select(
            IntPtr L,
            int argStart,
            LuaArgMatchCandidate[] candidates,
            out int selectedIndex)
        {
            return SelectCore(L, argStart, candidates, out selectedIndex);
        }

        internal static LuaOverloadMatch SelectMethod(
            IntPtr L,
            int argStart,
            LuaArgMatchCandidate[] candidates,
            out int selectedIndex)
        {
            return SelectCore(L, argStart, candidates, out selectedIndex);
        }

        /// <summary>
        /// Single-candidate score using the shared MethodBase cache (GTAP closed methods).
        /// </summary>
        internal static LuaOverloadMatch SelectMethod(
            IntPtr L,
            int argStart,
            MethodInfo method,
            out int selectedIndex)
        {
            selectedIndex = -1;
            if (!TryScore(
                    L,
                    argStart,
                    LuaArgMatchCandidate.GetOrCreate(method),
                    out _,
                    out _,
                    out _,
                    out _))
            {
                return LuaOverloadMatch.None;
            }

            selectedIndex = 0;
            return LuaOverloadMatch.BestMatch;
        }

        private static LuaOverloadMatch SelectCore(
            IntPtr L,
            int argStart,
            LuaArgMatchCandidate[] candidates,
            out int selectedIndex)
        {
            selectedIndex = -1;
            int bestScore = -1;
            int bestOptionalUsed = int.MaxValue;
            int bestParamsExpanded = int.MaxValue;
            int bestParamsKind = int.MaxValue;
            int bestCount = 0;

            for (int i = 0; i < candidates.Length; i++)
            {
                if (!TryScore(
                        L,
                        argStart,
                        candidates[i],
                        out int score,
                        out int optionalUsed,
                        out int paramsExpanded,
                        out int paramsKind))
                {
                    continue;
                }

                bool better = score > bestScore
                    || (score == bestScore && optionalUsed < bestOptionalUsed)
                    || (score == bestScore
                        && optionalUsed == bestOptionalUsed
                        && paramsExpanded < bestParamsExpanded)
                    || (score == bestScore
                        && optionalUsed == bestOptionalUsed
                        && paramsExpanded == bestParamsExpanded
                        && paramsKind < bestParamsKind);

                if (better)
                {
                    bestScore = score;
                    bestOptionalUsed = optionalUsed;
                    bestParamsExpanded = paramsExpanded;
                    bestParamsKind = paramsKind;
                    selectedIndex = i;
                    bestCount = 1;
                }
                else if (score == bestScore
                    && optionalUsed == bestOptionalUsed
                    && paramsExpanded == bestParamsExpanded
                    && paramsKind == bestParamsKind)
                {
                    // When two params overloads tie with 0 varargs passed, prefer the first declared overload (xLua compat).
                    if (paramsKind != 0 && paramsExpanded == 0 && optionalUsed > 0)
                    {
                        continue;
                    }

                    bestCount++;
                }
            }

            if (bestCount == 0)
            {
                selectedIndex = -1;
                return LuaOverloadMatch.None;
            }

            if (bestCount > 1)
            {
                selectedIndex = -1;
                return LuaOverloadMatch.Ambiguous;
            }

            return LuaOverloadMatch.BestMatch;
        }

        private static bool TryScore(
            IntPtr L,
            int argStart,
            LuaArgMatchCandidate candidate,
            out int score,
            out int optionalUsed,
            out int paramsExpanded,
            out int paramsKind)
        {
            score = 0;
            optionalUsed = 0;
            paramsExpanded = 0;
            paramsKind = candidate.ParamsKind;
            int paramStart = candidate.ParamStart;
            int top = LuaDll.lua_gettop(L);
            int slot = argStart;
            int outCount = 0;
            for (int i = paramStart; i < candidate.Parameters.Length; i++)
            {
                // out: 0 Lua slots (spec 03-BYREF §5 / 04-METHOD-OVERLOAD §3.3).
                if (candidate.IsOut[i])
                {
                    outCount++;
                    continue;
                }

                LuaMarshalBinding binding = candidate.Bindings[i];
                Type declaredType = candidate.ParameterTypes[i];
                int available = top >= slot ? top - slot + 1 : 0;

                if (candidate.IsParams[i])
                {
                    if (available == 0)
                    {
                        optionalUsed++;
                        continue;
                    }

                    Type arrayType = declaredType;
                    // Whole-array pass-through: matching szarray userdata only (not table / nil).
                    if (available == 1 && ParamsArrayUtil.LooksLikeArrayUserDataArg(L, slot, arrayType))
                    {
                        if (!TryMatch(L, slot, arrayType, out int arrayPart))
                        {
                            score = -1;
                            return false;
                        }

                        score += arrayPart;
                        slot += 1;
                        continue;
                    }

                    // Expand: each Lua arg matches element type (nil → null element).
                    Type elementType = arrayType.GetElementType();
                    for (int k = 0; k < available; k++)
                    {
                        if (!TryMatch(L, slot + k, elementType, out int elemPart))
                        {
                            score = -1;
                            return false;
                        }

                        score += elemPart;
                    }

                    slot += available;
                    paramsExpanded = 1;
                    continue;
                }

                int need = binding.StackSlots > 0 ? binding.StackSlots : 1;
                if (available >= need)
                {
                    if (!TryMatchParameter(L, slot, declaredType, binding, out int part))
                    {
                        score = -1;
                        return false;
                    }

                    score += part;
                    slot += need;
                    continue;
                }

                if (candidate.HasDefault[i])
                {
                    optionalUsed++;
                    continue;
                }

                score = -1;
                return false;
            }

            // Leftover Lua args are only legal when consumed by params expand or trailing xLua out placeholders.
            if (slot <= top)
            {
                int leftover = top - slot + 1;
                if (outCount > 0 && leftover <= outCount)
                {
                    optionalUsed += leftover;
                }
                else
                {
                    score = -1;
                    return false;
                }
            }

            return true;
        }

        private static bool TryMatchParameter(
            IntPtr L,
            int slot,
            Type declaredType,
            LuaMarshalBinding binding,
            out int score)
        {
            score = 0;
            if (binding != null && binding.MarshalType == LuaMarshalType.Table)
            {
                Type nullableUnderlying = Nullable.GetUnderlyingType(declaredType);
                if (nullableUnderlying != null && LuaDll.lua_isnil(L, slot))
                {
                    score = 1;
                    return true;
                }

                if (LuaDll.lua_istable(L, slot))
                {
                    score = 15;
                    return true;
                }

                return false;
            }

            if (binding != null && binding.MarshalType == LuaMarshalType.UnpackedValues)
            {
                for (int i = 0; i < binding.Members.Length; i++)
                {
                    Type memberType = CompositeMarshal.GetMemberType(binding.Members[i].Member);
                    if (!TryMatch(L, slot + i, memberType, out int part))
                    {
                        return false;
                    }

                    score += part;
                }

                return true;
            }

            return TryMatch(L, slot, declaredType, out score);
        }

        private static bool TryMatch(IntPtr L, int index, Type declaredType, out int score)
        {
            score = 0;
            if (declaredType == null)
            {
                return false;
            }

            if (declaredType.IsByRef)
            {
                declaredType = declaredType.GetElementType();
            }

            Type nullableUnderlying = Nullable.GetUnderlyingType(declaredType);
            if (nullableUnderlying != null)
            {
                if (LuaDll.lua_isnil(L, index))
                {
                    score = 1;
                    return true;
                }

                return TryMatch(L, index, nullableUnderlying, out score);
            }

            LuaDataType luaType = LuaDll.lua_type(L, index);

            // XLua.RawObject (XLua.Cast.*) disambiguates overloads by its wrapped Target runtime type.
            if (luaType == LuaDataType.UserData
                && !typeof(XLua.RawObject).IsAssignableFrom(declaredType)
                && declaredType != typeof(XLua.LuaUserData)
                && declaredType != typeof(XLua.LuaBase)
                && ObjectRegistry.TryGetObject(L, index, out object rawObjCandidate)
                && rawObjCandidate is XLua.RawObject rawObject)
            {
                object target = rawObject.Target;
                if (target == null)
                {
                    if (!declaredType.IsValueType)
                    {
                        score = 1;
                        return true;
                    }

                    return false;
                }

                Type targetType = target.GetType();
                if (targetType == declaredType)
                {
                    score = 20;
                    return true;
                }

                if (declaredType.IsAssignableFrom(targetType))
                {
                    score = declaredType == typeof(object) ? 2 : 10;
                    return true;
                }

                return false;
            }

            if (declaredType == typeof(string))
            {
                if (luaType == LuaDataType.String)
                {
                    score = 10;
                    return true;
                }

                if (luaType == LuaDataType.Nil)
                {
                    score = 1;
                    return true;
                }

                // ByObj userdata with string view — e.g. zlua.cast(..., string). Use view, not runtime.
                if (luaType == LuaDataType.UserData
                    && ObjectRegistry.TryGetObject(L, index, out object strObj)
                    && strObj != null)
                {
                    Type viewType = ObjectRegistry.GetViewType(L, index) ?? strObj.GetType();
                    if (!typeof(string).IsAssignableFrom(viewType))
                    {
                        return false;
                    }

                    score = viewType == typeof(string) ? 20 : 10;
                    return true;
                }

                return false;
            }

            if (declaredType == typeof(bool))
            {
                if (luaType == LuaDataType.Boolean)
                {
                    score = 10;
                    return true;
                }

                if (luaType == LuaDataType.UserData
                    && ObjectRegistry.TryGetObject(L, index, out object boolObj)
                    && boolObj != null)
                {
                    Type viewType = ObjectRegistry.GetViewType(L, index) ?? boolObj.GetType();
                    if (viewType == typeof(bool) && boolObj is bool)
                    {
                        score = 20;
                        return true;
                    }
                }

                return false;
            }

            if (declaredType.IsEnum)
            {
                if (luaType == LuaDataType.Number)
                {
                    // ImplicitEnum — below Identity / ImplicitNumeric for int32-range integers.
                    score = 12;
                    return true;
                }

                if (luaType == LuaDataType.UserData
                    && ObjectRegistry.TryGetObject(L, index, out object enumObj)
                    && enumObj != null)
                {
                    Type viewType = ObjectRegistry.GetViewType(L, index) ?? enumObj.GetType();
                    if (viewType == declaredType && enumObj.GetType() == declaredType)
                    {
                        score = 20;
                        return true;
                    }
                }

                return false;
            }

            if (declaredType == typeof(decimal))
            {
                if (luaType == LuaDataType.Number)
                {
                    score = 10;
                    return true;
                }

                if (luaType == LuaDataType.UserData
                    && ObjectRegistry.TryGetObject(L, index, out object decObj)
                    && decObj != null)
                {
                    Type viewType = ObjectRegistry.GetViewType(L, index) ?? decObj.GetType();
                    if (viewType == typeof(decimal) && decObj is decimal)
                    {
                        score = 20;
                        return true;
                    }
                }

                return false;
            }

            if (declaredType.IsPrimitive && declaredType != typeof(IntPtr) && declaredType != typeof(UIntPtr))
            {
                if (luaType == LuaDataType.UserData
                    && ObjectRegistry.TryGetObject(L, index, out object primObj)
                    && primObj != null)
                {
                    Type viewType = ObjectRegistry.GetViewType(L, index) ?? primObj.GetType();
                    if (viewType == declaredType && primObj.GetType() == declaredType)
                    {
                        score = 20;
                        return true;
                    }
                }

                if (luaType != LuaDataType.Number)
                {
                    return false;
                }

                // Align with Il2Cpp ConversionKind (METHOD_OVERLOAD §3.6):
                // I1–U4 + lua integer → Identity; I8/U8 → ImplicitExtendedInteger (worse).
                // R4/R8 + lua integer → ImplicitNumeric; otherwise Identity.
                bool isLuaInteger = LuaDll.lua_isinteger(L, index) != 0;
                if (declaredType == typeof(float) || declaredType == typeof(double))
                {
                    score = isLuaInteger ? 14 : 20; // ImplicitNumeric vs Identity
                    return true;
                }

                // Non-integer floats must be finite and within range to match integral overloads.
                if (!isLuaInteger)
                {
                    double dv = LuaDll.lua_tonumber(L, index);
                    if (double.IsNaN(dv) || double.IsInfinity(dv))
                    {
                        return false;
                    }

                    if (declaredType == typeof(ulong))
                    {
                        if (dv < 0.0 || dv >= 18446744073709551616.0)
                        {
                            return false;
                        }
                    }
                    else if (dv < -9223372036854775808.0 || dv >= 9223372036854775808.0)
                    {
                        return false;
                    }
                }

                if (declaredType == typeof(long) || declaredType == typeof(ulong))
                {
                    score = 8; // ImplicitExtendedInteger
                    return true;
                }

                // Prefer canonical int > uint > short/ushort > sbyte/byte/char on Lua integer/number ties.
                if (declaredType == typeof(int))
                {
                    score = isLuaInteger ? 20 : 14;
                    return true;
                }

                if (declaredType == typeof(uint))
                {
                    score = isLuaInteger ? 19 : 13;
                    return true;
                }

                if (declaredType == typeof(short) || declaredType == typeof(ushort))
                {
                    score = isLuaInteger ? 18 : 13;
                    return true;
                }

                // remaining integral primitives (sbyte, byte, char)
                score = isLuaInteger ? 17 : 12;
                return true;
            }

            if (declaredType == typeof(IntPtr) || declaredType == typeof(UIntPtr)
                || PointerMarshal.IsPointerLikeType(declaredType))
            {
                if (luaType == LuaDataType.Number || luaType == LuaDataType.LightUserData
                    || luaType == LuaDataType.UserData || luaType == LuaDataType.Nil)
                {
                    score = 5;
                    return true;
                }

                return false;
            }

            if (declaredType == typeof(XLua.LuaTable))
            {
                if (luaType == LuaDataType.Table)
                {
                    score = 20;
                    return true;
                }

                if (luaType == LuaDataType.Nil)
                {
                    score = 1;
                    return true;
                }

                return false;
            }

            if (declaredType == typeof(XLua.LuaFunction))
            {
                if (luaType == LuaDataType.Function)
                {
                    score = 20;
                    return true;
                }

                if (luaType == LuaDataType.Nil)
                {
                    score = 1;
                    return true;
                }

                return false;
            }

            if (declaredType == typeof(XLua.LuaUserData))
            {
                if (luaType == LuaDataType.UserData)
                {
                    score = 15;
                    return true;
                }

                if (luaType == LuaDataType.Nil)
                {
                    score = 1;
                    return true;
                }

                return false;
            }

            if (declaredType == typeof(XLua.LuaBase))
            {
                if (luaType == LuaDataType.Table || luaType == LuaDataType.Function || luaType == LuaDataType.UserData)
                {
                    score = 15;
                    return true;
                }

                if (luaType == LuaDataType.Nil)
                {
                    score = 1;
                    return true;
                }

                return false;
            }

            if (StructMarshal.IsStructType(declaredType))
            {
                if (luaType == LuaDataType.Table)
                {
                    score = 4;
                    return true;
                }

                if (luaType != LuaDataType.UserData)
                {
                    return false;
                }

                unsafe
                {
                    ByValUserDataHeader* header = StructMarshal.GetByValHeader(L, index);
                    if (header == null)
                    {
                        return false;
                    }

                    Type headerType = TypeHandleStore.GetType(header->TypeHandle);
                    if (headerType != declaredType)
                    {
                        return false;
                    }
                }

                score = 20;
                return true;
            }

            if (typeof(Delegate).IsAssignableFrom(declaredType))
            {
                if (luaType == LuaDataType.Function)
                {
                    score = 10;
                    return true;
                }

                if (luaType == LuaDataType.Nil)
                {
                    score = 1;
                    return true;
                }

                if (luaType == LuaDataType.UserData
                    && ObjectRegistry.TryGetObject(L, index, out object delObj)
                    && delObj != null
                    && declaredType.IsInstanceOfType(delObj))
                {
                    score = 20;
                    return true;
                }

                return false;
            }

            if (declaredType.IsArray && declaredType.GetArrayRank() == 1 && declaredType.IsSZArray)
            {
                if (luaType == LuaDataType.String && declaredType == typeof(byte[]))
                {
                    score = 8;
                    return true;
                }

                if (luaType == LuaDataType.Table)
                {
                    score = 5;
                    return true;
                }

                if (luaType == LuaDataType.Nil)
                {
                    score = 1;
                    return true;
                }

                if (luaType == LuaDataType.UserData
                    && ObjectRegistry.TryGetObject(L, index, out object arr)
                    && arr != null
                    && declaredType.IsInstanceOfType(arr))
                {
                    score = 20;
                    return true;
                }

                return false;
            }

            if (luaType == LuaDataType.Nil)
            {
                score = declaredType == typeof(object) ? 1 : 2;
                return !declaredType.IsValueType;
            }

            if (luaType == LuaDataType.String)
            {
                if (!declaredType.IsAssignableFrom(typeof(string)))
                {
                    return false;
                }

                score = declaredType == typeof(string) ? 10 : 3;
                return true;
            }

            if (luaType == LuaDataType.Boolean)
            {
                if (!declaredType.IsAssignableFrom(typeof(bool)))
                {
                    return false;
                }

                score = declaredType == typeof(bool) ? 10 : 3;
                return true;
            }

            if (luaType == LuaDataType.Number)
            {
                if (declaredType.IsAssignableFrom(typeof(int)) || declaredType.IsAssignableFrom(typeof(double)))
                {
                    score = 3;
                    return true;
                }

                return false;
            }

            if (luaType == LuaDataType.Function)
            {
                if (declaredType == typeof(object))
                {
                    score = 2;
                    return true;
                }

                if (!typeof(Delegate).IsAssignableFrom(declaredType))
                {
                    return false;
                }

                score = 10;
                return true;
            }

            if (luaType == LuaDataType.Table)
            {
                if (declaredType == typeof(object))
                {
                    score = 2;
                    return true;
                }

                if (declaredType.IsArray && declaredType.GetArrayRank() == 1 && declaredType.IsSZArray)
                {
                    score = 5;
                    return true;
                }

                if (declaredType.IsClass && !declaredType.IsAbstract && declaredType.GetConstructor(Type.EmptyTypes) != null)
                {
                    score = 4;
                    return true;
                }

                return false;
            }

            if (luaType == LuaDataType.UserData)
            {
                unsafe
                {
                    ByValUserDataHeader* byVal = StructMarshal.GetByValHeader(L, index);
                    if (byVal != null)
                    {
                        Type structType = TypeHandleStore.GetType(byVal->TypeHandle);
                        if (structType != null && declaredType.IsAssignableFrom(structType))
                        {
                            score = declaredType == structType ? 20 : (declaredType == typeof(object) ? 2 : 10);
                            return true;
                        }

                        return false;
                    }
                }

                if (!ObjectRegistry.TryGetObject(L, index, out object obj))
                {
                    return false;
                }

                if (obj == null)
                {
                    score = 1;
                    return !declaredType.IsValueType;
                }

                // Overload / facade must use declared view, not runtime type (e.g. cast to object).
                Type viewType = ObjectRegistry.GetViewType(L, index) ?? obj.GetType();
                if (!declaredType.IsAssignableFrom(viewType))
                {
                    return false;
                }

                score = declaredType == viewType ? 20 : 10;
                if (declaredType == typeof(object))
                {
                    score = 2;
                }

                return true;
            }

            return false;
        }
    }
}
