-- Cases for the differential test of string.find, string.match, string.gmatch and string.gsub
-- (patternFunctionsMatchStockLua in tst_host.cpp). The test loads this file as the plugin "diff",
-- which gets Lectern's guarded pattern functions, and again in a stock Lua state under the same
-- chunk name. Each run of the command "run" calls the next batch of cases under pcall and notifies
-- one line per case, then "done" after the last batch. Both states must notify the same lines,
-- error messages included.

local cases = {}

local function case(name, ...)
  cases[rawlen(cases) + 1] = table.pack(name, ...)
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

local function show(value)
  local kind = type(value)
  if kind == "string" then
    local bytes = { string.byte(value, 1, -1) }
    for i = 1, rawlen(bytes) do
      bytes[i] = escaped[bytes[i]]
    end
    return '"' .. table.concat(bytes) .. '"'
  elseif kind == "number" then
    return math.type(value) .. " " .. string.format("%q", value)
  elseif kind == "nil" or kind == "boolean" then
    return tostring(value)
  end
  return kind
end

local function showAll(...)
  local parts = {}
  for i = 1, select("#", ...) do
    parts[i] = show((select(i, ...)))
  end
  return table.concat(parts, ", ")
end

-- Every match of a gmatch loop, each as its list of captures.
local function gmatchAll(...)
  local iterate = string.gmatch(...)
  local found = {}
  while true do
    local captures = table.pack(iterate())
    if captures.n == 0 then
      return table.concat(found, " ")
    end
    found[rawlen(found) + 1] = "{" .. showAll(table.unpack(captures, 1, captures.n)) .. "}"
  end
end

local function outcome(ok, ...)
  if ok then
    return "-> " .. showAll(...)
  end
  return "error " .. show((...))
end

local function runCase(index)
  local c = cases[index]
  local name = c[1]
  local line = index .. " " .. name .. "(" .. showAll(table.unpack(c, 2, c.n)) .. ") "
  if name == "gmatch" then
    local ok, result = pcall(gmatchAll, table.unpack(c, 2, c.n))
    return line .. (ok and "-> " .. result or "error " .. show(result))
  end
  return line .. outcome(pcall(string[name], table.unpack(c, 2, c.n)))
end

local text = "Hello, World! 123 _x\t\r\0\1\31\127\128\200\255 ok"

-- Character classes and their complements.
for _, class in ipairs({ "a", "c", "d", "g", "l", "p", "s", "u", "w", "x", "z" }) do
  case("gsub", text, "%" .. class, "<%0>")
  case("gsub", text, "%" .. string.upper(class), "<%0>")
  case("find", text, "%" .. class .. "+")
end
case("gsub", text, ".", "<%0>")
case("find", "a@b", "%@")
case("find", "aqbQ", "%q")
case("find", "aqbQ", "%Q")
local specials = "a.b%c(d)e[f]g^h$i*j+k-l?m"
for _, item in ipairs({ "%.", "%%", "%(", "%)", "%[", "%]", "%^", "%$", "%*", "%+", "%-", "%?" }) do
  case("gsub", specials, item, "!")
end

-- Sets and ranges.
for _, set in ipairs({
  "[abc]", "[^abc]", "[a-f]", "[^a-f]", "[%a_]", "[%d%s]", "[^%w]", "[%]]", "[]]", "[^]]", "[a-]",
  "[-a]", "[%-]", "[a%-z]", "[z-a]", "[%%]", "[.]", "[%a-z]", "[\0-\31]", "[\128-\255]", "[^\0]",
  "[%z]", "[^%Z]",
}) do
  case("gsub", text .. "-]%.[z", set, "<%0>")
  case("find", text, set .. "+")
end

-- Balanced strings and frontiers.
case("find", "f(a(b)c)d", "%b()")
case("gsub", "f(a(b)c)d (e) (", "%b()", "<%0>")
case("match", "[[x]] [y", "%b[]")
case("find", "abc", "%bxy")
case("find", "x(y", "%b()")
case("gsub", "if a then if b then x end end", "%bie", "<%0>")
case("gsub", "THE (quick) fox", "%f[%a]%a+", "<%0>")
case("gsub", "THE (quick) fox", "%f[%A]", "|")
case("gsub", "hello world", "%f[%w]", "^")
case("gsub", "hello world", "%f[%W]", "$")
case("find", "abc", "%f[%z]")
case("find", "abc", "%f[^%z]")

