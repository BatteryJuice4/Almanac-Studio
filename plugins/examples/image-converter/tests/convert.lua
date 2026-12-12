-- The whole way: the command, the file, the question, the helper program and the module.
local png = ("89504e470d0a1a0a0000000d494844520000000800000002080000000040ffc2310000000e49444154789c63608081ff50000023ee07f9dfbf6f1d0000000049454e44ae426082")
  :gsub("%x%x", function(h) return string.char(tonumber(h, 16)) end) -- 8 x 2: a black row, a white one

test.start()
test.command("image")
test.choose_file("My Line.png", png)
test.equal(test.question(), "How wide may it be?")
test.answer(1)
test.ok(test.wait(10000, function() return test.file("art/my_line.lua") end), "the module should be written")

local art = load(test.file("art/my_line.lua"))()
test.equal(art, {w = 8, h = 2, bits = "\255\0"})

-- Not a picture: it says so, and the helper goes on.
test.command("image")
test.choose_file("notes.png", "hello")
test.answer(1)
test.ok(test.wait(10000, function()
  local out = test.output()
  return out[#out] == "notes.png: it is not a PNG file"
end), "it should say what is wrong")
