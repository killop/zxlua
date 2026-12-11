-- xLua compatibility layer for ZLua (loaded automatically after zlualib.lua).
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
local function pack_n(...)
    return { n = select('#', ...), ... }
end

local import_type = __zlua_xlua_import_type
local import_generic_type = __zlua_xlua_import_generic_type
local is_fast_getter = __zlua_xlua_is_fast_getter

-- Lua 5.1 pairs() does not honor __pairs metamethods on userdata; polyfill so pairs(csList/csArray) works.
if _VERSION == 'Lua 5.1' then
    local _raw_pairs = pairs
    local _dbg_getmt = debug and debug.getmetatable
    function pairs(t)
        -- Always inspect the real metatable when debug.getmetatable is available so
        -- a table-valued __metatable protection sentinel can never spoof __pairs.
        local mt = (_dbg_getmt ~= nil) and _dbg_getmt(t) or getmetatable(t)
        if type(mt) == 'table' then
            local pm = rawget(mt, '__pairs')
            if pm ~= nil then
                return pm(t)
            end
        end
        return _raw_pairs(t)
    end
end

-- 1. Dynamic CS.* namespace root (zero-config, lazy, cached via rawset)
local cs_ns_mt = {}
local cs_ns_tables = setmetatable({}, { __mode = 'k' })

local function register_ns_table(tbl)
    cs_ns_tables[tbl] = true
    return tbl
end

local function clear_ns_placeholders()
    for tbl in pairs(cs_ns_tables) do
        for k, v in pairs(tbl) do
            if k ~= '.fqn' and type(v) == 'table' and getmetatable(v) == cs_ns_mt then
                rawset(tbl, k, nil)
            end
        end
    end
end

function cs_ns_mt:__index(key)
    if type(key) ~= 'string' then
        return nil
    end
    local fqn = rawget(self, '.fqn')
    local full = (fqn and (fqn .. '.' .. key)) or key

    local obj = import_type(full)
    if obj == nil then
        obj = register_ns_table({ ['.fqn'] = full })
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
    local obj = register_ns_table({ ['.fqn'] = fqn })
    setmetatable(obj, cs_ns_mt)
    return obj
end

function __zlua_xlua_clear_ns_cache()
    clear_ns_placeholders()
end

CS = CS or {}
register_ns_table(CS)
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
        local resolved = import_type(t)
        if resolved ~= nil then
            return __zlua_typeof(resolved)
        end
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
xlua.load_assembly = function(name)
    local res = __zlua_xlua_load_assembly(name)
    clear_ns_placeholders()
    return res
