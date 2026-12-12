# Suggestions waiting for a decision

Ideas for Almanac Studio that came up while working, which need the user's yes first: they are
big, cost money, reach the network, or change a file format. **Nothing here is built.** The OS's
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
**My advice:** after the `OS_REPO_TOKEN` secret is set and the Windows and macOS builds are
green, start unsigned, and say so on the download page.

## 3. More to start from than one button (2026-12-12)

New Project makes an app with one button that counts. Three more starting points would save most
people their first evening: **a list with records** (add, edit, delete, saved to the card),
**a form** made in the designer with its handlers, and **a drawing or game** with a timer. Each
in Lua first, then C and Rust, with a picture in the New Project window.

**Needs your yes for:** which ones, as they'll be copied into many apps.
**My advice:** yes, the list and the form first.

## 4. A project's screens in one picture (2026-12-12)

A **Map** tab with every form as a small picture and lines between the ones that open each other,
read from the code. Good for seeing an app as a whole, and for GB Studio users, who expect it.

**Needs your yes for:** a big piece of work (a week or so), and it can only follow simple code.
**My advice:** later; first see whether app makers use several forms at all.

## 5. Telling people about new versions (2026-12-12)

Studio could ask GitHub once a week whether there is a newer version, and say so in the status
bar. It would be the first time Studio goes online by itself.

**Needs your yes for:** going online. **My advice:** yes, with a question at first start and a
choice in Preferences; nothing about the user is sent.

## 6. Studio in other languages (2026-12-12)

Its texts are ready for translation (`tr()`), but there are no translations and no way to choose.
**Needs your yes for:** which languages, and who checks them: I can write them, but a person who
speaks the language should read them.
**My advice:** wait until someone offers.
