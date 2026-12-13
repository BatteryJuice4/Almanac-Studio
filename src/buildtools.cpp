// buildtools.cpp — see buildtools.h.
#include "buildtools.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimer>

#include "nativebuild.h"
#include "project.h"

namespace
{
const char *const kTarget = "thumbv8m.main-none-eabihf"; // cargo-pda's device target
const char *const kRiscvTarget = "riscv32imac-unknown-none-elf"; // and for --for riscv32

QString osRelease(const QString &key)
{
    QFile f("/etc/os-release");
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString();
    }
    for (const QByteArray &l : f.readAll().split('\n')) {
        QString s = QString::fromUtf8(l).trimmed();
        if (s.startsWith(key + "=")) {
            s = s.mid(key.size() + 1);
            s.remove('"');
            return s;
        }
    }
    return QString();
}

// A program in rustup's folder first (a desktop launch's PATH may lack it).
QString find(const QString &name)
{
    return findNativeTool(name);
}
} // namespace

QString buildToolsSystem()
{
    const QString t = QSysInfo::productType();
    if (t == "macos" || t == "osx") {
        return "macos";
    }
    if (t == "windows") {
        return "windows";
    }
    const QString ids = osRelease("ID") + " " + osRelease("ID_LIKE");
    for (const char *k : {"arch", "debian", "ubuntu", "fedora"}) {
        if (ids.split(' ').contains(k)) {
            return QString(k) == "ubuntu" ? "debian" : k;
        }
    }
    return "other";
}

