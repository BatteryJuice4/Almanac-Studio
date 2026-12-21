// starters.h — what a new app can start from (File ▸ New Project): the empty app with one
// button (Project::create), and the folders in starters/, each the same small app in Lua, C
// and Rust. A starter is the new project of its language with the starter's own files put
// over it; its forms' code is made then, by the form designer's own writer.
//
//   starters/<id>/icon.pbm, picture.png (what it looks like; tests/test_starters.cpp makes it)
//   starters/<id>/{lua,c,rust}/...  the files, with %NAME% and %ID% filled in
//   starters/<id>/forms/*.form      the forms, for every language
//   starters/<id>/common/...        files for every language as they are (a game's maps and art;
//                                   tools/mkstarterart.py draws the game starters')
#pragma once

#include <QList>
#include <QString>

#include "project.h"

struct Starter {
    QString id; // "" the empty app
    QString name, about;
    QString picture; // a file, 240 x 240; empty if there is none
    QList<Project::Lang> langs; // the languages it is made in; empty: all three
    QStringList sdkFiles;       // the SDK's files a Lua project gets (sdk/lua/scene.lua: scene.lua)
    bool madeIn(Project::Lang l) const
    {
        return langs.isEmpty() || langs.contains(l);
    }
};
// The starter with this id, or nullptr.
const Starter *findStarter(const QString &id);

// The empty app first.
const QList<Starter> &starters();
// Makes <parent>/<id>.pda from a starter; false and *error as Project::create().
bool createFromStarter(const QString &starter, const QString &parent, const QString &id, const QString &name,
                       Project *out, QString *error, Project::Lang lang);
