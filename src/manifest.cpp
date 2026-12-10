// manifest.cpp — manifest.json, with the device's own checks (os/firmware/os/pkg.c).
#include "manifest.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QObject>

extern "C" {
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
    if (toJson().size() > kFileMax) {
        out << QObject::tr("manifest.json is over 4 KB: the device won't list the app.");
    }
    return out;
}
