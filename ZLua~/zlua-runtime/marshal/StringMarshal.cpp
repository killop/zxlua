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

#include "StringMarshal.h"

#include "ObjectRegistry.h"
#include "../utils/LuaException.h"
#include "../utils/MetadataUtil.h"

#include "gc/GarbageCollector.h"
#include "gc/WriteBarrier.h"
#include "vm/String.h"
#include <climits>
#include <cstring>
#include <memory>
#include <utility>
// utf8::* comes from Il2CppCompatible.h (via ZLuaCommon.h) using ZLUA_UNITY_VERSION.
#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE
extern "C"
{
#include "lua/zlua_fastmt.h"
}
#endif

namespace zlua
{

// Domain-thread-only, like the Lua state. Retain at most 64 KiB per encoding.
static constexpr size_t kScratchLimitBytes = 64 * 1024;
static char* s_utf8Scratch = nullptr;
static size_t s_utf8ScratchCap = 0;
static Il2CppChar* s_utf16Scratch = nullptr;
static size_t s_utf16ScratchCap = 0;

// Direct-mapped short ASCII string cache (Lua interned char* -> GC-rooted Il2CppString*).
// Self-validates bytes via memcmp so Lua GC address reuse can never produce stale hits.
static constexpr size_t kShortStrCacheSize = 256;
static constexpr size_t kShortStrCacheMask = kShortStrCacheSize - 1;
static constexpr size_t kShortStrMaxLen = 32;

struct ShortStringCacheSlot
{
    const char* luaPtr;
    uint32_t len;
    char bytes[kShortStrMaxLen];
};

static ShortStringCacheSlot s_shortStrSlots[kShortStrCacheSize];
static Il2CppString** s_shortStrRoots = nullptr;

#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE
static constexpr size_t kPushStrCacheSize = 64;
static constexpr size_t kPushStrMaxLen = 128;
static Il2CppString** s_pushStrRoots = nullptr;

static Il2CppString** EnsurePushStrRoots()
{
    if (ZLUA_UNLIKELY(s_pushStrRoots == nullptr))
    {
        s_pushStrRoots = static_cast<Il2CppString**>(
            il2cpp::gc::GarbageCollector::AllocateFixed(kPushStrCacheSize * sizeof(Il2CppString*), nullptr));
        if (s_pushStrRoots != nullptr)
            std::memset(s_pushStrRoots, 0, kPushStrCacheSize * sizeof(Il2CppString*));
    }
    return s_pushStrRoots;
}

static inline void StorePushStrCacheTop(lua_State* L, Il2CppString* str, size_t len)
{
    if (ZLUA_LIKELY(len <= kPushStrMaxLen))
    {
        Il2CppString** roots = EnsurePushStrRoots();
        if (ZLUA_LIKELY(roots != nullptr))
        {
            const size_t slot = ((reinterpret_cast<uintptr_t>(str) >> 4) ^ (reinterpret_cast<uintptr_t>(str) >> 10)) & (kPushStrCacheSize - 1);
            il2cpp::gc::WriteBarrier::GenericStore(&roots[slot], str);
            zlua_fast_store_cs_str_top(L, str);
        }
    }
}
#endif

static Il2CppString** EnsureShortStrRoots()
{
    if (ZLUA_UNLIKELY(s_shortStrRoots == nullptr))
    {
        s_shortStrRoots = static_cast<Il2CppString**>(
            il2cpp::gc::GarbageCollector::AllocateFixed(kShortStrCacheSize * sizeof(Il2CppString*), nullptr));
        std::memset(s_shortStrRoots, 0, kShortStrCacheSize * sizeof(Il2CppString*));
    }
    return s_shortStrRoots;
}

// Borrows the shared cache for small conversions and owns temporary storage
// for large ones. Capacities and preserved lengths are measured in T elements.
template <typename T>
class ScratchBuffer
{
public:
    ScratchBuffer(T*& cachedData, size_t& cachedCapacity) : cachedData_(cachedData), cachedCapacity_(cachedCapacity) {}

