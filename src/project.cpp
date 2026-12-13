// project.cpp — app projects: open, create from the template, install into a card.
#include "project.h"
#include "plugins.h"

#include <algorithm>
#include "pdafile.h"

#include <QDir>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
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
-- F1 on a pda.* name explains it; Help > Guide makes an app step by step.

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

bool copyFiles(const QString &from, const QStringList &files, const QString &to, QString *error)
{
    if (!QDir().mkpath(to)) {
        *error = QObject::tr("Cannot make %1.").arg(to);
        return false;
    }
    for (const QString &rel : files) {
        QString dst = to + "/" + rel;
        QDir().mkpath(QFileInfo(dst).absolutePath());
        if (!QFile::copy(from + "/" + rel, dst)) {
            *error = QObject::tr("Cannot copy %1.").arg(rel);
            return false;
        }
    }
    return true;
}

// Every file under dir, package-relative, without dot files and folders, or the folders
// in `skipDirs` at the top.
QStringList treeFiles(const QString &dir, const QStringList &skipDirs)
{
    QStringList out;
    QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QString rel = QDir(dir).relativeFilePath(it.next());
        QString top = rel.section('/', 0, 0);
        if (rel.startsWith('.') || rel.contains("/.") ||
            (rel.contains('/') && skipDirs.contains(top))) {
            continue; // editor and VCS files, build output
        }
        out << rel;
    }
    out.sort();
    return out;
}

const QStringList kBuildDirs{"build", "target"};

QString manifestNative(const QString &dir)
{
    QFile m(dir + "/manifest.json");
    if (!m.open(QIODevice::ReadOnly)) {
        return QString();
    }
    return QJsonDocument::fromJson(m.readAll()).object().value("native").toString();
}

bool setManifestName(const QString &path, const QString &name, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        *error = QObject::tr("Cannot read %1.").arg(path);
        return false;
    }
    QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    o["name"] = name;
    if (!o.contains("categories")) {
        o["categories"] = QJsonArray{"Utilities"};
    }
    return writeFile(path, QJsonDocument(o).toJson(), error);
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

QStringList Project::sourceFiles() const
{
    if (lang == Lang::Lua) {
        return luaFiles();
    }
    QStringList out;
    QStringList pats = lang == Lang::C ? QStringList{"*.c", "*.h"} : QStringList{"*.rs"};
    QDirIterator it(dir + "/src", pats, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        out << QDir(dir).relativeFilePath(it.next());
    }
    out.sort();
    if (out.removeOne(mainFile())) {
        out.prepend(mainFile());
    }
    out << (lang == Lang::C ? "CMakeLists.txt" : "Cargo.toml");
    return out;
}

QString Project::mainFile() const
{
    switch (lang) {
    case Lang::C:
        return "src/main.c";
    case Lang::Rust:
        return "src/lib.rs";
    default:
        return "main.lua";
    }
}

QString Project::hostBinary() const
{
    QString n = native.isEmpty() ? QStringLiteral("app.bin") : native;
    return n.left(n.size() - 4) + ".so";
}

QString Project::riscvBinary() const
{
    QString n = native.isEmpty() ? QStringLiteral("app.bin") : native;
    return n.left(n.size() - 4) + ".riscv32.bin";
}

void Project::setRiscv(bool on)
{
    riscv = on;
    QSettings s;
    QStringList dirs = s.value("riscvProjects").toStringList();
    dirs.removeAll(dir);
    if (on) {
        dirs << dir;
    }
    s.setValue("riscvProjects", dirs);
}

