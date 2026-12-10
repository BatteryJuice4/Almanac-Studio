// langfiles.cpp — an app's string files, read with the device's own code (os/lang.c).
#include "langfiles.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QRegularExpression>
#include <QStringDecoder>

extern "C" {
#include "os/lang.h"
}

#include "manifest.h"
#include "project.h"

namespace langfiles
{
namespace
{
// The languages the device reads files for: the manifest's well-formed tags, else "en".
QStringList tagsOf(const Manifest &m)
{
    QStringList out;
    for (const QString &l : m.languages) {
        QString t = Manifest::normTag(l);
        if (!t.isEmpty() && !out.contains(t) && out.size() < Manifest::kLangsMax) {
            out << t;
        }
    }
    if (out.isEmpty()) {
        out << "en";
    }
    return out;
}

QByteArray readFile(const QString &path, bool *ok = nullptr)
{
    QFile f(path);
    bool good = f.open(QIODevice::ReadOnly);
    if (ok) {
        *ok = good;
    }
    return good ? f.readAll() : QByteArray();
}

// The keys a string file defines, in order (each one checked with lang_find).
QStringList keysOf(const QByteArray &file)
{
    QStringList out;
    QByteArray head = file.left(kFileMax);
    for (const QByteArray &raw : head.split('\n')) {
        QByteArray line = raw.trimmed();
        int eq = line.indexOf('=');
        if (line.isEmpty() || line.startsWith('#') || eq <= 0) {
            continue;
        }
        QByteArray key = line.left(eq).trimmed();
        int n = 0;
        if (lang_find(head.constData(), head.size(), key.constData(), &n) &&
            !out.contains(QString::fromUtf8(key))) {
            out << QString::fromUtf8(key);
        }
    }
    return out;
}

// The key a plural form belongs to ("apples.few" -> "apples"), else the key itself.
QString baseKey(const QString &key)
{
    static const QStringList cats = {"zero", "one", "two", "few", "many", "other"};
    int dot = key.lastIndexOf('.');
    if (dot > 0 && cats.contains(key.mid(dot + 1))) {
        return key.left(dot);
    }
    return key;
}

QString some(const QStringList &keys)
{
    QStringList shown = keys.mid(0, 5);
    QString s = shown.join(", ");
    if (keys.size() > shown.size()) {
        s += QObject::tr(" and %1 more").arg(keys.size() - shown.size());
    }
    return s;
}

QString languageName(const QString &tag, bool english)
{
    const lang_info_t *i = lang_info(tag.toLatin1().constData());
    if (!i) {
        return tag;
    }
    return QString::fromUtf8(english ? i->english : i->name);
}
} // namespace

QString fileFor(const QString &tag)
{
    return "lang/" + tag + ".txt";
}

QStringList usedKeys(const Project &p)
{
    static const QRegularExpression call(
        R"((?:pda\.tr|pda::tr|lang::tr|pda_tr)\s*\(\s*(["'])((?:\\.|(?!\1).)*)\1)");
    QStringList out;
    for (const QString &rel : p.sourceFiles()) {
        if (!rel.endsWith(".lua") && !rel.endsWith(".rs") && !rel.endsWith(".c") &&
            !rel.endsWith(".h")) {
            continue;
        }
        QString text = QString::fromUtf8(readFile(p.path(rel)));
        auto it = call.globalMatch(text);
        while (it.hasNext()) {
            QString key = it.next().captured(2);
            if (!key.isEmpty() && !out.contains(key)) {
                out << key;
            }
        }
    }
    return out;
}

bool hasKey(const QByteArray &file, const QString &key)
{
    QByteArray head = file.left(kFileMax);
    int n = 0;
    for (const char *suffix : {"", ".other", ".one", ".two", ".few", ".many", ".zero"}) {
        QByteArray k = key.toUtf8() + suffix;
        if (lang_find(head.constData(), head.size(), k.constData(), &n)) {
            return true;
        }
    }
    return false;
}

QVector<PackageIssue> check(const Project &p, const Manifest &m)
{
    QVector<PackageIssue> out;
    auto warn = [&out](const QString &f, const QString &msg) {
        out.append({PackageIssue::Warning, f, msg});
    };
    QStringList tags = tagsOf(m);
    QStringList used = usedKeys(p);
    QStringList defaultKeys;
    QByteArray defaultFile;
    for (int i = 0; i < tags.size(); i++) {
        QString rel = fileFor(tags[i]);
        bool ok = false;
        QByteArray file = readFile(p.path(rel), &ok);
        if (!ok) {
            if (i == 0 && !used.isEmpty()) {
                warn(rel, QObject::tr("There is no string file for %1, the default language: "
                                      "pda.tr shows each key itself (Project: Add String "
                                      "Files).")
                              .arg(tags[i]));
            } else if (i > 0) {
                warn(rel, QObject::tr("There is no string file for %1: people who read it see "
                                      "the app in %2 (Project: Add String Files).")
                              .arg(languageName(tags[i], true), languageName(tags[0], true)));
            }
            continue;
        }
        if (file.size() > kFileMax) {
            warn(rel, QObject::tr("The file is over 32 KB: the device reads only the first "
                                  "32 KB of it."));
        }
        QStringDecoder utf8(QStringDecoder::Utf8);
        QString decoded = utf8.decode(file); // decodes only when converted
        Q_UNUSED(decoded);
        if (utf8.hasError()) {
            warn(rel, QObject::tr("The file isn't UTF-8 text: save it as UTF-8, or letters "
                                  "with accents show wrong."));
        }
        int lineNo = 0;
        for (const QByteArray &raw : file.split('\n')) {
            lineNo++;
            QByteArray line = raw.trimmed();
            if (!line.isEmpty() && !line.startsWith('#') && line.indexOf('=') <= 0) {
                warn(rel, QObject::tr("Line %1 is neither \"key = text\" nor a # comment: the "
                                      "device skips it.")
                              .arg(lineNo));
            }
        }
        if (i == 0) {
            defaultFile = file;
            defaultKeys = keysOf(file);
            QStringList missing;
            for (const QString &k : used) {
                if (!hasKey(file, k)) {
                    missing << k;
                }
            }
            if (!missing.isEmpty()) {
                warn(rel, QObject::tr("The default language has no text for %1: pda.tr shows "
                                      "the key itself.")
                              .arg(some(missing)));
            }
        } else if (!defaultKeys.isEmpty()) {
            QStringList missing;
            for (const QString &k : defaultKeys) {
                QString base = baseKey(k);
                if (!hasKey(file, base) && !missing.contains(base)) {
                    missing << base;
                }
            }
            if (!missing.isEmpty()) {
                warn(rel, QObject::tr("No text for %1: shown in %2 instead.")
                              .arg(some(missing), languageName(tags[0], true)));
            }
        }
    }
    // Files no listed language reads.
    QDir langDir(p.path("lang"));
    for (const QString &f : langDir.entryList({"*.txt"}, QDir::Files, QDir::Name)) {
        QString tag = Manifest::normTag(f.chopped(4));
        if (!tags.contains(tag) || f != tag + ".txt") {
            warn("lang/" + f,
                 tag.isEmpty() || !tags.contains(tag)
                     ? QObject::tr("The manifest's \"languages\" doesn't list this language: "
                                   "the device never reads the file (App Details: Languages).")
                     : QObject::tr("Name the file %1.txt: the device looks for that name.")
                           .arg(tag));
        }
    }
    return out;
}

QStringList addFiles(const Project &p, const Manifest &m, QString *error)
{
    QStringList done;
    QStringList tags = tagsOf(m);
    if (!QDir(p.dir).mkpath("lang")) {
        *error = QObject::tr("Cannot make the folder %1.").arg(p.path("lang"));
        return done;
    }
    QString name = m.name.isEmpty() ? p.id : m.name;
    auto write = [&](const QString &rel, const QByteArray &data, bool append) {
        QFile f(p.path(rel));
        QIODevice::OpenMode mode = QIODevice::WriteOnly | (append ? QIODevice::Append
                                                                  : QIODevice::NewOnly);
        if (!f.open(mode) || f.write(data) != data.size()) {
            *error = QObject::tr("Cannot write %1.").arg(p.path(rel));
            return false;
        }
        done << rel;
        return true;
    };
    // The default language: every key the code uses.
    QString defRel = fileFor(tags[0]);
    QByteArray def = readFile(p.path(defRel));
    bool haveDef = QFileInfo::exists(p.path(defRel));
    QByteArray add;
    if (!haveDef) {
        add += QString("# %1, %2 (the default: every key is here)\n")
                   .arg(name, languageName(tags[0], true))
                   .toUtf8();
    }
    for (const QString &k : usedKeys(p)) {
        if (!hasKey(def, k)) {
            add += (k + " = " + k + "\n").toUtf8();
        }
    }
    if (!add.isEmpty()) {
        if (haveDef && !def.isEmpty() && !def.endsWith('\n')) {
            add.prepend('\n');
        }
        if (!write(defRel, add, haveDef)) {
            return done;
        }
        def += add;
    }
    // The others: the default's lines to translate.
    for (int i = 1; i < tags.size(); i++) {
        QString rel = fileFor(tags[i]);
        if (QFileInfo::exists(p.path(rel))) {
            continue;
        }
        QByteArray text = QString("# %1, %2. Translate each line from %3 and take away its "
                                  "\"# \".\n")
                              .arg(name, languageName(tags[i], false),
                                   languageName(tags[0], true))
                              .toUtf8();
        for (const QByteArray &raw : def.split('\n')) {
            QByteArray line = raw.trimmed();
            if (!line.isEmpty() && !line.startsWith('#') && line.indexOf('=') > 0) {
                text += "# " + line + "\n";
            }
        }
        if (!write(rel, text, false)) {
            return done;
        }
    }
    return done;
}
} // namespace langfiles
