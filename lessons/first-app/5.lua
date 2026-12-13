-- Tally: counts things.

local ID_PLUS, ID_MINUS = 1, 2
local count = 0
local app = {}

function app.start()
  pda.title("My Tally")
  pda.button{id = ID_MINUS, x = 20, y = 170, w = 90, h = 40, text = "-", font = "large"}
  pda.button{id = ID_PLUS, x = 130, y = 170, w = 90, h = 40, text = "+", font = "large"}
end

function app.draw()
  pda.fill_rect(0, 40, pda.SCREEN_W, 110, pda.BG)
  local s = tostring(count)
  pda.text((pda.SCREEN_W - pda.text_width(s, "large")) // 2, 80, s, "large")
end

return app
