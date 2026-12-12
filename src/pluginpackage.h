// pluginpackage.h — a plugin's folder as one file, for its way to and from a store
// (docs/plugins.md, "Sharing"): an ordinary ZIP with the folder in it. The store's checks
// are in ../Almanac-Store's core/src/plugin.rs: keep the limits in step.
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

constexpr qint64 kPluginPackedMax = 12ll << 20;

// What goes into the package: everything but hidden files, the tests and Python's caches.
QStringList pluginFiles(const QString &dir);
// `<id>/...` as a ZIP. Empty: *error.
QByteArray packPlugin(const QString &dir, QString *error);
// Unpacks into the empty folder `to`, and lets its helper programs be started.
bool unpackPlugin(const QByteArray &zip, const QString &to, QString *error);
