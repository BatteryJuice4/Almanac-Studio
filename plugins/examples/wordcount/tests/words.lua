-- The plugin's own functions, without starting it.
local lib = require("lib")
test.equal(lib.words("  two  words "), 2)
test.equal(lib.words(""), 0)
test.equal(lib.base("apples.few"), "apples")
test.equal(lib.base("menu.file"), "menu.file")
test.equal(lib.strings("# no\n a = b = c \r\n"), {{key = "a", text = "b = c", line = 2}})
