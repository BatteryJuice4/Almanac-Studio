-- The garden: the hero walks with the arrows (or toward the pen), picks up the key, opens the door
-- by walking into it, and finds the chest. Slimes follow along paths (pda.path) and cost a heart.
local scene = require("scene")
local play = {}
local map, people, tiles, info, ground
local anims = {}
local p, cam_x, cam_y, clock, hearts, has_key, door_open, hurt_until, slimes, done

local SPEED, SLIME_SPEED, NEAR = 60, 26, 8 * 16 -- pixels a second; slimes wake this close

local function overlaps(a, o)
  return a.x < o.x + o.w and o.x < a.x + a.w and a.y < o.y + o.h and o.y < a.y + a.h
end

local function centre(b)
  return b.x + b.w // 2, b.y + b.h // 2
end

local function open_door()
  local d = pda.objects(map, "door")[1]
  pda.set_tile(map, ground, d.x // info.tile_w, d.y // info.tile_h, 7) -- the open way
  door_open = true
end

local function save()
  pda.save_game(0, string.format("%d,%d,%d,%s,%s", p.x, p.y, hearts, tostring(has_key), tostring(door_open)))
end

local function load_saved()
  local s = pda.load_game(0)
  if not s then
    return
  end
  local x, y, h, k, d = s:match("^(%-?%d+),(%-?%d+),(%d+),(%a+),(%a+)$")
  if x then
    p.x, p.y, hearts = tonumber(x), tonumber(y), tonumber(h)
    has_key = k == "true"
    if has_key then
      local key = pda.objects(map, "key")[1]
      pda.set_object(map, key.index, key.x, key.y, false)
    end
    if d == "true" then
      open_door()
    end
  end
end

local function draw()
  pda.clear(pda.WHITE)
  pda.draw_map(map, cam_x, cam_y)
  for _, s in ipairs(slimes) do
    pda.draw_frame(people, pda.anim_frame(people, anims.slime, clock), s.x - 2 - cam_x, s.y - 7 - cam_y)
  end
  local blink = clock < hurt_until and (clock // 100) % 2 == 0
  if not blink then
    pda.draw_frame(people, p.moving and pda.anim_frame(people, anims[p.face].anim, clock) or anims[p.face].first,
                   p.x - 4 - cam_x, p.y - 8 - cam_y)
  end
  pda.fill_rect(0, 0, 74, 20, pda.WHITE)
  for i = 1, 3 do
    pda.draw_frame(tiles, i <= hearts and 10 or 11, 2 + (i - 1) * 16, 2)
  end
  if has_key then
    pda.draw_frame(tiles, 8, 54, 2)
  end
end
play.draw = draw

function play.enter()
  map = assert(pda.load_map("pkg:world.tmj"))
  people = assert(pda.load_sheet("pkg:people.tsj"))
  tiles = assert(pda.load_sheet("pkg:tiles.tsj"))
  info = pda.map_info(map)
  ground = pda.map_layer(map, "ground")
  for _, name in ipairs({"down", "up", "left", "right", "slime"}) do
    local a = pda.anim(people, name)
    anims[name] = a
  end
  for _, name in ipairs({"down", "up", "left", "right"}) do
    anims[name] = {anim = anims[name], first = ({down = 0, up = 2, left = 4, right = 6})[name]}
  end
  local s = pda.objects(map, "player")[1]
  p = {x = s.x + 4, y = s.y + 8, w = 8, h = 8, fx = 0, fy = 0, face = "down", moving = false}
  clock, hearts, has_key, door_open, hurt_until, done = 0, 3, false, false, 0, false
  slimes = {}
  for _, o in ipairs(pda.objects(map, "slime")) do
    slimes[#slimes + 1] = {x = o.x + 2, y = o.y + 7, w = 12, h = 9, fx = 0, fy = 0, way = nil, think = 0}
  end
  load_saved()
  cam_x, cam_y = pda.camera(map, p.x, p.y, 0, 0)
  pda.frames(20)
end

function play.leave()
  if not done then
    save()
  end
  pda.free_map(map)
end

-- One step toward a point in pixels a second (sub-pixels kept in 1/1000).
local function step(b, tx, ty, speed, dt)
  local cx, cy = centre(b)
  local dx, dy = tx - cx, ty - cy
  local sx = dx > 1 and 1 or dx < -1 and -1 or 0
  local sy = dy > 1 and 1 or dy < -1 and -1 or 0
  b.fx, b.fy = b.fx + sx * speed * dt, b.fy + sy * speed * dt
  local mx, my = b.fx // 1000, b.fy // 1000
  b.fx, b.fy = b.fx - mx * 1000, b.fy - my * 1000
  pda.move(map, b, mx, my)
end

local function slimes_move(dt)
  local pcx, pcy = centre(p)
  for _, s in ipairs(slimes) do
    local cx, cy = centre(s)
    s.think = s.think - dt
    if s.think <= 0 then -- a new way twice a second, only when near
      s.think = 500
      s.way = nil
      if math.abs(pcx - cx) + math.abs(pcy - cy) < NEAR then
        s.way = pda.path(map, cx // 16, cy // 16, pcx // 16, pcy // 16)
      end
    end
    if s.way and s.way[1] then
      local nxt = s.way[1]
      local tx, ty = nxt.col * 16 + 8, nxt.row * 16 + 8
      if math.abs(tx - cx) <= 1 and math.abs(ty - cy) <= 1 then
        table.remove(s.way, 1)
      else
        step(s, tx, ty, SLIME_SPEED, dt)
      end
    end
    if clock >= hurt_until and overlaps(s, p) then
      hearts = hearts - 1
      hurt_until = clock + 1200
      pda.tune(2, "T180 O3 C8 <C8")
      if hearts == 0 then
        done = true
        pda.save_game(0, nil)
        scene.go("finish", false)
        return true
      end
    end
  end
end

function play.frame(dt)
  clock = clock + dt
  local pad = pda.pad()
  local dx = (pad.right and 1 or 0) - (pad.left and 1 or 0)
  local dy = (pad.down and 1 or 0) - (pad.up and 1 or 0)
  local px, py = pda.pen()
  if px then -- toward the pen
    local cx, cy = centre(p)
    local tx, ty = px + cam_x - cx, py + cam_y - cy
    dx = tx > 4 and 1 or tx < -4 and -1 or 0
    dy = ty > 4 and 1 or ty < -4 and -1 or 0
  end
  p.moving = dx ~= 0 or dy ~= 0
  if dx ~= 0 then
    p.face = dx < 0 and "left" or "right"
  elseif dy ~= 0 then
    p.face = dy < 0 and "up" or "down"
  end
  p.fx = p.fx + dx * SPEED * dt
  p.fy = p.fy + dy * SPEED * dt
  local mx, my = p.fx // 1000, p.fy // 1000
  p.fx, p.fy = p.fx - mx * 1000, p.fy - my * 1000
  local hit = pda.move(map, p, mx, my)
  local key = pda.objects(map, "key")[1]
  if key.visible and overlaps(p, key) then
    pda.set_object(map, key.index, key.x, key.y, false)
    has_key = true
    pda.tune(1, "T200 O5 C16 E16 G16")
  end
  if has_key and not door_open and (hit.top or hit.bottom or hit.left or hit.right) then
    local d = pda.objects(map, "door")[1]
    local cx, cy = centre(p)
    if math.abs(cx - (d.x + 8)) < 16 and math.abs(cy - (d.y + 8)) < 16 then
      open_door()
      pda.tune(1, "T160 O4 G8 >C8")
    end
  end
  if overlaps(p, pda.objects(map, "chest")[1]) then
    done = true
    pda.save_game(0, nil)
    scene.go("finish", true)
    return
  end
  if slimes_move(dt) then
    return
  end
  cam_x, cam_y = pda.camera(map, p.x, p.y, cam_x, cam_y)
  draw()
end

return play
