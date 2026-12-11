// pdafile.h — one-file app packages (the OS's docs/store.md, os/pkgzip.h): a ZIP of the
// package files the device needs, deflated, checked against the device's rules first.
#pragma once

#include <QString>
#include <QStringList>

// Writes `files` (relative to `dir`) as a .pda package at `out`. False, with *error, if a
// file can't be read or the package breaks the device's rules (names, depth, count, size).
bool writePdaFile(const QString &dir, const QStringList &files, const QString &out,
                  QString *error);