end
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
        if level < 0 then
            error('bad argument #1 (level must be non-negative)', 3)
        end
        local info = debug.getinfo(level + 1, 'f')
        return info and info.func
    end

    function setfenv(fn, env)
        if type(env) ~= 'table' then
            error("bad argument #2 to 'setfenv' (table expected)", 2)
        end
        if fn == 0 then
            return nil
        end
        if type(fn) == 'number' then
            fn = getfunction(fn + 1)
        end
        if type(fn) ~= 'function' then
            error("bad argument #1 to 'setfenv' (function or valid stack level expected)", 2)
        end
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
        if fn == nil then
            fn = 1
        end
        if fn == 0 then
            return _G
        end
        if type(fn) == 'number' then
            fn = getfunction(fn + 1)
        end
        if type(fn) ~= 'function' then
            return _G
        end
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
        return _G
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
    -- Fast path for 1D C# arrays (SZArray, bounded 1D T[*], and System.Array typed refs).
    local okArr, arrLen, arrLb, arrGet, arrNeedUnbox = pcall(function()
        if obj.Rank == 1 then
            local needUnbox = false
            local okGet, getter = pcall(function() return obj.get end)
            if not okGet or getter == nil then
                okGet, getter = pcall(function() return obj.GetValue end)
                needUnbox = true
            end
            if okGet and getter ~= nil then
                local lb = 0
                local okLb, lbVal = pcall(function() return obj:GetLowerBound(0) end)
                if okLb and type(lbVal) == 'number' then
                    lb = lbVal
                end
                return obj.Length, lb, getter, needUnbox
            end
        end
        return nil, nil, nil, false
    end)
    if okArr and arrLen ~= nil and arrGet ~= nil then
        local arrEnd = arrLb + arrLen
        if not arrNeedUnbox then
            local function arr_iter(a, k)
                local nextIdx = k + 1
                if nextIdx < arrEnd then
                    return nextIdx, arrGet(a, nextIdx)
                end
            end
            return arr_iter, obj, arrLb - 1
        end
        local arr_unbox_kind = {}
        local function arr_iter_unbox(a, k)
            local nextIdx = k + 1
            if nextIdx < arrEnd then
                local val = arrGet(a, nextIdx)
                if type(val) == 'userdata' then
                    local okT, rt = pcall(function() return val:GetType() end)
                    if okT and rt ~= nil then
                        local isBoxed = arr_unbox_kind[rt]
                        if isBoxed == nil then
                            isBoxed = (rt.IsPrimitive or rt.IsEnum) and true or false
                            arr_unbox_kind[rt] = isBoxed
                        end
                        if isBoxed then
                            local okU, unboxed = pcall(zlua.unbox, val)
                            if okU then
                                val = unboxed
                            end
                        end
                    end
                end
                return nextIdx, val
            end
        end
        return arr_iter_unbox, obj, arrLb - 1
    end

    -- Distinguish dictionaries (IDictionary / IDictionary<,> / IReadOnlyDictionary<,>)
    -- from sequences (e.g. List<KeyValuePair<string, int>>). Sequences must yield
    -- (idx, element) so a null KeyValuePair.Key never becomes nil and terminates generic for.
    local function is_dict_type(dt)
        if dt == nil then
            return false
        end
        local ns = dt.Namespace
        local nm = dt.Name
        if ns == 'System.Collections' and nm == 'IDictionary' then
            return true
        end
        if ns == 'System.Collections.Generic' and (nm == 'IDictionary`2' or nm == 'IReadOnlyDictionary`2' or nm == 'Dictionary`2') then
            return true
        end
        return false
    end

    local is_dictionary = false
    do
        local okObjT, objType = pcall(function() return obj:GetType() end)
        if okObjT and objType ~= nil then
            if is_dict_type(objType) then
                is_dictionary = true
            else
                local okIf, ifaces = pcall(function() return objType:GetInterfaces() end)
                if okIf and ifaces ~= nil then
                    local okLen, n = pcall(function() return ifaces.Length end)
                    if okLen and type(n) == 'number' then
                        for i = 0, n - 1 do
                            local okI, iface = pcall(function() return ifaces[i] end)
                            if okI and is_dict_type(iface) then
                                is_dictionary = true
                                break
                            end
                        end
                    end
                end
            end
        end
    end

    -- Cache element classification per runtime System.Type so heterogeneous collections
    -- (e.g. List<object>/ArrayList returning System.Object-metatable wrappers) accurately
    -- distinguish KeyValuePair/DictionaryEntry, boxed primitives/enums, and regular objects.
    local type_kind = {}
    local function classify_userdata(u)
        local ok, t = pcall(function() return u:GetType() end)
        if not ok or t == nil then
            return 'obj', nil
        end
        local cached = type_kind[t]
        if cached ~= nil then
            return cached, t
        end
        local kind = 'obj'
        if is_dictionary and ((t.Name == 'KeyValuePair`2' and t.Namespace == 'System.Collections.Generic') or (t.Name == 'DictionaryEntry' and t.Namespace == 'System.Collections')) then
            kind = 'kvp'
        elseif t.IsPrimitive or t.IsEnum then
            kind = 'unbox'
        end
        type_kind[t] = kind
        return kind, t
    end

    local idx = -1
    local function lua_iter(cs_iter)
        if cs_iter:MoveNext() then
            idx = idx + 1
            local current = cs_iter.Current
            if type(current) == 'userdata' then
                local kind, rt = classify_userdata(current)
                if kind == 'kvp' then
                    local okKv, kvKey, kvVal = pcall(function() return current.Key, current.Value end)
                    if okKv then
                        if kvKey ~= nil then
                            return kvKey, kvVal
                        end
                        return idx, current
                    end
                    if rt ~= nil then
                        local okCast, casted = pcall(xlua.cast, current, rt)
                        if okCast and casted ~= nil then
                            local okKv2, kvKey2, kvVal2 = pcall(function() return casted.Key, casted.Value end)
                            if okKv2 and kvKey2 ~= nil then
                                return kvKey2, kvVal2
                            end
                        end
                    end
                elseif kind == 'unbox' then
                    local okU, unboxed = pcall(zlua.unbox, current)
                    if okU then
                        current = unboxed
                    end
                end
            end
            return idx, current
        end
    end
    return lua_iter, obj:GetEnumerator(), nil
end

