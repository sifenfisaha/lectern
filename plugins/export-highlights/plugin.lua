-- Export highlights
--
-- Reads the document's annotations and hands a result back to the reader. Every highlight and
-- note becomes Markdown under a "## Page N" heading, pages in order. One command saves it to a
-- file the user picks through lectern.save_text, the other puts the same text on the clipboard.

local function documentName()
  local title = lectern.document_title()
  if title then
    return title
  end
  local path = lectern.document_path()
  if path then
    local file = path:match("([^/\\]+)$") or path
    return (file:gsub("%.[Pp][Dd][Ff]$", ""))
  end
  return "Untitled"
end

local function quote(text)
  return "> " .. (text:gsub("\n", "\n> "))
end

-- Returns the Markdown and how many annotations it holds, or nil when there are none.
local function markdown()
  local byPage, pages, count = {}, {}, 0
  for _, mark in ipairs(lectern.annotations()) do
    if mark.page and (mark.kind == "highlight" or mark.kind == "note") then
      if not byPage[mark.page] then
        byPage[mark.page] = {}
        pages[#pages + 1] = mark.page
      end
      table.insert(byPage[mark.page], mark)
      count = count + 1
    end
  end
  if count == 0 then
    return nil
  end
  table.sort(pages)

  local lines = { "# Highlights from " .. documentName(), "" }
  for _, page in ipairs(pages) do
    lines[#lines + 1] = "## Page " .. page
    lines[#lines + 1] = ""
    for _, mark in ipairs(byPage[page]) do
      if mark.kind == "note" then
        lines[#lines + 1] = "**Note:** " .. mark.text
      else
        if mark.quote ~= "" then
          lines[#lines + 1] = quote(mark.quote)
        end
        if mark.text ~= "" then
          if mark.quote ~= "" then
            lines[#lines + 1] = ""
          end
          lines[#lines + 1] = mark.text
        end
      end
      lines[#lines + 1] = ""
    end
  end
  return table.concat(lines, "\n"), count
end

local function withMarkdown(use)
  return function()
    local text, count = markdown()
    if not text then
      lectern.notify("This document has no highlights or notes to export.")
      return
    end
    use(text, count)
  end
end

return {
  name = "Export highlights",
  version = "1.0",
  description = "Exports highlights and notes as Markdown, grouped by page.",
  author = "Lectern",
  commands = {
    {
      id = "save",
      title = "Export highlights to Markdown",
      run = withMarkdown(function(text)
        local name = documentName():gsub('[\\/:*?"<>|]', "-")
        lectern.save_text(name .. " highlights.md", text)
      end),
    },
    {
      id = "copy",
      title = "Copy highlights as Markdown",
      run = withMarkdown(function(text, count)
        lectern.set_clipboard(text)
        lectern.notify(string.format("Copied %d highlights and notes as Markdown.", count))
      end),
    },
  },
}
