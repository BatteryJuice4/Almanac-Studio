-- AI on This Computer: a model the user runs themselves, for Studio's AI panel. It looks for
-- a program that offers "chat completions" at the ports such programs use, or at the port
-- in its settings. It has no permission for the internet, so nothing leaves the computer.
local chat = require("chat")

local ports = {11434, 8080, 1234, 8000}
local url            -- where the program was found
local running = {}

local ai = studio.ai_provider{
  id = "chat",
  title = "This Computer",
  sends_to = "a program on this computer",
  send = function(request, reply)
    running[request.id] = chat.ask{
      url = url,
      pictures = studio.setting("pictures", false),
      request = request,
      reply = reply,
      done = function() running[request.id] = nil end,
    }
  end,
  stop = function(id)
    if running[id] then
      running[id]:stop()
      running[id] = nil
    end
  end,
  settings = function() ShowSettings() end,
}

-- Tries each port in turn; then fn(how many models).
local function look(fn)
  local port = studio.setting("port", 0)
  local try = port > 0 and {port} or ports
  local function next_one(i)
    if not try[i] then
      url = nil
      ai:models{}
      ai:status("No program with a model was found on this computer. Start one, then press Settings and Look Again.")
      return fn and fn(0)
    end
    local at = ("http://127.0.0.1:%d/v1"):format(try[i])
    chat.models(at, nil, function(list)
      if not list or #list == 0 then
        return next_one(i + 1)
      end
      url = at
      ai:models(list)
      ai:status(nil)
      if fn then
        fn(#list)
      end
    end)
  end
  next_one(1)
end

local panel -- made the first time it is asked for

function ShowSettings(note)
  panel = panel or studio.panel{id = "settings", title = "AI on This Computer"}
  panel:show{
    {{kind = "label", text = "Port (0 looks at the usual ones)"},
     {kind = "field", id = "port", text = ("%d"):format(studio.setting("port", 0)), on = function(v)
       local p = math.tointeger(tonumber(v)) or 0
       studio.set_setting("port", p > 0 and p < 65536 and p or 0)
     end},
     {kind = "button", text = "Look Again", on = function()
       look(function(n) ShowSettings(n > 0 and ("Found %d at %s."):format(n, url) or "Nothing found.") end)
     end}},
    {{kind = "check", id = "pictures", text = "The model can see pictures",
      checked = studio.setting("pictures", false),
      on = function(v) studio.set_setting("pictures", v) end}},
    {{kind = "label", id = "note", text = note or (url and "Using " .. url) or "Nothing found."}},
  }
  panel:open()
end

ai:status("Looking for a program on this computer...")
look()
