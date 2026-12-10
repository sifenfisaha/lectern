-- Cases for the differential test of table.insert, table.remove, table.move, table.concat and
-- table.sort (libraryFunctionsMatchStockLua in tst_host.cpp). The test loads this file as the
-- plugin "diff", which gets Lectern's guarded table functions, and again in a stock Lua state under
-- the same chunk name. Each run of the command "run" calls the next cases under pcall and
-- notifies one line per case: the arguments, the results, the arguments afterwards, and every
-- metamethod call in order. The last run notifies "done". Both states must notify the same lines.
--
-- table.sort's order is defined for a strict order without ties. Lua picks pivots at random only
-- after a lopsided partition of more than 128 elements, so smaller arrays sort the same way every
-- time, ties and invalid order functions included, and larger arrays here hold distinct values.

local cases = {}
local log = {}
local stores = setmetatable({}, { __mode = "k" }) -- proxy to the table behind it

local function case(name, make)
  cases[rawlen(cases) + 1] = { name = name, make = make }
end

local function note(text)
  log[rawlen(log) + 1] = text
end

-- Results are written in printable ASCII, so they pass through QString unchanged.
local escaped = {}
for byte = 0, 255 do
  if byte >= 32 and byte < 127 and byte ~= 92 then
    escaped[byte] = string.char(byte)
  else
    escaped[byte] = string.format("\\%03d", byte)
  end
end

local show

-- Keys in a fixed order: integers ascending, then strings ascending. Few keys are sorted by
-- insertion; many integer keys are read as one range.
local function sortedKeys(t)
  local integers, strings, count, low, high = {}, {}, 0, math.huge, -math.huge
  for key in next, t do
    if math.type(key) == "integer" then
      count = count + 1
      integers[count] = key
      if key < low then low = key end
      if key > high then high = key end
    else
      strings[rawlen(strings) + 1] = key
    end
  end
  if count > 64 then
    integers = {}
    for key = low, high do
      if rawget(t, key) ~= nil then integers[rawlen(integers) + 1] = key end
    end
  else
    for i = 2, count do
      local key, j = integers[i], i - 1
      while j >= 1 and integers[j] > key do integers[j + 1] = integers[j] j = j - 1 end
      integers[j + 1] = key
    end
  end
  for i = 2, rawlen(strings) do
    local key, j = strings[i], i - 1
    while j >= 1 and strings[j] > key do strings[j + 1] = strings[j] j = j - 1 end
    strings[j + 1] = key
  end
  for i = 1, rawlen(strings) do integers[rawlen(integers) + 1] = strings[i] end
  return integers
end

-- Long arrays print as their length and a hash of their contents.
local function showTable(t)
  local keys = sortedKeys(t)
  if rawlen(keys) > 100 then
    local hash = 0
    for i = 1, rawlen(keys) do
      local text = show(keys[i]) .. "=" .. show(rawget(t, keys[i]))
      for j = 1, rawlen(text) do hash = (hash * 31 + string.byte(text, j)) % 4294967291 end
    end
    return "{" .. rawlen(keys) .. " entries, hash " .. hash .. "}"
  end
  local parts = {}
  for i = 1, rawlen(keys) do
    parts[i] = show(keys[i]) .. "=" .. show(rawget(t, keys[i]))
  end
  return "{" .. table.concat(parts, " ") .. "}"
end

show = function(value)
  local kind = type(value)
  if kind == "string" then
    local bytes = { string.byte(value, 1, -1) }
    for i = 1, rawlen(bytes) do
      bytes[i] = escaped[bytes[i]]
    end
    return '"' .. table.concat(bytes) .. '"'
  elseif kind == "number" then
    return math.type(value) .. " " .. string.format("%q", value)
  elseif kind == "table" then
    if stores[value] then return "proxy" .. showTable(stores[value]) end
    if rawget(value, "name") then return "<" .. rawget(value, "name") .. ">" end
    return showTable(value)
  elseif kind == "nil" or kind == "boolean" then
    return tostring(value)
  end
  return kind
end

local function showAll(values)
  local parts = {}
  for i = 1, values.n do parts[i] = show(values[i]) end
  return table.concat(parts, ", ")
end

