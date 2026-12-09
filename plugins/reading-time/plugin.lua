-- Reading time
--
-- Shows an event handler and storage working together. On every page change it estimates the
-- minutes left in the document, assuming each remaining page holds as many words as the current
-- one, and shows the estimate at most once a minute so paging quickly does not flood the reader.
-- The reading speed lives in storage, so it survives restarts. Plugins cannot ask for typed
-- input, so the "Change reading speed" command steps through common speeds.

local SPEEDS = { 150, 200, 250, 300, 400 }
local DEFAULT_SPEED = 250
local QUIET_SECONDS = 60

local lastShown -- os.time() of the last estimate shown

local function speed()
  return tonumber(lectern.storage.get("words_per_minute")) or DEFAULT_SPEED
end

local function wordsOn(page)
  local words = 0
  for _ in lectern.page_text(page):gmatch("%S+") do
    words = words + 1
  end
  return words
end

local function showEstimate(page)
  local now = os.time()
  if lastShown and now - lastShown < QUIET_SECONDS then
    return
  end
  local words = wordsOn(page)
  if words == 0 then
    return -- A page without text, such as a scan, gives nothing to estimate from.
  end
  local pagesLeft = lectern.page_count() - page + 1
  local minutes = math.ceil(words * pagesLeft / speed())
  lastShown = now
  lectern.notify(string.format("About %d %s left in this document.", minutes, minutes == 1 and "minute" or "minutes"))
end

return {
  name = "Reading time",
  version = "1.0",
  description = "Estimates the minutes left in the document as you turn pages.",
  author = "Lectern",
  commands = {
    {
      id = "set-speed",
      title = "Change reading speed",
      run = function()
        local current = speed()
        local nextSpeed = SPEEDS[1]
        for _, candidate in ipairs(SPEEDS) do
          if candidate > current then
            nextSpeed = candidate
            break
          end
        end
        lectern.storage.set("words_per_minute", tostring(nextSpeed))
        lectern.notify(string.format("Reading speed: %d words per minute.", nextSpeed))
      end,
    },
  },
  on = {
    page_changed = function(event)
      local page = event.page or lectern.current_page()
      if page then
        showEstimate(page)
      end
    end,
  },
}
