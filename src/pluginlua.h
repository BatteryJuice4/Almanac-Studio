// pluginlua.h — small helpers for the plugins' Lua bindings (plugins.cpp, pluginextra.cpp).
// A binding must not raise a Lua error while a C++ object is alive: errors jump over
// destructors.
#pragma once

#include <QByteArray>
#include <QJsonValue>
#include <QString>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

namespace pluginlua
{
inline QByteArray bytes(lua_State *L, int i)
{
    size_t n = 0;
    const char *s = lua_tolstring(L, i, &n);
    return s ? QByteArray(s, qsizetype(n)) : QByteArray();
}
inline QString str(lua_State *L, int i)
{
    return QString::fromUtf8(bytes(L, i));
}
inline void push(lua_State *L, const QByteArray &b)
{
    lua_pushlstring(L, b.constData(), size_t(b.size()));
}
inline void push(lua_State *L, const QString &s)
{
    push(L, s.toUtf8());
}
// A text field of the table at `t`.
inline QString field(lua_State *L, int t, const char *name)
{
    lua_pushstring(L, name);
    lua_rawget(L, t); // raw: no metamethod can raise an error here
    const QString s = lua_type(L, -1) == LUA_TSTRING ? str(L, -1) : QString();
    lua_pop(L, 1);
    return s;
}

// The value at `i` as JSON. A table with a first entry is an array, else an object
// (an empty one too). False: something JSON can't hold (*why, a constant text).
bool toJson(lua_State *L, int i, QJsonValue *out, const char **why);
// JSON as a Lua value (null: nil). Arrays and objects become tables.
void pushJson(lua_State *L, const QJsonValue &v);
} // namespace pluginlua
