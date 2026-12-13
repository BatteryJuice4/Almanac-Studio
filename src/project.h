// project.h — an app project: a package folder (<id>.pda) with manifest.json, as the
// device installs it (os/sdk/README.md, "Packages"). A Lua app has main.lua; a native app
// (os/sdk/include/pda_native.h) has its sources (C: CMakeLists.txt + src/, Rust:
// Cargo.toml + src/) and is built into app.so (simulator) and app.bin (device).
// A plugin for Studio is a project too: a folder with plugin.json (plugins.h) and Lua code.
#pragma once

#include <QString>
#include <QStringList>

struct Project {
    enum class Lang { Lua, C, Rust };

    QString dir;  // absolute path of the <id>.pda folder
    QString id;   // the folder name without ".pda"
    QString name; // the manifest's "name" (or the id)
    Lang lang = Lang::Lua;
    QString native; // the manifest's "native" (app.bin) for C and Rust apps
    bool riscv = false;  // native apps: also built for devices with a RISC-V processor (setRiscv)
    bool plugin = false; // a plugin for Studio, not an app (its language is Lua)

    bool isOpen() const
    {
        return !dir.isEmpty();
    }
    QString path(const QString &rel) const
    {
        return dir + "/" + rel;
    }
    bool isNative() const
    {
        return lang != Lang::Lua;
    }
    QStringList luaFiles() const;    // package-relative, main.lua first
    QStringList sourceFiles() const; // what the files pane favours: Lua, or C/Rust sources
    QString mainFile() const;        // main.lua, src/main.c, src/lib.rs
    // The simulator's file for a native app (app.so for app.bin).
    QString hostBinary() const;
    // The device's file for RISC-V (app.riscv32.bin for app.bin; os/firmware/os/native_bin.c).
    QString riscvBinary() const;
    // Also build for RISC-V: Studio's own setting, kept for each project.
    void setRiscv(bool on);
    // The files that make up the installed app, package-relative: everything but build
    // folders, sources and build files of native apps, the other target's binary, and
    // dot files.
    QStringList packageFiles(bool forDevice) const;

    // The folder's name: "<id>.pda", a plugin's "<id>".
    QString folderName() const
    {
        return plugin ? id : id + ".pda";
    }

    // Opens a package folder or a plugin's; false and *error if it is neither.
    static bool open(const QString &dir, Project *out, QString *error);
    // Makes a new package <parent>/<id>.pda from the template; false and *error on
    // failure (bad id, folder exists, cannot write).
    // C copies os/sdk/templates/c; Rust runs the Rust SDK's `cargo pda new`.
    static bool create(const QString &parent, const QString &id, const QString &name, Project *out,
                       QString *error, Lang lang = Lang::Lua);
    // The same from a template folder (a plugin's): every file copied, with %NAME% and %ID%
    // in its text files filled in.
    static bool createFrom(const QString &templateDir, const QString &parent, const QString &id, const QString &name,
                           Project *out, QString *error);
    // A new plugin <parent>/<id>, from plugins/template.
    static bool createPlugin(const QString &parent, const QString &id, const QString &name, Project *out,
                             QString *error);
    // A template file's text with %NAME% and %ID% filled in; data that isn't text as it is.
    static QByteArray fillTemplate(const QByteArray &data, const QString &id, const QString &name);
    // A copy of the whole project (sources too, not build output) as <parent>/<folderName()>.
    bool copyTo(const QString &parent, QString *error) const;
    // The device's rule: 1-24 characters of a-z, 0-9, '-', '_'.
    static bool validId(const QString &id);

    // Copies the package into a card's PDA/apps/ (replacing an older copy, keeping the
    // app's data in PDA/appdata/), as copying it over USB would.
    // forDevice: a native app's app.bin, not app.so.
    bool installTo(const QString &cardRoot, QString *error, bool forDevice = false) const;

    // The one-file package's usual name: "<id>.<version>.pda" (the manifest's version).
    QString packageFileName() const;
    // Writes the device's files as a one-file package (pdafile.h; native apps: app.bin).
    bool writePackageFile(const QString &out, QString *error) const;
};

// cargo-pda (the Almanac Rust SDK), on PATH or in ~/.cargo/bin; empty if not installed.
QString cargoPdaPath();

// A place in a package file, from an error message such as
// "tally stopped: tally/main.lua:42: attempt to ..." or "tally/main.lua:3: '=' expected".
struct SourceLocation {
    QString file;    // package-relative ("main.lua", "lib/util.lua")
    int line = 0;    // 1-based; 0 if none was found
    QString message; // what follows "file:line: "
};
SourceLocation findLocation(const QString &text, const QString &id);
// A place in a compiler's message: "src/main.c:12:5: error: ..." (GCC, Clang, with an
// absolute or package-relative path) or "  --> src/lib.rs:12:5" (rustc).
SourceLocation findBuildLocation(const QString &line, const QString &projectDir);
// A place in a plugin's error: "main.lua:12: ...", for a file the plugin's folder has.
SourceLocation findPluginLocation(const QString &text, const QString &pluginDir);
