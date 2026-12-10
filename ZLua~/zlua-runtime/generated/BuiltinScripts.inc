static const char kZLuaGlobalsLua[] = R"zlua(function __zluaErrorHandler(err)
    return debug.traceback(err, 2)
end
)zlua";

static const char kZLuaLibLua[] = R"zlua(zlua = zlua or {}

function zlua.typeof(typeTable)
    return __zlua_typeof(typeTable)
end

function zlua.get_type_from_name(typeFullName)
    return __zlua_get_type_from_name(typeFullName)
end

function zlua.make_generic_type(genericType, ...)
    return __zlua_make_generic_type(genericType, ...)
end

function zlua.inflate(type, methodNameOrSignature, ...)
    return __zlua_inflate(type, methodNameOrSignature, ...)
end

function zlua.make_szarray_type(elementType)
    return __zlua_make_szarray_type(elementType)
end

function zlua.make_mdarray_type(elementType, rank)
    return __zlua_make_mdarray_type(elementType, rank)
end

function zlua.new_szarray_by_element_type(elementType, length)
    return __zlua_new_szarray_by_element_type(elementType, length)
end

function zlua.new_szarray_by_szarray_type(szarrayType, length)
    return __zlua_new_szarray_by_szarray_type(szarrayType, length)
end

function zlua.new_mdarray_by_mdarray_type(mdarrayType, lowbounds, sizes)
    return __zlua_new_mdarray_by_mdarray_type(mdarrayType, lowbounds, sizes)
end

function zlua.new_mdarray_by_spec(elementType, lowbounds, sizes)
    return __zlua_new_mdarray_by_spec(elementType, lowbounds, sizes)
end

function zlua.to_bytes(szarray)
    return __zlua_to_bytes(szarray)
end

function zlua.to_table(szarray)
    return __zlua_to_table(szarray)
end

function zlua.to_delegate(func, delegateType)
    return __zlua_to_delegate(func, delegateType)
end

function zlua.get_opaquevalue(opaque_handle)
    return __zlua_get_opaquevalue(opaque_handle)
end

function zlua.set_opaquevalue(opaque_handle, new_value)
    return __zlua_set_opaquevalue(opaque_handle, new_value)
end

function zlua.box(typeArg, value)
    return __zlua_box(typeArg, value)
end

function zlua.unbox(boxedValue)
    return __zlua_unbox(boxedValue)
end

function zlua.cast(obj, targetType)
    return __zlua_cast(obj, targetType)
end

zlua.types = {
    void = "System.Void",
    bool = "System.Boolean",
    char = "System.Char",
    byte = "System.Byte",
    sbyte = "System.SByte",
    short = "System.Int16",
    ushort = "System.UInt16",
    int = "System.Int32",
    int32 = "System.Int32",
    uint = "System.UInt32",
    long = "System.Int64",
    ulong = "System.UInt64",
    float = "System.Single",
    double = "System.Double",
    intptr = "System.IntPtr",
    uintptr = "System.UIntPtr",
    decimal = "System.Decimal",
    object = "System.Object",
    string = "System.String",
}
)zlua";

static const char kZLuaXLuaCompatLua[] = R"zlua(-- xLua compatibility layer for ZLua (loaded automatically after zlualib.lua).
-- Provides dynamic CS.* namespace resolution, typeof, cast, xlua.*, uint64.*,
-- setfenv/getfenv (Lua 5.2+), IEnumerable pairs, require 'CS', and require 'xlua.util'.

local rawget = rawget
local rawset = rawset
local setmetatable = setmetatable
local getmetatable = getmetatable
local type = type
local select = select
local error = error
local tostring = tostring
local unpack = unpack or table.unpack

local import_type = __zlua_xlua_import_type
local import_generic_type = __zlua_xlua_import_generic_type

-- 1. Dynamic CS.* namespace root (zero-config, lazy, cached via rawset)
local cs_ns_mt = {}

