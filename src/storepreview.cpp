// storepreview.cpp — see storepreview.h. The shapes follow the OS's docs/store.md and what
// Almanac-Store's core/src/lib.rs writes; the device reads them with os/store_idx.c.
#include "storepreview.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

#include "project.h"
#include "simlib.h"
#include "storeclient.h"

namespace
{
// A throwaway key: anyone may sign a preview with it, and it signs nothing else.
const char kSeed[33] = "Almanac Studio's preview key 01!";

QByteArray readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

bool writeFile(const QString &path, const QByteArray &bytes, QString *error)
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size() || !f.commit()) {
        *error = QCoreApplication::translate("StorePreview", "Cannot write %1: %2").arg(path, f.errorString());
        return false;
    }
    return true;
}

QString sha(const QByteArray &b)
{
    return QString::fromLatin1(QCryptographicHash::hash(b, QCryptographicHash::Sha256).toHex());
}

QJsonArray strings(const QJsonObject &m, const char *key)
{
    QJsonArray out;
    for (const QJsonValue &v : m.value(key).toArray()) {
        if (v.isString()) {
            out << v;
        }
    }
    return out;
}
} // namespace

QString StorePreview::sourceUrl()
{
    return QStringLiteral("https://www.test/studio-preview/");
}

QString StorePreview::sourceName()
{
    return QStringLiteral("Studio Preview");
}

void StorePreview::splitNotes(const QString &text, QString *summary, QString *description)
{
    const QString t = text.trimmed();
    const int cut = t.indexOf("\n\n");
    *summary = QString(cut < 0 ? t : t.left(cut)).replace(QChar(10), QChar(32)).trimmed();
    *description = cut < 0 ? QString() : t.mid(cut + 2).trimmed();
}

