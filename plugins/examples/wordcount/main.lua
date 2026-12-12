-- Word Count: counts the words in an app's string files and lists what is wrong with them in
-- Problems: a linter. It checks when a project opens and each time a string file is saved.
local lib = require("lib")

local panel
local totals = "" -- the panel's text

local function check()
  local limit = studio.setting("longest", 60)
  local files, keys = {}, {} -- path -> its strings; path -> the set of its keys
  for _, path in ipairs(studio.project.files()) do
    if path:match("^lang/[%w-]+%.txt$") then
      files[#files + 1] = path
      keys[path] = {}
      files[path] = lib.strings(studio.project.read(path) or "")
      for _, s in ipairs(files[path]) do
        keys[path][lib.base(s.key)] = true
      end
    end
  end
  local found, lines = {}, {}
  for _, path in ipairs(files) do
    local words = 0
    for _, s in ipairs(files[path]) do
      words = words + lib.words(s.text)
      if utf8.len(s.text) and utf8.len(s.text) > limit then
        found[#found + 1] = {file = path, line = s.line, level = "warning",
          message = ("%s has %d characters; more than %d may not fit."):format(s.key, utf8.len(s.text), limit)}
      end
    end
    for _, other in ipairs(files) do -- what English has and this one doesn't
      if other == "lang/en.txt" and other ~= path then
        for _, s in ipairs(files[other]) do
          if not keys[path][lib.base(s.key)] then
            keys[path][lib.base(s.key)] = true -- once
            found[#found + 1] = {file = path, line = 1, level = "error",
              message = ("%s is missing (it is in en.txt)."):format(s.key)}
          end
        end
      end
    end
    lines[#lines + 1] = ("%s: %d words"):format(path:match("([%w-]+)%.txt$"), words)
  end
  studio.problems.set("strings", found)
  totals = #lines > 0 and table.concat(lines, "\n") or "This app has no string files (lang/en.txt)."
  if panel then
    panel:set("totals", totals)
  end
end

local function checkIfOpen()
  if studio.project.info() then
    check()
  end
end

studio.command{id = "count", title = "Count the Words", run = function()
  checkIfOpen()
  panel = panel or studio.panel{id = "words", title = "Words"}
  panel:show{
    {{kind = "text", id = "totals", text = totals}},
    {{kind = "label", text = "Warn above"},
     {kind = "field", id = "longest", text = tostring(studio.setting("longest", 60)), on = function(v)
       studio.set_setting("longest", math.max(1, math.floor(tonumber(v) or 60)))
       checkIfOpen()
     end},
     {kind = "label", text = "characters"}},
  }
end}

studio.on("project", checkIfOpen)
studio.on("saved", function(path)
  if path:match("^lang/") then
    check()
  end
end)
checkIfOpen()
