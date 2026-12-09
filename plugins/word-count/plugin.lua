-- Word count
--
-- The smallest useful plugin: one command that reads text through the lectern table and answers
-- with lectern.notify. It counts the current page, and the selection when there is one.
--
-- Characters are counted without whitespace, because the spaces and line breaks in a PDF's text
-- come from text extraction rather than from the author.

local function count(text)
  local words = 0
  for _ in text:gmatch("%S+") do
    words = words + 1
  end
  local visible = text:gsub("%s", "")
  return words, utf8.len(visible) or #visible
end

local function describe(label, text)
  local words, characters = count(text)
  return string.format("%s: %d words, %d characters", label, words, characters)
end

return {
  name = "Word count",
  version = "1.0",
  description = "Counts the words and characters on the current page and in the selection.",
  author = "Lectern",
  commands = {
    {
      id = "count",
      title = "Count words on this page",
      shortcut = "Ctrl+Alt+W",
      run = function()
        local page = lectern.current_page()
        if not page then
          lectern.notify("Open a document to count its words.")
          return
        end
        local message = describe("Page " .. page, lectern.page_text(page))
        local selection = lectern.selection()
        if selection then
          message = message .. ". " .. describe("Selection", selection)
        end
        lectern.notify(message)
      end,
    },
  },
}
