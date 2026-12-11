-- ZLua migration adaptor (shared by xLua / toLua / SLua).
-- Spec: docs/spec/12-MIGRATION-ADAPTORS.md
--
-- export_types shape:
--   {
--     top_namespace = "CS",  -- optional; nil/"" → _G
--     types = {
--       ["Asm"] = {
--         { full_name = "Ns.Type" },  -- omit export_name when same as full_name
--         { full_name = "Ns.Outer+Inner", export_name = "Ns.Outer.Inner" },
--       },
--     },
--   }
-- export_name defaults to full_name when omitted.
-- export_name without '.' → eager rawset on root.
-- export_name with '.' → namespace tables + lazy __index.

local M = {}

local pending = setmetatable({}, { __mode = "k" })
local resolved_owners = setmetatable({}, { __mode = "k" })
local chained_ns = setmetatable({}, { __mode = "k" })

local function resolve_type(assembly_name, type_full_name)
    local asm = CSharp[assembly_name]
    if asm == nil then
        error(string.format(
            "zlua adaptor: assembly not found: %s (type %s)",
            tostring(assembly_name), tostring(type_full_name)))
    end
    local t = asm[type_full_name]
    if t == nil then
        error(string.format(
            "zlua adaptor: type not found: CSharp[%q][%q]",
            assembly_name, type_full_name))
    end
    return t
end