local function runCase(index)
  local c = cases[index]
  log = {}
  local args = c.make()
  local before = showAll(args)
  log = {}
  local results = table.pack(pcall(table[c.name], table.unpack(args, 1, args.n)))
  local outcome
  if results[1] then
    outcome = "-> " .. showAll(table.pack(table.unpack(results, 2, results.n)))
  else
    outcome = "error " .. show(results[2])
  end
  return index .. " " .. c.name .. "(" .. before .. ") " .. outcome .. " | after " .. showAll(args)
    .. " | log " .. table.concat(log, " ")
end

-- A table whose reads, writes and length go through metamethods that log each call.
local function proxy(values, length)
  local store = {}
  for i = 1, rawlen(values) do store[i] = values[i] end
  local p = setmetatable({}, {
    __index = function(_, key) note("r" .. show(key)) return store[key] end,
    __newindex = function(_, key, value) note("w" .. show(key) .. "=" .. show(value)) store[key] = value end,
    __len = function() note("#") return length or rawlen(store) end,
  })
  stores[p] = store
  return p
end

local Item = { __lt = function(a, b) note("<") return a.key < b.key end }
local function item(key, name)
  return setmetatable({ key = key, name = name }, Item)
end

local function copy(values)
  local t = {}
  for i = 1, rawlen(values) do t[i] = values[i] end
  return t
end

local function args(...)
  return table.pack(...)
end

local descending = function(a, b) return a > b end
local byKey = function(a, b) return a.key < b.key end
local noThrees = function(a, b) if a == 3 or b == 3 then error("no threes") end return a < b end
local alwaysTrue = function() return true end
local truthy = function(a, b) return a < b and 1 or nil end

-- table.insert.
case("insert", function() return args({ 1, 2, 3 }, 4) end)
case("insert", function() return args({ 1, 2, 3 }, 1, 0) end)
case("insert", function() return args({ 1, 2, 3 }, 2, 9) end)
case("insert", function() return args({ 1, 2, 3 }, 4, 9) end)
case("insert", function() return args({ 1, 2, 3 }, 5, 9) end)
case("insert", function() return args({ 1, 2, 3 }, 0, 9) end)
case("insert", function() return args({ 1, 2, 3 }, -1, 9) end)
case("insert", function() return args({}, 1, 9) end)
case("insert", function() return args({}, 9) end)
case("insert", function() return args({ 1, 2, 3 }, "2", 9) end)
case("insert", function() return args({ 1, 2, 3 }, 1.5, 9) end)
case("insert", function() return args({ 1, 2, 3 }, 2.0, 9) end)
case("insert", function() return args({ 1, 2, 3 }) end)
case("insert", function() return args({ 1, 2, 3 }, 1, 2, 3) end)
case("insert", function() return args({ 1, 2, 3 }, nil) end)
case("insert", function() return args(nil, 1) end)
case("insert", function() return args("abc", 1) end)
case("insert", function() return args(proxy({ 1, 2, 3 }), 1, 0) end)
case("insert", function() return args(proxy({ 1, 2, 3 }), 9) end)
case("insert", function() return args(proxy({ 1, 2 }, 5), 2, 0) end)
case("insert", function() return args(proxy({}, math.maxinteger), 1) end)

-- table.remove.
case("remove", function() return args({ 1, 2, 3 }) end)
case("remove", function() return args({ 1, 2, 3 }, 1) end)
case("remove", function() return args({ 1, 2, 3 }, 2) end)
case("remove", function() return args({ 1, 2, 3 }, 3) end)
case("remove", function() return args({ 1, 2, 3 }, 4) end)
case("remove", function() return args({ 1, 2, 3 }, 5) end)
case("remove", function() return args({ 1, 2, 3 }, 0) end)
case("remove", function() return args({ 1, 2, 3 }, -1) end)
case("remove", function() return args({}) end)
case("remove", function() return args({}, 0) end)
case("remove", function() return args({}, 1) end)
case("remove", function() return args({}, 2) end)
case("remove", function() return args({ [0] = "zero" }, 0) end)
case("remove", function() return args({ 1, 2, 3 }, "1") end)
case("remove", function() return args({ 1, 2, 3 }, 1.5) end)
case("remove", function() return args(nil) end)
case("remove", function() return args(proxy({ 1, 2, 3 }), 1) end)
case("remove", function() return args(proxy({ 1, 2, 3 })) end)
case("remove", function() return args(proxy({ 1, 2 }, 4), 2) end)

