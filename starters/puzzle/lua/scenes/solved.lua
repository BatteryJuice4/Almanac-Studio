-- A room done: its moves among the best, and the next room.
local scene = require("scene")
local solved = {}
local ROOMS = 3
local room, moves, place

local function middle(y, s, font)
  pda.text((pda.SCREEN_W - pda.text_width(s, font)) // 2, y, s, font, pda.BLACK)
end

function solved.enter(n, m)
  room, moves = n, m
  place = pda.add_score("room" .. room, "You", moves, true) -- fewer moves are better
  pda.tune(1, "T160 O5 C8 E8 G8 >C4")
  if room < ROOMS then
    pda.button{id = 1, x = 60, y = 150, w = 120, h = 20, text = "Next Room"}
  end
  pda.button{id = 2, x = 60, y = 180, w = 120, h = 20, text = "Rooms"}
end

function solved.draw()
  pda.fill_rect(0, 0, pda.SCREEN_W, 140, pda.WHITE)
  middle(50, "Room " .. room .. " done!", "large")
  middle(90, moves .. " moves", "std")
  if place == 1 then
    middle(110, "Your fewest yet!", "bold")
  end
end

function solved.control(id)
  if id == 1 then
    scene.go("play", room + 1)
  else
    scene.go("title")
  end
end

return solved
