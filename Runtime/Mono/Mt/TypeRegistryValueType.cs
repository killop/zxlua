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
using ZLua.Emit;
using ZLua.Marshaling;
using ZLua.Utils;

namespace ZLua.Mt
{
    internal static class TypeRegistryValueType
    {
        private static readonly LuaCSFunction s_enumCastFrom = EnumCastFrom;
        internal static void CreateTypeTable(IntPtr L, Type type)
        {
            // Non-enum, non-nullable struct (and primitive boxed path uses ByObj only).
            TypeBinding binding = MetaBinding.EnsureBinding(type);

            LuaDll.lua_createtable(L, 0, 8);
            int typeTableIndex = LuaDll.lua_gettop(L);

            TypeRegistryCommon.WriteCommonTypeFields(L, type, typeTableIndex);
            TypeRegistryCommon.RegisterStaticLiteralFields(L, type, typeTableIndex);

            if (!type.IsPrimitive)
            {
                LuaDll.lua_pushboolean(L, 1);
                LuaDll.lua_setfield(L, typeTableIndex, LuaConsts.Struct);
            }

            bool isStruct = StructMarshal.IsStructType(type);
            if (isStruct)
            {
                TypeRegistryCommon.AttachByValInstanceMetatable(L, type, typeTableIndex, binding);
            }

            TypeRegistryCommon.AttachByObjInstanceMetatable(L, type, typeTableIndex, binding);
            TypeRegistryCommon.AttachStaticTypeMetatable(
                L,
                type,
                typeTableIndex,
                binding,
                enableConstructorCall: isStruct,
                enableStructDefault: isStruct);
            MemberTableEmitter.Fill(L, binding, typeTableIndex);
        }

        internal static void CreateEnumTypeTable(IntPtr L, Type type)
        {
            TypeBinding binding = MetaBinding.EnsureBinding(type);

            LuaDll.lua_createtable(L, 0, 8);
            int typeTableIndex = LuaDll.lua_gettop(L);

            TypeRegistryCommon.WriteCommonTypeFields(L, type, typeTableIndex);
            LuaDll.lua_pushboolean(L, 1);
            LuaDll.lua_setfield(L, typeTableIndex, LuaConsts.Enum);
            TypeRegistryCommon.RegisterStaticLiteralFields(L, type, typeTableIndex);
            // xLua Enum.__CastFrom(intOrString) compatibility
            TypeHandleStore.PushLightUserData(L, type);
            LuaCallbackGate.PushCClosure(
                L,
                global::System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(s_enumCastFrom),
                1);
            LuaDll.lua_setfield(L, typeTableIndex, "__CastFrom");
            TypeRegistryCommon.AttachByObjInstanceMetatable(L, type, typeTableIndex, binding);
            TypeRegistryCommon.AttachStaticTypeMetatable(
                L,
                type,
                typeTableIndex,
                binding,
                enableConstructorCall: false,
                enableStructDefault: false);
            MemberTableEmitter.Fill(L, binding, typeTableIndex);
        }

        internal static void CreateNullableTypeTable(IntPtr L, Type type)
        {
            TypeBinding binding = MetaBinding.EnsureBinding(type);

            LuaDll.lua_createtable(L, 0, 8);
            int typeTableIndex = LuaDll.lua_gettop(L);

            TypeRegistryCommon.WriteCommonTypeFields(L, type, typeTableIndex);
            LuaDll.lua_pushboolean(L, 1);
            LuaDll.lua_setfield(L, typeTableIndex, LuaConsts.Nullable);

            TypeRegistryCommon.AttachStaticTypeMetatable(
                L,
                type,
                typeTableIndex,
                binding,
                enableConstructorCall: false,
                enableStructDefault: false);
            MemberTableEmitter.Fill(L, binding, typeTableIndex);
        }

        [MonoLuaCallback(typeof(LuaCSFunction))]
        private static int EnumCastFrom(IntPtr L)
        {
            LuaCallbackBoundary.Enter();
            try
            {
                try
                {
                    Type enumType = TypeHandleStore.ReadLightUserData(
                        L, LuaDll.lua_upvalueindex(LuaCallbackGate.ManagedUpvalueIndex(1)));
                    if (enumType == null || !enumType.IsEnum)
                    {
                        LuaCallbackBoundary.Throw("xlua: __CastFrom invalid enum type");
                    }

                    LuaDataType argType = LuaDll.lua_type(L, 1);
                    if (argType == LuaDataType.Number)
                    {
                        Type underlying = Enum.GetUnderlyingType(enumType);
                        object raw = TypedMarshal.PopObject(L, 1, underlying);
                        object enumVal = Enum.ToObject(enumType, raw);
                        TypedMarshal.PushObject(L, enumVal, enumType);
                        return 1;
                    }

                    if (argType == LuaDataType.String)
                    {
                        string name = LuaDllExtension.tostring(L, 1);
                        object enumVal = Enum.Parse(enumType, name, ignoreCase: true);
                        TypedMarshal.PushObject(L, enumVal, enumType);
                        return 1;
                    }

                    LuaCallbackBoundary.Throw("#1 argument must be an integer or a string");
                    return 0;
                }
                catch (Exception ex)
                {
                    return LuaCallbackBoundary.ToLuaError(L, ex);
                }
            }
            finally
            {
                LuaCallbackBoundary.Leave();
            }
        }
    }
}