QList<BuildTool> buildTools(const QString &system)
{
    // the system's package commands for the C tools
    struct Pkg {
        const char *cmake, *cc, *ninja, *arm, *clangd, *format, *gdb;
    };
    Pkg pkg{};
    if (system == "arch") {
        pkg = {"sudo pacman -S cmake", "sudo pacman -S gcc",
               "sudo pacman -S ninja", "sudo pacman -S arm-none-eabi-gcc arm-none-eabi-newlib",
               "sudo pacman -S clang", "sudo pacman -S clang", "sudo pacman -S gdb"};
    } else if (system == "debian") {
        pkg = {"sudo apt install cmake",
               "sudo apt install build-essential",
               "sudo apt install ninja-build",
               "sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi",
               "sudo apt install clangd",
               "sudo apt install clang-format",
               "sudo apt install gdb"};
    } else if (system == "fedora") {
        pkg = {"sudo dnf install cmake",
               "sudo dnf install gcc",
               "sudo dnf install ninja-build",
               "sudo dnf install arm-none-eabi-gcc-cs arm-none-eabi-newlib",
               "sudo dnf install clang-tools-extra",
               "sudo dnf install clang-tools-extra",
               "sudo dnf install gdb"};
    } else if (system == "macos") {
        pkg = {"brew install cmake", "xcode-select --install",
               "brew install ninja", "brew install --cask gcc-arm-embedded",
               "brew install llvm",  "brew install clang-format", ""};
    } else if (system == "windows") {
        pkg = {"winget install Kitware.CMake",     "pacman -S mingw-w64-ucrt-x86_64-gcc",
               "winget install Ninja-build.Ninja", "winget install Arm.GnuArmEmbeddedToolchain",
               "winget install LLVM.LLVM",         "winget install LLVM.LLVM", ""};
    } else {
        pkg = {"", "", "", "", "", "", ""};
    }
    const QString rustup = system == "windows"
                               ? QStringLiteral("winget install Rustlang.Rustup")
                               : QStringLiteral("curl --proto '=https' --tlsv1.2 -sSf "
                                                "https://sh.rustup.rs | sh");
    QString cc;
    for (const char *c : {"cc", "gcc", "clang"}) {
        if (cc.isEmpty()) {
            cc = find(c);
        }
    }
    QList<BuildTool> t;
    t << BuildTool{"cmake",  "CMake",       QObject::tr("C apps: builds them"),
                   false,    find("cmake"), {"--version"},
                   pkg.cmake};
    t << BuildTool{"cc",
                   QObject::tr("C compiler"),
                   QObject::tr("C apps: runs them on Studio's device"),
                   false,
                   cc,
                   {"--version"},
                   pkg.cc};
    t << BuildTool{"ninja",
                   "Ninja",
                   QObject::tr("C apps: faster builds (CMake uses it when it is there)"),
                   true,
                   find("ninja"),
                   {"--version"},
                   pkg.ninja};
    t << BuildTool{"arm",
                   QObject::tr("Arm GNU Toolchain"),
                   QObject::tr("C apps: builds them for the device (Install to Card, packages)"),
                   false,
                   find("arm-none-eabi-gcc"),
                   {"--version"},
                   pkg.arm};
    t << BuildTool{"clangd",
                   "clangd",
                   QObject::tr("C apps: code help (completion, errors as you type)"),
                   true,
                   find("clangd"),
                   {"--version"},
                   pkg.clangd};
    t << BuildTool{"clang-format", "clang-format",       QObject::tr("C apps: Format Document"),
                   true,           find("clang-format"), {"--version"},
                   pkg.format};
    t << BuildTool{"cargo",
                   QObject::tr("Rust (rustup)"),
                   QObject::tr("Rust apps: builds them"),
                   false,
                   find("cargo"),
                   {"--version"},
                   rustup};
    t << BuildTool{"target",
                   QObject::tr("Rust's device target"),
                   QObject::tr("Rust apps: builds them for the device (%1)").arg(kTarget),
                   false,
                   find("rustup"),
                   {"target", "list", "--installed"},
                   QString("rustup target add %1").arg(kTarget)};
    t << BuildTool{"riscv",
                   QObject::tr("RISC-V compiler"),
                   QObject::tr("C apps: builds them for devices with a RISC-V processor too"),
                   true,
                   riscvCompiler(),
                   {"--version"},
                   QString()};
    t << BuildTool{"target-riscv",
                   QObject::tr("Rust's RISC-V target"),
                   QObject::tr("Rust apps: builds them for devices with a RISC-V processor too"),
                   true,
                   find("rustup"),
                   {"target", "list", "--installed"},
                   QString("rustup target add %1").arg(kRiscvTarget)};
    t << BuildTool{"cargo-pda",
                   QObject::tr("Almanac Rust SDK (cargo-pda)"),
                   QObject::tr("Rust apps: builds and packs them; its examples"),
                   false,
                   cargoPdaPath(),
                   {"sdk"},
                   "cargo install --path cargo-pda"};
    t << BuildTool{
        "rust-analyzer",       "rust-analyzer", QObject::tr("Rust apps: code help"), true,
        find("rust-analyzer"), {"--version"},   "rustup component add rust-analyzer"};
    t << BuildTool{"rustfmt",
                   "rustfmt",
                   QObject::tr("Rust apps: Format Document"),
                   true,
                   find("rustfmt"),
                   {"--version"},
                   "rustup component add rustfmt"};
    if (system != "macos" && system != "windows") { // where Studio can use it
        t << BuildTool{"gdb",
                       "gdb",
                       QObject::tr("C and Rust apps: the debugger, and where a crash happened"),
                       true,
                       find("gdb"),
                       {"--version"},
                       pkg.gdb};
    }
    // words for the rows that need them
    for (BuildTool &b : t) {
        if (b.key == "cargo-pda") {
            b.note = QObject::tr("In the Almanac Rust SDK's folder:");
        } else if (b.key == "cc" && system == "windows") {
            b.note = QObject::tr("In MSYS2's shell (msys2.org):");
        } else if (b.install.isEmpty()) {
            b.note =
                b.key == "arm"
                    ? QObject::tr("From your system's packages (arm-none-eabi-gcc and newlib), or "
                                  "developer.arm.com.")
                : b.key == "clangd"
                    ? QObject::tr("From your system's packages (often in clang or clang-tools).")
                : b.key == "riscv"
                    ? QObject::tr("xPack's riscv-none-elf-gcc (xpack.github.io), or one with newlib "
                                  "from your system's packages.")
                : b.key == "cmake" ? QObject::tr("From your system's packages, or cmake.org.")
                : b.key == "cc"    ? QObject::tr("gcc or clang from your system's packages.")
                                   : QObject::tr("From your system's packages.");
        }
    }
    return t;
}

