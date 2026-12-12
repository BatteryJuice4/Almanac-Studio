// examples.h — the example apps Studio offers: Lua and C from the OS's SDK
// (os/sdk/examples) and Rust from the Almanac Rust SDK that cargo-pda belongs to (its
// examples/ and tests/ apps, found with `cargo pda sdk`). Opening one copies it into the
// projects folder; a Rust copy is made standalone (its own workspace, the SDK's pda crate
// by absolute path), as `cargo pda new` makes a project.
#pragma once

#include <QList>
#include <QString>

#include "project.h"

struct Example {
    QString dir;    // the example's own folder
    QString name;   // its manifest's "name"
    QString about;  // the first sentence of its main source's opening comment
    QString copyId; // the id its copy gets ("birds-rs" when a Lua example is "birds")
    Project::Lang lang = Project::Lang::Lua;
    bool plugin = false; // a plugin for Studio (plugins/examples)

    QString folderName(const QString &id) const // its copy's
    {
        return plugin ? id : id + ".pda";
    }
};

// The Rust SDK's folder: $ALMANAC_RUST_SDK, else what `cargo pda sdk` prints (asked once).
// Empty when there is no SDK (or its cargo-pda is too old to say).
QString rustSdkDir();
// Every example: Lua, then C, then Rust, each sorted by name; then Studio's plugins.
QList<Example> listExamples();
// The example in a folder (as listExamples() describes it); false if it is not one.
bool exampleAt(const QString &dir, Example *out);
// "a two-sided screen (pda.h revision 27), a list ..." from a source's opening comment
// (Lua "--", C "/* * */", Rust "//!"), the app's name before a colon left out.
QString describeSource(const QString &text);
// A Rust SDK member's Cargo.toml made standalone: "x.workspace = true" keys take the
// SDK's [workspace.package] values, dependencies' relative paths become absolute (from
// srcDir), and an empty [workspace] is added.
QString standaloneCargoToml(const QString &text, const QString &srcDir, const QString &sdkDir);
// Pictures of the example, from the screenshot tests that run it: the OS's tests/ui
// scripts and the SDK's examples/tests for Lua and C, the Rust SDK's tests/<name>.txt
// for Rust (else its Lua twin's). The `check` pictures taken while the app is open, in
// order (at most `max`), mono or colour ($THEME); empty if no test runs it.
QStringList examplePictures(const Example &e, bool color, int max = 12);
// One script's: the checks after `app <id>` (until another app or Home), where <id> is
// the app a `copydir` whose source ends with `source` installed (any copydir if empty).
QStringList scriptPictures(const QString &script, const QString &source, const QStringList &refDirs,
                           bool color);
// The example's copy in parent (made the first time), as *target. fresh: another copy
// beside an earlier one, "<copyId>-2.pda" (the first number free), its manifest's name
// "<name> 2" (Copy Again).
bool copyExample(const Example &e, const QString &parent, QString *target, QString *error, bool fresh = false);
// Whether the example was copied into parent before.
bool exampleCopied(const Example &e, const QString &parent);
