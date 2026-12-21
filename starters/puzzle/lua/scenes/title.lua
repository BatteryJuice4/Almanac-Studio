-- The rooms to choose from, each with its fewest moves so far.
local scene = require("scene")
local title = {}
local ROOMS = 3

local function middle(y, s, font)
  pda.text((pda.SCREEN_W - pda.text_width(s, font)) // 2, y, s, font, pda.BLACK)
end

function title.enter()
  for room = 1, ROOMS do
    local best = pda.scores("room" .. room)[1]
    local label = "Room " .. room .. (best and ("  (" .. best.score .. ")") or "")
    pda.button{id = room, x = 60, y = 90 + (room - 1) * 30, w = 120, h = 20, text = label}
  end
end

function title.draw() -- after the buttons: clears only above them
  pda.fill_rect(0, 0, pda.SCREEN_W, 85, pda.WHITE)
  middle(30, "%NAME%", "large")
  middle(62, "Push the crates onto the marks.", "std")
end

function title.control(id)
  scene.go("play", id)
end

return title
