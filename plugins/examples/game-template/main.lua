-- Game Template: the folder templates/projects/Game appears in New Project while this plugin
-- is on. The plugin itself only adds levels to a game made from it.

local EMPTY = [==[
return [[
##########
#@.......#
#........#
#........#
#........#
#........#
#........#
#.......*#
##########
]]
]==]

studio.command{id = "level", title = "New Level", menu = "Project", run = function()
  local app = studio.project.info()
  if not app then
    return studio.notify("Open a game first.")
  end
  local have = {}
  for _, path in ipairs(studio.project.files()) do
    have[path] = true
  end
  if not have["levels/1.lua"] then
    return studio.notify("This app isn't a game made from the template: it has no levels/1.lua.")
  end
  local n = 1
  while have[("levels/%d.lua"):format(n)] do
    n = n + 1
  end
  local path = ("levels/%d.lua"):format(n)
  local ok, why = studio.project.write(path, EMPTY)
  if not ok then
    return studio.notify(why)
  end
  studio.project.open(path)
  studio.notify(path .. " added: # walls, @ the player, * the way out.")
end}
