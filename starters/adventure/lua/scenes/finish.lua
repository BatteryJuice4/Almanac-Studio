-- The end: the chest found, or the hearts gone. A tap goes back to the title.
local scene = require("scene")
local finish = {}
local won

local function middle(y, s, font)
  pda.text((pda.SCREEN_W - pda.text_width(s, font)) // 2, y, s, font, pda.BLACK)
end

function finish.enter(found)
  won = found
  pda.tune(1, found and "T160 O5 C8 E8 G8 >C4" or "T120 O4 E8 D8 C4")
end

function finish.draw()
  pda.clear(pda.WHITE)
  middle(70, won and "The chest is yours!" or "The slimes won.", "large")
  middle(110, won and "You found what the garden kept." or "Keep away from them next time.", "std")
  middle(170, "Tap to go on", "bold")
end

function finish.pen_down()
  scene.forget()
  scene.go("title")
end

return finish
