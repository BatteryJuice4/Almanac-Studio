// zipfile.cpp — see zipfile.h.
#include "zipfile.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QSet>

#include <cstring>
#include <memory>

extern "C" {
#include "os/inflate.h"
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

quint32 get(const QByteArray &d, qint64 at, int bytes)
{
    quint32 v = 0;
    for (int i = 0; i < bytes; i++) {
        v |= quint32(static_cast<quint8>(d[at + i])) << (8 * i);
    }
    return v;
}

struct Input {
    const char *at;
    qint64 left;
};

int readSome(void *ctx, uint8_t *buf, int cap)
{
    auto *in = static_cast<Input *>(ctx);
    const int n = int(qMin(in->left, qint64(cap)));
    memcpy(buf, in->at, size_t(n));
    in->at += n;
    in->left -= n;
    return n;
}

struct Output {
    QByteArray data;
    qint64 most;
};

int writeSome(void *ctx, const uint8_t *data, int n)
{
    auto *out = static_cast<Output *>(ctx);
    if (out->data.size() + n > out->most) {
        return -1; // more than the directory said
    }
    out->data.append(reinterpret_cast<const char *>(data), n);
    return 0;
}
} // namespace

bool zipNameOk(const QString &n, int depth)
{
    if (n.count('/') > depth) {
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

QByteArray zipFiles(const QString &dir, const QStringList &files, const QString &prefix,
                    const ZipLimits &limits, QString *error)
{
    if (files.size() > limits.files) {
        *error = QObject::tr("The package has %1 files; at most %2 are allowed.")
                     .arg(files.size())
                     .arg(limits.files);
        return {};
    }
    QByteArray zip, central;
    qint64 total = 0;
    for (const QString &rel : files) {
        if (!zipNameOk(rel, limits.depth)) {
            *error = QObject::tr("%1: a name that is not allowed in a package.").arg(rel);
            return {};
        }
        QFile f(dir + "/" + rel);
        if (!f.open(QIODevice::ReadOnly)) {
            *error = QObject::tr("Cannot read %1.").arg(rel);
            return {};
        }
        QByteArray data = f.readAll();
        total += data.size();
        if (total > limits.bytes) {
            *error = QObject::tr("The package is over %1 MB unpacked.").arg(limits.bytes >> 20);
            return {};
        }
        QByteArray packed = deflateRaw(data);
        bool deflated = !packed.isEmpty() && packed.size() < data.size();
        const QByteArray &body = deflated ? packed : data;
        QByteArray name = (prefix + rel).toUtf8();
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
    return zip;
}

bool unzipTo(const QByteArray &zip, const QString &to, const ZipLimits &limits, QString *error)
{
    const auto bad = [error](const QString &why) {
        *error = why;
        return false;
    };
    const QString damaged = QObject::tr("The package is damaged.");
    qint64 end = zip.size() - 22;
    while (end >= 0 && end > zip.size() - 22 - 65536 && get(zip, end, 4) != 0x06054b50) {
        end--;
    }
    if (end < 0 || get(zip, end, 4) != 0x06054b50) {
        return bad(damaged);
    }
    struct Entry {
        QString name;
        quint32 method, crc, packed, size, at;
    };
    QVector<Entry> entries;
    const int count = int(get(zip, end + 10, 2));
    qint64 at = get(zip, end + 16, 4);
    for (int i = 0; i < count; i++) {
        if (at + 46 > zip.size() || get(zip, at, 4) != 0x02014b50) {
            return bad(damaged);
        }
        const int name = int(get(zip, at + 28, 2));
        const qint64 next = at + 46 + name + get(zip, at + 30, 2) + get(zip, at + 32, 2);
        if (next > zip.size() || (get(zip, at + 8, 2) & 1)) {
            return bad(damaged);
        }
        entries << Entry{QString::fromUtf8(zip.mid(at + 46, name)), get(zip, at + 10, 2), get(zip, at + 16, 4),
                         get(zip, at + 20, 4), get(zip, at + 24, 4), get(zip, at + 42, 4)};
        at = next;
    }
    // one folder that holds everything is taken off
    QString top = entries.isEmpty() ? QString() : entries[0].name.section('/', 0, 0) + '/';
    for (const Entry &e : std::as_const(entries)) {
        if (!e.name.startsWith(top)) {
            top.clear();
            break;
        }
    }
    auto z = std::make_unique<inflate_t>();
    QSet<QString> seen;
    qint64 total = 0;
    for (const Entry &e : std::as_const(entries)) {
        const QString rel = e.name.mid(top.size());
        if (rel.isEmpty() || rel.endsWith('/')) {
            continue; // a folder: made with its files
        }
        if (!zipNameOk(rel, limits.depth)) {
            return bad(QObject::tr("%1: a name that is not allowed in a package.").arg(rel));
        }
        total += e.size;
        if (seen.contains(rel.toLower()) || seen.size() >= limits.files || total > limits.bytes) {
            return bad(QObject::tr("The package has too many files, or too big ones."));
        }
        seen.insert(rel.toLower());
        if (qint64(e.at) + 30 > zip.size() || get(zip, e.at, 4) != 0x04034b50) {
            return bad(damaged);
        }
        const qint64 start = qint64(e.at) + 30 + get(zip, qint64(e.at) + 26, 2) + get(zip, qint64(e.at) + 28, 2);
        if (start + e.packed > zip.size()) {
            return bad(damaged);
        }
        QByteArray data;
        if (e.method == 0) {
            data = zip.mid(start, e.packed);
        } else if (e.method == 8) {
            Input in{zip.constData() + start, e.packed};
            Output out{{}, e.size};
            *z = inflate_t();
            z->read = readSome;
            z->read_ctx = &in;
            z->write = writeSome;
            z->write_ctx = &out;
            if (inflate_run(z.get()) != INFLATE_OK) {
                return bad(damaged);
            }
            data = out.data;
        }
        if (data.size() != qint64(e.size) || crc32(data) != e.crc) {
            return bad(damaged);
        }
        const QString file = to + '/' + rel;
        QFile f(file);
        if (!QDir().mkpath(QFileInfo(file).path()) || !f.open(QIODevice::WriteOnly | QIODevice::NewOnly) ||
            f.write(data) != data.size() || !f.flush()) {
            return bad(QObject::tr("%1 can't be written.").arg(rel));
        }
    }
    return true;
}
