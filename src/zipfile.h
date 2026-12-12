// zipfile.h — the ZIP files packages travel in: an app's .pda (pdafile.h) and a plugin's
// folder on its way to and from a store (pluginpackage.h). Ordinary files only, in a size
// the caller limits: no links, no names that lead out of the folder.
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

struct ZipLimits {
    qint64 bytes; // all files unpacked
    int files;
    int depth; // folders inside folders
};

// A relative name with '/' between folders: none empty or starting with '.', no '\\', ':'
// or control characters.
bool zipNameOk(const QString &name, int depth);
// `files` (relative to `dir`) as a ZIP, each name with `prefix` before it. Empty: *error.
QByteArray zipFiles(const QString &dir, const QStringList &files, const QString &prefix,
                    const ZipLimits &limits, QString *error);
// Unpacks into the empty folder `to`, without the top folder when everything is in one.
bool unzipTo(const QByteArray &zip, const QString &to, const ZipLimits &limits, QString *error);
