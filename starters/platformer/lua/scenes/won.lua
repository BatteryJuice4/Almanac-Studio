-- Out of the door: the time, its place among the best, and a tap to play again.
local scene = require("scene")
local won = {}
local got, of, secs, place

local function middle(y, s, font)
  pda.text((pda.SCREEN_W - pda.text_width(s, font)) // 2, y, s, font, pda.BLACK)
end

function won.enter(gems, total, seconds)
  got, of, secs = gems, total, seconds
  place = pda.add_score("time", "You", secs, true) -- fewer seconds are better
  pda.tune(1, "T160 O5 C8 E8 G8 >C4")
  pda.frames(10)
end

function won.draw()
  pda.clear(pda.WHITE)
  middle(50, "Out in " .. secs .. " s", "large")
  middle(90, "Gems: " .. got .. " of " .. of, "std")
  if place == 1 then
    middle(110, "Your best time!", "bold")
  elseif place then
    middle(110, "Number " .. place .. " of your times", "std")
  end
  middle(170, "Tap or press A to play again", "bold")
end

function won.pen_down()
  scene.go("play")
end

function won.frame()
  if pda.held("a") then
    scene.go("play")
  end
end

return won
