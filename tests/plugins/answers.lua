local log = studio.log
local say = function(tag) return function(a, b) log(tag, a, b) end end
studio.command{id = "ask", title = "Ask", run = function()
  studio.ask("Which <b>one</b>?", {"This", "That"}, say("answer"))
  log(pcall(studio.ask, "two", {"x"}, print))
end}
studio.command{id = "file", title = "Choose", run = function() studio.choose_file("A word list", "Text (*.txt)", say("file")) end}
studio.command{id = "web", title = "Web", run = function()
  log(pcall(studio.http, "ftp://x.test/", {}, print))
  studio.http("URL", {headers = {["X-Mine"] = "yes"}, body = "four"}, say("web"))
end}
studio.command{id = "screen", title = "Screen", run = function()
  log(studio.device.screen("pics/shot.png"))
  log(studio.device.screen("shot.txt"))
  for _, c in ipairs{"power battery 3500", "screenshot /tmp/x.png", "copydir /etc /sd/x", " screenshot x",
                     "app memo\nscreenshot x", "\"screenshot\" x", "web serve a b /etc/passwd"} do
    log((pcall(studio.device.command, c)))
  end
end}
local h
studio.command{id = "help", title = "Help", run = function()
  log(studio.helper("nothing"))
  log(studio.helper("outside"))
  h = studio.helper("count")
  h:on("progress", function(p) log("progress", p.done) end)
  h:call("count", {text = "one two three"}, function(r, e) log("count", r and r.words, e) end)
  h:call("oops", nil, say("oops"))
  h:call("sleep", nil, say("sleep"))
end}
studio.command{id = "stop", title = "Stop It", run = function() h:call("die") end}
studio.command{id = "late", title = "Late", run = function() h:call("count", {}, say("late")) end}
