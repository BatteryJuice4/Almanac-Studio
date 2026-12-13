-- Tally: counts things.

local ID_PLUS, ID_MINUS = 1, 2
local app = {}

function app.start()
  pda.title("My Tally")
  pda.button{id = ID_MINUS, x = 20, y = 170, w = 90, h = 40, text = "-", font = "large"}
  pda.button{id = ID_PLUS, x = 130, y = 170, w = 90, h = 40, text = "+", font = "large"}
end

return app
