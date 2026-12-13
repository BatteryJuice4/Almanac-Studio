-- %NAME%: a small game: tap the dot before it jumps away. 20 jumps, a little faster each time.
-- It draws the screen itself (app.draw) and moves by a timer (app.timer).

local JUMPS = 20
local RADIUS = 14
local TOP = 40 -- below the title and the score

local x, y
local jumps = 0 -- so far; the game is on from 1 to JUMPS
local caught = 0
local hit = false -- this dot is caught already

local app = {}

local function middle(line, text, font)
  pda.text((pda.SCREEN_W - pda.text_width(text, font)) // 2, line, text, font)
end

local function playing()
  return jumps > 0 and jumps <= JUMPS
end

local function jump()
  jumps = jumps + 1
  hit = false
  if playing() then
    x = math.random(RADIUS, pda.SCREEN_W - RADIUS - 1)
    y = math.random(TOP + RADIUS, pda.SCREEN_H - RADIUS - 1)
    pda.timer(1000 - 25 * jumps)
  end
  app.draw()
end

function app.start()
  pda.title("%NAME%")
end

function app.draw()
  pda.fill_rect(0, 20, pda.SCREEN_W, pda.SCREEN_H - 20, pda.BG)
  if playing() then
    pda.text(4, 22, "Caught: " .. caught)
    pda.circle(x, y, hit and RADIUS // 3 or RADIUS, pda.ACCENT)
    return
  end
  if jumps > 0 then
    middle(90, caught .. " of " .. JUMPS, "large")
  end
  middle(120, "Tap the dot before it jumps.")
  middle(140, "Tap to start.", "bold")
end

function app.timer()
  jump()
end

function app.pen_down(px, py)
  if not playing() then
    jumps, caught = 0, 0
    jump()
  elseif not hit and (px - x) ^ 2 + (py - y) ^ 2 <= (RADIUS + 4) ^ 2 then
    hit = true
    caught = caught + 1
    pda.beep(1500, 30)
    app.draw()
  end
end

return app
