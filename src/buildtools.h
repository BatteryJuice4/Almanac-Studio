// buildtools.h — the tools C and Rust apps need (user, 2026-12-11): which are found, their
// versions, and how to install the rest on this system (Help ▸ Build Tools...). Each is
// checked by running it, so a broken install shows as missing too.
#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

class QProcess;

struct BuildTool {
    QString key;     // "cmake"
    QString name;    // "CMake"
    QString purpose; // what it is for
    bool optional = false;
    QString program; // what runs (empty: not found)
    QStringList args;
    QString install; // the command that installs it here (empty: no single command)
    QString note;    // words to go with it: where to run it, or how to get it without one
    // after the check:
    bool checked = false;
    bool found = false;
    QString version; // its first line of output, or what was found
    QString problem; // found but not usable, or why it is missing
};

// The system install hints are for: "arch", "debian", "fedora", "macos", "windows" or
// "other" (from /etc/os-release's ID and ID_LIKE on Linux).
QString buildToolsSystem();
// The tools, not yet checked, with hints for `system`.
QList<BuildTool> buildTools(const QString &system);
// Fills in a tool's result from what its program printed (the tests feed it).
void readToolOutput(BuildTool &t, int exitCode, const QString &output);

// Checks every tool at once, without blocking (each program has 15 seconds).
class BuildToolsCheck : public QObject
{
    Q_OBJECT
  public:
    explicit BuildToolsCheck(QObject *parent = nullptr);
    ~BuildToolsCheck() override;
    void start(); // again after an install: Check Again
    QList<BuildTool> tools() const
    {
        return tools_;
    }
    bool isRunning() const
    {
        return running_ > 0;
    }
    int missing() const; // the needed ones not found

  signals:
    void checked(int index);
    void done();

  private:
    QList<BuildTool> tools_;
    QList<QProcess *> procs_;
    int running_ = 0;
};
