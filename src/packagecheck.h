// packagecheck.h — checks a project against what the device accepts (os/sdk/README.md,
// "Packages"), so problems show in Studio rather than as a missing app on the device.
#pragma once

#include <QString>
#include <QVector>

struct Project;

struct PackageIssue {
    enum Level { Warning, Error } level; // Error: the device won't list or run the app
    QString file;                        // package-relative, or empty
    QString message;
};

// A native app is checked as built: its app.so (simulator) or, forDevice, its app.bin, and
// only the files that install (not sources or build folders).
QVector<PackageIssue> checkPackage(const Project &project, bool forDevice = false);