-- Captures, position captures and back-references.
case("find", "hello world", "(o)(r)")
case("match", "hello world", "(h)(e)(l)(l)(o)")
case("match", "key = value", "(%w+)%s*=%s*(%w+)")
case("match", "hello", "()ll()")
case("match", "hello", "(h(el)(l))o")
case("match", "hello", "()")
case("match", "", "()")
case("find", "hello", "(l)()")
case("match", "hello", string.rep("(", 32) .. "h" .. string.rep(")", 32))
case("match", "hello", string.rep("(", 33) .. "h" .. string.rep(")", 33))
case("match", "hello", string.rep("()", 33))
case("find", "abcabc", "(abc)%1")
case("match", "xyzxyzxy", "(x(y)z)%1%2")
case("match", "aaaa", "(a*)%1")
case("match", "hello hello", "(%w+) %1")
case("match", "abc", "%1")
case("match", "abc", "(a)%2")
case("match", "abc", "(a%1)")
case("match", "abc", "()%1")
case("match", "abc", "(a)%0")
case("match", "abc", "(a)%9")

-- Anchors.
case("find", "hello", "^h")
case("find", "hello", "^e")
case("find", "hello", "o$")
case("find", "hello", "l$")
case("find", "hello", "^hello$")
case("find", "", "^$")
case("find", "a$b", "a$b")
case("find", "^a", "^^a")
case("find", "hello", "$")
case("find", "hello", "^")
case("match", "  trim me  ", "^%s*(.-)%s*$")
case("gsub", "hello", "^h", "J")
case("gsub", "hello", "^", ">")
case("gsub", "hello", "$", "<")
case("gsub", "hello", "^x", "J")
case("gmatch", "^a^a", "^a")
case("gmatch", "hello", "^h")

-- Repetition.
for _, item in ipairs({ "a*", "a+", "a-", "a?", ".*", ".+", ".-", ".?", "%a*", "%a+", "%a-", "[ab]*", "[ab]+", "[ab]-", "[ab]?" }) do
  case("gsub", "baaac abba", item, "<%0>")
  case("find", "baaac abba", item .. "c")
  case("match", "baaac abba", "(" .. item .. ")(" .. item .. ")$")
end
case("match", "aaab", "a-b")
case("match", "aaab", "a*ab")
case("match", "aaab", "a+ab")
case("match", "aaa", "a?a?a?aaa")
case("match", "<a><b>", "<(.-)>")
case("match", "<a><b>", "<(.*)>")
case("find", "xxx", "x*$")
case("match", string.rep("a", 150), string.rep("a?", 150))
case("match", string.rep("a", 250), string.rep("a?", 250))
case("match", string.rep("a", 300), string.rep("a", 300))
case("match", "a*", "*")
case("match", "a+", "a+?")
case("match", "-", "-")
case("match", "?", "?")

-- init arguments.
for _, init in ipairs({ 0, 1, 2, -1, -2, -100, 5, 6, 7, 100, math.maxinteger, math.mininteger, 2.0, "3", "x", 2.5, true }) do
  case("find", "hello", "l", init)
  case("find", "hello", "", init)
  case("find", "hello", "l", init, true)
  case("match", "hello", "(l)", init)
  case("gmatch", "hello", "l", init)
end

-- Plain find, explicit or because the pattern has no special characters.
case("find", "a.b", ".", 1, true)
case("find", "a+b", "+", 1, true)
case("find", "a+b", "a+", 1, true)
case("find", "a+b", "a+", 1, false)
case("find", "a+b", "a+", 1, nil)
case("find", "a+b", "+b", 1, 1)
case("find", "aXbXc", "X", 3, true)
case("find", "a\0b\0c", "\0c")
case("find", "a\0b\0c", "b\0")
case("find", "a\0b.c", "\0b.")
case("find", "aaaaab", "aab")
case("find", "abc", "abcd")
case("find", "", "")
case("find", "", "", 2)
case("find", "abc", "", 4)
case("find", "abc", "", 5)

-- gmatch.
case("gmatch", "hello world from lua", "%a+")
case("gmatch", "k1=v1, k2=v2", "(%w+)=(%w+)")
case("gmatch", "abc", "")
case("gmatch", "abc", "()")
case("gmatch", "abc", "x*")
case("gmatch", "a,b,,c", "([^,]*)")
case("gmatch", "hello", "l", 4)
case("gmatch", "hello", "", 10)
case("gmatch", nil, "a")
case("gmatch", "a", {})

-- gsub with string replacements and the count limit.
case("gsub", "hello world", "o", "0")
case("gsub", "hello world", "(o)", "[%1]")
case("gsub", "hello world", "(l)(l)", "%2%1")
case("gsub", "hello world", "l+", "%0%0")
case("gsub", "hello world", "o", "%%")
case("gsub", "hello world", "o", "100%%")
case("gsub", "hello world", "o", "%")
case("gsub", "hello world", "o", "%x")
case("gsub", "hello world", "o", "%1")
case("gsub", "hello world", "o", "%2")
case("gsub", "hello world", "(o)", "%2")
case("gsub", "hello world", "()o", "%1")
case("gsub", "hello world", "(o", "x")
for digit = 0, 9 do
  case("gsub", "abcdefghij", "(a)(b)(c)(d)(e)(f)(g)(h)(i)", "%" .. digit)