    T* EnsureCapacity(size_t requiredCapacity, size_t preservedLength = 0)
    {
        T* currentData = temporaryData_ ? temporaryData_.get() : cachedData_;
        size_t currentCapacity = temporaryData_ ? temporaryCapacity_ : cachedCapacity_;
        if (requiredCapacity <= currentCapacity)
            return currentData;

        const size_t cacheLimit = kScratchLimitBytes / sizeof(T);
        size_t newCapacity = requiredCapacity;
        if (requiredCapacity <= cacheLimit)
        {
            newCapacity = cachedCapacity_ == 0 ? 256 / sizeof(T) : cachedCapacity_;
            while (newCapacity < requiredCapacity)
                newCapacity *= 2;
        }

        // Allocate and copy before replacing the old storage, so allocation
        // failure leaves both the cached data and any converted prefix intact.
        std::unique_ptr<T[]> newData(new T[newCapacity]);
        if (preservedLength != 0)
            std::memcpy(newData.get(), currentData, preservedLength * sizeof(T));

        if (requiredCapacity > cacheLimit)
        {
            temporaryData_ = std::move(newData);
            temporaryCapacity_ = newCapacity;
            return temporaryData_.get();
        }

        delete[] cachedData_;
        cachedData_ = newData.release();
        cachedCapacity_ = newCapacity;
        return cachedData_;
    }

private:
    T*& cachedData_;
    size_t& cachedCapacity_;
    std::unique_ptr<T[]> temporaryData_;
    size_t temporaryCapacity_ = 0;
};

void StringMarshal::ClearScratch()
{
    delete[] s_utf8Scratch;
    s_utf8Scratch = nullptr;
    s_utf8ScratchCap = 0;
    delete[] s_utf16Scratch;
    s_utf16Scratch = nullptr;
    s_utf16ScratchCap = 0;
    std::memset(s_shortStrSlots, 0, sizeof(s_shortStrSlots));
    if (s_shortStrRoots != nullptr)
    {
        for (size_t i = 0; i < kShortStrCacheSize; ++i)
        {
            il2cpp::gc::WriteBarrier::GenericStoreNull(&s_shortStrRoots[i]);
        }
    }
#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE
    if (s_pushStrRoots != nullptr)
    {
        for (size_t i = 0; i < kPushStrCacheSize; ++i)
        {
            il2cpp::gc::WriteBarrier::GenericStoreNull(&s_pushStrRoots[i]);
        }
    }
#endif
}

void StringMarshal::Push(lua_State* L, Il2CppString* str)
{
    if (str == nullptr)
    {
        lua_pushnil(L);
        return;
    }
#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE
    if (ZLUA_LIKELY(zlua_fast_try_push_cs_str(L, str)))
        return;
#endif
    const size_t len = static_cast<size_t>(str->length);
    if (len == 0)
    {
        lua_pushliteral(L, "");
        return;
    }
    ScratchBuffer<char> buffer(s_utf8Scratch, s_utf8ScratchCap);
    char* output = buffer.EnsureCapacity(len);
    size_t asciiLength = 0;
    while (asciiLength < len && str->chars[asciiLength] <= 0x7F)
    {
        output[asciiLength] = static_cast<char>(str->chars[asciiLength]);
        ++asciiLength;
    }
    if (asciiLength == len)
    {
        lua_pushlstring(L, output, len);
#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE
        StorePushStrCacheTop(L, str, len);
#endif
        return;
    }

    // Keep the converted ASCII prefix. Each remaining UTF-16 unit needs at
    // most three UTF-8 bytes (a valid surrogate pair uses 4 bytes across 2 units <= 6).
    const size_t remainingLength = len - asciiLength;
    if (remainingLength > (SIZE_MAX - asciiLength) / 3)
        LuaException::Throw("zlua: string is too long to marshal to UTF-8");
    const size_t requiredCapacity = asciiLength + remainingLength * 3;
    output = buffer.EnsureCapacity(requiredCapacity, asciiLength);
    char* dst = output + asciiLength;
    for (size_t i = asciiLength; i < len; ++i)
    {
        uint32_t cp = static_cast<uint16_t>(str->chars[i]);
        if (cp >= 0xD800u && cp <= 0xDBFFu)
        {
            if (i + 1 < len)
            {
                const uint32_t trail = static_cast<uint16_t>(str->chars[i + 1]);
                if (trail >= 0xDC00u && trail <= 0xDFFFu)
                {
                    cp = 0x10000u + (((cp - 0xD800u) << 10) | (trail - 0xDC00u));
                    ++i;
                }
                else
                {
                    cp = 0xFFFDu;
                }
            }
            else
            {
                // Trailing unpaired lead surrogate: emit U+FFFD without reading past end.
                cp = 0xFFFDu;
            }
        }
        else if (cp >= 0xDC00u && cp <= 0xDFFFu)
        {
            cp = 0xFFFDu;
        }

        if (cp <= 0x7Fu)
        {
            *dst++ = static_cast<char>(cp);
        }
        else if (cp <= 0x7FFu)
        {
            *dst++ = static_cast<char>(0xC0u | (cp >> 6));
            *dst++ = static_cast<char>(0x80u | (cp & 0x3Fu));
        }
        else if (cp <= 0xFFFFu)
        {
            *dst++ = static_cast<char>(0xE0u | (cp >> 12));
            *dst++ = static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu));
            *dst++ = static_cast<char>(0x80u | (cp & 0x3Fu));
        }
        else
        {
            *dst++ = static_cast<char>(0xF0u | (cp >> 18));
            *dst++ = static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu));
            *dst++ = static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu));
            *dst++ = static_cast<char>(0x80u | (cp & 0x3Fu));
        }
    }
    lua_pushlstring(L, output, static_cast<size_t>(dst - output));
