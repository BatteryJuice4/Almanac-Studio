-- Image Converter: a PNG picture becomes art/<name>.lua, for pda.bitmap. Reading PNG files is
-- work for a helper program (helpers/convert.py); this file asks the questions.

local helper

local function convert(name, png, width)
  if not helper then
    local why
    helper, why = studio.helper("convert")
    if not helper then
      return studio.notify(why)
    end
  end
  -- Messages are JSON, which holds text: the file's bytes go as hexadecimal digits.
  local hex = png:gsub(".", function(c) return ("%02x"):format(c:byte()) end)
  helper:call("convert", {png = hex, width = width}, function(art, why)
    if not art then
      return studio.notify(name .. ": " .. why)
    end
    local module = name:gsub("%.%w+$", ""):lower():gsub("[^%w_]+", "_")
    local path = "art/" .. module .. ".lua"
    local bits = art.bits:gsub("%x%x", "\\x%0"):gsub(("."):rep(96), "%0\\z\n  ")
    local ok, err = studio.project.write(path, ([[
-- Made from %s by Image Converter.
--   local art = require("art.%s")
--   pda.bitmap(x, y, art.w, art.h, art.bits)
return {w = %d, h = %d, bits = "\z
  %s"}
]]):format(name, module, art.w, art.h, bits))
    studio.notify(ok and ("%s: %d x %d pixels."):format(path, art.w, art.h) or err)
  end)
end

studio.command{id = "image", title = "Convert an Image...", run = function()
  if not studio.project.info() then
    return studio.notify("Open an app first.")
  end
  studio.choose_file("Convert an Image", "Pictures (*.png)", function(name, png)
    if not name then
      return
    end
    studio.ask("How wide may it be?", {"As it is", "Full screen", "An icon"}, function(i)
      if i > 0 then
        convert(name, png, ({0, 240, 24})[i])
      end
    end)
  end)
end}
