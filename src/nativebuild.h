// nativebuild.h — builds a C or Rust app (os/tools/pdabuild.sh, which runs CMake or the
// Rust SDK's cargo-pda) for the simulator (app.so) or the device (app.bin), with its
// output line by line.
#pragma once

#include <QObject>
#include <QProcess>

#include "project.h"

// The environment builds and language servers run in: rustup's cargo first on PATH.
QProcessEnvironment nativeBuildEnv();
// A tool on that PATH (an absolute path), or empty.
QString findNativeTool(const QString &name);
// A compiler for RISC-V devices (or $PDA_RISCV_GCC), or empty.
QString riscvCompiler();

class NativeBuild : public QObject
{
    Q_OBJECT
  public:
    explicit NativeBuild(QObject *parent = nullptr);
    ~NativeBuild() override;

    // Starts a build; false (and a line saying why) if one is running or it can't start.
    bool start(const Project &p, bool forDevice);
    bool isRunning() const;
    void cancel();
    // For tests and the command line: blocks until done; the result.
    bool waitForFinished(int ms);
    // What a missing tool would stop: empty if the build can start.
    static QString missingTool(const Project &p, bool forDevice);

  signals:
    // level 1 normal, 2 warning, 3 error (as the device's log levels)
    void line(int level, const QString &text);
    void finished(bool ok);

  private:
    void readOutput(bool flush);

    QProcess *proc_ = nullptr;
    QByteArray pending_;
    bool ok_ = false;
    bool done_ = true;
};