#if defined(ZLUA_VM) && ZLUA_FAST_METATABLE
    StorePushStrCacheTop(L, str, len);
#endif
}

Il2CppString* StringMarshal::PopFromRawUtf8(const char* str, size_t len, uint32_t luaHash)
{
    if (len == 0)
        return il2cpp::vm::String::Empty();

    if (ZLUA_LIKELY(len <= kShortStrMaxLen))
    {
        const size_t slotIdx = (luaHash != 0 ? static_cast<size_t>(luaHash) : (reinterpret_cast<uintptr_t>(str) >> 4)) & kShortStrCacheMask;
        ShortStringCacheSlot& slot = s_shortStrSlots[slotIdx];
        if (ZLUA_LIKELY(slot.luaPtr == str && slot.len == static_cast<uint32_t>(len) && std::memcmp(slot.bytes, str, len) == 0))
        {
            return s_shortStrRoots[slotIdx];
        }

        Il2CppChar stackBuf[kShortStrMaxLen];
        size_t asciiLen = 0;
        while (asciiLen < len && static_cast<uint8_t>(str[asciiLen]) <= 0x7F)
        {
            stackBuf[asciiLen] = static_cast<Il2CppChar>(static_cast<uint8_t>(str[asciiLen]));
            ++asciiLen;
        }
        if (ZLUA_LIKELY(asciiLen == len))
        {
            Il2CppString* managed = il2cpp::vm::String::NewUtf16(stackBuf, static_cast<int32_t>(len));
            Il2CppString** roots = EnsureShortStrRoots();
            il2cpp::gc::WriteBarrier::GenericStore(&roots[slotIdx], managed);
            slot.luaPtr = str;
            slot.len = static_cast<uint32_t>(len);
            std::memcpy(slot.bytes, str, len);
            return managed;
        }
    }

    if (len > static_cast<size_t>(INT32_MAX))
        LuaException::Throw("zlua: string is too long to marshal to System.String");

    ScratchBuffer<Il2CppChar> buffer(s_utf16Scratch, s_utf16ScratchCap);
    Il2CppChar* output = buffer.EnsureCapacity(len);
    size_t asciiLength = 0;
    while (asciiLength < len && static_cast<uint8_t>(str[asciiLength]) <= 0x7F)
    {
        output[asciiLength] = static_cast<Il2CppChar>(static_cast<uint8_t>(str[asciiLength]));
        ++asciiLength;
    }
    if (asciiLength == len)
        return il2cpp::vm::String::NewUtf16(output, static_cast<int32_t>(len));

    if (utf8::is_valid(str + asciiLength, str + len))
    {
        Il2CppChar* end = utf8::unchecked::utf8to16(str + asciiLength, str + len, output + asciiLength);
        return il2cpp::vm::String::NewUtf16(output, static_cast<int32_t>(end - output));
    }

    // Lenient UTF-8 -> UTF-16 decode matching System.Text.Encoding.UTF8:
    // replace invalid byte sequences with U+FFFD while preserving all valid characters.
    Il2CppChar* dst = output + asciiLength;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(str + asciiLength);
    const uint8_t* endPtr = reinterpret_cast<const uint8_t*>(str + len);
    while (p < endPtr)
    {
        const uint8_t b0 = p[0];
        if (b0 <= 0x7F)
        {
            *dst++ = static_cast<Il2CppChar>(b0);
            ++p;
            continue;
        }
        if (b0 >= 0xC2 && b0 <= 0xDF)
        {
            if (p + 1 < endPtr && (p[1] & 0xC0) == 0x80)
            {
                uint32_t cp = ((static_cast<uint32_t>(b0 & 0x1F) << 6) | static_cast<uint32_t>(p[1] & 0x3F));
                *dst++ = static_cast<Il2CppChar>(cp);
                p += 2;
                continue;
            }
            *dst++ = static_cast<Il2CppChar>(0xFFFD);
            ++p;
            continue;
        }
        if (b0 >= 0xE0 && b0 <= 0xEF)
        {
            if (p + 2 < endPtr && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80)
            {
                const uint8_t b1 = p[1];
                const bool validLead =
                    (b0 == 0xE0) ? (b1 >= 0xA0 && b1 <= 0xBF)
                    : (b0 == 0xED) ? (b1 >= 0x80 && b1 <= 0x9F)
                    : true;
                if (validLead)
                {
                    uint32_t cp = (static_cast<uint32_t>(b0 & 0x0F) << 12)
                                | (static_cast<uint32_t>(b1 & 0x3F) << 6)
                                | static_cast<uint32_t>(p[2] & 0x3F);
                    *dst++ = static_cast<Il2CppChar>(cp);
                    p += 3;
                    continue;
                }
            }
            *dst++ = static_cast<Il2CppChar>(0xFFFD);
            if (p + 1 < endPtr && (p[1] & 0xC0) == 0x80)
            {
                const uint8_t b1 = p[1];
                const bool validSecond =
                    (b0 == 0xE0) ? (b1 >= 0xA0 && b1 <= 0xBF)
                    : (b0 == 0xED) ? (b1 >= 0x80 && b1 <= 0x9F)
                    : true;
                p += validSecond ? 2 : 1;
            }
            else
            {
                ++p;
            }
            continue;
        }
        if (b0 >= 0xF0 && b0 <= 0xF4)
        {
            if (p + 3 < endPtr && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80 && (p[3] & 0xC0) == 0x80)
            {
                const uint8_t b1 = p[1];
                const bool validLead =
                    (b0 == 0xF0) ? (b1 >= 0x90 && b1 <= 0xBF)
                    : (b0 == 0xF4) ? (b1 >= 0x80 && b1 <= 0x8F)
                    : true;
                if (validLead)
                {
                    uint32_t cp = (static_cast<uint32_t>(b0 & 0x07) << 18)
                                | (static_cast<uint32_t>(b1 & 0x3F) << 12)
                                | (static_cast<uint32_t>(p[2] & 0x3F) << 6)
                                | static_cast<uint32_t>(p[3] & 0x3F);
                    cp -= 0x10000;
                    *dst++ = static_cast<Il2CppChar>(0xD800 | (cp >> 10));
                    *dst++ = static_cast<Il2CppChar>(0xDC00 | (cp & 0x3FF));
                    p += 4;
                    continue;
                }
            }
            *dst++ = static_cast<Il2CppChar>(0xFFFD);
            if (p + 1 < endPtr && (p[1] & 0xC0) == 0x80)
            {
                const uint8_t b1 = p[1];
                const bool validSecond =
                    (b0 == 0xF0) ? (b1 >= 0x90 && b1 <= 0xBF)
                    : (b0 == 0xF4) ? (b1 >= 0x80 && b1 <= 0x8F)
                    : true;
                if (validSecond)
                {
                    p += (p + 2 < endPtr && (p[2] & 0xC0) == 0x80) ? 3 : 2;
                    continue;
                }
            }
            ++p;
            continue;
        }
        *dst++ = static_cast<Il2CppChar>(0xFFFD);
        ++p;
    }
    return il2cpp::vm::String::NewUtf16(output, static_cast<int32_t>(dst - output));
}

Il2CppString* StringMarshal::Pop(lua_State* L, int idx)
{
    int type = lua_type(L, idx);
    if (ZLUA_LIKELY(type == LUA_TSTRING))
    {
        size_t len = 0;
        const char* str = lua_tolstring(L, idx, &len);
        return PopFromRawUtf8(str, len, 0);
    }
    if (type == LUA_TUSERDATA)
    {
        Il2CppObject* obj = ObjectRegistry::Pop(L, idx);
        if (obj != nullptr && MetadataUtil::IsXLuaRawObject(obj))
            obj = MetadataUtil::UnwrapXLuaRawObject(obj);
        if (obj == nullptr)
            return nullptr;
        Il2CppClass* klass = obj->klass;
        if (klass->byval_arg.type != IL2CPP_TYPE_STRING)
        {
            LuaException::ThrowFormat("zlua argument mismatch: object type:%s.%s is not of type: System.String", klass->namespaze, klass->name);
        }
        return (Il2CppString*)obj;
    }
    if (type == LUA_TNIL)
    {
        return nullptr;
    }
    LuaException::ThrowFormat("zlua argument mismatch: expected string or nil, got: %s", lua_typename(L, lua_type(L, idx)));
    return nullptr;
}
} // namespace zlua
