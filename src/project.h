// project.h — an app project: a package folder (<id>.pda) with main.lua and
// manifest.json, as the device installs it (os/sdk/README.md, "Packages").
#pragma once

#include <QString>
#include <QStringList>

struct Project {
    QString dir;  // absolute path of the <id>.pda folder
    QString id;   // the folder name without ".pda"
    QString name; // the manifest's "name" (or the id)

    bool isOpen() const
    {
        return !dir.isEmpty();
    }
    QString path(const QString &rel) const
    {
        return dir + "/" + rel;
    }
    QStringList luaFiles() const; // package-relative, main.lua first

    // Opens a package folder; false and *error if it is not one.
    static bool open(const QString &dir, Project *out, QString *error);
    // Makes a new package <parent>/<id>.pda from the template; false and *error on
    // failure (bad id, folder exists, cannot write).
    static bool create(const QString &parent, const QString &id, const QString &name, Project *out,
                       QString *error);
    // The device's rule: 1-24 characters of a-z, 0-9, '-', '_'.
    static bool validId(const QString &id);

    // Copies the package into a card's PDA/apps/ (replacing an older copy, keeping the
    // app's data in PDA/appdata/), as copying it over USB would.
    bool installTo(const QString &cardRoot, QString *error) const;
};

// A place in a package file, from an error message such as
// "tally stopped: tally/main.lua:42: attempt to ..." or "tally/main.lua:3: '=' expected".
struct SourceLocation {
    QString file;    // package-relative ("main.lua", "lib/util.lua")
    int line = 0;    // 1-based; 0 if none was found
    QString message; // what follows "file:line: "
};
SourceLocation findLocation(const QString &text, const QString &id);
