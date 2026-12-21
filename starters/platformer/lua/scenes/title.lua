-- The title: the best time, and a tap (or A) starts.
local scene = require("scene")
local title = {}
local hero

local function middle(y, s, font)
  pda.text((pda.SCREEN_W - pda.text_width(s, font)) // 2, y, s, font, pda.BLACK)
end

function title.enter()
  hero = hero or assert(pda.load_sheet("pkg:hero.tsj"))
  pda.frames(10) -- to see A pressed
end

function title.draw()
  pda.clear(pda.WHITE)
  middle(50, "%NAME%", "large")
  pda.draw_frame(hero, 0, pda.SCREEN_W // 2 - 8, 90)
  local best = pda.scores("time")[1]
  if best then
    middle(130, "Best time: " .. best.score .. " s", "std")
  else
    middle(130, "Pick up the gems, find the door.", "std")
  end
  middle(170, "Tap or press A to start", "bold")
end

function title.pen_down()
  scene.go("play")
end

function title.frame()
  if pda.held("a") then
    scene.go("play")
  end
end

return title