-- table.move.
case("move", function() return args({ 1, 2, 3, 4, 5 }, 1, 3, 3) end)
case("move", function() return args({ 1, 2, 3, 4, 5 }, 2, 5, 1) end)
case("move", function() return args({ 1, 2, 3, 4, 5 }, 1, 5, 2) end)
case("move", function() return args({ 1, 2, 3, 4, 5 }, 1, 5, 1) end)
case("move", function() return args({ 1, 2, 3 }, 1, 3, 1, {}) end)
case("move", function() return args({ 1, 2, 3 }, 1, 3, 3, { "a", "b", "c", "d" }) end)
case("move", function() return args({ 1, 2, 3 }, 3, 1, 1, {}) end)
case("move", function() return args({ 1, 2, 3 }, 0, 2, 1, {}) end)
case("move", function() return args({ 1, 2, 3 }, -2, 1, 5) end)
case("move", function() return args({ 1, 2, 3 }, 1, 3, -1) end)
case("move", function() return args({}, math.mininteger, 0, 1) end)
case("move", function() return args({}, math.mininteger, math.mininteger + 2, 1) end)
case("move", function() return args({ [math.maxinteger] = "last" }, math.maxinteger - 1, math.maxinteger, 1) end)
case("move", function() return args({ 1, 2, 3 }, 1, 3, math.maxinteger) end)
case("move", function() return args({ 1, 2, 3 }, 1, 3, math.maxinteger - 2) end)
case("move", function() return args({ 1, 2, 3 }, 1, 3) end)
case("move", function() return args({ 1, 2, 3 }, "1", "2", "3") end)
case("move", function() return args({ 1, 2, 3 }, 1, 3, 1, 5) end)
case("move", function() return args(nil, 1, 3, 1) end)
case("move", function() local t = { 1, 2, 3, 4 } return args(t, 1, 3, 2, t) end)
case("move", function() return args(proxy({ 1, 2, 3, 4 }), 1, 3, 2) end)
case("move", function() return args(proxy({ 1, 2, 3, 4 }), 2, 4, 1) end)
case("move", function() return args(proxy({ 1, 2, 3 }), 1, 3, 2, proxy({})) end)

-- table.concat.
case("concat", function() return args({ "a", "b", "c" }) end)
case("concat", function() return args({ "a", "b", "c" }, ", ") end)
case("concat", function() return args({ "a", "b", "c" }, ", ", 2) end)
case("concat", function() return args({ "a", "b", "c" }, ", ", 2, 3) end)
case("concat", function() return args({ "a", "b", "c" }, ", ", 3, 2) end)
case("concat", function() return args({ "a", "b", "c" }, ", ", 2, 2) end)
case("concat", function() return args({ "a", "b", "c" }, nil, 2) end)
case("concat", function() return args({ "a", "b", "c" }, 7) end)
case("concat", function() return args({ 1, 2.5, -0.0, 1e100, math.mininteger, 2^63 }, " ") end)
case("concat", function() return args({}) end)
case("concat", function() return args({}, ",", 1, 0) end)
case("concat", function() return args({ "a", {}, "c" }) end)
case("concat", function() return args({ "a", true }) end)
case("concat", function() return args({ "a", "b" }, ",", 1, 3) end)
case("concat", function() return args({ "a", "b" }, ",", 0, 1) end)
case("concat", function() return args({ "a", "b" }, {}) end)
case("concat", function() return args({ "a", "b" }, ",", 1.5) end)
case("concat", function() return args("abc") end)
case("concat", function() return args(nil) end)
case("concat", function() return args({ "a\0b", "\200" }, "\0") end)
case("concat", function() return args(proxy({ "x", "y", "z" }), "-") end)
case("concat", function() return args(proxy({ "x", "y" }, 3)) end)

