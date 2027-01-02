local env = {}

local _mock_inv = nil
local _mock_game = nil
local _hooked_scripts = {}
local _event_chains = {}

local has_bit, bit_lib = pcall(require, "bit")
if not has_bit then
    bit_lib = _G.bit
end

env.const = {
    NUM_EQUIP_SLOTS = 10,
    IMOD_ROTTEN = 41,
    ITEM_TYPE_HORSE = 1,
    ITEM_TYPE_GOODS = 11,
    ITP_MERCHANDISE = 0x00010000,
    ITP_FOOD = 0x00080000,
    ITP_CONSUMABLE = 0x02000000,
    WEEK_HOURS = 168,

    HORSE_CLASS_NONE = 0,
    HORSE_CLASS_PACK = 1,
    HORSE_CLASS_LIGHT = 2,
    HORSE_CLASS_WAR = 3,

    STATUS_COLOR_OVERWEIGHT = 0xFFB82018,
    STATUS_COLOR_WARNING = 0xFF9A4E08,
    STATUS_COLOR_BONUS = 0xFF1F6B28,
    STATUS_COLOR_DEFAULT = 0,

    HORSE_TIP_COLOR_PACK = 0xCC9944,
    HORSE_TIP_COLOR_MOUNT = 0x77CC77,

    QUEUE_COLOR_ETA = 0xFFE9C45D,
    QUEUE_COLOR_INELIGIBLE = 0xFFFF8278,

    WINDOW_MODE_VIEW = 0,
    WINDOW_MODE_LOOT = 1,
    WINDOW_MODE_TRADE = 2,
    WINDOW_MODE_CHEST = 3,
    WINDOW_MODE_EQUIP_OTHER = 4,

    FREELANCER_MIN_FOOD_UNITS = 50,
}

function env.set_mock(inv_tbl, game_tbl)
    _mock_inv = inv_tbl
    _mock_game = game_tbl
    _hooked_scripts = {}
    _event_chains = {}
end

function env.reset_mock()
    _mock_inv = nil
    _mock_game = nil
    _hooked_scripts = {}
    _event_chains = {}
end

function env.inv()
    return _mock_inv or _G.wse2_inv
end

function env.game()
    return _mock_game or _G.game
end

function env.int_div(a, b)
    if b == 0 then return 0 end
    local q = a / b
    if q >= 0 then
        return math.floor(q)
    else
        return math.ceil(q)
    end
end

function env.clamp(v, lo, hi)
    if lo ~= nil and v < lo then return lo end
    if hi ~= nil and v > hi then return hi end
    return v
end

function env.build_set(list)
    local s = {}
    if type(list) == "table" then
        for k, v in pairs(list) do
            if type(k) == "number" and v == true then
                s[k] = true
            elseif type(v) == "number" then
                s[v] = true
            end
        end
    end
    return s
end

function env.band(a, b)
    if bit_lib and bit_lib.band then
        return bit_lib.band(a, b)
    end
    local res, p = 0, 1
    while a > 0 and b > 0 do
        local ra, rb = a % 2, b % 2
        if ra == 1 and rb == 1 then res = res + p end
        a = (a - ra) / 2
        b = (b - rb) / 2
        p = p * 2
    end
    return res
end

function env.op(name, ...)
    local g = env.game()
    if not g or not g.op then return nil end
    local fn = g.op[name]
    if type(fn) ~= "function" then return nil end
    return fn(...)
end

function env.reg(idx, val)
    local g = env.game()
    if not g or not g.reg then return 0 end
    if val ~= nil then
        g.reg[idx] = val
        return val
    end
    return g.reg[idx] or 0
end

function env.sreg(idx, val)
    local g = env.game()
    if not g or not g.sreg then return "" end
    if val ~= nil then
        g.sreg[idx] = val
        return val
    end
    return g.sreg[idx] or ""
end

