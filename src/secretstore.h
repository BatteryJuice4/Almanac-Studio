// secretstore.h — keys and passwords for plugins, kept in the system's password store and
// nowhere else (docs/ai.md): the desktop's keyring on Linux (through libsecret's `secret-tool`),
// Credential Manager on Windows, the login keychain on macOS.
#pragma once

#include <QMap>
#include <QObject>
#include <QString>

#include <functional>

namespace SecretStore
{
// `owner` is whose it is (a plugin): one owner never gets another's. The answer comes later,
// unless `context` is gone by then. value is empty when there is none; error says what failed.
void get(const QString &owner, const QString &name, QObject *context,
         std::function<void(const QString &value, const QString &error)> done);
void set(const QString &owner, const QString &name, const QString &value, // empty: forget it
         QObject *context, std::function<void(const QString &error)> done);
void clear(const QString &owner); // all of them, for a plugin that is removed

// Tests put a map here ("owner/name" -> value): the user's real store is never touched.
extern QMap<QString, QString> *pretend;
} // namespace SecretStore