function cs_ns_mt:__index(key)
    if type(key) ~= 'string' then
        return nil
    end
    local fqn = rawget(self, '.fqn')
    local full = (fqn and (fqn .. '.' .. key)) or key

    local obj = import_type(full)
    if obj == nil then
        obj = { ['.fqn'] = full }
        setmetatable(obj, cs_ns_mt)
    end

    rawset(self, key, obj)
    return obj
end

function cs_ns_mt:__newindex()
    local fqn = rawget(self, '.fqn')
    error('No such type: ' .. tostring(fqn or 'CS'), 2)
end

function cs_ns_mt:__call(...)
    local n = select('#', ...)
    local fqn = rawget(self, '.fqn')
    if n > 0 and fqn ~= nil then
        local gt = import_generic_type(fqn, ...)
        if gt ~= nil then
            return gt
        end
    end
    error('No such type: ' .. tostring(fqn or 'CS'), 2)
end

-- Helper exposed to C#/C++ for nested open-generic placeholder tables (e.g. Outer.Inner(Int32))
function __zlua_xlua_make_ns_table(fqn)
    local obj = { ['.fqn'] = fqn }
    setmetatable(obj, cs_ns_mt)
    return obj
end

CS = CS or {}
setmetatable(CS, cs_ns_mt)

if package and package.preload then
    package.preload['CS'] = function()
        return CS
    end
end

-- 2. Global typeof() compatible with both ZLua type tables and xLua conventions
function typeof(t)
    if t == nil then
        error('typeof: argument is nil', 2)
    end
    local tp = type(t)
    if tp == 'table' then
        if rawget(t, '__klass') ~= nil then
            return __zlua_typeof(t)
        end
        local ust = rawget(t, 'UnderlyingSystemType')
        if ust ~= nil then
            return ust
        end
        local fqn = rawget(t, '.fqn')
        if fqn ~= nil then
            local resolved = import_type(fqn)
            if resolved ~= nil then
                return __zlua_typeof(resolved)
            end
        end
    elseif tp == 'string' then
        return __zlua_typeof(__zlua_get_type_from_name(t))
    elseif tp == 'userdata' then
        return t
    end
    error('typeof expects a C# type table', 2)
end

-- 3. xlua global library + global cast()
xlua = xlua or {}
xlua.import_type = import_type
xlua.import_generic_type = import_generic_type
xlua.load_assembly = __zlua_xlua_load_assembly
xlua.cast = __zlua_xlua_cast
xlua.structclone = __zlua_xlua_structclone
xlua.access = __zlua_xlua_access
xlua.private_accessible = __zlua_xlua_private_accessible
xlua.get_generic_method = __zlua_xlua_get_generic_method
xlua.metatable_operation = __zlua_xlua_metatable_operation
xlua.tofunction = __zlua_xlua_tofunction
xlua.release = __zlua_xlua_release
xlua.type = __zlua_xlua_type

xlua.getmetatable = function(cs)
    return __zlua_xlua_metatable_operation(cs)
end

xlua.setmetatable = function(cs, mt)
    return __zlua_xlua_metatable_operation(cs, mt)
end

xlua.setclass = function(parent, name, impl)
    if type(impl) == 'table' and rawget(impl, 'UnderlyingSystemType') == nil then
        local prev = parent[name]
        if prev ~= nil then
            impl.UnderlyingSystemType = prev.UnderlyingSystemType
        end
    end
    rawset(parent, name, impl)
end

xlua.hotfix = function()
    error('xlua.hotfix is not supported in ZLua; use HybridCLR or Lua modules instead.', 2)
end

cast = xlua.cast

-- 4. uint64 library (exact unsigned 64-bit math via native runtime)
uint64 = uint64 or {}
uint64.tostring = __zlua_xlua_uint64_tostring
uint64.compare = __zlua_xlua_uint64_compare
uint64.divide = __zlua_xlua_uint64_divide
uint64.remainder = __zlua_xlua_uint64_remainder
uint64.parse = __zlua_xlua_uint64_parse

