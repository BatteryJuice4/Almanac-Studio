// project.cpp — app projects: open, create from the template, install into a card.
#include "project.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace
{

const char *kMainLua = R"(-- %NAME%: a new Almanac app. Tap the button to count.
-- The guide: os/sdk/docs (tools/docs.sh builds it); the reference: os/sdk/README.md.

local ID_COUNT = 1
local count = 0

local app = {}

function app.start()
  pda.title("%NAME%")
  pda.button{id = ID_COUNT, x = 70, y = 100, w = 100, h = 24, text = "Count: 0"}
end

function app.control(id, value)
  if id == ID_COUNT then
    count = count + 1
    pda.set(ID_COUNT, "Count: " .. count)
  end
end

return app
)";

// A 24 x 24 icon: a frame with a star-like sparkle (original art).
const char *kIcon = "P1\n# icon\n24 24\n"
                    "111111111111111111111111\n100000000000000000000001\n"
                    "100000000000000000000001\n100000000001000000000001\n"
                    "100000000001000000000001\n100000000011100000000001\n"
                    "100000000011100000000001\n100000000111110000000001\n"
                    "100011111111111111110001\n100001111111111111100001\n"
                    "100000111111111111000001\n100000011111111110000001\n"
                    "100000001111111100000001\n100000011111111110000001\n"
                    "100000011110011110000001\n100000111100001111000001\n"
                    "100000111000000111000001\n100001110000000011100001\n"
                    "100001100000000001100001\n100000000000000000000001\n"
                    "100000000000000000000001\n100000000000000000000001\n"
                    "100000000000000000000001\n111111111111111111111111\n";

bool writeFile(const QString &path, const QByteArray &data, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(data) != data.size()) {
        if (error) {
            *error = QObject::tr("Cannot write %1.").arg(path);
        }
        return false;
    }
    return true;
}

bool copyTree(const QString &from, const QString &to, QString *error)
{
    if (!QDir().mkpath(to)) {
        *error = QObject::tr("Cannot make %1.").arg(to);
        return false;
    }
    QDirIterator it(from, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QString src = it.next();
        QString rel = QDir(from).relativeFilePath(src);
        if (rel.startsWith(".")) {
            continue; // editor and VCS files stay behind
        }
        QString dst = to + "/" + rel;
        if (it.fileInfo().isDir()) {
            QDir().mkpath(dst);
        } else if (!QFile::copy(src, dst)) {
            *error = QObject::tr("Cannot copy %1.").arg(rel);
            return false;
        }
    }
    return true;
}

} // namespace

bool Project::validId(const QString &id)
{
    static const QRegularExpression re("^[a-z0-9_-]{1,24}$");
    return re.match(id).hasMatch();
}

QStringList Project::luaFiles() const
{
    QStringList out;
    QDirIterator it(dir, {"*.lua"}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        out << QDir(dir).relativeFilePath(it.next());
    }
    out.sort();
    if (out.removeOne("main.lua")) {
        out.prepend("main.lua");
    }
    return out;
}

bool Project::open(const QString &path, Project *out, QString *error)
{
    QFileInfo fi(path);
    QString base = fi.fileName();
    if (!fi.isDir() || !base.endsWith(".pda")) {
        *error = QObject::tr("An app project is a folder named <id>.pda.");
        return false;
    }
    QString id = base.left(base.size() - 4);
    if (!validId(id)) {
        *error = QObject::tr("\"%1\" is not a valid app id: use 1 to 24 characters of a-z, "
                             "0-9, - and _.")
                     .arg(id);
        return false;
    }
    if (!QFileInfo::exists(fi.absoluteFilePath() + "/main.lua")) {
        *error = QObject::tr("The folder has no main.lua.");
        return false;
    }
    Project p;
    p.dir = fi.absoluteFilePath();
    p.id = id;
    p.name = id;
    QFile m(p.path("manifest.json"));
    if (m.open(QIODevice::ReadOnly)) {
        QJsonObject o = QJsonDocument::fromJson(m.readAll()).object();
        if (o.value("name").isString() && !o.value("name").toString().isEmpty()) {
            p.name = o.value("name").toString();
        }
    }
    *out = p;
    return true;
}

bool Project::create(const QString &parent, const QString &id, const QString &name, Project *out,
                     QString *error)
{
    if (!validId(id)) {
        *error = QObject::tr("Use 1 to 24 characters of a-z, 0-9, - and _ for the id.");
        return false;
    }
    QString dir = QDir(parent).absoluteFilePath(id + ".pda");
    if (QFileInfo::exists(dir)) {
        *error = QObject::tr("%1 already exists.").arg(dir);
        return false;
    }
    if (!QDir().mkpath(dir)) {
        *error = QObject::tr("Cannot make %1.").arg(dir);
        return false;
    }
    QString shown = name.trimmed().isEmpty() ? id : name.trimmed();
    QJsonObject manifest{{"name", shown},
                         {"version", "1.0"},
                         {"api", 1},
                         {"author", ""},
                         {"categories", QJsonArray{"Utilities"}}};
    QByteArray lua = QByteArray(kMainLua).replace("%NAME%", shown.toUtf8());
    if (!writeFile(dir + "/manifest.json", QJsonDocument(manifest).toJson(), error) ||
        !writeFile(dir + "/main.lua", lua, error) || !writeFile(dir + "/icon.pbm", kIcon, error)) {
        return false;
    }
    return open(dir, out, error);
}

bool Project::installTo(const QString &cardRoot, QString *error) const
{
    QString apps = cardRoot + "/PDA/apps";
    QString target = apps + "/" + id + ".pda";
    if (QFileInfo::exists(target) && !QDir(target).removeRecursively()) {
        *error = QObject::tr("Cannot replace the installed copy in %1.").arg(target);
        return false;
    }
    return copyTree(dir, target, error);
}

SourceLocation findLocation(const QString &text, const QString &id)
{
    // "<id>/<file>.lua:<line>: <message>", the chunk names the device gives package files.
    QRegularExpression re(QRegularExpression::escape(id) +
                          "/([A-Za-z0-9_./-]+\\.lua):(\\d+):\\s*(.*)");
    SourceLocation loc;
    QRegularExpressionMatch m = re.match(text);
    if (m.hasMatch()) {
        loc.file = m.captured(1);
        loc.line = m.captured(2).toInt();
        loc.message = m.captured(3).section('\n', 0, 0);
    }
    return loc;
}
