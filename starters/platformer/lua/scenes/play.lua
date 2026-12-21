-- The level: the hero runs (left and right, or the pen at the screen's sides), jumps (A, up, or the
-- pen near the top), picks up gems and leaves by the door. Thorns and the gap send it back.
local scene = require("scene")
local play = {}
local map, hero, walk, info
local box_dx, box_dy -- the hero's box inside its frame (hero.tsj's collision box)
local p, start, cam_x, cam_y, gems, total, clock, time_ms, started
local shown -- what the screen shows, to draw only when it changes

local RUN, JUMP, GRAVITY, FALL = 80, -380, 900, 300 -- pixels a second (a second)

local function overlaps(a, o)
  return a.x < o.x + o.w and o.x < a.x + a.w and a.y < o.y + o.h and o.y < a.y + a.h
end

local function frame_now()
  if not p.ground then
    return 3
  elseif p.vx ~= 0 then
    return pda.anim_frame(hero, walk, clock)
  end
  return 0
end

local function draw()
  pda.clear(pda.WHITE)
  pda.draw_map(map, cam_x, cam_y)
  pda.draw_frame(hero, frame_now(), p.x - box_dx - cam_x, p.y - box_dy - cam_y, p.face)
  pda.draw_particles(cam_x, cam_y)
  pda.fill_rect(0, 0, pda.SCREEN_W, 12, pda.WHITE)
  pda.text(2, 1, "Gems: " .. gems .. " of " .. total, "small", pda.BLACK)
  local t = time_ms // 1000 .. " s"
  pda.text(pda.SCREEN_W - pda.text_width(t, "small") - 2, 1, t, "small", pda.BLACK)
end
play.draw = draw

local function back_to_start()
  pda.particles(p.x + p.w // 2, p.y + p.h // 2, 16, {speed = 80, life = 400, gravity = 200, size = 2, color = pda.BLACK})
  pda.tune(2, "T200 O4 C16 <G16")
  p.x, p.y, p.vx, p.vy, p.fx, p.fy = start.x, start.y, 0, 0, 0, 0
end

local function hurts()
  local col, row = (p.x + p.w // 2) // info.tile_w, (p.y + p.h - 1) // info.tile_h
  local t = pda.tile(map, 1, col, row)
  return t ~= 0 and pda.tile_prop(map, t, "hurts") == true
end

function play.enter()
  map = assert(pda.load_map("pkg:level.tmj"))
  hero = assert(pda.load_sheet("pkg:hero.tsj"))
  walk = pda.anim(hero, "walk")
  info = pda.map_info(map)
  local _, _, w, h
  box_dx, box_dy, w, h = pda.frame_box(hero, 0)
  local s = pda.objects(map, "player")[1]
  start = {x = s.x, y = s.y - h}
  p = {x = start.x, y = start.y, w = w, h = h, vx = 0, vy = 0, fx = 0, fy = 0, ground = false, face = ""}
  gems, total, clock, time_ms, started = 0, #pda.objects(map, "gem"), 0, 0, false
  cam_x, cam_y = pda.camera(map, p.x + p.w // 2, p.y + p.h // 2, 0, 0)
  pda.frames(30)
end

function play.leave()
  pda.free_map(map)
  pda.clear_particles()
end

function play.frame(dt)
  local pad = pda.pad()
  local left, right, jump = pad.left, pad.right, pad.a or pad.up
  local px, py = pda.pen()
  if px then
    if py < 80 then
      jump = true
    elseif px < pda.SCREEN_W // 3 then
      left = true
    elseif px >= pda.SCREEN_W * 2 // 3 then
      right = true
    end
  end
  p.vx = (right and 1 or 0) - (left and 1 or 0)
  started = started or p.vx ~= 0 or jump
  if started then
    time_ms = time_ms + dt
  end
  clock = clock + dt
  if p.vx ~= 0 then
    p.face = p.vx < 0 and "x" or ""
  end
  if jump and p.ground then
    p.vy = JUMP
    pda.tune(1, "T200 O5 C16 G16")
  end
  p.vy = math.min(p.vy + GRAVITY * dt // 1000, FALL)
  p.fx = p.fx + p.vx * RUN * dt -- in 1/1000 pixel
  p.fy = p.fy + p.vy * dt
  local dx, dy = p.fx // 1000, p.fy // 1000
  p.fx, p.fy = p.fx - dx * 1000, p.fy - dy * 1000
  local hit = pda.move(map, p, dx, dy)
  if hit.bottom or hit.top then
    p.vy = 0
  end
  p.ground = hit.bottom
  if hurts() or p.y > info.h then
    back_to_start()
  end
  for _, o in ipairs(pda.objects(map, "gem")) do
    if o.visible and overlaps(p, o) then
      pda.set_object(map, o.index, o.x, o.y, false)
      gems = gems + 1
      pda.particles(o.x + 8, o.y + 8, 12, {speed = 60, life = 400, gravity = 120, size = 2, color = pda.BLACK})
      pda.tune(2, "T240 O6 E32 A32")
    end
  end
  local door = pda.objects(map, "door")[1]
  if overlaps(p, door) then
    scene.go("won", gems, total, time_ms // 1000)
    return
  end
  local sparks = pda.step_particles(dt)
  cam_x, cam_y = pda.camera(map, p.x + p.w // 2, p.y + p.h // 2, cam_x, cam_y)
  local now = table.concat({p.x, p.y, cam_x, cam_y, frame_now(), p.face, gems, time_ms // 1000}, ",")
  if now ~= shown or sparks > 0 then -- the screen changes only when something on it does
    shown = now
    draw()
  end
end

return play
