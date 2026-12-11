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
    QString dir;     // the example's own folder
    QString name;    // its manifest's "name"
    QString about;   // the first sentence of its main source's opening comment
    QString copyId;  // the id its copy gets ("birds-rs" when a Lua example is "birds")
    Project::Lang lang = Project::Lang::Lua;
};

// The Rust SDK's folder: $ALMANAC_RUST_SDK, else what `cargo pda sdk` prints (asked once).
// Empty when there is no SDK (or its cargo-pda is too old to say).
QString rustSdkDir();
// Every example: Lua, then C, then Rust, each sorted by name.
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
// The example's copy in parent (made the first time), as *target.
bool copyExample(const Example &e, const QString &parent, QString *target, QString *error);
