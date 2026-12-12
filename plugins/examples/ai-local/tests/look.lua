-- The program is found at one of the usual ports.
test.web("http://127.0.0.1:8080/v1/models", 200, [[{"data":[{"id":"small"},{"id":"big"}]}]])
test.start()
test.wait(2000, function() return test.ai("chat").status == "" and #test.ai("chat").models > 0 end)
test.equal(test.ai("chat").models, {"big", "small"})
test.web("http://127.0.0.1:8080/v1/chat/completions", 200,
  'data: {"choices":[{"delta":{"content":"Hi"},"finish_reason":"stop"}]}\n\ndata: [DONE]\n\n')
test.ai("chat", {id = 1, model = "big", system = "", tools = {},
  messages = {{role = "user", content = {{type = "text", text = "Hello"}}}}})
test.wait(1000, function() return #test.ai_said() > 1 end)
test.equal(test.ai_said(), {{type = "text", text = "Hi"}, {type = "done", reason = "stop"}})
