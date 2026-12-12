-- %NAME%: find the way out (*) of each level with the arrow keys or by tapping beside the
-- player. Levels are in levels/: # a wall, @ the player, * the way out.

local CELL = 24
local TOP = 24 -- under the title
local app = {}
local level, walls, px, py, ox, oy = 1

local function load(n)
  local ok, text = pcall(require, "levels." .. n)
  if not ok then
    return false -- there is no such level
  end
  walls = {}
  local y = 0
  for line in text:gmatch("[^\r\n]+") do
    walls[y] = {}
    for x = 0, #line - 1 do
      local c = line:sub(x + 1, x + 1)
      walls[y][x] = c == "#"
      if c == "@" then px, py = x, y end
      if c == "*" then ox, oy = x, y end
    end
    y = y + 1
  end
  level = n
  return true
end

function app.draw()
  pda.fill_rect(0, TOP, pda.SCREEN_W, pda.SCREEN_H - TOP, pda.BG)
  for y, row in pairs(walls) do
    for x, wall in pairs(row) do
      if wall then
        pda.fill_rect(x * CELL, TOP + y * CELL, CELL - 1, CELL - 1, pda.TEXT)
      end
    end
  end
  pda.text(ox * CELL + 8, TOP + oy * CELL + 4, "*", "large")
  pda.fill_rect(px * CELL + 5, TOP + py * CELL + 5, CELL - 11, CELL - 11, pda.TEXT)
end

local function move(dx, dy)
  if walls[py + dy] and walls[py + dy][px + dx] == false then
    px, py = px + dx, py + dy
  end
  app.draw()
  if px == ox and py == oy then
    local next = level + 1
    if load(next) then
      pda.alert("Out!", "On to level " .. next .. ".")
    else
      pda.alert("Well done", "That was the last level. Once more?")
      load(1)
    end
    app.draw()
  end
end

function app.start()
  pda.title("%NAME%")
  load(1)
end

function app.key(name)
  if name == "up" then move(0, -1)
  elseif name == "down" then move(0, 1)
  elseif name == "left" then move(-1, 0)
  elseif name == "right" then move(1, 0)
  end
end

function app.pen_down(x, y)
  if y < TOP then
    return
  end
  local dx, dy = x - (px * CELL + CELL // 2), y - (TOP + py * CELL + CELL // 2)
  if math.abs(dx) > math.abs(dy) then
    move(dx > 0 and 1 or -1, 0)
  else
    move(0, dy > 0 and 1 or -1)
  end
end

return app