-- table.sort.
case("sort", function() return args({ 5, 3, 1, 4, 2 }) end)
case("sort", function() return args({ 5, 3, 1, 4, 2 }, descending) end)
case("sort", function() return args({ "pear", "apple", "fig", "Apple", "" }) end)
case("sort", function() return args({ 3, 1.5, -2, 2^53, math.mininteger, 0.0, -0.0 }) end)
case("sort", function() return args({}) end)
case("sort", function() return args({ 1 }) end)
case("sort", function() return args({ 2, 1 }) end)
case("sort", function() return args({ 3, 2, 1 }) end)
case("sort", function() return args({ 1, "a", 2 }) end)
case("sort", function() return args({ 3, nil, 1 }) end)
case("sort", function() return args({ 3, 0 / 0, 1, 2 }) end)
case("sort", function() return args({ 5, 3, 1, 4, 2 }, noThrees) end)
case("sort", function() return args({ 5, 4, 2, 1 }, noThrees) end)
case("sort", function() return args({ 5, 3, 1, 4, 2, 6, 8, 7 }, alwaysTrue) end)
case("sort", function() return args({ 5, 3, 1, 4, 2 }, truthy) end)
case("sort", function() return args({ 5, 3, 1, 4, 2 }, rawequal) end)
case("sort", function() return args({ 5, 3, 1, 4, 2 }, math.max) end)
case("sort", function() return args({ 5, 3, 1 }, 1) end)
case("sort", function() return args({ 5, 3, 1 }, false) end)
case("sort", function() return args(nil) end)
case("sort", function() return args({ item(3, "c"), item(1, "a"), item(2, "b") }) end)
case("sort", function() return args({ item(2, "b1"), item(1, "a1"), item(2, "b2"), item(1, "a2"), item(2, "b3") }, byKey) end)
case("sort", function() return args({ item(1, "a"), 1 }) end)
case("sort", function() return args(proxy({ 4, 1, 3, 2 })) end)
case("sort", function() return args(proxy({ 4, 1, 3 }, 5)) end)
case("sort", function() return args(proxy({}, 1 << 31)) end)

-- Generated cases on small arrays: every function, random arguments, some of them invalid.
math.randomseed(20261211)
local pool = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 3, 2.5, -1, 0 }
local strings = { "a", "b", "c", "10", "9", "", "B" }
local comparators = { false, descending, noThrees, alwaysTrue, truthy }

local function randomValues(length, from)
  local values = {}
  for i = 1, length do values[i] = from[math.random(rawlen(from))] end
  return values
end

for _ = 1, 700 do
  local length = math.random(0, 8)
  local values = randomValues(length, pool)
  local position = math.random(-1, length + 2)
  local first, last, target = math.random(-1, length + 2), math.random(-1, length + 2), math.random(-1, length + 3)
  local useProxy = math.random(1, 6) == 1
  local function subject() return useProxy and proxy(values) or copy(values) end
  case("insert", function() return args(subject(), position, 0) end)
  case("remove", function() return args(subject(), position) end)
  if math.random(1, 2) == 1 then
    case("move", function() return args(subject(), first, last, target) end)
  else
    case("move", function() return args(subject(), first, last, target, copy({ "x", "y" })) end)
  end
  local words = randomValues(length, strings)
  case("concat", function() return args(copy(words), ({ "", ",", 1 })[math.random(3)], first, last) end)
  local comparator = comparators[math.random(rawlen(comparators))] or nil
  local mixed = math.random(1, 5) == 1 and randomValues(length, { 1, "a", 2 }) or values
  case("sort", function() return args(useProxy and proxy(mixed) or copy(mixed), comparator) end)
end

-- Generated sorts of up to 128 elements with ties, which still sort the same way every time.
for _ = 1, 100 do
  local length = math.random(2, 128)
  local values = randomValues(length, pool)
  case("sort", function() return args(copy(values)) end)
  local items = {}
  for i = 1, length do items[i] = item(math.random(1, 5), "i" .. i) end
  case("sort", function() return args(copy(items), byKey) end)
end

-- Generated sorts of large arrays of distinct values, numbers and strings.
for _ = 1, 40 do
  local length = math.random(129, 3000)
  local permutation = {}
  for i = 1, length do
    local j = math.random(i)
    permutation[i] = permutation[j]
    permutation[j] = i
  end
  case("sort", function() return args(copy(permutation)) end)
  case("sort", function() return args(copy(permutation), descending) end)
  local words = {}
  for i = 1, length do words[i] = string.format("w%05d", permutation[i]) end
  case("sort", function() return args(copy(words)) end)
end

local nextCase = 1

-- Lectern cuts a notice at 4096 bytes, so a longer line goes out in pieces.
local function report(line)
  for from = 1, math.max(rawlen(line), 1), 4000 do
    lectern.notify(string.sub(line, from, from + 3999))
  end
end

return {
  name = "Table cases",
  commands = {
    {
      id = "run",
      -- Each run stops after 0.1 s of work, well inside a plugin's time limit. How the cases fall
      -- into runs does not change what is notified.
      run = function()
        local start = os.clock()
        while nextCase <= rawlen(cases) and os.clock() - start < 0.1 do
          report(runCase(nextCase))
          nextCase = nextCase + 1
        end
        if nextCase > rawlen(cases) then
          lectern.notify("done")
        end
      end,
    },
  },
}
