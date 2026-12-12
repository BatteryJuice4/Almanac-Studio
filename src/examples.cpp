// examples.cpp — see examples.h.
#include "examples.h"
#include "plugins.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>

#include <algorithm>

namespace
{
QString osExamples()
{
    return QStringLiteral(ALMANAC_OS_DIR "/sdk/examples");
}

QString readText(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

int langOrder(Project::Lang l)
{
    return l == Project::Lang::Lua ? 0 : l == Project::Lang::C ? 1 : 2;
}

QStringList folders(const QString &parent)
{
    QStringList out;
    QDirIterator it(parent, {"*.pda"}, QDir::Dirs);
    while (it.hasNext()) {
        out << it.next();
    }
    return out;
}
} // namespace

QString rustSdkDir()
{
    static bool asked = false;
    static QString dir;
    QString env = qEnvironmentVariable("ALMANAC_RUST_SDK");
    if (!env.isEmpty()) {
        return QFileInfo::exists(env + "/pda/Cargo.toml") ? QDir::cleanPath(env) : QString();
    }
    if (!asked) {
        asked = true;
        QString tool = cargoPdaPath();
        if (!tool.isEmpty()) {
            QProcess p;
            p.start(tool, {"sdk"});
            if (p.waitForFinished(5000) && p.exitStatus() == QProcess::NormalExit &&
                p.exitCode() == 0) {
                QString d = QString::fromLocal8Bit(p.readAllStandardOutput()).trimmed();
                if (QFileInfo::exists(d + "/pda/Cargo.toml")) {
                    dir = QDir::cleanPath(d);
                }
            } else {
                p.kill();
            }
        }
    }
    return dir;
}

QString describeSource(const QString &text)
{
    QStringList parts;
    bool inBlock = false;
    for (const QString &raw : text.split('\n')) {
        QString l = raw.trimmed();
        QString body;
        if (l.startsWith("//!")) {
            body = l.mid(3);
        } else if (l.startsWith("--") && !l.startsWith("--[[")) {
            body = l.mid(2);
        } else if (l.startsWith("/*")) {
            inBlock = true;
            body = l.mid(2);
        } else if (inBlock && l.startsWith("*") && !l.startsWith("*/")) {
            body = l.mid(1);
        } else {
            break;
        }
        int end = body.indexOf("*/");
        if (end >= 0) {
            body = body.left(end);
            inBlock = false;
        }
        body = body.trimmed();
        if (body.isEmpty()) {
            if (!parts.isEmpty()) {
                break; // the end of the first paragraph
            }
            continue;
        }
        parts << body;
        if (end >= 0) {
            break;
        }
    }
    QString s = parts.join(' ');
    s.remove('`'); // Markdown code marks in Rust's doc comments
    int colon = s.indexOf(": ");
    if (colon > 0 && colon <= 30 && !s.left(colon).contains('.')) {
        s = s.mid(colon + 2); // "Birds: a two-sided ..."
    }
    int stop = s.indexOf(QRegularExpression("\\.(\\s|$)"));
    if (stop >= 0) {
        s = s.left(stop + 1);
    }
    if (!s.isEmpty()) {
        s[0] = s[0].toUpper();
    }
    return s;
}

bool exampleAt(const QString &dir, Example *out)
{
    Project p;
    QString err;
    if (!Project::open(dir, &p, &err)) {
        return false;
    }
    Example e;
    e.dir = p.dir;
    e.name = p.name;
    e.lang = p.lang;
    e.plugin = p.plugin;
    e.about = p.plugin ? PluginInfo::read(p.dir).description.section(". ", 0, 0) : describeSource(readText(p.path(p.mainFile())));
    // which revision of the API it came with means nothing to someone choosing an example
    static const QRegularExpression revision("\\s*\\(pda\\.h revisions? [^)]*\\)");
    e.about.remove(revision);
    e.copyId = p.id;
    // A Rust example of the same name as a Lua or C one ("birds") gets its own copy.
    if (p.lang == Project::Lang::Rust && QFileInfo::exists(osExamples() + "/" + p.id + ".pda") &&
        !QFileInfo(dir).canonicalFilePath().startsWith(QFileInfo(osExamples()).canonicalFilePath() +
                                                       "/")) {
        e.copyId = p.id + "-rs";
    }
    *out = e;
    return true;
}

QList<Example> listExamples()
{
    QStringList dirs;
    for (const QString &d : folders(osExamples())) {
        if (QFileInfo(d).fileName() != "crash.pda") { // a test, not an example
            dirs << d;
        }
    }
    QString sdk = rustSdkDir();
    if (!sdk.isEmpty()) {
        dirs << folders(sdk + "/examples") << folders(sdk + "/tests");
    }
    QDirIterator plugins(QStringLiteral(ALMANAC_STUDIO_DIR "/plugins/examples"), QDir::Dirs | QDir::NoDotAndDotDot);
    while (plugins.hasNext()) {
        dirs << plugins.next();
    }
    QList<Example> out;
    for (const QString &d : dirs) {
        Example e;
        if (exampleAt(d, &e)) {
            out << e;
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Example &a, const Example &b) {
        if (a.plugin != b.plugin) {
            return b.plugin;
        }
        if (a.lang != b.lang) {
            return langOrder(a.lang) < langOrder(b.lang);
        }
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    return out;
}

QString standaloneCargoToml(const QString &text, const QString &srcDir, const QString &sdkDir)
{
    // The SDK's shared package values.
    QHash<QString, QString> shared;
    QString section;
    static const QRegularExpression keyValue("^([A-Za-z0-9_-]+)\\s*=\\s*(.+)$");
    for (const QString &raw : readText(sdkDir + "/Cargo.toml").split('\n')) {
        QString l = raw.trimmed();
        if (l.startsWith('[')) {
            section = l;
        } else if (section == "[workspace.package]") {
            auto m = keyValue.match(l);
            if (m.hasMatch()) {
                shared.insert(m.captured(1), m.captured(2));
            }
        }
    }
    static const QRegularExpression inherited("^([A-Za-z0-9_-]+)\\.workspace\\s*=\\s*true\\s*$");
    static const QRegularExpression relPath("path\\s*=\\s*\"([^\"]+)\"");
    QStringList out;
    bool hasWorkspace = false;
    section.clear();
    for (const QString &line : text.split('\n')) {
        QString l = line.trimmed();
        if (l.startsWith('[')) {
            section = l;
            hasWorkspace = hasWorkspace || l == "[workspace]";
        }
        auto m = inherited.match(l);
        if (m.hasMatch() && section == "[package]") {
            if (shared.contains(m.captured(1))) {
                out << m.captured(1) + " = " + shared.value(m.captured(1));
            }
            continue;
        }
        if (section.contains("dependencies") && l.contains('{')) {
            auto p = relPath.match(line);
            if (p.hasMatch() && QDir::isRelativePath(p.captured(1))) {
                QString abs = QDir::cleanPath(QDir(srcDir).absoluteFilePath(p.captured(1)));
                QString fixed = line;
                fixed.replace(p.capturedStart(1), p.capturedLength(1),
                              QDir::fromNativeSeparators(abs));
                out << fixed;
                continue;
            }
        }
        out << line;
    }
    QString s = out.join('\n');
    if (!hasWorkspace) {
        if (!s.endsWith('\n')) {
            s += '\n';
        }
        s += "\n# Its own workspace, wherever the folder is.\n[workspace]\n";
    }
    return s;
}

bool exampleCopied(const Example &e, const QString &parent)
{
    return QFileInfo::exists(parent + "/" + e.folderName(e.copyId));
}

bool copyExample(const Example &e, const QString &parent, QString *target, QString *error, bool fresh)
{
    QString id = e.copyId;
    int number = 0;
    if (fresh) { // the first "<id>-N" free, the id kept to the device's 24 characters
        for (number = 2;; number++) {
            QString suffix = QString("-%1").arg(number);
            id = e.copyId.left(24 - int(suffix.size())) + suffix;
            if (!QFileInfo::exists(parent + "/" + e.folderName(id))) {
                break;
            }
        }
    }
    *target = parent + "/" + e.folderName(id);
    if (QFileInfo::exists(*target)) {
        return true; // made before: the user's copy, maybe changed
    }
    Project src;
    if (!Project::open(e.dir, &src, error)) {
        return false;
    }
    src.id = id;
    if (!src.copyTo(parent, error)) {
        return false;
    }
    if (number > 0) { // "Tally 2": told apart in the lists (the manifest's own text kept)
        QFile m(*target + (e.plugin ? "/plugin.json" : "/manifest.json"));
        if (m.open(QIODevice::ReadOnly)) {
            QString text = QString::fromUtf8(m.readAll());
            m.close();
            static const QRegularExpression nameRe("(\"name\"\\s*:\\s*\")((?:[^\"\\\\]|\\\\.)*)\"");
            auto mm = nameRe.match(text);
            if (mm.hasMatch()) {
                text.replace(mm.capturedStart(2), mm.capturedLength(2), mm.captured(2) + QString(" %1").arg(number));
                if (m.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    m.write(text.toUtf8());
                }
            }
        }
    }
    if (e.lang == Project::Lang::Rust) {
        QString sdk = rustSdkDir();
        QString toml = standaloneCargoToml(readText(e.dir + "/Cargo.toml"), e.dir,
                                           sdk.isEmpty() ? QDir::cleanPath(e.dir + "/../..") : sdk);
        QFile f(*target + "/Cargo.toml");
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(toml.toUtf8()) < 0) {
            *error = QObject::tr("Cannot write %1.").arg(f.fileName());
            return false;
        }
    }
    return true;
}

// ---- Previews ---------------------------------------------------------------------------

QStringList scriptPictures(const QString &script, const QString &source, const QStringList &refDirs,
                           bool color)
{
    QFile f(script);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {};
    }
    const QString theme = color ? QStringLiteral("color") : QStringLiteral("mono");
    QString id; // the app the script installed from `source`
    bool open = false;
    QStringList out;
    while (!f.atEnd()) {
        QString line = QString::fromUtf8(f.readLine());
        int hash = line.indexOf(QRegularExpression("(^|\\s)#"));
        if (hash >= 0) {
            line.truncate(hash);
        }
        const QStringList w = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
        if (w.isEmpty()) {
            continue;
        }
        if (w[0] == "copydir" && w.size() == 3 && id.isEmpty() &&
            (source.isEmpty() || w[1].endsWith(source))) {
            QString dst = QFileInfo(w[2]).fileName();
            if (dst.endsWith(".pda")) {
                id = dst.chopped(4);
            }
        } else if (w[0] == "app" && w.size() == 2) {
            open = !id.isEmpty() && w[1] == id;
        } else if (w[0] == "key" && w.size() >= 2 && w[1] == "home") {
            open = false;
        } else if (w[0] == "check" && w.size() == 2 && open) {
            QString name = QString(w[1]).replace("$THEME", theme);
            for (const QString &d : refDirs) {
                QString png = d + "/" + name + ".png";
                if (QFileInfo::exists(png)) {
                    if (!out.contains(png)) {
                        out << png;
                    }
                    break;
                }
            }
        }
    }
    return out;
}

QStringList examplePictures(const Example &e, bool color, int max)
{
    const QString os = QStringLiteral(ALMANAC_OS_DIR);
    const QString folder = QFileInfo(e.dir).fileName(); // birds.pda
    const QString base = folder.chopped(4);
    QStringList out;
    auto add = [&out](const QStringList &more) {
        for (const QString &p : more) {
            if (!out.contains(p)) {
                out << p;
            }
        }
    };
    auto fromFolder = [&](const QString &dir, const QString &source, const QStringList &refs) {
        // the script named like the example first, then the rest by name
        QStringList scripts;
        for (const QFileInfo &fi : QDir(dir).entryInfoList({"*.txt"}, QDir::Files, QDir::Name)) {
            if (fi.completeBaseName() == base) {
                scripts.prepend(fi.absoluteFilePath());
            } else {
                scripts << fi.absoluteFilePath();
            }
        }
        for (const QString &sc : scripts) {
            add(scriptPictures(sc, source, refs, color));
        }
    };
    if (e.lang == Project::Lang::Rust) {
        QString sdk = rustSdkDir();
        if (!sdk.isEmpty()) {
            add(scriptPictures(sdk + "/tests/" + base + ".txt", "@PKG@",
                               {sdk + "/tests/ref", os + "/tests/ui/ref"}, color));
        }
    }
    if (out.isEmpty()) { // Lua and C, and a Rust example's Lua twin
        fromFolder(os + "/sdk/examples/tests", "../" + folder, {os + "/sdk/examples/tests/ref"});
        fromFolder(os + "/tests/ui", "sdk/examples/" + folder, {os + "/tests/ui/ref"});
    }
    while (out.size() > max) {
        out.removeLast();
    }
    return out;
}