void readToolOutput(BuildTool &t, int exitCode, const QString &output)
{
    t.checked = true;
    const QString first = output.trimmed().section('\n', 0, 0).trimmed();
    if (t.key == "target" || t.key == "target-riscv") {
        const QString name = t.key == "target" ? kTarget : kRiscvTarget;
        t.found = exitCode == 0 && output.split('\n').contains(name);
        t.version = t.found ? name : QString();
        if (!t.found) {
            t.problem =
                exitCode == 0 ? QObject::tr("not added") : QObject::tr("rustup did not answer");
        }
        return;
    }
    if (t.key == "cargo-pda") {
        t.found = exitCode == 0 && !first.isEmpty();
        t.version =
            t.found ? QObject::tr("SDK in %1").arg(QDir::toNativeSeparators(first)) : QString();
        if (!t.found) {
            t.problem = QObject::tr("too old to say where its SDK is: install it again");
        }
        return;
    }
    t.found = exitCode == 0;
    t.version = first;
    if (!t.found) {
        t.problem = t.key == "rust-analyzer"
                        ? QObject::tr("rustup's stand-in is there, the tool itself isn't")
                        : QObject::tr("it did not run (%1)").arg(first.left(80));
        return;
    }
    if (t.key == "cargo" && !t.program.startsWith(QDir::homePath() + "/.cargo/") &&
        find("rustup").isEmpty()) {
        t.problem = QObject::tr("not rustup's: this Rust can't build for the device");
    }
}

BuildToolsCheck::BuildToolsCheck(QObject *parent) : QObject(parent) {}

BuildToolsCheck::~BuildToolsCheck()
{
    for (QProcess *p : procs_) {
        p->disconnect(this);
        p->kill();
        p->waitForFinished(1000);
        delete p;
    }
}

int BuildToolsCheck::missing() const
{
    int n = 0;
    for (const BuildTool &t : tools_) {
        n += t.checked && !t.optional && (!t.found || !t.problem.isEmpty());
    }
    return n;
}

void BuildToolsCheck::start()
{
    for (QProcess *p : procs_) {
        p->disconnect(this);
        p->kill();
        p->deleteLater();
    }
    procs_.clear();
    tools_ = buildTools(buildToolsSystem());
    running_ = 0;
    for (int i = 0; i < tools_.size(); i++) {
        BuildTool &t = tools_[i];
        if (t.program.isEmpty()) {
            t.checked = true;
            t.problem = QObject::tr("not found");
            QTimer::singleShot(0, this, [this, i]() { emit checked(i); });
            continue;
        }
        auto *p = new QProcess(this);
        p->setProcessEnvironment(nativeBuildEnv());
        procs_ << p;
        running_++;
        auto finish = [this, p, i](int code) {
            if (!procs_.contains(p)) {
                return;
            }
            QString out = QString::fromUtf8(p->readAllStandardOutput());
            if (out.trimmed().isEmpty() ||
                code != 0) { // what went wrong, or a tool that prints there
                out += QString::fromUtf8(p->readAllStandardError());
            }
            readToolOutput(tools_[i], code, out);
            procs_.removeAll(p);
            p->deleteLater();
            emit checked(i);
            if (--running_ == 0) {
                emit done();
            }
        };
        connect(p, &QProcess::finished, this, [finish](int code, QProcess::ExitStatus st) {
            finish(st == QProcess::NormalExit ? code : -1);
        });
        connect(p, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart) {
                finish(-1);
            }
        });
        QTimer::singleShot(15000, p, [p]() { p->kill(); });
        p->start(t.program, t.args);
    }
    if (running_ == 0) {
        QTimer::singleShot(0, this, &BuildToolsCheck::done);
    }
}