end
case("gsub", "hello", "", "-")
case("gsub", "hello", "x*", "-")
case("gsub", "", "", "x")
case("gsub", "", "x*", "x")
for _, limit in ipairs({ 0, 1, 2, -1, 1.0, 1.5, "2", "x", math.maxinteger, math.mininteger }) do
  case("gsub", "abc", "%w", "%0%0", limit)
end
case("gsub", "abc", "b", 5)
case("gsub", "abc", "b", 2.5)
case("gsub", "abc", "b", true)
case("gsub", "abc", "b")
case("gsub", "abc", "b", nil)

-- gsub with table replacements.
local vars = { name = "Ada", age = 36, nope = false, list = {} }
case("gsub", "$name is $age", "%$(%w+)", vars)
case("gsub", "$name $missing $nope", "%$(%w+)", vars)
case("gsub", "$list", "%$(%w+)", vars)
case("gsub", "abc", "%w", { a = 1, b = "B" })
case("gsub", "abc", "()", { "one", "two", "three", "four" })

-- gsub with function replacements, including errors and nested pattern calls.
case("gsub", "hello world", "%w+", function(word) return string.upper(word) end)
case("gsub", "hello world", "(%w)(%w*)", function(first, rest) return rest .. first .. "ay" end)
case("gsub", "hello", "()(l)()", function(...) return showAll(...) end)
case("gsub", "hello", "l", function() return nil end)
case("gsub", "hello", "l", function() return false end)
case("gsub", "hello", "l", function() return 7 end)
case("gsub", "hello", "l", function() return {} end)
case("gsub", "hello", "l", function() error("boom") end)
case("gsub", "hello", "l", function() error({}) end)
case("gsub", "hello", "%w", function(c) return (c:gsub(".", "%0%0")) end)
case("gsub", "hello", "%w", function(c) return select(3, c:find("(.)")) end)
case("gsub", "a(b)c", "%b()", function(c) return c:match("%((.-)%)") end)

-- Bad arguments.
case("find", nil, "a")
case("find", "a", nil)
case("find", "a", {})
case("find", 123, 2)
case("find", 1.5, "%.")
case("find", "a", "a", {})
case("match", "a")
case("gsub", {}, "a", "b")

-- Malformed patterns.
for _, pattern in ipairs({ "%", "a%", "[", "[a", "[^", "[%", "[]", "[^]", "(", ")", "%b", "%ba", "%f", "%fa", "%f[a", "(()", "%g%" }) do
  case("find", "abc", pattern)
  case("match", "abc", pattern)
  case("gsub", "abc", pattern, "x")
  case("gmatch", "abc", pattern)
end

-- Generated pairs: short subjects, so that no case backtracks for long.
math.randomseed(20261210)
local subjectChars = { "a", "b", "c", "a", "b", "(", ")", " ", "1", ".", "%", "-", "]", "^", "$", "\0", "\200", "A" }
local patternPieces = {
  "a", "b", "c", ".", " ", "1", "\0", "%a", "%d", "%s", "%w", "%W", "%p", "%z", "%%", "%.", "%(", "%)",
  "[ab]", "[^a]", "[a-c]", "[%a%d]", "[]a]", "%b()", "%bab", "%f[%w]", "%f[%W]", "%f[a]",
  "(", ")", "()", "(a)", "(.)", "%1", "%2", "%0",
  "*", "+", "-", "?", "^", "$", "%", "[", "]",
}
local replacements = {
  "<%0>", "%1", "-", "%%", "%2", "", 7, { a = "A", b = false, ["1"] = 1 },
  function(...) return showAll(...) end,
}

local function pick(list)
  return list[math.random(rawlen(list))]
end

local function randomString(list, longest)
  local parts = {}
  for i = 1, math.random(0, longest) do
    parts[i] = pick(list)
  end
  return table.concat(parts)
end

for _ = 1, 3000 do
  local subject = randomString(subjectChars, 10)
  local pattern = randomString(patternPieces, 6)
  local init = math.random(-4, 13)
  case("find", subject, pattern, init)
  case("find", subject, pattern, init, true)
  case("match", subject, pattern)
  case("gmatch", subject, pattern, init)
  case("gsub", subject, pattern, pick(replacements), math.random(-1, 4))
end

local nextCase = 1
local batchSize = 500

-- Lectern cuts a notice at 4096 bytes, so a longer line goes out in pieces.
local function report(line)
  for from = 1, math.max(rawlen(line), 1), 4000 do
    lectern.notify(string.sub(line, from, from + 3999))
  end
end

return {
  name = "Pattern cases",
  commands = {
    {
      id = "run",
      run = function()
        local last = math.min(nextCase + batchSize - 1, rawlen(cases))
        for index = nextCase, last do
          report(runCase(index))
        end
        nextCase = last + 1
        if nextCase > rawlen(cases) then
          lectern.notify("done")
        end
      end,
    },
  },
}
