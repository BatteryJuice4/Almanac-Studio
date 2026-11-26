// luacheck.h — compiles Lua source with the device's own Lua 5.4 (no running), to find
// syntax errors before an app is run.
#pragma once

#include <QByteArray>
#include <QString>

// Empty if the source compiles; otherwise Lua's message, e.g.
// "tally/main.lua:12: 'end' expected (to close 'function' at line 3) near <eof>"
// (chunk name "<id>/<file>", as on the device, so findLocation() reads it).
QString luaSyntaxError(const QByteArray &source, const QString &chunkName);