-- 8. Built-in xlua.util module (preloaded so require 'xlua.util' works out of the box)
if package and package.preload then
    package.preload['xlua.util'] = function()
        local function async_to_sync(async_func, callback_pos)
            return function(...)
                local _co, ismain = coroutine.running()
                if not _co or ismain then
                    error('this function must be run in coroutine', 2)
                end
                local rets
                local waiting = false
                local function cb_func(...)
                    if waiting then
                        assert(coroutine.resume(_co, ...))
                    else
                        rets = pack_n(...)
                    end
                end
                local params = pack_n(...)
                local pos = callback_pos or (params.n + 1)
                if pos < 1 then
                    pos = 1
                elseif pos > params.n + 1 then
                    pos = params.n + 1
                end
                for i = params.n, pos, -1 do
                    params[i + 1] = params[i]
                end
                params[pos] = cb_func
                params.n = params.n + 1
                async_func(unpack(params, 1, params.n))
                if rets == nil then
                    waiting = true
                    rets = pack_n(coroutine.yield())
                end
                return unpack(rets, 1, rets.n)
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
            local params = pack_n(...)
            local generator = setmetatable({
                w_func = function()
                    func(unpack(params, 1, params.n))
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
                local ret = pack_n(func(...))
                xlua.hotfix(cs, field, func_after)
                return unpack(ret, 1, ret.n)
            end
            xlua.hotfix(cs, field, func_after)
        end

        local function bind(func, obj)
            return function(...)
                return func(obj, ...)
            end
        end

        -- Bitwise OR compatible across Lua 5.1 / 5.2 / 5.3 / 5.4 / 5.5 / LuaJIT (including negative [Flags] enums)
        local native_bor
        local chunk_loader = loadstring or load
        if chunk_loader ~= nil then
            local okLoad, fn = pcall(chunk_loader, 'return function(a, b) return a | b end')
            if okLoad and type(fn) == 'function' then
                local ok, compiled = pcall(fn)
                if ok and type(compiled) == 'function' then
                    native_bor = compiled
                end
            end
        end

        local function bor2(a, b)
            if native_bor ~= nil then
                return native_bor(a, b)
            end
            local was_neg = (a < 0) or (b < 0)
            local ua = (a < 0) and (a % 4294967296) or a
            local ub = (b < 0) and (b % 4294967296) or b
            local res, mask = 0, 1
            while ua > 0 or ub > 0 do
                local ra = ua % 2
                local rb = ub % 2
                if ra ~= 0 or rb ~= 0 then
                    res = res + mask
                end
                ua = (ua - ra) / 2
                ub = (ub - rb) / 2
                mask = mask * 2
            end
            if was_neg and res >= 2147483648 then
                res = res - 4294967296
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
            if csobj_mt == nil then
                error('xlua.util.state: target object has no metatable', 2)
            end
            -- Copy non-index metamethods (__gc, __tostring, __eq, operators, etc.) without clobbering user fields in st.
            for k, v in pairs(csobj_mt) do
                if type(k) == 'string' and k ~= '__index' and k ~= '__newindex' and rawget(st, k) == nil then
                    rawset(st, k, v)
                end
            end
            -- Delegate C# member access through the original metatable WITHOUT temporarily swapping
            -- obj's metatable during live C# property getter/setter calls (so re-entrant Lua callbacks
            -- continue to see attached state fields in st).
            local orig_index = rawget(csobj_mt, '__index')
            local orig_newindex = rawget(csobj_mt, '__newindex')
            st.__index = function(obj, k)
                local v = rawget(st, k)
                if v ~= nil then
                    return v
                end
                if type(orig_index) == 'function' then
                    return orig_index(obj, k)
                end
                if type(orig_index) == 'table' then
                    if type(k) ~= 'string' then
                        local idx_get = rawget(csobj_mt, 1)
                        if idx_get ~= nil then
                            return idx_get(obj, k)
                        end
                    end
                    local entry = orig_index[k]
                    if entry ~= nil then
                        if (is_fast_getter and is_fast_getter(entry))
                            or (type(orig_newindex) == 'table' and rawget(orig_newindex, k) ~= nil) then
                            return entry(obj)
                        end
                        return entry
                    end
                    local idx_get = rawget(csobj_mt, 1)
                    if idx_get ~= nil then
                        return idx_get(obj, k)
                    end
                end
                debug.setmetatable(obj, csobj_mt)
                local ok, res = pcall(function() return obj[k] end)
                debug.setmetatable(obj, st)
                if not ok then
                    error(res, 2)
                end
                return res
            end
            st.__newindex = function(obj, k, v)
                if rawget(st, k) ~= nil then
                    rawset(st, k, v)
                    return
                end
                if type(orig_newindex) == 'function' then
                    orig_newindex(obj, k, v)
                    return
                end
                if type(orig_newindex) == 'table' then
                    if type(k) ~= 'string' then
                        local idx_set = rawget(csobj_mt, 2)
                        if idx_set ~= nil then
                            idx_set(obj, k, v)
                            return
                        end
                    end
                    local setter = rawget(orig_newindex, k)
                    if setter ~= nil then
                        setter(obj, v)
                        return
                    end
                    if type(orig_index) == 'table' and rawget(orig_index, k) == nil then
                        local idx_set = rawget(csobj_mt, 2)
                        if idx_set ~= nil then
                            idx_set(obj, k, v)
                            return
                        end
                    end
                end
                debug.setmetatable(obj, csobj_mt)
                local ok, err = pcall(function() obj[k] = v end)
                debug.setmetatable(obj, st)
                if not ok then
                    error(err, 2)
                end
            end
            debug.setmetatable(csobj, st)
            if getmetatable(csobj) ~= st then
                error('xlua.util.state: cannot attach per-instance state to an inline value-type struct', 2)
            end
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
