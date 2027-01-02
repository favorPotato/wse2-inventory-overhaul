local env = require("wse2_inv.env")

local text = {}

local CORE_CSV_DIR = "lua/wse2_inv/lang"
local CORE_CSV_FILE = "core.csv"

function text.load_core()
    local inv = env.inv()
    if inv and type(inv.loadLocaleCsv) == "function" then
        return inv.loadLocaleCsv(CORE_CSV_DIR, CORE_CSV_FILE)
    end
    return false
end

function text.load_mod_csv(dir_rel, filename)
    local inv = env.inv()
    if inv and type(inv.loadLocaleCsv) == "function" and dir_rel and filename then
        return inv.loadLocaleCsv(dir_rel, filename)
    end
    return false
end

function text.get(key, fallback)
    local inv = env.inv()
    local fb = fallback ~= nil and fallback or key
    if inv and type(inv.loc) == "function" then
        local v = inv.loc(key, fb)
        if type(v) == "string" and v ~= "" then
            return v
        end
    end
    return fb
end

function text.fmt(key, vars, fallback)
    local tmpl = text.get(key, fallback)
    if type(vars) ~= "table" then
        return tmpl
    end
    return (tmpl:gsub("{([%w_]+)}", function(name)
        local v = vars[name]
        if v == nil then return "{" .. name .. "}" end
        return tostring(v)
    end))
end