bool StorePreview::make(const Project &p, const QString &pdaFile, Source *out, QString *error)
{
    QJsonParseError pe;
    const QJsonObject m = QJsonDocument::fromJson(readFile(p.path("manifest.json")), &pe).object();
    if (pe.error != QJsonParseError::NoError || m.isEmpty()) {
        *error = QCoreApplication::translate("StorePreview", "manifest.json can't be read: %1").arg(pe.errorString());
        return false;
    }
    const QByteArray pkg = readFile(pdaFile);
    if (pkg.isEmpty()) {
        *error = QCoreApplication::translate("StorePreview", "The package %1 can't be read.").arg(pdaFile);
        return false;
    }
    const QString version = m.value("version").toString("0");
    QString summary, description;
    splitNotes(QString::fromUtf8(readFile(storeNotesPath(p))), &summary, &description);
    const QString changes = QString::fromUtf8(readFile(storeChangesPath(p, version))).trimmed();
    const QString today = QDate::currentDate().toString(Qt::ISODate);

    // what the package asks for and needs (Almanac-Store's Package::needs, uses, machines)
    QJsonArray needs;
    for (const char *k : {"net", "records", "tracks", "mic"}) {
        if (m.value(k).toBool()) {
            needs << QString(k);
        }
    }
    QJsonObject uses;
    const QJsonObject mu = m.value("uses").toObject();
    for (auto it = mu.begin(); it != mu.end(); ++it) {
        const QString v = it.value().toString();
        if ((v == "needed" || v == "optional") && it.key().size() <= 15) {
            uses[it.key()] = v;
        }
    }
    QJsonArray machines;
    const QStringList files = p.packageFiles(true);
    qint64 unpacked = 0;
    for (const QString &f : files) {
        unpacked += QFileInfo(p.path(f)).size();
    }
    if (m.value("native").isString()) {
        if (files.contains("app.bin")) {
            machines << QString("arm");
        }
        if (files.contains("app.riscv32.bin")) {
            machines << QString("riscv32");
        }
    }
    const int api = m.value("api").toInt(1);

    QJsonObject v{{"version", version}, {"date", today}, {"size", pkg.size()}, {"sha256", sha(pkg)},
                  {"api", api}, {"changes", changes}};
    if (m.contains("revision")) {
        v["revision"] = m.value("revision").toInt();
    }
    QJsonObject page{{"id", p.id},
                     {"name", m.value("name").toString(p.id)},
                     {"version", version},
                     {"author", m.value("author").toString()},
                     {"summary", summary},
                     {"description", description},
                     {"changes", changes},
                     {"categories", strings(m, "categories")},
                     {"languages", strings(m, "languages")},
                     {"needs", needs},
                     {"files", int(files.size())},
                     {"unpacked", unpacked},
                     {"native", m.value("native").isString()},
                     {"versions", QJsonArray{v}}};
    if (!uses.isEmpty()) {
        page["uses"] = uses;
    }
    if (!machines.isEmpty()) {
        page["machines"] = machines;
    }
    out->page = QJsonDocument(page).toJson(QJsonDocument::Indented);
    out->icon = readFile(p.path("icon.pbm"));

    QJsonObject e{{"id", p.id},
                  {"kind", "app"},
                  {"name", m.value("name").toString(p.id)},
                  {"version", version},
                  {"api", api},
                  {"author", m.value("author").toString()},
                  {"summary", summary},
                  {"categories", strings(m, "categories")},
                  {"languages", strings(m, "languages")},
                  {"needs", needs},
                  {"size", pkg.size()},
                  {"sha256", sha(pkg)},
                  {"page_sha256", sha(out->page)},
                  {"price", 0},
                  {"updated", today}};
    if (!uses.isEmpty()) {
        e["uses"] = uses;
    }
    if (!machines.isEmpty()) {
        e["machines"] = machines;
    }
    if (m.value("names").isObject()) {
        e["names"] = m.value("names");
    }
    if (m.contains("revision")) {
        e["revision"] = m.value("revision").toInt();
    }
    if (!out->icon.isEmpty()) {
        e["icon_sha256"] = sha(out->icon);
    }
    out->entry = e;
    const QJsonObject index{{"store", 1},
                            {"name", sourceName()},
                            {"updated", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
                            {"next_key", QJsonValue::Null},
                            {"apps", QJsonArray{e}}};
    out->index = QJsonDocument(index).toJson(QJsonDocument::Indented);

    uint8_t pub[32], sig[64];
    const auto *seed = reinterpret_cast<const uint8_t *>(kSeed);
    simlib_sign_key(seed, pub);
    simlib_sign(seed, out->index.constData(), size_t(out->index.size()), sig);
    out->sig = QByteArray(reinterpret_cast<const char *>(sig), 64);
    out->key = QByteArray(reinterpret_cast<const char *>(pub), 32).toHex() + "\n";
    return true;
}

bool StorePreview::write(const Source &s, const Project &p, const QString &pdaFile, const QString &dir, QString *error)
{
    QDir(dir).removeRecursively();
    const QString version = s.entry.value("version").toString();
    return writeFile(dir + "/index.json", s.index, error) && writeFile(dir + "/index.sig", s.sig, error) &&
           writeFile(dir + "/key.pub", s.key, error) && writeFile(dir + "/apps/" + p.id + ".json", s.page, error) &&
           (s.icon.isEmpty() || writeFile(dir + "/icons/" + p.id + ".pbm", s.icon, error)) &&
           writeFile(dir + "/pkg/" + p.id + "." + version + ".pda", readFile(pdaFile), error);
}

bool StorePreview::addToDevice(const Source &s, const QString &dataDir, QString *error)
{
    // /flash/store.json: {"sources": [{"name", "url", "key"}], ...} (os/store.h)
    const QString file = dataDir + "/flash/store.json";
    QJsonObject root = QJsonDocument::fromJson(readFile(file)).object();
    QJsonArray sources, old = root.value("sources").toArray();
    for (const QJsonValue &v : old) {
        if (v.toObject().value("url").toString() != sourceUrl()) {
            sources << v;
        }
    }
    sources << QJsonObject{{"name", sourceName()}, {"url", sourceUrl()}, {"key", QString::fromLatin1(s.key.trimmed())}};
    root["sources"] = sources;
    if (!writeFile(file, QJsonDocument(root).toJson(QJsonDocument::Compact), error)) {
        return false;
    }
    // the Store's cache: <first four bytes of the URL's SHA-256, hex>.json and .sig (store_app.c's
    // cache_path), as if it had refreshed
    const QByteArray h = QCryptographicHash::hash(sourceUrl().toUtf8(), QCryptographicHash::Sha256).left(4).toHex();
    const QString cache = dataDir + "/sd/PDA/.cache/store/" + QString::fromLatin1(h);
    // and its icon, named by the first eight bytes of its SHA-256 (icon_path)
    const QString icon = dataDir + "/sd/PDA/.cache/store/icons/" +
                         QString::fromLatin1(QCryptographicHash::hash(s.icon, QCryptographicHash::Sha256).left(8).toHex()) +
                         ".pbm";
    return writeFile(cache + ".json", s.index, error) && writeFile(cache + ".sig", s.sig, error) &&
           (s.icon.isEmpty() || writeFile(icon, s.icon, error));
}