QStringList Project::packageFiles(bool forDevice) const
{
    // The form designer's files (forms/<name>.form), the app's tests (tests/, apptests.h)
    // and the device's screenshots (screenshots/) are Studio's, never the device's.
    auto design = [](const QString &rel) {
        return (rel.startsWith("forms/") && rel.endsWith(".form")) || rel.startsWith("tests/") ||
               rel.startsWith("screenshots/");
    };
    if (!isNative()) {
        QStringList out = treeFiles(dir, {});
        out.erase(std::remove_if(out.begin(), out.end(), design), out.end());
        return out;
    }
    QStringList out;
    QString bin = native.isEmpty() ? QStringLiteral("app.bin") : native;
    QStringList skip{"CMakeLists.txt", "Cargo.toml", "Cargo.lock", forDevice ? hostBinary() : bin};
    if (!forDevice || !riscv) {
        skip << riscvBinary(); // when it isn't built now, it would be an older version's
    }
    for (const QString &rel : treeFiles(dir, kBuildDirs + QStringList{"src"})) {
        if (!skip.contains(rel) && !design(rel)) {
            out << rel;
        }
    }
    return out;
}

bool Project::open(const QString &path, Project *out, QString *error)
{
    QFileInfo fi(path);
    QString base = fi.fileName();
    if (fi.isDir() && !base.endsWith(".pda") && QFileInfo::exists(fi.absoluteFilePath() + "/plugin.json")) {
        const PluginInfo info = PluginInfo::read(fi.absoluteFilePath());
        Project p;
        p.dir = fi.canonicalFilePath();
        p.id = info.id.isEmpty() ? base : info.id; // a bad plugin.json is said in Problems
        p.name = info.name.isEmpty() ? p.id : info.name;
        p.plugin = true;
        *out = p;
        return true;
    }
    if (!fi.isDir() || !base.endsWith(".pda")) {
        *error = QObject::tr("An app project is a folder named <id>.pda; a plugin's has a plugin.json.");
        return false;
    }
    QString id = base.left(base.size() - 4);
    if (!validId(id)) {
        *error = QObject::tr("\"%1\" is not a valid app id: use 1 to 24 characters of a-z, "
                             "0-9, - and _.")
                     .arg(id);
        return false;
    }
    Project p;
    if (QFileInfo::exists(fi.absoluteFilePath() + "/Cargo.toml")) {
        p.lang = Lang::Rust;
    } else if (QFileInfo::exists(fi.absoluteFilePath() + "/CMakeLists.txt")) {
        p.lang = Lang::C;
    } else if (!QFileInfo::exists(fi.absoluteFilePath() + "/main.lua")) {
        *error = QObject::tr("The folder has no main.lua (nor CMakeLists.txt or Cargo.toml "
                             "of a native app).");
        return false;
    }
    if (p.isNative()) {
        p.native = manifestNative(fi.absoluteFilePath());
        if (p.native.isEmpty()) {
            *error = QObject::tr("A native app's manifest.json needs \"native\": \"app.bin\".");
            return false;
        }
    }
    p.dir = fi.canonicalFilePath(); // not through a link: paths are compared with it everywhere
    p.id = id;
    p.name = id;
    p.riscv = p.isNative() && QSettings().value("riscvProjects").toStringList().contains(p.dir);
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

QByteArray Project::fillTemplate(const QByteArray &data, const QString &id, const QString &name)
{
    if (data.left(8192).contains('\0')) {
        return data;
    }
    QString safe = name; // it may land inside quotes in any language
    safe.remove('"').remove('\\');
    return QByteArray(data).replace("%NAME%", safe.toUtf8()).replace("%ID%", id.toUtf8());
}

// Every file of a template into a new folder, its names filled in.
static bool copyTemplate(const QString &from, const QString &dir, const QString &id, const QString &shown,
                         QString *error)
{
    if (QFileInfo::exists(dir)) {
        *error = QObject::tr("%1 already exists.").arg(dir);
        return false;
    }
    for (const QString &rel : treeFiles(from, kBuildDirs)) {
        QFile f(from + "/" + rel);
        if (QFileInfo(f).isSymLink()) {
            continue; // it could point anywhere
        }
        if (!f.open(QIODevice::ReadOnly)) {
            *error = QObject::tr("Cannot read %1.").arg(rel);
            return false;
        }
        const QString to = dir + "/" + rel;
        QDir().mkpath(QFileInfo(to).path());
        if (!writeFile(to, Project::fillTemplate(f.readAll(), id, shown), error)) {
            return false;
        }
        QFile::setPermissions(to, QFile::permissions(to) | (f.permissions() & (QFile::ExeOwner | QFile::ExeUser)));
    }
    return true;
}

bool Project::createFrom(const QString &templateDir, const QString &parent, const QString &id, const QString &name,
                         Project *out, QString *error)
{
    if (!validId(id)) {
        *error = QObject::tr("Use 1 to 24 characters of a-z, 0-9, - and _ for the id.");
        return false;
    }
    const QString dir = QDir(parent).absoluteFilePath(id + ".pda");
    const QString shown = name.trimmed().isEmpty() ? id : name.trimmed();
    return copyTemplate(templateDir, dir, id, shown, error) &&
           setManifestName(dir + "/manifest.json", shown, error) && open(dir, out, error);
}

bool Project::createPlugin(const QString &parent, const QString &id, const QString &name, Project *out,
                           QString *error)
{
    if (!PluginInfo::validId(id)) {
        *error = QObject::tr("Use 1 to 40 characters of a-z, 0-9, - and _ for the id, starting with a letter.");
        return false;
    }
    const QString dir = QDir(parent).absoluteFilePath(id);
    const QString shown = name.trimmed().isEmpty() ? id : name.trimmed();
    return copyTemplate(QStringLiteral(ALMANAC_STUDIO_DIR "/plugins/template"), dir, id, shown, error) &&
           open(dir, out, error);
}

bool Project::create(const QString &parent, const QString &id, const QString &name, Project *out,
                     QString *error, Lang lang)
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
    QString shown = name.trimmed().isEmpty() ? id : name.trimmed();
    if (lang == Lang::Rust) {
        QString tool = cargoPdaPath();
        if (tool.isEmpty()) {
            *error = QObject::tr("Rust apps need the Almanac Rust SDK: install it with "
                                 "\"cargo install --path cargo-pda\" in its folder.");
            return false;
        }
        if (!QDir().mkpath(parent)) {
            *error = QObject::tr("Cannot make %1.").arg(parent);
            return false;
        }
        QProcess p;
        p.setWorkingDirectory(parent);
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.start(tool, {"new", id});
        if (!p.waitForFinished(60000) || p.exitCode() != 0) {
            *error = QObject::tr("cargo pda new failed: %1")
                         .arg(QString::fromUtf8(p.readAll()).trimmed());
            return false;
        }
        if (!setManifestName(dir + "/manifest.json", shown, error)) {
            return false;
        }
        QByteArray lib;
        QFile f(dir + "/src/lib.rs");
        if (f.open(QIODevice::ReadOnly)) {
            lib = f.readAll().replace("\"" + id.toUtf8() + "\"", "\"" + shown.toUtf8() + "\"");
            lib.replace("//! " + id.toUtf8() + ":", "//! " + shown.toUtf8() + ":");
            f.close();
            writeFile(dir + "/src/lib.rs", lib, error);
        }
        return open(dir, out, error);
    }
    if (lang == Lang::C) {
        QString tpl = QStringLiteral(ALMANAC_OS_DIR "/sdk/templates/c");
        QStringList files = treeFiles(tpl, kBuildDirs);
        if (files.isEmpty()) {
            *error = QObject::tr("The C template is missing (%1).").arg(tpl);
            return false;
        }
        if (!copyFiles(tpl, files, dir, error)) {
            return false;
        }
        for (const QString &rel : {QStringLiteral("src/main.c"), QStringLiteral("manifest.json")}) {
            QFile f(dir + "/" + rel);
            if (!f.open(QIODevice::ReadOnly)) {
                continue;
            }
            QByteArray text = f.readAll().replace("%NAME%", shown.toUtf8());
            f.close();
            if (!writeFile(dir + "/" + rel, text, error)) {
                return false;
            }
        }
        // The template finds the SDK relative to itself; tools/pdabuild.sh passes PDA_SDK.
        return setManifestName(dir + "/manifest.json", shown, error) && open(dir, out, error);
    }
    if (!QDir().mkpath(dir)) {
        *error = QObject::tr("Cannot make %1.").arg(dir);
        return false;
    }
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

bool Project::copyTo(const QString &parent, QString *error) const
{
    QString bin = native.isEmpty() ? QStringLiteral("app.bin") : native;
    QStringList files = treeFiles(dir, kBuildDirs);
    files.removeAll(bin);
    files.removeAll(hostBinary());
    files.removeAll(riscvBinary());
    return copyFiles(dir, files, parent + "/" + folderName(), error);
}

bool Project::installTo(const QString &cardRoot, QString *error, bool forDevice) const
{
    QString apps = cardRoot + "/PDA/apps";
    QString target = apps + "/" + id + ".pda";
    if (QFileInfo::exists(target) && !QDir(target).removeRecursively()) {
        *error = QObject::tr("Cannot replace the installed copy in %1.").arg(target);
        return false;
    }
    return copyFiles(dir, packageFiles(forDevice), target, error);
}

QString Project::packageFileName() const
{
    QString version = "1.0";
    QFile m(dir + "/manifest.json");
    if (m.open(QIODevice::ReadOnly)) {
        QString v = QJsonDocument::fromJson(m.readAll()).object().value("version").toString();
        if (!v.isEmpty()) {
            version = v;
        }
    }
    return id + "." + version + ".pda";
}

bool Project::writePackageFile(const QString &out, QString *error) const
{
    return writePdaFile(dir, packageFiles(true), out, error);
}

QString cargoPdaPath()
{
    QString p = QStandardPaths::findExecutable("cargo-pda");
    if (p.isEmpty()) {
        p = QStandardPaths::findExecutable("cargo-pda", {QDir::homePath() + "/.cargo/bin"});
    }
    return p;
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

SourceLocation findPluginLocation(const QString &text, const QString &pluginDir)
{
    static const QRegularExpression re("(?:^|[\\s:])([A-Za-z0-9_][A-Za-z0-9_./-]*\\.lua):(\\d+):\\s*(.*)");
    SourceLocation loc;
    const QRegularExpressionMatch m = re.match(text);
    if (m.hasMatch() && QFileInfo::exists(pluginDir + "/plugin.json") &&
        QFileInfo(pluginDir + "/" + m.captured(1)).isFile()) {
        loc.file = m.captured(1);
        loc.line = m.captured(2).toInt();
        loc.message = m.captured(3).section('\n', 0, 0);
    }
    return loc;
}

SourceLocation findBuildLocation(const QString &line, const QString &projectDir)
{
    SourceLocation loc;
    static const QRegularExpression cc(
        "^((?:[A-Za-z]:[\\\\/])?[^\\s:][^:]*):(\\d+):(?:\\d+:)?\\s*(?:fatal )?(error|warning|note):\\s*(.*)$");
    static const QRegularExpression rs("^\\s*--> ((?:[A-Za-z]:[\\\\/])?[^:]+):(\\d+):\\d+");
    QRegularExpressionMatch m = cc.match(line);
    QString file;
    if (m.hasMatch()) {
        file = m.captured(1);
        loc.line = m.captured(2).toInt();
        loc.message = m.captured(4);
    } else if ((m = rs.match(line)).hasMatch()) {
        file = m.captured(1);
        loc.line = m.captured(2).toInt();
    } else {
        return loc;
    }
    QString abs = QDir::isAbsolutePath(file) ? file : QDir(projectDir).absoluteFilePath(file);
    abs = QDir::cleanPath(abs);
    QString rel = QDir(projectDir).relativeFilePath(abs);
    if (rel.startsWith("..") || QDir::isAbsolutePath(rel) || !QFileInfo::exists(abs)) {
        return SourceLocation(); // not one of the project's files (the SDK's, a library's)
    }
    loc.file = rel;
    return loc;
}
