// manifest.cpp — manifest.json, with the device's own checks (os/firmware/os/pkg.c).
#include "manifest.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QObject>

extern "C" {
#include "os/lang.h"
#include "os/part.h"
#include "os/pkg.h"
#include "pda.h"
}

QStringList Manifest::standardCategories()
{
    return {PDA_CAT_ORGANIZER, PDA_CAT_UTILITIES, PDA_CAT_COMMUNICATION, PDA_CAT_READING,
            PDA_CAT_CREATIVE,  PDA_CAT_GAMES,     PDA_CAT_SYSTEM};
}

int Manifest::currentApi()
{
    return PDA_API_VERSION;
}

QList<QPair<QString, QString>> Manifest::features()
{
    QList<QPair<QString, QString>> out;
    for (int f = 1; f < PDA_FEAT_COUNT; f++) {
        out << qMakePair(QString(part_name(f)), QString(part_title(f)));
    }
    return out;
}

bool Manifest::load(const QString &path, Manifest *out, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        *error = QObject::tr("Cannot open %1.").arg(path);
        return false;
    }
    QJsonParseError pe;
    QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (!doc.isObject()) {
        *error = QObject::tr("manifest.json isn't a JSON object: %1.").arg(pe.errorString());
        return false;
    }
    QJsonObject o = doc.object();
    Manifest m;
    m.name = o.take("name").toString();
    m.version = o.take("version").toString();
    m.author = o.take("author").toString();
    m.api = o.take("api").toInt(0);
    for (const QJsonValue &v : o.take("categories").toArray()) {
        m.categories << v.toString();
    }
    m.anyScreen = o.take("screen").toString() == "any";
    m.net = o.take("net").toBool();
    m.records = o.take("records").toBool();
    m.tracks = o.take("tracks").toBool();
    m.mic = o.take("mic").toBool();
    m.bluetooth = o.take("bluetooth").toBool();
    m.background = o.take("background").toBool();
    for (const QJsonValue &v : o.take("sync").toArray()) {
        m.sync << v.toString();
    }
    for (const QJsonValue &v : o.take("opens").toArray()) {
        m.opens << v.toString();
    }
    for (const QJsonValue &v : o.take("receives").toArray()) {
        m.receivesText = m.receivesText || v.toString() == "text";
    }
    for (const QJsonValue &v : o.take("find").toArray()) {
        m.find << v.toString();
    }
    for (const QJsonValue &v : o.take("languages").toArray()) {
        m.languages << v.toString();
    }
    m.names = o.take("names").toObject();
    m.uses = o.take("uses").toObject();
    m.extra = o;
    *out = m;
    return true;
}

QByteArray Manifest::toJson() const
{
    QJsonObject o = extra;
    o["name"] = name;
    o["version"] = version;
    o["api"] = api;
    if (!author.isEmpty()) {
        o["author"] = author;
    }
    if (!categories.isEmpty()) {
        o["categories"] = QJsonArray::fromStringList(categories);
    }
    if (anyScreen) {
        o["screen"] = "any";
    }
    if (net) {
        o["net"] = true;
    }
    if (records) {
        o["records"] = true;
    }
    if (tracks) {
        o["tracks"] = true;
    }
    if (mic) {
        o["mic"] = true;
    }
    if (bluetooth) {
        o["bluetooth"] = true;
    }
    if (background) {
        o["background"] = true;
    }
    if (!sync.isEmpty()) {
        o["sync"] = QJsonArray::fromStringList(sync);
    }
    if (!opens.isEmpty()) {
        o["opens"] = QJsonArray::fromStringList(opens);
    }
    if (receivesText) {
        o["receives"] = QJsonArray{"text"};
    }
    if (!find.isEmpty()) {
        o["find"] = QJsonArray::fromStringList(find);
    }
    if (!languages.isEmpty()) {
        o["languages"] = QJsonArray::fromStringList(languages);
    }
    if (!names.isEmpty()) {
        o["names"] = names;
    }
    if (!uses.isEmpty()) {
        o["uses"] = uses;
    }
    return QJsonDocument(o).toJson(QJsonDocument::Indented);
}

