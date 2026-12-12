// luacheck.h — compiles Lua source with the device's own Lua 5.4 (no running), to find
// syntax errors before an app is run.
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

// Empty if the source compiles; otherwise Lua's message, e.g.
// "tally/main.lua:12: 'end' expected (to close 'function' at line 3) near <eof>"
// (chunk name "<id>/<file>", as on the device, so findLocation() reads it).
QString luaSyntaxError(const QByteArray &source, const QString &chunkName);

// What one of Lua's messages means, in plain words, for someone new to Lua: "" if there is
// nothing to add. `names` are the pda.* calls, for "did you mean".
QString luaHint(const QString &message, const QStringList &names);