-- 5. setfenv / getfenv polyfill for Lua 5.2+
if not setfenv or not getfenv then
    local function getfunction(level)
        local info = debug.getinfo(level + 1, 'f')
        return info and info.func
    end

    function setfenv(fn, env)
        if type(fn) == 'number' then fn = getfunction(fn + 1) end
        local i = 1
        while true do
            local name = debug.getupvalue(fn, i)
            if name == '_ENV' then
                debug.upvaluejoin(fn, i, (function()
                    return env
                end), 1)
                break
            elseif not name then
                break
            end
            i = i + 1
        end
        return fn
    end

    function getfenv(fn)
        if type(fn) == 'number' then fn = getfunction(fn + 1) end
        local i = 1
        while true do
            local name, val = debug.getupvalue(fn, i)
            if name == '_ENV' then
                return val
            elseif not name then
                break
            end
            i = i + 1
        end
    end
end

-- 6. base(csobj) helper
local base_mt = {
    __index = function(t, k)
        local csobj = t['__csobj']
        local func = csobj['<>xLuaBaseProxy_' .. k]
        return function(_, ...)
            return func(csobj, ...)
        end
    end
}
base = function(csobj)
    return setmetatable({ __csobj = csobj }, base_mt)
end

-- 7. IEnumerable __pairs helper (used by Mono & Il2Cpp metatables)
function __zlua_xlua_enumerable_pairs(obj)
    -- Fast path for 1D C# arrays: avoid boxing through non-generic IEnumerator.Current (System.Object).
    local okArr, arrLen, arrGet = pcall(function()
        if obj.Rank == 1 and obj.get ~= nil then
            return obj.Length, obj.get
        end
        return nil, nil
    end)
    if okArr and arrLen ~= nil and arrGet ~= nil then
        local function arr_iter(a, k)
            local nextIdx = k + 1
            if nextIdx < arrLen then
                return nextIdx, arrGet(a, nextIdx)
            end
        end
        return arr_iter, obj, -1
    end

    local isKeyValuePair
    local shouldUnbox
    local function lua_iter(cs_iter, k)
        if cs_iter:MoveNext() then
            local current = cs_iter.Current
            if isKeyValuePair == nil then
                if type(current) == 'userdata' then
                    local ok, t = pcall(function() return current:GetType() end)
                    if ok and t ~= nil then
                        isKeyValuePair = (t.Name == 'KeyValuePair`2' and t.Namespace == 'System.Collections.Generic')
                        shouldUnbox = (not isKeyValuePair) and (t.IsPrimitive or t.IsEnum)
                    else
                        isKeyValuePair = false
                        shouldUnbox = false
                    end
                else
                    isKeyValuePair = false
                    shouldUnbox = false
                end
            end
            if isKeyValuePair then
                return current.Key, current.Value
            else
                if shouldUnbox and type(current) == 'userdata' then
                    local okU, unboxed = pcall(zlua.unbox, current)
                    if okU then
                        current = unboxed
                    end
                end
                return k + 1, current
            end
        end
    end
    return lua_iter, obj:GetEnumerator(), -1
end

