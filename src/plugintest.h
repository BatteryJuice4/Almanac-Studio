// plugintest.h — tests of a plugin: the Lua files in its tests/ folder, each run on its own
// in the plugin's sandbox, with a pretend Studio (a project, editor, device, panels and web
// that the test sets up and looks at) and the table `test` (docs/plugins.md, "Tests").
#pragma once

#include <QStringList>
#include <functional>

// The plugin's tests/*.lua, by name.
QStringList listPluginTests(const QString &dir);

// Runs one ("tests/count.lua"). True: it passed. Otherwise *error says what failed, with
// its place. What the test and the plugin print goes to `say`.
bool runPluginTest(const QString &dir, const QString &rel, QString *error,
                   const std::function<void(const QString &)> &say);

// `almanac-studio --run-plugin-tests DIR`: runs them all and prints how they went. Returns
// how many failed, or 100 if the folder is no plugin or has no tests.
int runPluginTestsCommand(const QString &dir);
