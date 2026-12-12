test.start()
test.command("level") -- an app that is no game: nothing is written
test.equal(test.file("levels/1.lua"), nil)

test.project{id = "maze", files = {["levels/1.lua"] = "", ["levels/2.lua"] = ""}}
test.command("level")
local level = test.file("levels/3.lua")
test.ok(level, "levels/3.lua should be there")
local rows = load(level)() -- an app's module returns the level's text
test.equal(select(2, rows:gsub("\n", "")), 9)
test.ok(rows:find("@", 1, true) and rows:find("*", 1, true))
test.equal(test.editor(), "levels/3.lua")
