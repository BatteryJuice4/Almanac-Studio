-- A room: the mover walks a square at a time (the arrows, or a tap beside it) and pushes a crate
-- when the square behind it is free. Room ▸ Undo (B) takes moves back.
local scene = require("scene")
local play = {}
local map, tiles, ground, room
local mover, crates, marks, moves, history
local held -- the direction held, so one press is one move

local FLOOR_MARK = 3 -- the map's tile for a mark (tiles.tsj's tile 2, gid 3)

local function crate_at(col, row)
  for i, c in ipairs(crates) do
    if c.col == col and c.row == row then
      return i
    end
  end
end

local function wall(col, row)
  return pda.solid(map, col * 16 + 8, row * 16 + 8)
end

local function solved()
  for _, c in ipairs(crates) do
    if not marks[c.row * 100 + c.col] then
      return false
    end
  end
  return true
end

local function draw()
  pda.draw_map(map, 0, 0, "ground")
  for _, c in ipairs(crates) do
    pda.draw_frame(tiles, marks[c.row * 100 + c.col] and 4 or 3, c.col * 16, c.row * 16)
  end
  pda.draw_frame(tiles, 5, mover.col * 16, mover.row * 16)
  local text = "Room " .. room .. "   Moves: " .. moves
  pda.fill_rect(0, 0, pda.SCREEN_W, 16, pda.BLACK)
  pda.text(4, 3, text, "std", pda.WHITE)
end
play.draw = draw

local function load_room()
  map = assert(pda.load_map("pkg:level" .. room .. ".tmj"))
  ground = pda.map_layer(map, "ground")
  local info = pda.map_info(map)
  marks, crates, history, moves = {}, {}, {}, 0
  for row = 0, info.rows - 1 do
    for col = 0, info.cols - 1 do
      if pda.tile(map, ground, col, row) == FLOOR_MARK then
        marks[row * 100 + col] = true
      end
    end
  end
  for _, o in ipairs(pda.objects(map, "crate")) do
    crates[#crates + 1] = {col = o.x // 16, row = o.y // 16}
  end
  local m = pda.objects(map, "mover")[1]
  mover = {col = m.x // 16, row = m.y // 16}
end

local function try(dc, dr)
  local col, row = mover.col + dc, mover.row + dr
  if wall(col, row) then
    return
  end
  local c = crate_at(col, row)
  if c then
    if wall(col + dc, row + dr) or crate_at(col + dc, row + dr) then
      return
    end
  end
  history[#history + 1] = {mover.col, mover.row, c, c and crates[c].col, c and crates[c].row}
  if c then
    crates[c].col, crates[c].row = col + dc, row + dr
    pda.tune(1, marks[(row + dr) * 100 + col + dc] and "T240 O6 C32 G32" or "T240 O4 C32")
  end
  mover.col, mover.row = col, row
  moves = moves + 1
  draw()
  if solved() then
    scene.go("solved", room, moves)
  end
end

local function undo()
  local h = table.remove(history)
  if h then
    mover.col, mover.row = h[1], h[2]
    if h[3] then
      crates[h[3]].col, crates[h[3]].row = h[4], h[5]
    end
    moves = moves - 1
    draw()
  end
end

function play.enter(n)
  room = n
  tiles = tiles or assert(pda.load_sheet("pkg:tiles.tsj"))
  load_room()
  pda.menu{{"Room", {1, "Undo", "U"}, {2, "Start Again"}, {3, "Rooms"}}}
  held = "start"
  pda.frames(20)
end

function play.leave()
  pda.menu(nil)
  pda.free_map(map)
end

function play.menu(id)
  if id == 1 then
    undo()
  elseif id == 2 then
    pda.free_map(map)
    load_room()
    draw()
  elseif id == 3 then
    scene.go("title")
  end
end

function play.pen_down(x, y) -- a tap beside the mover: a step that way
  local dc, dr = x // 16 - mover.col, y // 16 - mover.row
  if math.abs(dc) > math.abs(dr) then
    try(dc > 0 and 1 or -1, 0)
  elseif dr ~= 0 then
    try(0, dr > 0 and 1 or -1)
  end
end

function play.frame()
  local pad = pda.pad()
  local now = pad.left and "left" or pad.right and "right" or pad.up and "up" or pad.down and "down" or
              pad.b and "b" or nil
  if now == held then
    return
  end
  held = now
  if now == "left" then
    try(-1, 0)
  elseif now == "right" then
    try(1, 0)
  elseif now == "up" then
    try(0, -1)
  elseif now == "down" then
    try(0, 1)
  elseif now == "b" then
    undo()
  end
end

return play
