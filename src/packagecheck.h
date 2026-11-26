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

QVector<PackageIssue> checkPackage(const Project &project);
