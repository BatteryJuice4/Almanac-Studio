// codeformat.h — Format Document (Edit menu; docs/plugins.md, round 3): lays a source file
// out evenly. Lua with Studio's own formatter (luacode.h), C with clang-format, Rust with
// rustfmt; a .clang-format or rustfmt.toml in the app's folder is followed.
#pragma once

#include <QString>

bool canFormat(const QString &path); // .lua, .c, .h, .rs

// `text` (the file's, saved or not) laid out, in *out. False and *error if it can't be: a
// syntax error, or a tool that isn't installed.
bool formatSource(const QString &path, const QString &text, QString *out, QString *error);
