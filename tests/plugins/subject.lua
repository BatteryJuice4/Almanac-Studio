-- The plugin test_plugins.cpp's pluginTests() tests.
local panel = studio.panel{id = "p", title = "P"}
local function shown(n)
  panel:show{
    {{kind = "label", id = "n", text = tostring(n)}},
    {{kind = "button", text = "More", on = function() shown(n + 1) end},
     {kind = "check", id = "c", on = function(v) print("check", v) end},
     {kind = "choice", id = "o", items = {"x", "y"}, on = function(i, t) print("choice", i, t) end},
     {kind = "field", id = "f", text = "", on = function(t) print("field", t) end}},
  }
end
shown(1)
studio.command{id = "fail", title = "Fail", run = function() error("no") end}
studio.command{id = "write", title = "Write", run = function()
  print(studio.project.write("a/b.txt", "hi"))
  print(studio.project.write("../b.txt", "hi"))
end}
studio.command{id = "ask", title = "Ask", run = function()
  studio.ask("Sure?", {"Yes", "No"}, function(i, label) print("answer", i, label) end)
end}
studio.command{id = "pick", title = "Pick", run = function()
  studio.choose_file("Pick", "*", function(name, data) print("picked", name, data and #data) end)
end}
studio.command{id = "web", title = "Web", run = function()
  for _, u in ipairs{"https://example.test/a", "https://example.test/b"} do
    studio.http(u, {}, function(status, body) print("web", status, body) end)
  end
end}
studio.command{id = "late", title = "Late", run = function()
  studio.later(20, function() print("late") end)
  studio.later(30, function() error("late error") end)
end}
studio.command{id = "dev", title = "Dev", run = function()
  studio.device.tap(3, 4)
  studio.device.key("home")
  studio.device.command("power battery 3500")
  print(pcall(studio.device.command, "screenshot /tmp/x"))
end}
studio.on("before_run", function() return false, "not today" end)
studio.on("saved", function(path) studio.problems.set("s", {{file = path, line = 2, message = "m"}}) end)
