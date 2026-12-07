-- Runs inside REAPER for tests/e2e/reaper.mjs: watches a folder for numbered Lua commands
-- (cmd-1.lua, cmd-2.lua, ...), runs each, and writes its result as JSON (res-1.json, ...).
-- The folder is the one this script runs from: reaper.mjs copies it into each run's folder.
local folder = debug.getinfo(1, "S").source:match("^@(.*)[/\\]") or "."
local next_command = 1

local function json(v)
  local t = type(v)
  if t == "nil" then return "null" end
  if t == "boolean" then return tostring(v) end
  if t == "number" then
    if v ~= v or v == math.huge or v == -math.huge then return "null" end
    return string.format("%.17g", v)
  end
  if t == "string" then
    return '"' .. v:gsub('[%c"\\]', function(c)
      local map = { ['"'] = '\\"', ['\\'] = '\\\\', ['\n'] = '\\n', ['\r'] = '\\r', ['\t'] = '\\t' }
      return map[c] or string.format("\\u%04x", c:byte())
    end) .. '"'
  end
  if t == "table" then
    if #v > 0 or next(v) == nil then
      local items = {}
      for i = 1, #v do items[i] = json(v[i]) end
      return "[" .. table.concat(items, ",") .. "]"
    end
    local items = {}
    for k, x in pairs(v) do items[#items + 1] = json(tostring(k)) .. ":" .. json(x) end
    return "{" .. table.concat(items, ",") .. "}"
  end
  return json(tostring(v))
end

local function write(name, text)
  local temp = folder .. "/" .. name .. ".part"
  local f = assert(io.open(temp, "wb"))
  f:write(text)
  f:close()
  os.remove(folder .. "/" .. name)
  os.rename(temp, folder .. "/" .. name)
end

local function tick()
  local path = folder .. "/cmd-" .. next_command .. ".lua"
  local f = io.open(path, "rb")
  if f then
    local code = f:read("a")
    f:close()
    local n = next_command
    next_command = n + 1
    local fn, problem = load(code, "cmd-" .. n)
    local ok, result
    if fn then ok, result = pcall(fn) else ok, result = false, problem end
    -- A command may ask to run something after its answer is written (quitting REAPER).
    local after
    if ok and type(result) == "table" and type(result.__after) == "function" then
      after = result.__after
      result.__after = nil
    end
    write("res-" .. n .. ".json", json(ok and { ok = true, result = result } or { ok = false, error = tostring(result) }))
    if after then after() return end
  end
  reaper.defer(tick)
end

write("ready.json", json({ version = reaper.GetAppVersion(), resource = reaper.GetResourcePath() }))
tick()
