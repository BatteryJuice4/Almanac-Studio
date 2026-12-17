-- Tally: counts things.

local ID_PLUS, ID_MINUS = 1, 2
local count = 0
local app = {}

function app.start()
  count = tonumber(pda.read("tally.txt") or "") or 0
  pda.title("My Tally")
  pda.button{id = ID_MINUS, x = 20, y = 170, w = 90, h = 40, text = "-", font = "large"}
  pda.button{id = ID_PLUS, x = 130, y = 170, w = 90, h = 40, text = "+", font = "large"}
  pda.menu{
    {"Options", {10, "Reset", "R"}},
  }
end

function app.draw()
  pda.fill_rect(0, 40, pda.SCREEN_W, 110, pda.BG)
  local s = tostring(count)
  pda.text((pda.SCREEN_W - pda.text_width(s, "large")) // 2, 80, s, "large")
end

function app.control(id)
  if id == ID_PLUS then
    count = count + 1
  elseif id == ID_MINUS and count > 0 then
    count = count - 1
  end
  app.draw()
end

function app.stop()
  pda.write("tally.txt", tostring(count))
end

function app.menu(id)
  if id == 10 and pda.alert("Reset", "Set the count back to 0?", "Reset|Cancel", "confirm") == 1 then
    count = 0
    app.draw()
  end
end

return app
