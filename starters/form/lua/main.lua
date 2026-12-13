-- %NAME%: splits a bill. The screen is the form forms/main.form: open it to change it.
-- A control's event calls the function here that is named for it (BILL: app.bill_changed).

local form = require("forms.main")

local app = {}

local function show()
  -- in cents, so that nothing is lost to rounding
  local bill = math.floor((tonumber(pda.get(form.BILL)) or 0) * 100 + 0.5)
  local all = math.max(bill, 0) * (100 + pda.get(form.TIP)) // 100
  local people = pda.get(form.PEOPLE)
  local each = (all + people - 1) // people
  if pda.get(form.ROUND) then
    each = (each + 99) // 100 * 100
  end
  pda.set(form.EACH, ("Each pays %d.%02d"):format(each // 100, each % 100))
end

function app.start()
  form.create(app)
  show()
end

function app.control(id, value, col)
  if form.control(app, id, value, col) then return end
end

function app.bill_changed()
  show()
end

function app.tip_changed(value)
  show()
end

function app.people_changed(value)
  show()
end

function app.round_changed(on)
  show()
end

return app
