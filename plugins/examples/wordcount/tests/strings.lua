-- The linter: long texts and missing keys, then fixed.
test.project{files = {
  ["main.lua"] = "return {}",
  ["lang/en.txt"] = "# English\ntitle = Fruit Stand\napples.one = {1} apple\napples.other = {1} apples\n"
    .. "hello = " .. ("word "):rep(20) .. "\n",
  ["lang/pl.txt"] = "title = Owoce\napples.few = {1} jabłka\n",
}}
test.start()
test.equal(test.problems(), {
  {file = "lang/en.txt", line = 5, level = "warning",
   message = "hello has 99 characters; more than 60 may not fit."},
  {file = "lang/pl.txt", line = 1, level = "error", message = "hello is missing (it is in en.txt)."},
})

test.command("count")
test.equal(test.shown("words", "totals"), "en: 26 words\npl: 3 words")

test.use("words", "longest", "200") -- the warning goes
test.equal(#test.problems(), 1)