function env.gvar(name, val)
    local g = env.game()
    if not g or g.gvar == nil then
        if val ~= nil then return false end
        return nil
    end
    if val ~= nil then
        local ok = pcall(function()
            g.gvar[name] = val
        end)
        return ok
    end
    local ok, res = pcall(function()
        return g.gvar[name]
    end)
    if not ok then
        return nil
    end
    return res
end

function env.script_no(name)
    if type(name) == "number" then return name end
    if type(name) ~= "string" or name == "" then return nil end
    local g = env.game()
    if not g then return nil end
    local no = nil
    if type(g.getScriptNo) == "function" then
        no = g.getScriptNo(name)
    elseif g.script then
        no = g.script[name]
    end
    if type(no) == "number" and no >= 0 then
        return no
    end
    return nil
end

function env.call_script(name_or_no, ...)
    local no = env.script_no(name_or_no)
    if no == nil then return false end
    local ok = env.op("call_script", no, ...)
    return ok ~= false
end

function env.hook_script(name, fn)
    local g = env.game()
    if not g or type(g.hookScript) ~= "function" then return false end
    local no = env.script_no(name)
    if no == nil then return false end
    g.hookScript(no, fn)
    if fn ~= nil then
        _hooked_scripts[no] = name
    else
        _hooked_scripts[no] = nil
    end
    return true
end

function env.unhook_all()
    local g = env.game()
    if g and type(g.hookScript) == "function" then
        for no in pairs(_hooked_scripts) do
            g.hookScript(no, nil)
        end
    end
    _hooked_scripts = {}
end

function env.get_hooked_scripts()
    return _hooked_scripts
end

function env.chain_event(event_name, fn)
    local g = env.game()
    if not g or type(fn) ~= "function" then return false end
    local chain = _event_chains[event_name]
    if not chain then
        chain = { list = {} }
        _event_chains[event_name] = chain
    end
    for _, existing in ipairs(chain.list) do
        if existing == fn then
            return true
        end
    end
    local prev = rawget(g, event_name)
    chain.list[#chain.list + 1] = fn
    g[event_name] = function(...)
        if type(prev) == "function" then
            local ok, err = pcall(prev, ...)
            if not ok then
                env.log("event " .. tostring(event_name) .. " previous handler failed: " .. tostring(err))
            end
        end
        return fn(...)
    end
    return true
end

function env.get_num_items()
    local inv = env.inv()
    if inv and type(inv.getNumItems) == "function" then
        local n = inv.getNumItems()
        if type(n) == "number" and n >= 0 then return n end
    end
    local g = env.game()
    if g then
        local get_num = rawget(g, "getNumItems")
        if type(get_num) == "function" then
            local n = get_num()
            if type(n) == "number" and n >= 0 then return n end
        end
    end
    return 0
end

function env.get_current_hours()
    return env.op("store_current_hours") or 0
end

function env.has_item_property(item_id, flag)
    if item_id == nil or item_id < 0 then return false end
    local res = env.op("item_has_property", item_id, flag)
    return res == true or (type(res) == "number" and res ~= 0)
end

function env.item_base_value(item_id)
    if item_id == nil or item_id < 0 then return 0 end
    local v = env.op("store_item_value", item_id)
    if v == nil or v == 0 then
        v = env.op("item_get_value", item_id)
    end
    return v or 0
end

function env.item_raw_value(item_id)
    if item_id == nil or item_id < 0 then return 0 end
    return env.op("item_get_value", item_id) or 0
end

function env.is_troop_hero(troop_no)
    local res = env.op("troop_is_hero", troop_no)
    return res == true or (type(res) == "number" and res ~= 0)
end

function env.is_troop_wounded(troop_no)
    local res = env.op("troop_is_wounded", troop_no)
    return res == true or (type(res) == "number" and res ~= 0)
end

function env.is_troop_mounted(troop_no)
    local res = env.op("troop_is_mounted", troop_no)
    return res == true or (type(res) == "number" and res ~= 0)
end

function env.log(msg)
    local fn = _G._print or _G.print
    if type(fn) == "function" then
        fn("[wse2_inv] " .. tostring(msg))
    end
end

return env
