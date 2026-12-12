// pluginpackage.cpp — see pluginpackage.h.
#include "pluginpackage.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonObject>
#include <QObject>

#include "plugins.h"
#include "zipfile.h"

static const ZipLimits kLimits{32ll << 20, 1000, 10};

QStringList pluginFiles(const QString &dir)
{
    QStringList out;
    const QDir d(dir);
    QDirIterator it(dir, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString rel = d.relativeFilePath(it.next());
        if (!rel.startsWith("tests/") && !("/" + rel).contains("/.") && !("/" + rel).contains("/__pycache__/")) {
            out << rel;
        }
    }
    out.sort();
    return out;
}

QByteArray packPlugin(const QString &dir, QString *error)
{
    const PluginInfo p = PluginInfo::read(dir);
    if (!p.error.isEmpty()) {
        *error = p.error;
        return {};
    }
    const QByteArray zip = zipFiles(dir, pluginFiles(dir), p.id + "/", kLimits, error);
    if (zip.size() > kPluginPackedMax) {
        *error = QObject::tr("The package is %1 MB; a store takes at most %2.")
                     .arg(double(zip.size()) / (1 << 20), 0, 'f', 1)
                     .arg(kPluginPackedMax >> 20);
        return {};
    }
    return zip;
}

bool unpackPlugin(const QByteArray &zip, const QString &to, QString *error)
{
    if (!unzipTo(zip, to, kLimits, error)) {
        return false;
    }
    // a ZIP made elsewhere doesn't say which files are programs; plugin.json does
    const PluginInfo p = PluginInfo::read(to);
    for (const QJsonValue &h : p.helpers) {
        const QJsonObject files = h.toObject();
        for (auto f = files.constBegin(); f != files.constEnd(); ++f) {
            const QString rel = f.value().toString(), path = to + '/' + rel;
            if (f.key() != "interpreter" && f.key() != "script" && zipNameOk(rel, kLimits.depth) && QFile::exists(path)) {
                QFile::setPermissions(path, QFile::permissions(path) | QFile::ExeOwner | QFile::ExeUser);
            }
        }
    }
    return true;
}
