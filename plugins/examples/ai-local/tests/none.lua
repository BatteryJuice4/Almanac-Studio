-- Nothing runs: the panel says what to do.
test.start()
test.wait(2000, function() return not test.ai("chat").status:find("Looking") end)
test.ok(test.ai("chat").status:find("Start one"))
