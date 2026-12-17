// packagecheck.cpp — the device's package rules, in one place for Studio.
#include "packagecheck.h"

#include <functional>

#include <cstring>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QRegularExpression>

extern "C" {
#include "os/appset.h"
}

#include "luacheck.h"
#include "manifest.h"
#include "pbmicon.h"
#include "plugins.h"
#include "project.h"
#include "langfiles.h"

namespace
{
constexpr int kMaxDepth = 3;            // folders inside a package (pkg.c MAX_DEPTH)
constexpr qint64 kBigPackage = 4 << 20; // a hint, not a limit: the card is big, RAM isn't

// A plugin for Studio: what would stop it, and calls it has no permission for.
template <typename F> void checkPlugin(const Project &p, F err, F warn)
{
    const PluginInfo info = PluginInfo::read(p.dir);
    if (!info.error.isEmpty()) {
        err("plugin.json", info.error);
    }
    static const struct {
        const char *permission, *call;
    } needs[] = {
        {"project.read", R"(studio\.(project\.(files|read|open)|editor\.(file|selection))\b)"},
        {"project.read", R"(studio\.on\(\s*["'](opened|saved)["'])"},
        {"project.write", R"(studio\.(project\.write|editor\.insert|device\.screen)\b)"},
        {"problems", R"(studio\.problems\b)"},
        {"device", R"(studio\.device\b)"},
        {"build", R"(studio\.on\(\s*["'](before_run|after_build|before_install)["'])"},
        {"net", R"(studio\.http\b(?!\(\s*["']http:))"},
        {"net.local", R"(studio\.http\(\s*["']http:)"},
        {"ai", R"(studio\.ai_provider\b)"},
        {"helpers", R"(studio\.helper\b)"},
    };
    for (const QString &rel : p.luaFiles()) {
        QFile f(p.path(rel));
        if (!f.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QByteArray text = f.readAll();
        const QString se = luaSyntaxError(text, p.id + "/" + rel);
        if (!se.isEmpty()) {
            err(rel, se);
        }
        if (rel.startsWith("tests/")) {
            continue;
        }
        for (const auto &n : needs) {
            const QString permission = QString::fromLatin1(n.permission);
            const auto m = QRegularExpression(n.call).match(QString::fromUtf8(text));
            if (permission == "net" && info.permissions.contains("net.local")) {
                continue; // it may only talk to this computer
            }
            if (info.error.isEmpty() && m.hasMatch() && !info.permissions.contains(permission)) {
                warn(rel, QObject::tr("It uses %1, but plugin.json's \"permissions\" has no \"%2\": the call will fail.")
                              .arg(m.captured(0).section('(', 0, 0), permission));
            }
        }
    }
    for (auto h = info.helpers.constBegin(); h != info.helpers.constEnd(); ++h) {
        const QJsonObject files = h.value().toObject();
        for (auto f = files.constBegin(); f != files.constEnd(); ++f) {
            if (f.key() != "interpreter" && !QFileInfo(p.path(f.value().toString())).isFile()) {
                err("plugin.json", QObject::tr("The helper \"%1\" has no file %2.").arg(h.key(), f.value().toString()));
            }
        }
    }
}
} // namespace

QVector<PackageIssue> checkPackage(const Project &p, bool forDevice)
{
    QVector<PackageIssue> out;
    using Say = std::function<void(const QString &, const QString &)>;
    const Say err = [&out](const QString &f, const QString &m) {
        out.append({PackageIssue::Error, f, m});
    };
    const Say warn = [&out](const QString &f, const QString &m) {
        out.append({PackageIssue::Warning, f, m});
    };

    if (p.plugin) {
        checkPlugin(p, err, warn);
        return out;
    }
    if (p.isNative()) {
        QString bin = forDevice ? p.native : p.hostBinary();
        if (!QFileInfo::exists(p.path(bin))) {
            err(bin, forDevice
                         ? QObject::tr("There is no %1: build the app for the device.").arg(bin)
                         : QObject::tr("There is no %1: build the app.").arg(bin));
        }
    } else if (!QFileInfo::exists(p.path("main.lua"))) {
        err("main.lua", QObject::tr("There is no main.lua."));
    }
    // Manifest
    Manifest m;
    QString e;
    bool haveManifest = false;
    if (!QFileInfo::exists(p.path("manifest.json"))) {
        err("manifest.json",
            QObject::tr("There is no manifest.json: the device won't list the app."));
    } else if (!Manifest::load(p.path("manifest.json"), &m, &e)) {
        err("manifest.json", e);
    } else {
        haveManifest = true;
        for (const QString &prob : m.problems()) {
            bool fatal = prob.contains("won't list");
            out.append(
                {fatal ? PackageIssue::Error : PackageIssue::Warning, "manifest.json", prob});
        }
        if (QFileInfo(p.path("manifest.json")).size() > Manifest::kFileMax) {
            err("manifest.json", QObject::tr("manifest.json is over 4 KB: the device won't "
                                             "list the app."));
        }
        // The settings page (revision 19), read by the device's own parser.
        QFile mf(p.path("manifest.json"));
        if (mf.open(QIODevice::ReadOnly)) {
            QByteArray text = mf.readAll();
            json_t j;
            json_init(&j, text.constData(), (size_t)text.size());
            char key[16];
            if (json_obj_begin(&j)) {
                while (json_obj_key(&j, key, sizeof(key))) {
                    if (!strcmp(key, "settings")) {
                        if (appset_parse(&j, nullptr, 0) < 0) {
                            err("manifest.json",
                                QObject::tr("The \"settings\" page has a mistake (or more than "
                                            "%1 items): Settings won't show it. Each item needs "
                                            "a known type, a key used once and a label; a "
                                            "choice 2-8 items; a default in range.")
                                    .arg(APPSET_MAX));
                        }
                        break;
                    }
                    json_skip(&j);
                }
            }
        }
    }
    // "opens" (revision 45), by the device's rules (os/pkg.c read_opens).
    if (haveManifest && !m.opens.isEmpty()) {
        static const QRegularExpression ok(R"(^(\.[a-z0-9]{1,14}|[a-z0-9+.\-]{1,14}:)$)");
        QStringList bad;
        for (const QString &o : m.opens) {
            if (!ok.match(o).hasMatch()) {
                bad << o;
            }
        }
        if (!bad.isEmpty()) {
            warn("manifest.json",
                 QObject::tr("\"opens\" has %1, which the device leaves out: a link's scheme "
                             "and its colon (\"postcard:\") or a file's extension and its dot "
                             "(\".card\"), in small letters.")
                     .arg(bad.join(", ")));
        }
        if (m.opens.size() - bad.size() > 8) {
            warn("manifest.json", QObject::tr("\"opens\" lists more than eight: the device "
                                              "keeps the first eight."));
        }
    }
    // "sync" (Almanac Desktop): paths inside the app's folder, never out of it or hidden.
    if (haveManifest) {
        QStringList bad;
        for (const QString &s : m.sync) {
            if (s.isEmpty() || s.startsWith('/') || s.contains("..") || s.contains('\\') ||
                s.startsWith('.') || s.contains("/.")) {
                bad << s;
            }
        }
        if (!bad.isEmpty()) {
            warn("manifest.json", QObject::tr("\"sync\" has %1, which Almanac Desktop leaves "
                                              "out: name files inside the app's folder, not "
                                              "hidden ones (\"*.md\", \"notes/*.txt\").")
                                      .arg(bad.join(", ")));
        }
    }
    // String files (revision 33)
    if (haveManifest) {
        out += langfiles::check(p, m);
    }
    // Icon
    if (QFileInfo::exists(p.path("icon.pbm"))) {
        QFile f(p.path("icon.pbm"));
        PbmIcon icon;
        if (!f.open(QIODevice::ReadOnly) || !PbmIcon::parse(f.readAll(), &icon, &e)) {
            warn("icon.pbm", e + " " + QObject::tr("The launcher will show the generic icon."));
        } else if (icon.width() < 24 || icon.height() < 24) {
            warn("icon.pbm", QObject::tr("The icon is %1 x %2; 24 x 24 to 32 x 32 looks right.")
                                 .arg(icon.width())
                                 .arg(icon.height()));
        }
    } else {
        warn("icon.pbm", QObject::tr("There is no icon: the launcher will show the generic one."));
    }
    // Files: depth, Lua syntax, size
    qint64 total = 0;
    for (const QString &rel : p.packageFiles(forDevice)) {
        QFileInfo fi(p.path(rel));
        if (!p.isNative() || (rel != p.native && rel != p.hostBinary() && rel != p.riscvBinary())) {
            total += fi.size(); // the app's code isn't read into its memory like data
        }
        if (rel.count('/') > kMaxDepth) {
            err(rel, QObject::tr("Folders inside a package may go only %1 levels deep (the "
                                 "device's rule): deeper files aren't counted in the app's "
                                 "size, and Delete App may fail to remove them.")
                         .arg(kMaxDepth));
        }
        if (rel.endsWith(".lua") && !p.isNative()) {
            QFile f(fi.filePath());
            if (f.open(QIODevice::ReadOnly)) {
                QByteArray text = f.readAll();
                QString se = luaSyntaxError(text, p.id + "/" + rel);
                if (!se.isEmpty()) {
                    err(rel, se);
                }
                if (haveManifest && !m.net &&
                    (text.contains("pda.fetch") || text.contains("pda.connect"))) {
                    warn(rel, QObject::tr("It uses the network, but the manifest doesn't say "
                                          "\"net\": true (App Details: Network): every call "
                                          "will answer \"denied\"."));
                }
                if (haveManifest && !m.records &&
                    (text.contains("pda.records") || text.contains("pda.record(") ||
                     text.contains("pda.put_record") || text.contains("pda.delete_record"))) {
                    warn(rel, QObject::tr("It uses the calendar, contacts or to-dos, but the "
                                          "manifest doesn't say \"records\": true (App "
                                          "Details: Records): every call will answer \"not "
                                          "allowed\"."));
                }
                if (haveManifest && !m.uses.contains("location") && text.contains("pda.location")) {
                    warn(rel, QObject::tr("It asks where the device is, but the manifest's "
                                          "\"uses\" doesn't list \"location\" (App Details: "
                                          "Device parts): neither the Store nor the device can "
                                          "tell people that it wants a GPS."));
                }
                static const QRegularExpression trackCall(
                    R"(pda\.(documents|document_size|read_document)\(\s*["']track["'])");
                if (haveManifest && !m.tracks && QString::fromUtf8(text).contains(trackCall)) {
                    warn(rel, QObject::tr("It reads the GPS tracks, but the manifest doesn't say "
                                          "\"tracks\": true (App Details: Tracks): every call "
                                          "will answer \"not allowed\"."));
                }
                if (haveManifest && m.opens.isEmpty() && !m.receivesText &&
                    (text.contains("pda.launch_text") || text.contains("launch_text("))) {
                    warn(rel, QObject::tr("It asks what it was opened with, but the manifest has "
                                          "neither \"opens\" nor \"receives\" (App Details: "
                                          "Opens, Send To): no app will ever hand it anything."));
                }
                if (haveManifest && m.find.isEmpty() && text.contains("pda.find_target")) {
                    warn(rel, QObject::tr("It asks what the Find button found, but the manifest "
                                          "doesn't list its files in \"find\" (App Details: Find "
                                          "looks in): Find will never look in them."));
                }
                if (haveManifest && !m.background &&
                    (text.contains("pda.background(") || text.contains("pda_background_every") ||
                     text.contains("background_every("))) {
                    warn(rel, QObject::tr("It asks to run in the background, but the manifest "
                                          "doesn't say \"background\": true (App Details: "
                                          "Background): the call will answer \"not allowed\"."));
                }
                if (haveManifest && !m.mic && text.contains("pda.mic_open")) {
                    warn(rel, QObject::tr("It listens to the microphone, but the manifest "
                                          "doesn't say \"mic\": true (App Details: "
                                          "Microphone): the call will answer \"not allowed\"."));
                }
                if (haveManifest && !m.bluetooth &&
                    (text.contains("pda.ble_scan") || text.contains("ble::scan") ||
                     text.contains("pda_ble_scan"))) {
                    warn(rel, QObject::tr("It looks for Bluetooth devices, but the manifest "
                                          "doesn't say \"bluetooth\": true (App Details: "
                                          "Bluetooth): the call will answer \"not allowed\"."));
                }
            }
        }
    }
    if (total > kBigPackage) {
        warn(QString(), QObject::tr("The package is %1 MB: files the app reads are loaded into "
                                    "its 2 MB of memory.")
                            .arg(total / 1048576.0, 0, 'f', 1));
    }
    return out;
}
