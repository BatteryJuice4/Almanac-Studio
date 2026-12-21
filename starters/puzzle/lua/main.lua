-- %NAME%: a box-pushing puzzle. Push every crate onto a mark, a square at a time, in three rooms
-- (level1.tmj ... level3.tmj, made in Studio's map editor: add a room by adding a map). Scenes
-- (scene.lua): scenes/title.lua (the rooms), scenes/play.lua and scenes/solved.lua.
local scene = require("scene")
return scene.app{first = "title"}
