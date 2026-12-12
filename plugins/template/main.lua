-- %NAME%: a plugin for Almanac Studio.
-- Run (F5) loads it into this Studio, and again after each save. Stop ends it. Open an app
-- while it runs to try it there. The guide's "Plugins for Almanac Studio" has every call.

studio.command{
  id = "hello",
  title = "Say Hello",
  run = function()
    local app = studio.project.info()
    studio.notify("Hello from " .. studio.plugin.name .. (app and ", in " .. app.name or ""))
  end,
}
