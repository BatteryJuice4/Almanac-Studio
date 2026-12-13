-- %NAME%: a list that is kept on the card: New, Edit and Delete.
-- Each item is a line of the file list.txt in the app's own folder.

local LIST, NEW, EDIT, DELETE = 1, 2, 3, 4
local FILE = "list.txt"

local items = {}

local app = {}

local function load()
  for line in (pda.read(FILE) or ""):gmatch("[^\n]+") do
    items[#items + 1] = line
  end
end

-- Saved after every change, so that nothing is lost if the battery runs out.
local function save()
  local ok, why = pda.write(FILE, table.concat(items, "\n"))
  if not ok then
    pda.alert("Not Saved", why, "OK", "error")
  end
end

local function show(chosen)
  pda.items(LIST, items)
  pda.set(LIST, chosen)
end

function app.start()
  pda.title("%NAME%")
  pda.list{id = LIST, x = 4, y = 22, w = 232, h = 190, items = {}}
  pda.button{id = NEW, x = 4, y = 218, w = 50, h = 18, text = "New"}
  pda.button{id = EDIT, x = 60, y = 218, w = 50, h = 18, text = "Edit"}
  pda.button{id = DELETE, x = 116, y = 218, w = 60, h = 18, text = "Delete"}
  load()
  show(0)
end

function app.control(id, value)
  if id == NEW then
    local text = pda.prompt("New Item", "Item:", "", "text", 60)
    if text and text ~= "" then
      items[#items + 1] = text
      save()
      show(#items)
    end
    return
  end
  local row = pda.get(LIST) -- the chosen one; 0 if none is
  if row == 0 then
    return
  end
  if id == EDIT then
    local text = pda.prompt("Edit Item", "Item:", items[row], "text", 60)
    if text and text ~= "" then
      items[row] = text
      save()
      show(row)
    end
  elseif id == DELETE then
    if pda.alert("Delete", "Delete \"" .. items[row] .. "\"?", "Delete|Cancel", "confirm") == 1 then
      table.remove(items, row)
      save()
      show(0)
    end
  end
end

return app
