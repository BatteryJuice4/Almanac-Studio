// pdafile.cpp — see pdafile.h.
#include "pdafile.h"

#include <QObject>
#include <QSaveFile>

#include "zipfile.h"

extern "C" {
#include "os/pkgzip.h"
}

bool writePdaFile(const QString &dir, const QStringList &files, const QString &out,
                  QString *error)
{
    if (!files.contains("manifest.json")) {
        *error = QObject::tr("The package has no manifest.json.");
        return false;
    }
    const QByteArray zip =
        zipFiles(dir, files, QString(), {PKGZIP_MAX_BYTES, PKGZIP_FILES, PKGZIP_DEPTH}, error);
    if (zip.isEmpty()) {
        return false;
    }
    QSaveFile o(out);
    if (!o.open(QIODevice::WriteOnly) || o.write(zip) != zip.size() || !o.commit()) {
        *error = QObject::tr("Cannot write %1.").arg(out);
        return false;
    }
    return true;
}