local function path_segments(export_name)
    local parts = {}
    for part in (export_name or ""):gmatch("[^.]+") do
        parts[#parts + 1] = part
    end
    return parts
end

local function is_nested_child_of(parent_full, child_full)
    if type(parent_full) ~= "string" or type(child_full) ~= "string" then
        return false
    end
    local prefix = parent_full .. "+"
    return child_full:sub(1, #prefix) == prefix
end

local function is_ns_table(t)
    return type(t) == "table" and __zlua_xlua_is_ns_table and __zlua_xlua_is_ns_table(t)
end

local function is_placeholder(t)
    return type(t) == "table" and __zlua_xlua_is_ns_placeholder and __zlua_xlua_is_ns_placeholder(t)
end

local function is_cached_child(parent, key, value)
    if type(key) ~= "string" or not is_placeholder(value) then
        return false
    end
    if not is_ns_table(parent) then
        return false
    end
    local parent_name = rawget(parent, ".fqn")
    return (parent_name == nil or type(parent_name) == "string")
        and rawget(value, ".fqn") == (parent_name and (parent_name .. "." .. key) or key)
end

local function all_descendants_nested_under(ns_table, assembly_name, parent_full, visiting)
    visiting = visiting or {}
    if visiting[ns_table] then
        return false
    end
    visiting[ns_table] = true
    local map = pending[ns_table]
    if map ~= nil then
        for _, info in pairs(map) do
            if info.asm ~= assembly_name or not is_nested_child_of(parent_full, info.full) then
                return false
            end
            if info.nested ~= nil and not all_descendants_nested_under(info.nested, assembly_name, info.full, visiting) then
                return false
            end
        end
    end
    local owners = resolved_owners[ns_table]
    for k, v in next, ns_table do
        local owner = owners and owners[k]
        if owner ~= nil then
            if owner.asm ~= assembly_name or not is_nested_child_of(parent_full, owner.full)
                or not rawequal(v, resolve_type(owner.asm, owner.full)) then
                return false
            end
        elseif pending[v] ~= nil or is_cached_child(ns_table, k, v) then
            if not all_descendants_nested_under(v, assembly_name, parent_full, visiting) then
                return false
            end
        elseif k ~= ".fqn" or not is_placeholder(ns_table) then
            return false
        end
    end
    visiting[ns_table] = nil
    return true
end

-- Native type tables expose static members through __index. A successful
-- read of nil is still an occupied CLR property. Only a member miss is free.
local function existing_member(parent, key)
    local value = rawget(parent, key)
    if value ~= nil or rawget(parent, "__klass") == nil then
        return value
    end
    local ok, result = pcall(function() return parent[key] end)
    if ok and result ~= nil then
        return result
    end
    if not ok and type(result) == "string" then
        local name = rawget(parent, "__fullname")
        local missing = "zlua: member not found: " .. tostring(name) .. "." .. key
        if result:sub(-#missing) == missing then
            return nil
        end
    end
    error(string.format("zlua adaptor: path conflict at static member %s", tostring(key)))
end

local materialize_type

local function attach_nested_children(target_type_table, ns_table)
    local children = {}
    local function stage(key, value, owner)
        local existing = existing_member(target_type_table, key)
        if existing ~= nil and not rawequal(existing, value) then
            error(string.format("zlua adaptor: path conflict at nested member %s", tostring(key)))
        end
        children[key] = { value = value, owner = owner }
    end

    local child_owners = resolved_owners[ns_table]
    for k, v in next, ns_table do
        local owner = child_owners and child_owners[k]
        if owner ~= nil or pending[v] ~= nil then
            stage(k, v, owner)
        end
    end

    local map = pending[ns_table]
    if map ~= nil then
        for k, info in pairs(map) do
            stage(k, materialize_type(info), { asm = info.asm, full = info.full })
        end
    end

    if next(children) ~= nil then
        local owners = resolved_owners[target_type_table] or {}
        resolved_owners[target_type_table] = owners
        for k, child in pairs(children) do
            rawset(target_type_table, k, child.value)
            owners[k] = child.owner
        end
    end
end

materialize_type = function(info)
    local type_table = resolve_type(info.asm, info.full)
    if info.nested ~= nil then
        attach_nested_children(type_table, info.nested)
        info.nested = nil
    end
    return type_table
end

local ns_mt = {
    __index = function(t, key)
        local map = pending[t]
        local info = map and map[key]
        if info == nil then
            return nil
        end
        local type_table = materialize_type(info)
        map[key] = nil
        local owners = resolved_owners[t]
        if owners == nil then
            owners = {}
            resolved_owners[t] = owners
        end
        owners[key] = { asm = info.asm, full = info.full }
        rawset(t, key, type_table)
        return type_table
    end,
}

local function new_ns_table()
    local t = {}
    pending[t] = {}
    setmetatable(t, ns_mt)
    return t
end

local function is_resolved_type_table(t)
    if type(t) ~= "table" then
        return false
    end
    if is_ns_table(t) then
        return false
    end
    if rawget(t, "__fullname") ~= nil or rawget(t, "__klass") ~= nil then
        return true
    end
    local mt = getmetatable(t)
    -- A resolved ZLua (or user-mocked) type table has a non-ns_mt metatable and is not an xluacompat namespace proxy.
    return mt ~= nil and mt ~= ns_mt and rawget(t, ".fqn") == nil and chained_ns[t] == nil
end

local function attach_pending_to_ns(t)
    local existing_map = pending[t]
    if existing_map ~= nil then
        return existing_map
    end
    local map = {}
    pending[t] = map
    local old_mt = getmetatable(t)
    if old_mt == nil then
        setmetatable(t, ns_mt)
    elseif old_mt ~= ns_mt then
        -- Preserve all existing metamethods (e.g. xluacompat.lua cs_ns_mt __index/__call/__newindex)
        -- while resolving adaptor-registered pending keys first.
        local prev_idx = old_mt.__index
        local wrapped_mt = {}
        for k, v in pairs(old_mt) do
            wrapped_mt[k] = v
        end
        wrapped_mt.__index = function(tbl, key)
            local pmap = pending[tbl]
            local info = pmap and pmap[key]
            if info ~= nil then
                local type_table = materialize_type(info)
                pmap[key] = nil
                local owners = resolved_owners[tbl]
                if owners == nil then
                    owners = {}
                    resolved_owners[tbl] = owners
                end
                owners[key] = { asm = info.asm, full = info.full }
                rawset(tbl, key, type_table)
                return type_table
            end
            if type(prev_idx) == "function" then
                return prev_idx(tbl, key)
            elseif type(prev_idx) == "table" then
                return prev_idx[key]
            end
            return nil
        end
        chained_ns[t] = true
        setmetatable(t, wrapped_mt)
    end
    return map
end

local function ensure_ns_table(parent, name, leaf_full_name)
    local cur = existing_member(parent, name)
    if cur == nil then
        local parent_pending = pending[parent]
        local pinfo = parent_pending and parent_pending[name]
        if pinfo ~= nil then
            if is_nested_child_of(pinfo.full, leaf_full_name) then
                if pinfo.nested == nil then
                    pinfo.nested = new_ns_table()
                end
                return pinfo.nested
            end
            error(string.format(
                "zlua adaptor: path conflict at %s (type leaf vs namespace)",
                tostring(name)))
        end
        -- When parent has a dynamic metatable (e.g. xluacompat.lua CS root or nested cs_ns_mt),
        -- probe it first so we reuse existing namespace proxies (preserving CS.UnityEngine.Transform)
        -- and existing C# type tables (preserving CS.System.Environment.NewLine) instead of shadowing them.
        local parent_mt = getmetatable(parent)
        if parent_mt ~= nil and parent_mt ~= ns_mt and rawget(parent, "__klass") == nil then
            local ok_probe, probed = pcall(function() return parent[name] end)
            if ok_probe and probed ~= nil then
                cur = probed
            end
        end
        if cur == nil then
            cur = new_ns_table()
            rawset(parent, name, cur)
            return cur
        end
    end
    if type(cur) ~= "table" then
        error(string.format(
            "zlua adaptor: path conflict at %s (expected namespace table)",
            tostring(name)))
    end
    local parent_owners = resolved_owners[parent]
    local owner = parent_owners and parent_owners[name]
    if owner ~= nil then
        if rawequal(cur, resolve_type(owner.asm, owner.full)) and is_nested_child_of(owner.full, leaf_full_name) then
            return cur
        end
        error(string.format(
            "zlua adaptor: path conflict at %s (resolved type %s/%s vs namespace)",
            tostring(name), owner.asm, owner.full))
    end
    if is_resolved_type_table(cur) then
        -- Never replace an existing C# type table's metatable.
        return cur
    end
    attach_pending_to_ns(cur)
    return cur
end

local function same_owner(a, assembly_name, type_full_name)
    return a ~= nil and a.asm == assembly_name and a.full == type_full_name
end

local function already_mounted(parent, leaf, existing, assembly_name, type_full_name)
    local owners = resolved_owners[parent]
    local owner = owners and owners[leaf]
    if owner == nil then
        return false
    end
    if same_owner(owner, assembly_name, type_full_name)
        and rawequal(existing, resolve_type(assembly_name, type_full_name)) then
        return true
    end
    error(string.format("zlua adaptor: path conflict at %s (resolved alias for %s/%s)",
        tostring(leaf), owner.asm, owner.full))
end

local function register_pending(ns_table, leaf, assembly_name, type_full_name)
    local existing = existing_member(ns_table, leaf)
    if already_mounted(ns_table, leaf, existing, assembly_name, type_full_name) then
        return
    end
    if existing ~= nil then
        if pending[existing] ~= nil or is_cached_child(ns_table, leaf, existing) then
            if all_descendants_nested_under(existing, assembly_name, type_full_name) then
                if is_resolved_type_table(ns_table) then
                    local type_table = resolve_type(assembly_name, type_full_name)
                    attach_nested_children(type_table, existing)
                    local owners = resolved_owners[ns_table]
                    if owners == nil then
                        owners = {}
                        resolved_owners[ns_table] = owners
                    end
                    owners[leaf] = { asm = assembly_name, full = type_full_name }
                    rawset(ns_table, leaf, type_table)
                    return
                end
                rawset(ns_table, leaf, nil)
                local map = attach_pending_to_ns(ns_table)
                map[leaf] = { asm = assembly_name, full = type_full_name, nested = existing }
                return
            end
            error(string.format(
                "zlua adaptor: path conflict at %s (namespace vs type %s/%s)",
                tostring(leaf), assembly_name, type_full_name))
        end
        -- Existing value with no recorded adaptor owner: only accept if it is already the exact target type table.
        local type_table = resolve_type(assembly_name, type_full_name)
        if not rawequal(existing, type_table) then
            error(string.format(
                "zlua adaptor: path conflict at %s (existing value vs %s/%s)",
                tostring(leaf), assembly_name, type_full_name))
        end
        local owners = resolved_owners[ns_table]
        if owners == nil then
            owners = {}
            resolved_owners[ns_table] = owners
        end
        owners[leaf] = { asm = assembly_name, full = type_full_name }
        return
    end

    if is_resolved_type_table(ns_table) then
        -- Parent is already an active ZLua type table: resolve and mount nested type eagerly
        -- without touching parent's metatable.
        local type_table = resolve_type(assembly_name, type_full_name)
        local owners = resolved_owners[ns_table]
        if owners == nil then
            owners = {}
            resolved_owners[ns_table] = owners
        end
        owners[leaf] = { asm = assembly_name, full = type_full_name }
        rawset(ns_table, leaf, type_table)
        return
    end

    local map = attach_pending_to_ns(ns_table)

    local prev = map[leaf]
    if prev ~= nil then
        if not same_owner(prev, assembly_name, type_full_name) then
            error(string.format(
                "zlua adaptor: path conflict at %s: %s/%s vs %s/%s",
                tostring(leaf), prev.asm, prev.full, assembly_name, type_full_name))
        end
        return
    end

    map[leaf] = { asm = assembly_name, full = type_full_name }
end

local function mount_entry(root, assembly_name, full_name, export_name)
    local parts = path_segments(export_name)
    if #parts == 0 then
        error(string.format(
            "zlua adaptor: empty export_name for %s / %s",
            assembly_name, tostring(full_name)))
    end

    if #parts == 1 then
        local leaf = parts[1]
        local existing = existing_member(root, leaf)
        if already_mounted(root, leaf, existing, assembly_name, full_name) then
            return
        end
        local type_table = resolve_type(assembly_name, full_name)
        if existing ~= nil and not rawequal(existing, type_table) then
            if (pending[existing] ~= nil or is_cached_child(root, leaf, existing))
                and all_descendants_nested_under(existing, assembly_name, full_name) then
                attach_nested_children(type_table, existing)
            else
                error(string.format(
                    "zlua adaptor: path conflict at %s (assembly %s, type %s)",
                    leaf, assembly_name, full_name))
            end
        end
        local owners = resolved_owners[root]
        if owners == nil then
            owners = {}
            resolved_owners[root] = owners
        end
        owners[leaf] = { asm = assembly_name, full = full_name }
        rawset(root, leaf, type_table)
        return
    end

    local parent = root
    for i = 1, #parts - 1 do
        parent = ensure_ns_table(parent, parts[i], full_name)
    end
    register_pending(parent, parts[#parts], assembly_name, full_name)
end

local function ensure_root(top_namespace)
    if top_namespace == nil or top_namespace == "" then
        return _G
    end
    if type(top_namespace) ~= "string" then
        error("zlua adaptor: top_namespace must be a string or nil")
    end
    if top_namespace:find(".", 1, true) then
        error("zlua adaptor: top_namespace must be a single segment (got "
            .. top_namespace .. ")")
    end

    local root = rawget(_G, top_namespace)
    if root == nil then
        root = {}
        rawset(_G, top_namespace, root)
        return root
    end
    if type(root) ~= "table" then
        error(string.format(
            "zlua adaptor: global %q exists but is not a table",
            top_namespace))
    end
    return root
end

--- @param export_types table
function M.init(export_types)
    if type(export_types) ~= "table" then
        error("zlua adaptor: export_types must be a table")
    end

    local types = export_types.types
    if type(types) ~= "table" then
        error("zlua adaptor: export_types.types must be a table")
    end

    local root = ensure_root(export_types.top_namespace)

    for assembly_name, entries in pairs(types) do
        if type(entries) ~= "table" then
            error(string.format(
                "zlua adaptor: types[%q] must be an array",
                tostring(assembly_name)))
        end
        for i = 1, #entries do
            local entry = entries[i]
            if type(entry) ~= "table" then
                error(string.format(
                    "zlua adaptor: types[%s][%d] must be a table",
                    tostring(assembly_name), i))
            end
            local full_name = entry.full_name
            if type(full_name) ~= "string" or full_name == "" then
                error(string.format(
                    "zlua adaptor: invalid full_name in types[%s][%d]",
                    tostring(assembly_name), i))
            end
            local export_name = entry.export_name
            if export_name == nil then
                export_name = full_name
            elseif type(export_name) ~= "string" or export_name == "" then
                error(string.format(
                    "zlua adaptor: invalid export_name in types[%s][%d]",
                    tostring(assembly_name), i))
            end
            mount_entry(root, assembly_name, full_name, export_name)
        end
    end
end

return M
