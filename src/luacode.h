// luacode.h — reading Lua source without running it, for two things the editor does (user's
// plan, 2026-12-11, docs/plugins.md round 3): Format Document and Rename. Both work on
// source the device's Lua accepts (luacheck.h); nothing here knows about windows.
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

struct LuaToken {
    enum Type { Name, Keyword, Number, String, Symbol, Comment } type;
    int pos, length; // in the source
    int line;        // of its first character, from 1
    QString text;
};
// The tokens, comments included. Meant for valid source; on a broken string or comment it
// takes the rest as one token.
QList<LuaToken> luaTokens(const QString &source);

// The source laid out evenly: indentation by what encloses each line (in the file's own
// step, 2 spaces for a file without one), spaces around operators and after commas, no
// spaces at line ends, one blank line at most between lines. Lines are never split or
// joined, and strings and comments keep their text. Empty and *error if the source has a
// syntax error.
QString formatLua(const QString &source, QString *error);

struct LuaSymbol {
    enum Kind { None, Local, Global, Field, Label } kind = None;
    QString name;
};

// A place in a file where a name is. `sure` is false where the name may be another one
// spelled the same (a field of some other table).
struct CodePlace {
    QString rel;
    int line = 0, col = 0, length = 0; // line from 1, col from 0
    bool sure = true;
    QString lineText;
};

struct LuaFile {
    QString rel, text;
};

// The name at `pos` of `files[at]`, and every place it is: a local's scope, a global's or a
// field's everywhere in the files. Files with syntax errors are left out and named in
// *skipped. A name that isn't the app's (pda.*, Lua's own, the callbacks the OS calls) gives
// an empty list and *error.
QList<CodePlace> luaPlaces(const QList<LuaFile> &files, int at, int pos, LuaSymbol *symbol,
                           QStringList *skipped, QString *error);

// Whether giving those places `name` keeps every name's meaning: no other variable of that
// name is caught or hides it. Empty if so, else why not.
QString luaRenameProblem(const QList<LuaFile> &files, const LuaSymbol &symbol,
                         const QList<CodePlace> &places, const QString &name);

bool validLuaName(const QString &name); // and not a keyword

// `text` with each of the places that are in `rel` changed to `name`.
QString renamePlaces(const QString &rel, const QString &text, const QList<CodePlace> &places,
                     const QString &name);
