# Run it

This lesson makes **Tally**, a small app that counts things: people at a door, laps, birds.
It takes about twenty minutes, and you need to know nothing beforehand.

In the middle is `main.lua`, your app's code. It is written in a language called Lua. On the
side is a simulated Almanac, which runs your app as the real one would.

Press **F5** to run the app. So far it only shows its name, in the title at the top.

@run Run the app with F5

# Give it your own name

A line like this one tells the device to do something:

```lua
  pda.title("Tally")
```

`pda.title` is *what* to do, and the text between the quotes is what to do it *with*. Change
`Tally` to a name you like, but keep the quotes, then run it again.

@code pda\.title\s*\(\s*"(?!Tally")[^"]+"\s*\) :: Change the title in main.lua
@run Run it again (F5)

# Two buttons

Buttons are made when the app starts, in `app.start()`. Each gets a number, its **id**, so that
you can tell them apart later. Give the two numbers names first. This goes at the very top,
above `local app = {}`:

```lua
local ID_PLUS, ID_MINUS = 1, 2
```

Then the buttons themselves, on new lines below `pda.title`:

```lua
  pda.button{id = ID_MINUS, x = 20, y = 170, w = 90, h = 40, text = "-", font = "large"}
  pda.button{id = ID_PLUS, x = 130, y = 170, w = 90, h = 40, text = "+", font = "large"}
```

`x` and `y` say where a button goes, counted in dots from the top left corner. `w` and `h` are
its width and height. An app has 240 by 240 dots.

@code ID_PLUS\s*,\s*ID_MINUS\s*=\s*\d+\s*,\s*\d+ :: Name the two ids
@code pda\.button\s*\{[^}]*ID_MINUS[^}]*\} :: Make the - button
@code pda\.button\s*\{[^}]*ID_PLUS[^}]*\} :: Make the + button
@run Run it: two buttons that do nothing yet

# Make a mistake on purpose

Everyone makes mistakes while writing code, so here is how Studio shows them. Take away the
last `}` of one of the buttons, and press F5.

The app doesn't start. Studio goes to the line, marks it, and says what it didn't understand.
Sometimes the real mistake is a little above the marked line, because only there did it stop
making sense.

Now put the `}` back (**Ctrl+Z** undoes your last change), and run it again.

@error Run it with the mistake in it
@run Repair it and run it again

# Show a number

The app has to remember how many it has counted. A **variable** is a name for something that
can change. Put this one under the ids, above `local app = {}`:

```lua
local count = 0
```

The device calls `app.draw()` whenever the screen has to be painted. Put this below the `end`
of `app.start()`, above `return app`:

```lua
function app.draw()
  pda.fill_rect(0, 40, pda.SCREEN_W, 110, pda.BG)
  local s = tostring(count)
  pda.text((pda.SCREEN_W - pda.text_width(s, "large")) // 2, 80, s, "large")
end
```

The first line wipes the old number away. `tostring` makes text of the number, and the last
line draws it in the middle: half of the room that is left over goes on each side.

@code local\s+count\s*=\s*\d+ :: Make the variable count
@code function\s+app\.draw\s*\(\s*\)[\s\S]*pda\.text\s*\( :: Draw it in app.draw()
@run Run it: a big 0

# Count

When a button is tapped, the device calls `app.control()` with the button's id. Put this below
`app.draw()`'s `end`, above `return app`:

```lua
function app.control(id)
  if id == ID_PLUS then
    count = count + 1
  elseif id == ID_MINUS and count > 0 then
    count = count - 1
  end
  app.draw()
end
```

`count = count + 1` means: take the count, add one, and call that the count from now on. After
`and` comes a second condition, so that it never goes below 0.

Then run it and tap **+** on the device with the mouse.

@code function\s+app\.control\s*\([\s\S]*count\s*=\s*count\s*\+\s*1 :: Add one in app.control()
@code count\s*=\s*count\s*-\s*1 :: Take one away for the - button
@run Run it
@tap Tap the device

# Remember it

Run the app, count to 3 and run it again: it starts at 0. An app forgets everything when it
closes, unless it writes it to a file.

The device calls `app.stop()` when the app closes. Put this above `return app`:

```lua
function app.stop()
  pda.write("tally.txt", tostring(count))
end
```

And read it back as the first thing in `app.start()`, above `pda.title`:

```lua
  count = tonumber(pda.read("tally.txt") or "") or 0
```

The first time there is no such file: `pda.read` gives back nothing (and a message saying why),
so `or ""` hands `tonumber` an empty text instead, and `or 0` says what to use then.

@code function\s+app\.stop\s*\(\s*\)[\s\S]*pda\.write\s*\( :: Write the count in app.stop()
@code pda\.read\s*\( :: Read it in app.start()
@run Run it
@tap Count a little
@run Run it again: the number is still there

# A menu that asks first

To start again at 0, the app needs a Reset. It isn't used often, so it belongs in the menu. Put
this at the end of `app.start()`, after the buttons:

```lua
  pda.menu{
    {"Options", {10, "Reset", "R"}},
  }
```

10 is this command's id, and R is its shortcut letter. When it's chosen, the device calls
`app.menu()`. Put this above `return app`:

```lua
function app.menu(id)
  if id == 10 and pda.alert("Reset", "Set the count back to 0?", "Reset|Cancel", "confirm") == 1 then
    count = 0
    app.draw()
  end
end
```

`pda.alert` shows a question and waits. Its answer is 1 for the first button. Run the app, then
tap its title, choose Reset and see.

@code pda\.menu\s*\{[\s\S]*Reset :: Make the menu
@code function\s+app\.menu\s*\([\s\S]*pda\.alert\s*\( :: Ask, then set the count to 0
@run Run it
@tap Open the menu: tap the title

# You made an app

It counts, remembers, and asks before it throws something away. That is how the built-in apps
are made, too.

Where to go from here:

- **Its picture:** Project ▸ App Icon draws the icon for the launcher.
- **On a real Almanac:** Project ▸ Install to Card... copies it to the device's card.
- **More for Tally:** the guide's chapter [Your first app](guide:tutorial.md) adds a choice of
  what is counted, and the device's own buttons.
- **Everything else there is:** [Controls](guide:controls.md) shows every kind of button, list and
  field. **F1** on a `pda.` name in the code explains it.
- **Without writing positions by hand:** File ▸ New Project starts an app with a form that
  you draw.
