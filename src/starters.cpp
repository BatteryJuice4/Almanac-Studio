// starters.cpp — see starters.h.
#include "starters.h"
#include "places.h"

#include "formcode.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QObject>

namespace
{
QString folder(const QString &starter)
{
    return studioDir() + "/starters/" + starter;
}

// Every file under `from` into the project, over what is there.
bool overlay(const QString &from, const Project &p, const QString &name, QString *error)
{
    QDirIterator it(from, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QFile in(it.next());
        const QString to = p.path(QDir(from).relativeFilePath(in.fileName()));
        QFile out(to);
        QDir().mkpath(QFileInfo(to).path());
        if (!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            *error = QObject::tr("Cannot write %1.").arg(to);
            return false;
        }
        const QByteArray data = Project::fillTemplate(in.readAll(), p.id, name);
        if (out.write(data) != data.size() || !out.flush()) {
            *error = QObject::tr("Cannot write %1.").arg(to);
            return false;
        }
    }
    return true;
}
} // namespace

const QList<Starter> &starters()
{
    static const QList<Starter> all = [] {
        QList<Starter> l{
            {"", QObject::tr("Empty app"), QObject::tr("One button that counts. The shortest start."), {}},
            {"list", QObject::tr("A list that is kept"),
             QObject::tr("Items to add, change and delete, saved in a file on the card."), {}},
            {"form", QObject::tr("A form"),
             QObject::tr("A screen made with the form designer: fields and switches, and a result worked out from "
                         "them."),
             {}},
            {"game", QObject::tr("A drawing and a timer"),
             QObject::tr("A small game that draws its own screen and moves by itself."), {}},
            // The game starters (the OS's docs/games.md): Tiled maps, sprite sheets, scenes.
            {"platformer", QObject::tr("A platform game"),
             QObject::tr("Run and jump through a level made in the map editor, picking up gems: a title, the "
                         "level and the end as scenes, a best time kept."),
             {}, {Project::Lang::Lua, Project::Lang::Rust}, {"lua/scene.lua"}},
            {"adventure", QObject::tr("A top-down adventure"),
             QObject::tr("Walk a garden seen from above, find the key for the locked door and the chest behind it, "
                         "with slimes that follow you. Saved when you leave."),
             {}, {Project::Lang::Lua, Project::Lang::Rust}, {"lua/scene.lua"}},
            {"puzzle", QObject::tr("A box-pushing puzzle"),
             QObject::tr("Push the crates onto their marks, a square at a time, in three rooms made in the map "
                         "editor; undo, and the fewest moves kept."),
             {}, {Project::Lang::Lua, Project::Lang::Rust}, {"lua/scene.lua"}},
        };
        for (Starter &s : l) {
            const QString pic = folder(s.id.isEmpty() ? "empty" : s.id) + "/picture.png";
            s.picture = QFileInfo::exists(pic) ? pic : QString();
        }
        return l;
    }();
    return all;
}

const Starter *findStarter(const QString &id)
{
    for (const Starter &s : starters()) {
        if (s.id == id) {
            return &s;
        }
    }
    return nullptr;
}

bool createFromStarter(const QString &starter, const QString &parent, const QString &id, const QString &name,
                       Project *out, QString *error, Project::Lang lang)
{
    Project p;
    if (!Project::create(parent, id, name, &p, error, lang)) {
        return false;
    }
    if (starter.isEmpty()) {
        *out = p;
        return true;
    }
    const QString shown = name.trimmed().isEmpty() ? id : name.trimmed();
    const QString from = folder(starter);
    const Starter *known = findStarter(starter);
    if (known && !known->madeIn(lang)) {
        QDir(p.dir).removeRecursively(); // made a moment ago, by us
        *error = QObject::tr("This starter is not made in that language.");
        return false;
    }
    const QString sub = lang == Project::Lang::C ? "/c" : lang == Project::Lang::Rust ? "/rust" : "/lua";
    bool ok = QFileInfo::exists(from + sub);
    if (!ok) {
        *error = QObject::tr("The starter is missing (%1).").arg(from);
    }
    ok = ok && overlay(from + sub, p, shown, error);
    if (ok && QFileInfo::exists(from + "/common")) { // as they are: pictures, maps
        QDirIterator it(from + "/common", QDir::Files, QDirIterator::Subdirectories);
        while (ok && it.hasNext()) {
            const QString f = it.next(), to = p.path(QDir(from + "/common").relativeFilePath(f));
            QDir().mkpath(QFileInfo(to).path());
            QFile::remove(to);
            ok = QFile::copy(f, to);
            QFile::setPermissions(to, QFile::permissions(to) | QFile::WriteOwner);
            if (!ok) {
                *error = QObject::tr("Cannot write %1.").arg(to);
            }
        }
    }
    if (ok && known && lang == Project::Lang::Lua) {
        for (const QString &f : known->sdkFiles) {
            const QString src = osDir() + "/sdk/" + f, to = p.path(QFileInfo(f).fileName());
            QFile::remove(to);
            ok = QFile::copy(src, to);
            QFile::setPermissions(to, QFile::permissions(to) | QFile::WriteOwner);
            if (!ok) {
                *error = QObject::tr("The SDK's %1 is missing.").arg(f);
                break;
            }
        }
    }
    if (ok && QFileInfo::exists(from + "/icon.pbm")) {
        QFile::remove(p.path("icon.pbm"));
        ok = QFile::copy(from + "/icon.pbm", p.path("icon.pbm"));
        QFile::setPermissions(p.path("icon.pbm"), QFile::permissions(p.path("icon.pbm")) | QFile::WriteOwner);
    }
    for (const QFileInfo &f : QDir(from + "/forms").entryInfoList({"*.form"}, QDir::Files, QDir::Name)) {
        QFile in(f.absoluteFilePath());
        Form form;
        ok = ok && in.open(QIODevice::ReadOnly) && Form::fromJson(in.readAll(), &form, error);
        form.title.replace("%NAME%", shown);
        ok = ok && saveForm(p, f.completeBaseName(), form, error);
    }
    if (!ok) {
        QDir(p.dir).removeRecursively(); // made a moment ago, by us
        return false;
    }
    return Project::open(p.dir, out, error); // (the files are others now)
}
