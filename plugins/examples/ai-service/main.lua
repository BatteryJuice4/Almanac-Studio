-- AI Service: an AI on the internet for Studio's AI panel. It knows no service by name: the
-- user gives an address, a key from their own account there, and the model. The key is kept
-- in the system's password store, the rest in the plugin's settings.
local chat = require("chat")

local key            -- once it was read from the password store
local running = {}   -- request id -> the web request

local function host(url)
  return url:match("^https://([^/]+)") or "the service"
end

local address = studio.setting("address", "")

local ai = studio.ai_provider{
  id = "chat",
  title = "AI Service",
  sends_to = host(address),
  send = function(request, reply)
    local prices
    local input, output = studio.setting("price_in", 0), studio.setting("price_out", 0)
    if input > 0 or output > 0 then
      prices = {input = input, output = output, currency = studio.setting("currency", "USD")}
    end
    running[request.id] = chat.ask{
      url = address,
      key = key,
      pictures = studio.setting("pictures", true),
      prices = prices,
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

local function update()
  local model = studio.setting("model", "")
  ai:sends_to(host(address))
  ai:models(model ~= "" and {model} or {})
  ai:status(address == "" and "Press Settings and give the service's address."
            or not key and "Press Settings and give your key."
            or model == "" and "Press Settings and choose a model."
            or nil)
end

local panel -- made the first time it is asked for
local found = {}

function ShowSettings(note)
  local model = studio.setting("model", "")
  local chosen = 0
  for i, m in ipairs(found) do
    chosen = m == model and i or chosen
  end
  panel = panel or studio.panel{id = "settings", title = "AI Service"}
  panel:show{
    {{kind = "label", text = "Address"},
     {kind = "field", id = "address", text = address, on = function(v)
       v = v:gsub("%s", ""):gsub("/+$", "")
       if v ~= "" and not v:match("^https://[^/]") then
         return ShowSettings("The address must start with https://")
       end
       -- A key is for one service: it never goes to another address.
       if v ~= address and host(v) ~= host(address) and key then
         key = nil
         studio.secret.set("key", nil)
       end
       address = v
       studio.set_setting("address", v)
       update()
       ShowSettings()
     end}},
    {{kind = "label", text = "Key"},
     {kind = "password", id = "key", text = key or "", on = function(v)
       key = v ~= "" and v or nil
       studio.secret.set("key", key, function(ok, why)
         ShowSettings(not ok and "The key is kept only until Studio closes: " .. why
                      or key and "The key is in this computer's password store." or nil)
       end)
       update()
     end}},
    {{kind = "label", text = "Model"},
     {kind = "field", id = "model", text = model, on = function(v)
       studio.set_setting("model", (v:gsub("%s", "")))
       update()
     end},
     {kind = "button", text = "List Them", on = function()
       if address == "" then
         return ShowSettings("Give the address first.")
       end
       chat.models(address, key, function(list, why)
         found = list or {}
         ShowSettings(why)
       end)
     end}},
    #found > 0 and {{kind = "choice", id = "models", items = found, chosen = chosen,
                     on = function(i)
       studio.set_setting("model", found[i])
       update()
       ShowSettings()
     end}} or {{kind = "label", text = "The service's own pages say which models it has."}},
    {{kind = "check", id = "pictures", text = "The model can see pictures",
      checked = studio.setting("pictures", true),
      on = function(v) studio.set_setting("pictures", v) end}},
    {{kind = "label", text = "Price for a million tokens, read and written (0: not shown)"},
     {kind = "field", id = "price_in", text = ("%g"):format(studio.setting("price_in", 0)),
      on = function(v) studio.set_setting("price_in", tonumber(v) or 0) end},
     {kind = "field", id = "price_out", text = ("%g"):format(studio.setting("price_out", 0)),
      on = function(v) studio.set_setting("price_out", tonumber(v) or 0) end},
     {kind = "field", id = "currency", text = studio.setting("currency", "USD"),
      on = function(v) studio.set_setting("currency", v) end}},
    {{kind = "label", id = "note", text = note or ""}},
  }
  panel:open()
end

update()
studio.secret.get("key", function(value, why)
  key = value
  if why then
    studio.log("The key can't be read: " .. why)
  end
  update()
end)
