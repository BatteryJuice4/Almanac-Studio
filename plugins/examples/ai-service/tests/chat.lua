-- One question, a tool call and its answer, against a pretend service.
test.secret("key", "my-key")
studio.set_setting("address", "https://ai.example/v1")
studio.set_setting("model", "one")
studio.set_setting("price_in", 2)
studio.set_setting("price_out", 10)
test.start()
test.wait(1000, function() return test.ai("chat").status == "" end)
test.equal(test.ai("chat").sends_to, "ai.example")
test.equal(test.ai("chat").models, {"one"})

test.web("https://ai.example/v1/chat/completions", 200, table.concat({
  [[data: {"choices":[{"delta":{"role":"assistant","content":"Let me "}}]}]],
  [[data: {"choices":[{"delta":{"content":"look: é."}}]}]],
  [[data: {"choices":[{"delta":{"tool_calls":[{"index":0,"id":"c1","function":{"name":"read_file","arguments":"{\"pa"}}]}}]}]],
  [[data: {"choices":[{"delta":{"tool_calls":[{"index":0,"function":{"arguments":"th\":\"main.lua\"}"}}]},"finish_reason":"tool_calls"}]}]],
  [[data: {"choices":[],"usage":{"prompt_tokens":1000,"completion_tokens":100}}]],
  "data: [DONE]", ""}, "\n\n"))

local request = {
  id = 1, model = "one", system = "Be brief.",
  messages = {
    {role = "user", content = {{type = "text", text = "What is this?"}}},
    {role = "assistant", content = {
      {type = "tool_call", id = "c0", name = "screenshot", arguments = {}}}},
    {role = "tool", content = {
      {type = "tool_result", id = "c0", name = "screenshot", error = false, content = {
        {type = "text", text = "The screen:"},
        {type = "image", mime = "image/png", data = "QUJD"}}}}},
  },
  tools = {{name = "read_file", description = "Reads", schema = {type = "object"}}},
}
test.ai("chat", request)
test.wait(1000, function()
  local said = test.ai_said()
  return #said > 0 and said[#said].type == "done"
end)

local text, call, usage = "", nil, nil
for _, e in ipairs(test.ai_said()) do
  if e.type == "text" then text = text .. e.text end
  if e.type == "tool_call" then call = e end
  if e.type == "usage" then usage = e end
end
test.equal(text, "Let me look: é.")
test.equal(call.name, "read_file")
test.equal(call.arguments, {path = "main.lua"})
test.equal(usage.cost, 0.003)

local sent = test.requests()[1]
test.equal(sent.headers["Authorization"], "Bearer my-key")
local body = studio.json.decode(sent.body)
test.equal(body.messages[1], {role = "system", content = "Be brief."})
test.equal(body.messages[4].role, "tool")
test.equal(body.messages[5].content[2].image_url.url, "data:image/png;base64,QUJD")
test.equal(body.tools[1]["function"].name, "read_file")

-- The service says no.
test.web("https://ai.example/v1/chat/completions", 401, [[{"error":{"message":"Wrong key"}}]])
test.ai("chat", request)
test.wait(1000, function() return #test.ai_said() > 0 end)
test.equal(test.ai_said(), {{type = "failed", message = "The service answered 401: Wrong key"}})

-- Another address never gets this one's key.
ShowSettings()
test.use("settings", "address", "https://other.example/v1")
test.equal(test.secret("key"), nil)
test.ok(test.ai("chat").status ~= "")
test.equal(test.ai("chat").sends_to, "other.example")
