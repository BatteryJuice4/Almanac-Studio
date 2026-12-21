-- %NAME%: a top-down adventure. Walk the garden (world.tmj, made in Studio's map editor), find the
-- key, open the locked door and reach the chest behind it, keeping away from the slimes. Leaving
-- saves the game; the title offers to go on. Scenes (scene.lua): scenes/title.lua, scenes/play.lua
-- and scenes/finish.lua. The pictures are tiles.tsj and people.tsj, from Studio's sprite editor.
local scene = require("scene")
return scene.app{first = "title"}
