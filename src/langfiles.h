// langfiles.h — an app's string files, lang/<tag>.txt (os/firmware/os/lang.h, revision 33):
// the keys its code asks for, what the device would show, and new files to translate.
#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

#include "packagecheck.h"

struct Manifest;
struct Project;

namespace langfiles
{
constexpr int kFileMax = 32 * 1024; // the device reads up to 32 KB of a string file

// The keys the project's code passes as text to pda.tr (Lua), pda::tr (Rust) or pda_tr
// (C), in the order first used. Keys built at run time aren't seen.
QStringList usedKeys(const Project &p);
// Whether a string file (UTF-8 text) has key, read as the device reads it: the key itself,
// or for a count its "key.other" or another plural form.
bool hasKey(const QByteArray &file, const QString &key);
// The package-relative string file of a language: "lang/de.txt".
QString fileFor(const QString &tag);
// Problems with the string files of a project whose manifest is m.
QVector<PackageIssue> check(const Project &p, const Manifest &m);
// Writes the missing string files of m's languages: the default one with every used key
// it lacks (its text the key itself), the others with the default's lines commented out,
// to translate. Returns the files written or changed, package-relative.
QStringList addFiles(const Project &p, const Manifest &m, QString *error);
} // namespace langfiles
