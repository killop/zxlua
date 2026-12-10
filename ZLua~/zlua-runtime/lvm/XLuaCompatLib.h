// Copyright 2026 Code Philosophy (ZXLua compatibility extension)

#pragma once

#include "../ZLuaCommon.h"

namespace zlua
{
class XLuaCompatLib
{
public:
    static void RegisterGlobals(lua_State* L);
    static void ShutdownState();
};
} // namespace zlua
