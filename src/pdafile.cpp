// pdafile.cpp — see pdafile.h.
#include "pdafile.h"

#include <QFile>
#include <QObject>
#include <QSaveFile>

extern "C" {
#include "os/pkgzip.h"
}

namespace {

quint32 crc32(const QByteArray &d)
{
    quint32 c = 0xFFFFFFFFu;
    for (char ch : d) {
        c ^= static_cast<quint8>(ch);
        for (int k = 0; k < 8; k++) {
            c = (c & 1) ? (c >> 1) ^ 0xEDB88320u : c >> 1;
        }
    }
    return ~c;
}

// Raw DEFLATE (what a ZIP holds): qCompress gives a 4-byte size, a 2-byte zlib header,
// the stream, and a 4-byte Adler-32.
QByteArray deflateRaw(const QByteArray &d)
{
    QByteArray z = qCompress(d, 9);
    return z.size() > 10 ? z.mid(6, z.size() - 10) : QByteArray();
}

void put16(QByteArray &o, quint32 v)
{
    o.append(char(v & 0xFF));
    o.append(char((v >> 8) & 0xFF));
}

void put32(QByteArray &o, quint32 v)
{
    put16(o, v & 0xFFFF);
    put16(o, v >> 16);
}

bool nameOk(const QString &n)
{
    if (n.count('/') > PKGZIP_DEPTH) {
        return false;
    }
    for (const QString &part : n.split('/')) {
        if (part.isEmpty() || part.startsWith('.')) {
            return false;
        }
    }
    for (QChar c : n) {
        if (c.unicode() < 32 || c.unicode() == 127 || c == '\\' || c == ':') {
            return false;
        }
    }
    return true;
}

} // namespace

bool writePdaFile(const QString &dir, const QStringList &files, const QString &out,
                  QString *error)
{
    if (!files.contains("manifest.json")) {
        *error = QObject::tr("The package has no manifest.json.");
        return false;
    }
    if (files.size() > PKGZIP_FILES) {
        *error = QObject::tr("The package has %1 files; the device takes at most %2.")
                     .arg(files.size())
                     .arg(PKGZIP_FILES);
        return false;
    }
    QByteArray zip, central;
    qint64 total = 0;
    for (const QString &rel : files) {
        if (!nameOk(rel)) {
            *error = QObject::tr("%1: a name the device refuses.").arg(rel);
            return false;
        }
        QFile f(dir + "/" + rel);
        if (!f.open(QIODevice::ReadOnly)) {
            *error = QObject::tr("Cannot read %1.").arg(rel);
            return false;
        }
        QByteArray data = f.readAll();
        total += data.size();
        if (total > qint64(PKGZIP_MAX_BYTES)) {
            *error = QObject::tr("The package is over %1 MB unpacked.").arg(PKGZIP_MAX_BYTES >> 20);
            return false;
        }
        QByteArray packed = deflateRaw(data);
        bool deflated = !packed.isEmpty() && packed.size() < data.size();
        const QByteArray &body = deflated ? packed : data;
        QByteArray name = rel.toUtf8();
        quint32 crc = crc32(data), offset = quint32(zip.size());
        auto head = [&](QByteArray &o, quint32 sig, bool isCentral) {
            put32(o, sig);
            if (isCentral) {
                put16(o, 20);
            }
            put16(o, 20);
            put16(o, 0x0800); // UTF-8 names
            put16(o, deflated ? 8 : 0);
            put32(o, 0);
            put32(o, crc);
            put32(o, quint32(body.size()));
            put32(o, quint32(data.size()));
            put16(o, quint32(name.size()));
            put16(o, 0);
        };
        head(zip, 0x04034b50, false);
        zip.append(name).append(body);
        head(central, 0x02014b50, true);
        put16(central, 0); // comment
        put16(central, 0); // disk
        put16(central, 0); // internal attributes
        put32(central, 0); // external attributes
        put32(central, offset);
        central.append(name);
    }
    quint32 dirAt = quint32(zip.size());
    zip.append(central);
    put32(zip, 0x06054b50);
    put32(zip, 0);
    put16(zip, quint32(files.size()));
    put16(zip, quint32(files.size()));
    put32(zip, quint32(central.size()));
    put32(zip, dirAt);
    put16(zip, 0);
    QSaveFile o(out);
    if (!o.open(QIODevice::WriteOnly) || o.write(zip) != zip.size() || !o.commit()) {
        *error = QObject::tr("Cannot write %1.").arg(out);
        return false;
    }
    return true;
}
