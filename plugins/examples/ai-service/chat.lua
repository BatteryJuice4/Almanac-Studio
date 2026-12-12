-- chat.lua: the "chat completions" way of talking to an AI, which many services and many
-- programs for models on your own computer understand. Both AI examples have this same file.
--
--   chat.ask{url=, key=, model=, pictures=, prices=, request=, reply=, done=}
--
-- sends Studio's request and gives the reply what comes back, part by part.
local chat = {}

-- Studio's content (texts and pictures) as this format has it.
local function parts(content, pictures)
  local out, texts = {}, {}
  for _, c in ipairs(content) do
    if c.type == "text" then
      out[#out + 1] = {type = "text", text = c.text}
      texts[#texts + 1] = c.text
    elseif c.type == "image" and pictures then
      out[#out + 1] = {type = "image_url",
                       image_url = {url = "data:" .. c.mime .. ";base64," .. c.data}}
    elseif c.type == "image" then
      out[#out + 1] = {type = "text", text = "(a picture, which this AI can't see)"}
      texts[#texts + 1] = out[#out].text
    end
  end
  return out, table.concat(texts, "\n")
end

function chat.messages(request, pictures)
  local out = {{role = "system", content = request.system}}
  for _, m in ipairs(request.messages) do
    if m.role == "user" then
      out[#out + 1] = {role = "user", content = (parts(m.content, pictures))}
    elseif m.role == "assistant" then
      local _, text = parts(m.content)
      local calls = {}
      for _, c in ipairs(m.content) do
        if c.type == "tool_call" then
          calls[#calls + 1] = {id = c.id, type = "function",
                               ["function"] = {name = c.name,
                                               arguments = studio.json.encode(c.arguments)}}
        end
      end
      out[#out + 1] = {role = "assistant", content = text,
                       tool_calls = #calls > 0 and calls or nil}
    else -- "tool": one message for each result. Pictures can only come from the user.
      local seen = {}
      for _, r in ipairs(m.content) do
        local all, text = parts(r.content, pictures)
        for _, p in ipairs(all) do
          if p.type == "image_url" then
            seen[#seen + 1] = {type = "text", text = "The picture from " .. r.name .. ":"}
            seen[#seen + 1] = p
            text = text .. "\n(the picture follows)"
          end
        end
        out[#out + 1] = {role = "tool", tool_call_id = r.id,
                         content = (r.error and "Error: " or "") .. text}
      end
      if #seen > 0 then
        out[#out + 1] = {role = "user", content = seen}
      end
    end
  end
  return out
end

function chat.tools(request)
  local out = {}
  for _, t in ipairs(request.tools) do
    out[#out + 1] = {type = "function",
                     ["function"] = {name = t.name, description = t.description,
                                     parameters = t.schema}}
  end
  return #out > 0 and out or nil
end

-- What went wrong, from a status and what the service said.
local function why(status, body)
  if not status then
    return body
  end
  local said = studio.json.decode(body)
  local e = type(said) == "table" and (said.error or said.message)
  e = type(e) == "table" and e.message or e
  return ("The service answered %d: %s"):format(status, type(e) == "string" and e or body:sub(1, 300))
end
chat.why = why

-- Reads the answer's lines ("data: {...}"), which come in pieces cut anywhere.
local function reader(reply, prices)
  local rest, calls, finish, ended = "", {}, nil, false
  local r = {}
  local function event(e)
    local c = type(e.choices) == "table" and e.choices[1]
    if c then
      local d = c.delta or c.message or {}
      if type(d.content) == "string" and d.content ~= "" then
        reply:text(d.content)
      end
      for i, t in ipairs(d.tool_calls or {}) do
        local n = (t.index or i - 1) + 1
        local f = t["function"] or {}
        calls[n] = calls[n] or {id = "", name = "", arguments = ""}
        calls[n].id = t.id or calls[n].id
        calls[n].name = f.name or calls[n].name
        calls[n].arguments = calls[n].arguments .. (f.arguments or "")
      end
      finish = c.finish_reason or finish
    end
    if type(e.usage) == "table" then
      local input, output = e.usage.prompt_tokens or 0, e.usage.completion_tokens or 0
      r.usage = {input = input, output = output}
      if prices then
        r.usage.cost = (input * prices.input + output * prices.output) / 1e6
        r.usage.currency = prices.currency
      end
    end
    if e.error then
      r.failed = why(200, studio.json.encode(e))
    end
  end
  function r.feed(part)
    rest = rest .. part
    while true do
      local line, after = rest:match("^([^\n]*)\n()")
      if not line then
        break
      end
      rest = rest:sub(after)
      local data = line:match("^data:%s*(.-)%s*$")
      if data == "[DONE]" then
        ended = true
      elseif data and data ~= "" then
        local e = studio.json.decode(data)
        if type(e) == "table" then
          event(e)
        end
      end
    end
  end
  function r.finish()
    if rest ~= "" then
      r.feed("\n")
    end
    if r.usage then
      reply:usage(r.usage)
    end
    if r.failed or not (ended or finish) then
      return reply:fail(r.failed or "The answer broke off.")
    end
    for n = 1, 100 do
      local t = calls[n]
      if not t then
        break
      end
      reply:tool_call{id = t.id ~= "" and t.id or "call-" .. n, name = t.name,
                      arguments = t.arguments}
    end
    reply:done(finish == "length" and "length" or "stop")
  end
  return r
end

-- Returns the web request, to stop it.
function chat.ask(o)
  local headers = {["Content-Type"] = "application/json"}
  if o.key then
    headers["Authorization"] = "Bearer " .. o.key
  end
  local r = reader(o.reply, o.prices)
  return studio.http(o.url .. "/chat/completions", {
    headers = headers,
    timeout = 600,
    body = studio.json.encode{
      model = o.request.model,
      messages = chat.messages(o.request, o.pictures),
      tools = chat.tools(o.request),
      stream = true,
      stream_options = {include_usage = true},
    },
    stream = r.feed,
  }, function(status, body)
    if o.done then
      o.done()
    end
    if not status or status >= 300 then
      return o.reply:fail(why(status, body))
    end
    r.finish()
  end)
end

-- The models the service has, as a list of names; or nil and why not.
function chat.models(url, key, fn)
  return studio.http(url .. "/models",
    {headers = key and {["Authorization"] = "Bearer " .. key} or {}, timeout = 15},
    function(status, body)
      local said = status == 200 and studio.json.decode(body)
      local list = type(said) == "table" and said.data
      if type(list) ~= "table" then
        return fn(nil, status == 200 and "It sent no list of models." or why(status, body))
      end
      local names = {}
      for _, m in ipairs(list) do
        names[#names + 1] = type(m) == "table" and m.id or nil
      end
      table.sort(names)
      fn(names)
    end)
end

return chat
