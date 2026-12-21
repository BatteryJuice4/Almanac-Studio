-- The title, with buttons: Continue (when a game is saved) and New Game.
local scene = require("scene")
local title = {}
local people

local function middle(y, s, font)
  pda.text((pda.SCREEN_W - pda.text_width(s, font)) // 2, y, s, font, pda.BLACK)
end

function title.enter()
  people = people or assert(pda.load_sheet("pkg:people.tsj"))
  local saved = pda.saved(0) ~= nil
  pda.button{id = 1, x = 70, y = 160, w = 100, h = 20, text = "New Game"}
  if saved then
    pda.button{id = 2, x = 70, y = 130, w = 100, h = 20, text = "Continue"}
  end
end

function title.draw() -- after the buttons: clears only above them
  pda.fill_rect(0, 0, pda.SCREEN_W, 125, pda.WHITE)
  middle(40, "%NAME%", "large")
  pda.draw_frame(people, 0, pda.SCREEN_W // 2 - 20, 80)
  pda.draw_frame(people, 8, pda.SCREEN_W // 2 + 4, 80)
  middle(104, "Find the key, open the door.", "std")
end

function title.control(id)
  if id == 1 then
    pda.save_game(0, nil)
  end
  scene.go("play")
end

return title
