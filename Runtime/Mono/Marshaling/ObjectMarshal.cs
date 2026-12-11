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
using ZLua.Utils;

namespace ZLua.Marshaling
{
    internal static class ObjectMarshal
    {
        private static bool TryPushXLuaCompatObject(IntPtr L, object obj)
        {
            if (obj is XLua.LuaBase luaBase)
            {
                int luaRef = luaBase.GetValidatedLuaReference();
                LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, luaRef);
                return true;
            }

            if (obj is XLua.IXLuaTableProxy xluaProxy)
            {
                XLua.LuaTable underlyingTable = xluaProxy.UnderlyingTable;
                if (underlyingTable != null)
                {
                    int luaRef = underlyingTable.GetValidatedLuaReference();
                    LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, luaRef);
                }
                else
                {
                    LuaDll.lua_pushnil(L);
                }

                return true;
            }

            if (obj is ZLua.Lvm.ILuaTableBackedProxy monoProxy)
            {
                XLua.LuaTable underlyingTable = monoProxy.UnderlyingTable;
                if (underlyingTable != null)
                {
                    int luaRef = underlyingTable.GetValidatedLuaReference();
                    LuaDll.lua_rawgeti(L, LuaConsts.LuaRegistryIndex, luaRef);
                }
                else
                {
                    LuaDll.lua_pushnil(L);
                }

                return true;
            }