-- 8. Built-in xlua.util module (preloaded so require 'xlua.util' works out of the box)
if package and package.preload then
    package.preload['xlua.util'] = function()
        local function async_to_sync(async_func, callback_pos)
            return function(...)
                local _co = coroutine.running() or error('this function must be run in coroutine')
                local rets
                local waiting = false
                local function cb_func(...)
                    if waiting then
                        assert(coroutine.resume(_co, ...))
                    else
                        rets = { ... }
                    end
                end
                local params = { ... }
                table.insert(params, callback_pos or (#params + 1), cb_func)
                async_func(unpack(params))
                if rets == nil then
                    waiting = true
                    rets = { coroutine.yield() }
                end
                return unpack(rets)
            end
        end

        local function coroutine_call(func)
            return function(...)
                local co = coroutine.create(func)
                assert(coroutine.resume(co, ...))
            end
        end

        local move_end = {}
        local generator_mt = {
            __index = {
                MoveNext = function(self)
                    self.Current = self.co()
                    if self.Current == move_end then
                        self.Current = nil
                        return false
                    else
                        return true
                    end
                end,
                Reset = function(self)
                    self.co = coroutine.wrap(self.w_func)
                end,
            },
        }

        local function cs_generator(func, ...)
            local params = { ... }
            local generator = setmetatable({
                w_func = function()
                    func(unpack(params))
                    return move_end
                end,
            }, generator_mt)
            generator:Reset()
            return generator
        end

        local function loadpackage(...)
            local searchers = package.searchers or package.loaders
            for _, loader in ipairs(searchers) do
                local func = loader(...)
                if type(func) == 'function' then
                    return func
                end
            end
        end

        local function auto_id_map()
            -- no-op stub when hotfix is not enabled
        end

        local function hotfix_ex(cs, field, func)
            assert(type(field) == 'string' and type(func) == 'function', 'invalid argument: #2 string needed, #3 function needed!')
            local function func_after(...)
                xlua.hotfix(cs, field, nil)
                local ret = { func(...) }
                xlua.hotfix(cs, field, func_after)
                return unpack(ret)
            end
            xlua.hotfix(cs, field, func_after)
        end

        local function bind(func, obj)
            return function(...)
                return func(obj, ...)
            end
        end

        -- Pure Lua bitwise OR compatible across Lua 5.1 / 5.2 / 5.3 / 5.4 / 5.5 / LuaJIT
        local function bor2(a, b)
            local res, bit = 0, 1
            while a > 0 or b > 0 do
                local ra = a % 2
                local rb = b % 2
                if ra ~= 0 or rb ~= 0 then
                    res = res + bit
                end
                a = (a - ra) / 2
                b = (b - rb) / 2
                bit = bit * 2
            end
            return res
        end

        local function enum_or_op_ex(first, ...)
            local acc = first
            local n = select('#', ...)
            for i = 1, n do
                acc = bor2(acc, select(i, ...))
            end
            return acc
        end

        local function createdelegate(delegate_cls, obj, impl_cls, method_name, parameter_type_list)
            local BindingFlags = CS.System.Reflection.BindingFlags
            local flag = enum_or_op_ex(
                BindingFlags.Public,
                BindingFlags.NonPublic,
                BindingFlags.Instance,
                BindingFlags.Static
            )
            local implType = typeof(impl_cls)
            local m
            if parameter_type_list then
                m = implType:GetMethod(method_name, flag, nil, parameter_type_list, nil)
            else
                m = implType:GetMethod(method_name, flag)
            end
            return CS.System.Delegate.CreateDelegate(typeof(delegate_cls), obj, m)
        end

        local function state(csobj, st)
            local csobj_mt = getmetatable(csobj)
            for k, v in pairs(csobj_mt) do
                rawset(st, k, v)
            end
            local csobj_index, csobj_newindex = st.__index, st.__newindex
            st.__index = function(obj, k)
                local v = rawget(st, k)
                if v ~= nil then
                    return v
                end
                if type(csobj_index) == 'function' then
                    return csobj_index(obj, k)
                elseif type(csobj_index) == 'table' then
                    return csobj_index[k]
                end
                return nil
            end
            st.__newindex = function(obj, k, v)
                if rawget(st, k) ~= nil then
                    rawset(st, k, v)
                elseif type(csobj_newindex) == 'function' then
                    csobj_newindex(obj, k, v)
                elseif type(csobj_newindex) == 'table' then
                    csobj_newindex[k] = v
                end
            end
            debug.setmetatable(csobj, st)
            return st
        end

        local function print_func_ref_by_csharp()
            local registry = debug.getregistry()
            for k, v in pairs(registry) do
                if type(k) == 'number' and type(v) == 'function' then
                    local info = debug.getinfo(v)
                    if info then
                        print(string.format('%s:%d', info.short_src, info.linedefined))
                    end
                end
            end
        end

        return {
            async_to_sync = async_to_sync,
            coroutine_call = coroutine_call,
            cs_generator = cs_generator,
            loadpackage = loadpackage,
            auto_id_map = auto_id_map,
            hotfix_ex = hotfix_ex,
            bind = bind,
            createdelegate = createdelegate,
            state = state,
            print_func_ref_by_csharp = print_func_ref_by_csharp,
        }
    end
end
)zlua";