bool Manifest::save(const QString &path, QString *error) const
{
    QFile f(path);
    QByteArray data = toJson();
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(data) != data.size()) {
        *error = QObject::tr("Cannot write %1.").arg(path);
        return false;
    }
    return true;
}

QString Manifest::normTag(const QString &tag)
{
    QByteArray t = tag.trimmed().toUtf8();
    if (!lang_tag_ok(t.constData())) {
        return QString();
    }
    char out[LANG_TAG_MAX + 1];
    lang_tag_norm(t.constData(), out);
    return QString::fromLatin1(out);
}

QStringList Manifest::problems() const
{
    QStringList out;
    auto tooLong = [&out](const QString &what, const QString &v, int max) {
        if (v.toUtf8().size() > max) {
            out << QObject::tr(
                       "The %1 is longer than the device keeps (%2 bytes); it will be cut off.")
                       .arg(what)
                       .arg(max);
        }
    };
    if (name.trimmed().isEmpty()) {
        out << QObject::tr("The app has no name: the launcher will show its id.");
    }
    tooLong(QObject::tr("name"), name, kNameMax);
    tooLong(QObject::tr("version"), version, kVersionMax);
    tooLong(QObject::tr("author"), author, kAuthorMax);
    if (api < 1) {
        out << QObject::tr("\"api\" is missing: the device won't list the app.");
    } else if (api > currentApi()) {
        out << QObject::tr("\"api\" is %1 but this OS has API %2: the device won't list the app.")
                   .arg(api)
                   .arg(currentApi());
    }
    if (categories.size() > PDA_CATS_MAX) {
        out << QObject::tr("Only the first %1 categories count.").arg(PDA_CATS_MAX);
    }
    QStringList seen;
    for (const QString &c : categories) {
        if (!pkg_category_ok(c.toUtf8().constData())) {
            out << QObject::tr("\"%1\" can't be a category (1 to %2 characters, no spaces at "
                               "the ends, not All or Unfiled): it is left out.")
                       .arg(c)
                       .arg(PDA_CAT_NAME_MAX);
        } else if (seen.contains(c, Qt::CaseInsensitive)) {
            out << QObject::tr("\"%1\" is listed twice.").arg(c);
        }
        seen << c;
    }
    // The device's parts, as pkg_read_uses() reads them.
    for (auto it = uses.begin(); it != uses.end(); ++it) {
        if (!part_by_name(it.key().toUtf8().constData())) {
            out << QObject::tr("\"%1\" in \"uses\" isn't a part the system knows: it is left out.")
                       .arg(it.key());
        } else if (it.value().toString() != "needed" && it.value().toString() != "optional") {
            out << QObject::tr("\"uses\" says neither \"needed\" nor \"optional\" for %1.").arg(it.key());
        }
    }
    // Languages, as os/pkg.c reads them.
    QStringList tags;
    for (const QString &l : languages) {
        QString t = normTag(l);
        if (t.isEmpty()) {
            out << QObject::tr("\"%1\" isn't a language tag (such as en, de-CH or es-419): it "
                               "is left out.")
                       .arg(l);
        } else if (tags.contains(t)) {
            out << QObject::tr("The language %1 is listed twice.").arg(t);
        } else {
            tags << t;
        }
    }
    if (tags.size() > kLangsMax) {
        out << QObject::tr("Only the first %1 languages count.").arg(kLangsMax);
    }
    for (auto it = names.begin(); it != names.end(); ++it) {
        QString t = normTag(it.key());
        if (t.isEmpty()) {
            out << QObject::tr("\"%1\" in \"names\" isn't a language tag: its name is left "
                               "out.")
                       .arg(it.key());
            continue;
        }
        QString n = it.value().toString();
        if (n.isEmpty()) {
            out << QObject::tr("The name for %1 is empty: it is left out.").arg(t);
        }
        tooLong(QObject::tr("name for %1").arg(t), n, kNameMax);
        if (!tags.isEmpty() && t == tags.first()) {
            out << QObject::tr("The name for %1, the default language, is the app's Name: the "
                               "one in \"names\" isn't used.")
                       .arg(t);
        }
    }
    if (toJson().size() > kFileMax) {
        out << QObject::tr("manifest.json is over 4 KB: the device won't list the app.");
    }
    return out;
}
