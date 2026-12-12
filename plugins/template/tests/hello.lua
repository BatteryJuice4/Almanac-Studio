-- A test of the plugin, with a pretend project (Run > Run Tests).
test.project{name = "Tally"}
test.start()
test.command("hello")
local out = test.output()
test.ok(out[#out]:find("in Tally", 1, true), "it should name the open app")
