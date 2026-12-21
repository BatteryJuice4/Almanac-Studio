-- %NAME%: a platform game. Run and jump through the level (level.tmj, made in Studio's map editor),
-- pick up the gems and find the door. Three scenes (scene.lua): scenes/title.lua, scenes/play.lua and
-- scenes/won.lua. The pictures are hero.tsj and tiles.tsj, drawn in Studio's sprite editor.
local scene = require("scene")
return scene.app{first = "title"}
