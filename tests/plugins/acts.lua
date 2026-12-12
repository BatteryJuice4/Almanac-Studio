local log = studio.log
local p = studio.panel{id = "count", title = "Word Count", dock = "right"}
local function page(files)
  p:show{
    {{kind = "label", id = "total", text = "Press Count."}},
    {{kind = "button", id = "go", text = "Count", on = function()
        local n = 0
        for _ in studio.project.read("notes.txt"):gmatch("%a+") do n = n + 1 end
        p:set("total", n .. " words")
      end},
     {kind = "check", id = "all", text = "Every file", checked = true,
      on = function(v) log("check", v, p:get("all")) end},
     {kind = "choice", id = "how", items = {"Words", "Letters"}, chosen = 2,
      on = function(i, s) log("choice", i, s) end}},
    {{kind = "field", id = "find", text = "two", on = function(s) log("field", s) end}},
    {{kind = "list", id = "files", items = files, on = function(i, s) studio.project.open(s, 1) page({"again"}) end}},
  }
end
studio.command{id = "test", title = "Test", run = function()
  local i = studio.project.info()
  log(i.id, i.name, i.language)
  log(table.concat(studio.project.files(), " "))
  log(studio.project.read("../secret.txt"))
  log(studio.project.read("nothing.txt"))
  log(studio.project.write("../secret.txt", "x"))
  log(studio.project.write("forms/main.lua", "x"))
  log(studio.project.write(".git/config", "x"))
  log(studio.project.write("made/new.txt", "fresh\n"))
  log(studio.project.read("made/new.txt"))
  page(studio.project.files())
  log(p:get("find"), p:get("how"))
  log(p:get("nothing"))
  log(pcall(p.set, p, "nothing", 1))
  log(pcall(p.show, p, {{{kind = "video"}}}))
  log(pcall(p.show))
  studio.problems.set("words", {{file = "notes.txt", line = 1, level = "error", message = "Too few words"},
                                {message = "No title"}})
end}
studio.command{id = "clear", title = "Clear", run = function()
  studio.problems.set("words", {})
  log(studio.editor.file(), studio.editor.selection())
  log(studio.editor.insert("-- hi\n"))
end}
studio.on("saved", function(f) log("saved", f) end)
studio.on("opened", function(f) log("opened", f) end)
local tries = 0
studio.on("before_run", function()
  tries = tries + 1
  if tries == 1 then return false, "write more words" end
end)
studio.on("started", function() log("started", studio.device.running()) end)
studio.on("stopped", function() log("stopped") end)
studio.command{id = "shapes", title = "Shapes", run = function()
  local s = studio.panel{id = "shapes", title = "Shapes", dock = "right"}
  s:show{
    {{kind = "tree", id = "tree", chosen = 4, on = function(i, t) log("tree", i, t) end, items = {
        {text = "src", open = true, items = {"main.lua", {text = "lib", items = {"words.lua"}}}},
        "README.md"}}},
    {{kind = "picture", id = "pic", project_file = "art/cross.pbm", scale = 8,
      on = function(x, y) log("pixel", x, y) end},
     {kind = "picture", id = "later"}},
  }
  log(s:get("tree"))
  log(s:get("pic"), s:get("later"))
  s:set("tree", 5)
  log(s:get("tree"))
  s:set("later", {data = "P1\n2 1\n1 0\n"})
  log(s:get("later"))
  log(pcall(s.set, s, "later", {project_file = "../secret.txt"}))
  log(pcall(s.set, s, "later", {file = "../secret.txt"}))
  log(pcall(s.set, s, "later", {data = "nothing to see"}))
  log(pcall(s.show, s, {{{kind = "picture", file = "none.png"}}}))
end}
