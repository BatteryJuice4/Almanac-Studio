# Suggestions waiting for a decision

Ideas for Almanac Studio that came up while working, which need the user's yes first: they are
big, cost money, reach the network, or change a file format. **Nothing here is built.** The user went
over the list on 2026-12-12 (the OS's `docs/decisions.md`): downloads are agreed and come once the Windows and macOS builds are green; the rest is for later. The OS's
and Desktop's are in those repositories' own `docs/suggestions.md`.

## 1. Run on a real Almanac over USB (2026-12-12)

Today: Install to Card, unplug, find the app on the device, tap it. With the device plugged in,
**Run on Device** could build, copy and start the app, with the device's log and errors in Output,
as Run does on the simulated one.

**Needs:** the board, and two new commands on the firmware's USB console (receive a package,
start an app), with the same checks as an install from the card. Only while the user has allowed
it on the device (a new setting, off by default), or any PC it charges from could put apps on it.
**Needs your yes for:** the console commands and the setting.
**My advice:** yes, once the Rev 0 board works. It's what app makers will use most.

## 2. Downloads people can install (2026-12-12)

Studio has to be built from source today, which most app makers won't do. An AppImage for Linux,
an installer for Windows and a disk image for macOS, made by GitHub when a version is tagged.

**Needs your yes for:** publishing releases; and signing, which costs money: without it Windows
warns and macOS refuses until the user allows it by hand (an Apple developer account is about
$99 a year, a Windows certificate often more). Linux needs neither.
**My advice:** after the Windows and macOS builds are
green, start unsigned, and say so on the download page.

## 3. A project's screens in one picture (2026-12-12)

A **Map** tab with every form as a small picture and lines between the ones that open each other,
read from the code. Good for seeing an app as a whole, and for GB Studio users, who expect it.

**Needs your yes for:** a big piece of work (a week or so), and it can only follow simple code.
**My advice:** later; first see whether app makers use several forms at all.

## 4. Studio in other languages (2026-12-12)

Its texts are ready for translation (`tr()`), but there are no translations and no way to choose.
**Needs your yes for:** which languages, and who checks them: I can write them, but a person who
speaks the language should read them.
**My advice:** wait until someone offers.

## 5. What an app costs on the device, checked by tests (2026-12-13)

The OS was made faster with a list of what every step costs (instructions, display, card). Studio
shows speed while an app runs, but nothing notices when a change makes it slower. A test could
keep a figure for each step beside its pictures, and the Tests tab would show "opening the list: 3
times slower than before".

**Needs your yes for:** a new file beside an app's tests. **My advice:** yes, the one I'd build
first: most app makers won't think of it, and the device's chip isn't fast.

## 6. Try it with a full card (2026-12-13)

Apps are tried with three records and fail with three thousand: that is how a fault in
the OS's Find was found. Device ▸ Fill the Card would put made-up contacts, events, memos and
to-dos on the simulated device.

**Needs your yes for:** nothing but the time. **My advice:** yes, with 5.

## 7. Go back to an earlier moment (2026-12-13)

A bar under the device with the last minute's screens and events; a click shows what the app's
variables were then. For "it was right a moment ago".

**Needs your yes for:** a big piece of work, and for Lua only. **My advice:** later.

## 8. A first app, step by step, inside Studio (2026-12-13)

The guide's first chapter as a lesson: Studio says what to do next, looks whether it is done, and
goes on. For people who never made an app.

**Needs your yes for:** the text's tone and the app it makes. **My advice:** yes, once people can
download Studio.