local function decode_utf8(s)
    local cps = {}
    local i, n = 1, #s
    while i <= n do
        local b1 = s:byte(i)
        if b1 < 0x80 then
            cps[#cps + 1] = b1
            i = i + 1
        elseif b1 >= 0xC0 and b1 < 0xE0 and i + 1 <= n then
            local b2 = s:byte(i + 1)
            cps[#cps + 1] = (b1 - 0xC0) * 64 + (b2 - 0x80)
            i = i + 2
        elseif b1 >= 0xE0 and b1 < 0xF0 and i + 2 <= n then
            local b2, b3 = s:byte(i + 1), s:byte(i + 2)
            cps[#cps + 1] = (b1 - 0xE0) * 4096 + (b2 - 0x80) * 64 + (b3 - 0x80)
            i = i + 3
        elseif b1 >= 0xF0 and i + 3 <= n then
            local b2, b3, b4 = s:byte(i + 1), s:byte(i + 2), s:byte(i + 3)
            cps[#cps + 1] = (b1 - 0xF0) * 262144 + (b2 - 0x80) * 4096 + (b3 - 0x80) * 64 + (b4 - 0x80)
            i = i + 4
        else
            return nil, "invalid utf8 at byte " .. tostring(i)
        end
    end
    return cps
end

local function is_han(cp)
    return (cp >= 0x4E00 and cp <= 0x9FFF)
        or (cp >= 0x3400 and cp <= 0x4DBF)
        or (cp >= 0xF900 and cp <= 0xFAFF)
end

local FORBIDDEN_CPS = {
    [0x2192] = "arrow right",
    [0x2191] = "arrow up",
    [0x2193] = "arrow down",
    [0x2014] = "em dash",
    [0xFF0C] = "fullwidth comma",
    [0x3002] = "ideographic period",
    [0xFF1A] = "fullwidth colon",
    [0xFF1B] = "fullwidth semicolon",
    [0xFF01] = "fullwidth exclamation",
    [0xFF1F] = "fullwidth question",
    [0xFF08] = "fullwidth left paren",
    [0xFF09] = "fullwidth right paren",
    [0x201C] = "smart left double quote",
    [0x201D] = "smart right double quote",
    [0x2018] = "smart left single quote",
    [0x2019] = "smart right single quote",
    [0x3001] = "ideographic comma",
    [0x3010] = "left black lenticular bracket",
    [0x3011] = "right black lenticular bracket",
}

local PUNCT_NO_DOUBLE = {
    [string.byte(":")] = true,
    [string.byte(",")] = true,
    [string.byte(".")] = true,
    [string.byte(";")] = true,
    [string.byte("!")] = true,
    [string.byte("?")] = true,
    [string.byte(")")] = true,
    [string.byte("]")] = true,
}

local OPEN_BRACKET = {
    [string.byte("(")] = true,
    [string.byte("[")] = true,
}

local TRAIL_PUNCT = {
    [string.byte(":")] = true,
    [string.byte(",")] = true,
    [string.byte(".")] = true,
    [string.byte(";")] = true,
    [string.byte("!")] = true,
    [string.byte("?")] = true,
    [string.byte(")")] = true,
    [string.byte("]")] = true,
}

local function validate_cns_line(line)
    local cps, err = decode_utf8(line)
    if not cps then return false, err end
    local n = #cps
    if n == 0 then return true end

    for idx, cp in ipairs(cps) do
        if FORBIDDEN_CPS[cp] then
            return false, string.format("forbidden char U+%04X (%s) at index %d", cp, FORBIDDEN_CPS[cp], idx)
        end
    end

    if n >= 2 and cps[n] == 0x20 and TRAIL_PUNCT[cps[n - 1]] then
        return false, "trailing space after punctuation"
    end

    local i = 1
    while i <= n do
        local cp = cps[i]
        if is_han(cp) then
            local spaces = 0
            local j = i + 1
            while j <= n and cps[j] == 0x20 do
                spaces = spaces + 1
                j = j + 1
            end
            if j > n then
                if spaces ~= 1 then
                    return false, string.format("trailing han char must be followed by 1 space (got %d)", spaces)
                end
            else
                local nxt = cps[j]
                if is_han(nxt) then
                    if spaces ~= 1 then
                        return false, string.format("han followed by han must have 1 space (got %d) at %d", spaces, i)
                    end
                elseif nxt < 0x80 then
                    local expected = PUNCT_NO_DOUBLE[nxt] and 1 or 2
                    if spaces ~= expected then
                        return false, string.format("han followed by ASCII '%s' must have %d spaces (got %d) at %d", string.char(nxt), expected, spaces, i)
                    end
                end
            end
            i = j
        elseif cp < 0x80 and cp ~= 0x20 then
            local spaces = 0
            local j = i + 1
            while j <= n and cps[j] == 0x20 do
                spaces = spaces + 1
                j = j + 1
            end
            if j <= n and is_han(cps[j]) then
                if OPEN_BRACKET[cp] then
                    if spaces ~= 0 then
                        return false, string.format("opening bracket '%s' before han must have 0 spaces (got %d) at %d", string.char(cp), spaces, i)
                    end
                elseif cp == string.byte("}") then
                    if spaces > 1 then
                        return false, string.format("placeholder '}' before han must have 0 or 1 space (got %d) at %d", spaces, i)
                    end
                elseif spaces ~= 1 then
                    return false, string.format("ASCII '%s' before han must have 1 space (got %d) at %d", string.char(cp), spaces, i)
                end
            end
            i = j
        else
            i = i + 1
        end
    end
    return true
end

function text.validate_cns_spacing(str)
    if type(str) ~= "string" then
        return false, "value must be string"
    end
    local normalized = str:gsub("\\n", "\n"):gsub("%^", "\n")
    local line_no = 1
    local start_idx = 1
    while true do
        local nl = normalized:find("\n", start_idx, true)
        local line = nl and normalized:sub(start_idx, nl - 1) or normalized:sub(start_idx)
        local ok, err = validate_cns_line(line)
        if not ok then
            return false, string.format("line %d: %s", line_no, err)
        end
        if not nl then break end
        start_idx = nl + 1
        line_no = line_no + 1
    end
    return true
end

function text.extract_placeholders(str)
    local seen = {}
    local out = {}
    if type(str) ~= "string" then return out end
    for name in str:gmatch("{([%w_]+)}") do
        if not seen[name] then
            seen[name] = true
            out[#out + 1] = name
        end
    end
    table.sort(out)
    return out
end

return text