            return false;
        }

        internal static void Push(IntPtr L, object obj, Type viewType)
        {
            if (obj == null)
            {
                LuaDll.lua_pushnil(L);
                return;
            }

            if (obj is long boxedI64 && (viewType == null || viewType == typeof(long) || viewType == typeof(object)))
            {
                obj = PrimitiveMarshal.GetCanonicalBoxedInt64(boxedI64);
            }
            else if (obj is ulong boxedU64 && (viewType == null || viewType == typeof(ulong) || viewType == typeof(object)))
            {
                obj = PrimitiveMarshal.GetCanonicalBoxedUInt64(boxedU64);
            }

            if (TryPushXLuaCompatObject(L, obj))
            {
                return;
            }

            if (viewType == null)
            {
                LuaCallbackBoundary.Throw("zlua internal error: viewType is null");
            }

            // XLua.RawObject (XLua.Cast.*) stays as a ByObj userdata in Lua and unwraps on Lua->C# Pop.
            ObjectRegistry.Push(L, obj, viewType, LuaConsts.LuaNoRef);
        }

        internal static void Push(IntPtr L, object obj)
        {
            if (obj == null)
            {
                LuaDll.lua_pushnil(L);
                return;
            }

            if (obj is long boxedI64)
            {
                obj = PrimitiveMarshal.GetCanonicalBoxedInt64(boxedI64);
            }
            else if (obj is ulong boxedU64)
            {
                obj = PrimitiveMarshal.GetCanonicalBoxedUInt64(boxedU64);
            }

            if (TryPushXLuaCompatObject(L, obj))
            {
                return;
            }

            // XLua.RawObject (XLua.Cast.*) stays as a ByObj userdata in Lua and unwraps on Lua->C# Pop.
            ObjectRegistry.Push(L, obj, obj.GetType(), LuaConsts.LuaNoRef);
        }

        internal static object Pop(IntPtr L, int objIndex, Type declaredType)
        {
            if (declaredType == null)
            {
                LuaCallbackBoundary.Throw("zlua internal error: declaredType is null");
            }

            LuaDataType type = LuaDll.lua_type(L, objIndex);
            switch (type)
            {
                case LuaDataType.Nil:
                    return null;

                case LuaDataType.UserData:
                {
                    if (declaredType == typeof(XLua.LuaUserData) || declaredType == typeof(XLua.LuaBase))
                    {
                        LuaDll.lua_pushvalue(L, objIndex);
                        int udRef = LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex);
                        return XLua.LuaBase.CreateUserData(udRef);
                    }

                    if (declaredType.IsArray)
                    {
                        if (declaredType.GetArrayRank() == 1 && declaredType.IsSZArray)
                        {
                            return ArrayMarshal.PopSzArray(L, objIndex, declaredType);
                        }

                        return ArrayMarshal.PopFromArrayObject(L, objIndex, declaredType);
                    }

                    unsafe
                    {
                        ByValUserDataHeader* byVal = StructMarshal.GetByValHeader(L, objIndex);
                        if (byVal != null)
                        {
                            Type structType = TypeHandleStore.GetType(byVal->TypeHandle);
                            if (structType != null && declaredType.IsAssignableFrom(structType))
                            {
                                return StructMarshal.PopValue(L, objIndex, structType);
                            }

                            LuaCallbackBoundary.Throw(
                                $"zlua argument mismatch: struct {structType?.FullName} is not assignable to {declaredType.FullName}");
                        }
                    }

                    object obj = ObjectRegistry.Pop(L, objIndex);
                    if (obj is XLua.RawObject rawObject && !typeof(XLua.RawObject).IsAssignableFrom(declaredType))
                    {
                        obj = rawObject.Target;
                    }

                    if (obj != null && !declaredType.IsInstanceOfType(obj) && !IsAssignableRuntime(declaredType, obj.GetType()))
                    {
                        LuaCallbackBoundary.Throw(
                            $"zlua argument mismatch: object is not of type: {declaredType.FullName}");
                    }

                    return obj;
                }

                case LuaDataType.Boolean:
                {
                    if (!declaredType.IsAssignableFrom(typeof(bool)))
                    {
                        LuaCallbackBoundary.Throw("zlua argument mismatch: boolean value can only be assigned to boolean type");
                    }

                    return LuaDll.lua_toboolean(L, objIndex) != 0;
                }

                case LuaDataType.Number:
                {
                    if (LuaDll.lua_isinteger(L, objIndex) != 0)
                    {
                        long wide = LuaDll.lua_tointeger(L, objIndex);
                        if (wide >= int.MinValue && wide <= int.MaxValue)
                        {
                            if (!declaredType.IsAssignableFrom(typeof(int)))
                            {
                                LuaCallbackBoundary.Throw(
                                    "zlua argument mismatch: number value can only be assigned to int32 type");
                            }

                            return (int)wide;
                        }

                        if (!declaredType.IsAssignableFrom(typeof(long)))
                        {
                            LuaCallbackBoundary.Throw(
                                "zlua argument mismatch: integer out of int32 range requires int64-compatible target");
                        }

                        return wide;
                    }

                    if (!declaredType.IsAssignableFrom(typeof(double)))
                    {
                        LuaCallbackBoundary.Throw("zlua argument mismatch: number value can only be assigned to double type");
                    }

                    return LuaDll.lua_tonumber(L, objIndex);
                }

                case LuaDataType.String:
                {
                    if (declaredType == typeof(byte[]))
                    {
                        return BytesMarshal.ReadByteArray(L, objIndex);
                    }

                    if (!declaredType.IsAssignableFrom(typeof(string)))
                    {
                        LuaCallbackBoundary.Throw("zlua argument mismatch: string value can only be assigned to string type");
                    }

                    return LuaDllExtension.tostring(L, objIndex);
                }

                case LuaDataType.Table:
                {
                    if (declaredType == typeof(XLua.LuaTable)
                        || declaredType == typeof(XLua.LuaBase)
                        || declaredType == typeof(object))
                    {
                        LuaDll.lua_pushvalue(L, objIndex);
                        int tblRef = LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex);
                        return XLua.LuaBase.CreateTable(tblRef);
                    }

                    if (declaredType.IsArray)
                    {
                        if (declaredType.GetArrayRank() == 1)
                        {
                            return ArrayMarshal.PopSzArray(L, objIndex, declaredType);
                        }

                        LuaCallbackBoundary.Throw("zlua not supported: mdarray cannot be popped from a table");
                    }

                    if (declaredType.IsInterface)
                    {
                        if (!ZLua.Lvm.LuaTableInterfaceProxyFactory.CanCreateProxy(declaredType))
                        {
                            LuaCallbackBoundary.Throw($"zlua argument mismatch: table value cannot be proxied to interface {declaredType.FullName}");
                        }

                        LuaDll.lua_pushvalue(L, objIndex);
                        XLua.LuaTable tempTbl = XLua.LuaBase.CreateTable(LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex));
                        try
                        {
                            return tempTbl.CastToType(declaredType);
                        }
                        finally
                        {
                            tempTbl.Dispose();
                        }
                    }

                    if (declaredType.IsClass && !declaredType.IsAbstract && declaredType.GetConstructor(Type.EmptyTypes) != null)
                    {
                        if (XLua.LuaTable.GetCollectionContract(declaredType, out _) != null)
                        {
                            LuaDll.lua_pushvalue(L, objIndex);
                            XLua.LuaTable tempTbl = XLua.LuaBase.CreateTable(LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex));
                            try
                            {
                                return tempTbl.CastToType(declaredType);
                            }
                            finally
                            {
                                tempTbl.Dispose();
                            }
                        }

                        return StructMarshal.PopFromLuaTable(L, objIndex, declaredType);
                    }

                    LuaCallbackBoundary.Throw("zlua argument mismatch: table value can only be assigned to array type");
                    return null;
                }

                case LuaDataType.Function:
                {
                    if (declaredType == typeof(XLua.LuaFunction)
                        || declaredType == typeof(XLua.LuaBase)
                        || declaredType == typeof(object))
                    {
                        LuaDll.lua_pushvalue(L, objIndex);
                        int fnRef = LuaDll.luaL_ref(L, LuaConsts.LuaRegistryIndex);
                        return XLua.LuaBase.CreateFunction(fnRef);
                    }

                    if (!typeof(Delegate).IsAssignableFrom(declaredType))
                    {
                        LuaCallbackBoundary.Throw("zlua argument mismatch: function value can only be assigned to delegate type");
                    }

                    return DelegateMarshal.Pop(L, objIndex, declaredType);
                }

                default:
                    LuaCallbackBoundary.Throw($"zlua argument mismatch: unsupported object type: {type}");
                    return null;
            }
        }

        private static bool IsAssignableRuntime(Type declaredType, Type runtimeType)
        {
            return declaredType.IsAssignableFrom(runtimeType);
        }
    }
}
