-- Reading string files ("key = text" lines, # comments).
local lib = {}

-- A list of {key=, text=, line=}.
function lib.strings(text)
  local out, n = {}, 0
  for line in (text .. "\n"):gmatch("(.-)\r?\n") do
    n = n + 1
    local key, value = line:match("^%s*([%w_.-]+)%s*=%s*(.-)%s*$")
    if key then
      out[#out + 1] = {key = key, text = value, line = n}
    end
  end
  return out
end

function lib.words(text)
  local n = 0
  for _ in text:gmatch("%S+") do
    n = n + 1
  end
  return n
end

-- "apples.few" and "apples.other" are the same text: languages have different plurals.
function lib.base(key)
  for _, form in ipairs{"zero", "one", "two", "few", "many", "other"} do
    local base = key:match("^(.+)%." .. form .. "$")
    if base then
      return base
    end
  end
  return key
end

return lib
