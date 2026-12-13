// nativebuild.cpp — runs os/tools/pdabuild.sh.
#include "nativebuild.h"

#include <QRegularExpression>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QEventLoop>
#include <QStandardPaths>
#include <QTimer>

namespace
{
QProcessEnvironment buildEnv()
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    // rustup's cargo and cargo-pda first: a desktop launch's PATH may lack them, and a
    // distribution's Rust (/usr/bin) has no device target.
    QString cargo = QDir::homePath() + "/.cargo/bin";
    QStringList path = env.value("PATH").split(QDir::listSeparator(), Qt::SkipEmptyParts);
#ifdef Q_OS_WIN
    cargo = QDir::toNativeSeparators(cargo);
#endif
    path.removeAll(cargo);
    if (QFileInfo::exists(cargo)) {
        path.prepend(cargo);
    }
    env.insert("PATH", path.join(QDir::listSeparator()));
    env.insert("CARGO_TERM_COLOR", "never");
    // compile_commands.json in build/sim, for clangd's code help (lsp.h)
    env.insert("CMAKE_EXPORT_COMPILE_COMMANDS", "ON");
    return env;
}

QString findTool(const QString &name)
{
    QString p = QStandardPaths::findExecutable(name);
    return p.isEmpty() ? QStandardPaths::findExecutable(name, {QDir::homePath() + "/.cargo/bin"})
                       : p;
}

int levelOf(const QString &l)
{
    QString t = l.trimmed();
    bool toolError = (t.startsWith("cargo-pda: ") || t.startsWith("mkpdabin: ")) &&
                     !t.contains(" bytes of code") && !t.contains("(simulator)") &&
                     !t.startsWith("cargo-pda: made ");
    if (t.startsWith("error") || l.contains(": error:") || l.contains(": fatal error:") ||
        t.startsWith("pdabuild: ") || toolError) {
        return 3;
    }
    if (t.startsWith("warning") || l.contains(": warning:")) {
        return 2;
    }
    return 1;
}
} // namespace

QProcessEnvironment nativeBuildEnv()
{
    return buildEnv();
}

QString findNativeTool(const QString &name)
{
    QString p = QStandardPaths::findExecutable(name, {QDir::homePath() + "/.cargo/bin"});
    return p.isEmpty() ? QStandardPaths::findExecutable(name) : p;
}

NativeBuild::NativeBuild(QObject *parent) : QObject(parent) {}

NativeBuild::~NativeBuild()
{
    cancel();
}

QString riscvCompiler()
{
    const QString set = qEnvironmentVariable("PDA_RISCV_GCC");
    if (!set.isEmpty() && QFileInfo::exists(set)) {
        return set;
    }
    // os/sdk/native/riscv32.cmake's names
    for (const char *n : {"riscv-none-elf-gcc", "riscv32-unknown-elf-gcc", "riscv64-unknown-elf-gcc"}) {
        const QString p = findTool(n);
        if (!p.isEmpty()) {
            return p;
        }
    }
    return QString();
}

// Whether rustup has a target. Yes when there is no asking: the build says what is wrong.
static bool rustTargetAdded(const QString &target)
{
    const QString rustup = findNativeTool("rustup");
    if (rustup.isEmpty()) {
        return true;
    }
    QProcess p;
    p.setProcessEnvironment(buildEnv());
    p.start(rustup, {"target", "list", "--installed"});
    if (!p.waitForFinished(5000) || p.exitCode() != 0) {
        return true;
    }
    return QString::fromUtf8(p.readAllStandardOutput()).split(QRegularExpression("\\s+")).contains(target);
}

QString NativeBuild::missingTool(const Project &p, bool forDevice)
{
    if (p.lang == Project::Lang::Rust) {
        if (findTool("cargo").isEmpty()) {
            return tr("Rust apps need Rust (rustup.rs).");
        }
        if (forDevice && p.riscv && !rustTargetAdded("riscv32imac-unknown-none-elf")) {
            return tr("Building for RISC-V devices needs Rust's target: \"rustup target add "
                      "riscv32imac-unknown-none-elf\".");
        }
        if (cargoPdaPath().isEmpty()) {
            return tr("Rust apps need the Almanac Rust SDK: \"cargo install --path cargo-pda\" "
                      "in its folder.");
        }
    } else if (p.lang == Project::Lang::C) {
        if (findTool("cmake").isEmpty()) {
            return tr("C apps need CMake.");
        }
        if (forDevice && findTool("arm-none-eabi-gcc").isEmpty()) {
            return tr("Building for the device needs the Arm GNU toolchain (arm-none-eabi-gcc).");
        }
        if (forDevice && p.riscv && riscvCompiler().isEmpty()) {
            return tr("Building for RISC-V devices needs a RISC-V compiler (riscv-none-elf-gcc).");
        }
    }
    return QString();
}

bool NativeBuild::isRunning() const
{
    return !done_;
}

bool NativeBuild::start(const Project &p, bool forDevice)
{
    if (isRunning()) {
        emit line(3, tr("A build is already running."));
        return false;
    }
    QString missing = missingTool(p, forDevice);
    if (!missing.isEmpty()) {
        emit line(3, missing + " " + tr("Help > Build Tools shows what is missing and how to install it."));
        return false;
    }
    delete proc_;
    proc_ = new QProcess(this);
    proc_->setProcessEnvironment(buildEnv());
    proc_->setProcessChannelMode(QProcess::MergedChannels);
    proc_->setWorkingDirectory(p.dir);
    pending_.clear();
    ok_ = false;
    done_ = false;
    connect(proc_, &QProcess::readyRead, this, [this] { readOutput(false); });
    connect(proc_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus st) {
        readOutput(true);
        ok_ = st == QProcess::NormalExit && code == 0;
        done_ = true;
        emit finished(ok_);
    });
    connect(proc_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart && !done_) {
            emit line(3, tr("Cannot start the build (sh)."));
            done_ = true;
            emit finished(false);
        }
    });
    emit line(1, forDevice ? tr("Building %1 for the device...").arg(p.name)
                           : tr("Building %1 for the simulator...").arg(p.name));
    QStringList args{QStringLiteral(ALMANAC_OS_DIR "/tools/pdabuild.sh"), forDevice ? "--device" : "--sim"};
    if (forDevice && p.riscv) {
        args << "--for" << "arm,riscv32";
    }
    proc_->start("sh", args << p.dir);
    return true;
}

void NativeBuild::cancel()
{
    if (proc_ && proc_->state() != QProcess::NotRunning) {
        proc_->kill();
        proc_->waitForFinished(3000);
    }
}

bool NativeBuild::waitForFinished(int ms)
{
    if (done_) {
        return ok_;
    }
    QEventLoop loop;
    QTimer t;
    t.setSingleShot(true);
    connect(&t, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(this, &NativeBuild::finished, &loop, &QEventLoop::quit);
    t.start(ms);
    loop.exec();
    return done_ && ok_;
}

void NativeBuild::readOutput(bool flush)
{
    pending_ += proc_->readAll();
    int nl;
    while ((nl = pending_.indexOf('\n')) >= 0) {
        QString l = QString::fromUtf8(pending_.left(nl)).trimmed().isEmpty()
                        ? QString()
                        : QString::fromUtf8(pending_.left(nl));
        pending_.remove(0, nl + 1);
        if (!l.isEmpty()) {
            emit line(levelOf(l), l);
        }
    }
    if (flush && !pending_.trimmed().isEmpty()) {
        QString l = QString::fromUtf8(pending_);
        pending_.clear();
        emit line(levelOf(l), l);
    }
}
