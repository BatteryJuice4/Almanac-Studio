// packagecheck.cpp — the device's package rules, in one place for Studio.
#include "packagecheck.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QObject>

#include "luacheck.h"
#include "manifest.h"
#include "pbmicon.h"
#include "project.h"

namespace
{
constexpr int kMaxDepth = 3;            // folders inside a package (pkg.c MAX_DEPTH)
constexpr qint64 kBigPackage = 4 << 20; // a hint, not a limit: the card is big, RAM isn't
} // namespace

QVector<PackageIssue> checkPackage(const Project &p, bool forDevice)
{
    QVector<PackageIssue> out;
    auto err = [&out](const QString &f, const QString &m) {
        out.append({PackageIssue::Error, f, m});
    };
    auto warn = [&out](const QString &f, const QString &m) {
        out.append({PackageIssue::Warning, f, m});
    };

    if (p.isNative()) {
        QString bin = forDevice ? p.native : p.hostBinary();
        if (!QFileInfo::exists(p.path(bin))) {
            err(bin, forDevice
                         ? QObject::tr("There is no %1: build the app for the device.").arg(bin)
                         : QObject::tr("There is no %1: build the app.").arg(bin));
        }
    } else if (!QFileInfo::exists(p.path("main.lua"))) {
        err("main.lua", QObject::tr("There is no main.lua."));
    }
    // Manifest
    Manifest m;
    QString e;
    if (!QFileInfo::exists(p.path("manifest.json"))) {
        err("manifest.json",
            QObject::tr("There is no manifest.json: the device won't list the app."));
    } else if (!Manifest::load(p.path("manifest.json"), &m, &e)) {
        err("manifest.json", e);
    } else {
        for (const QString &prob : m.problems()) {
            bool fatal = prob.contains("won't list");
            out.append(
                {fatal ? PackageIssue::Error : PackageIssue::Warning, "manifest.json", prob});
        }
        if (QFileInfo(p.path("manifest.json")).size() > Manifest::kFileMax) {
            err("manifest.json",
                QObject::tr("manifest.json is over 1 KB: the device reads only the first 1 KB."));
        }
    }
    // Icon
    if (QFileInfo::exists(p.path("icon.pbm"))) {
        QFile f(p.path("icon.pbm"));
        PbmIcon icon;
        if (!f.open(QIODevice::ReadOnly) || !PbmIcon::parse(f.readAll(), &icon, &e)) {
            warn("icon.pbm", e + " " + QObject::tr("The launcher will show the generic icon."));
        } else if (icon.width() < 24 || icon.height() < 24) {
            warn("icon.pbm", QObject::tr("The icon is %1 x %2; 24 x 24 to 32 x 32 looks right.")
                                 .arg(icon.width())
                                 .arg(icon.height()));
        }
    } else {
        warn("icon.pbm", QObject::tr("There is no icon: the launcher will show the generic one."));
    }
    // Files: depth, Lua syntax, size
    qint64 total = 0;
    for (const QString &rel : p.packageFiles(forDevice)) {
        QFileInfo fi(p.path(rel));
        if (!p.isNative() || (rel != p.native && rel != p.hostBinary())) {
            total += fi.size(); // the app's code isn't read into its memory like data
        }
        if (rel.count('/') > kMaxDepth) {
            err(rel, QObject::tr("Folders inside a package may go only %1 levels deep (the "
                                 "device's rule): deeper files aren't counted in the app's "
                                 "size, and Delete App may fail to remove them.")
                         .arg(kMaxDepth));
        }
        if (rel.endsWith(".lua") && !p.isNative()) {
            QFile f(fi.filePath());
            if (f.open(QIODevice::ReadOnly)) {
                QString se = luaSyntaxError(f.readAll(), p.id + "/" + rel);
                if (!se.isEmpty()) {
                    err(rel, se);
                }
            }
        }
    }
    if (total > kBigPackage) {
        warn(QString(), QObject::tr("The package is %1 MB: files the app reads are loaded into "
                                    "its 2 MB of memory.")
                            .arg(total / 1048576.0, 0, 'f', 1));
    }
    return out;
}
