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

#pragma once

#include "MarshalDefs.h"
#include "../utils/LuaException.h"

#if ZLUA_FAST_METATABLE
extern "C"
{
#include "lua/zlua_fastmt.h"
}
#endif

namespace zlua
{

class StructMarshal
{
  public:
    static void PushValue(lua_State* L, void* dataAddr, Il2CppClass* klass, int metatableRefIndex);
    static inline void PushBlittableFast(lua_State* L, const void* dataAddr, Il2CppClass* klass, size_t payloadSize, int metatableRefIndex)
    {
        IL2CPP_ASSERT(!klass->has_references && metatableRefIndex != LUA_NOREF);
#if defined(ZLUA_FASTMT_V3)
        ByValUserDataHeader header{};
        header.header.Init(UserDataKind::ByVal);
        header.pooled = 0;
        header.klass = klass;
        zlua_fast_push_blittable(L, metatableRefIndex, &header, sizeof(ByValUserDataHeader), dataAddr, payloadSize);
#else
        ByValUserDataHeader* header = static_cast<ByValUserDataHeader*>(LuaNewUserData(L, sizeof(ByValUserDataHeader) + payloadSize));
        header->header.Init(UserDataKind::ByVal);
        header->pooled = 0;
        header->klass = klass;
        std::memcpy(header->InlinePayload(), dataAddr, payloadSize);
        lua_rawgeti(L, LUA_REGISTRYINDEX, metatableRefIndex);
        lua_setmetatable(L, -2);
#endif
    }
    static inline void PushValue(lua_State* L, void* dataAddr, Il2CppClass* klass)
    {
        PushValue(L, dataAddr, klass, LUA_NOREF);
    }
    static void* PushZeroedValue(lua_State* L, Il2CppClass* klass);
    static void PopValue(lua_State* L, int index, Il2CppClass* klass, void* outDataAddr, bool needsWriteBarrierOnWriteReference = false);
    static bool TryWriteBackByVal(lua_State* L, int index, Il2CppClass* klass, const void* dataAddr);
    static void PopFromLuaTable(lua_State* L, int index, Il2CppClass* klass, void* outDataAddr, bool needsWriteBarrierOnWriteReference = false);
    static void PopulateObjectFromLuaTable(lua_State* L, int index, Il2CppObject* obj);
    static void PushNullableValue(lua_State* L, void* dataAddr, Il2CppClass* klass, int metatableRefIndex);
    static void PopNullableValue(lua_State* L, int index, Il2CppClass* klass, void* outDataAddr, bool needsWriteBarrierOnWriteReference = false);

#if defined(ZLUA_VM) && ZLUA_VM_INLINE_VEC
    static void ShutdownState();
    static int TryGetCachedInlineVecTag(Il2CppClass* klass);
    static int TryGetOrRegisterInlineVecTag(lua_State* L, Il2CppClass* klass, int metatableRefIndex = LUA_NOREF);
    static ByValUserDataHeader* MaterializeInlineVecIfNeeded(lua_State* L, int index);
#endif

    static inline ByValUserDataHeader* GetByValHeader(lua_State* L, int index)
    {
        if (ZLUA_UNLIKELY(lua_type(L, index) != LUA_TUSERDATA))
            return nullptr;
        if (ZLUA_UNLIKELY(zlua_rawlen(L, index) < sizeof(ByValUserDataHeader)))
            return nullptr;
        UserDataHeader* header = (UserDataHeader*)lua_touserdata(L, index);
        if (header == nullptr || !header->IsByVal())
            return nullptr;
        return (ByValUserDataHeader*)header;
    }

    static inline ByValUserDataHeader* GetByValHeaderUnchecked(lua_State* L, int index)
    {
        ByValUserDataHeader* header = GetByValHeader(L, index);
        if (ZLUA_UNLIKELY(header == nullptr))
            LuaException::Throw("zlua argument mismatch: expected C# struct value as self");
        return header;
    }
};
} // namespace zlua
