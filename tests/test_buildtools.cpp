// test_buildtools.cpp — the build tools page (buildtools.h, buildtoolsdialog.h): install
// hints per system, reading each tool's output, and a real check of this computer.
// STUDIO_SHOT_DIR=<folder> saves the page.
#include <QLabel>
#include <QSignalSpy>
#include <QTest>

#include "buildtools.h"
#include "buildtoolsdialog.h"

namespace
{
BuildTool tool(const QList<BuildTool> &list, const QString &key)
{
    for (const BuildTool &t : list) {
        if (t.key == key) {
            return t;
        }
    }
    return {};
}
} // namespace

class TestBuildTools : public QObject
{
    Q_OBJECT
  private slots:
    void hints();
    void reading();
    void realCheck();
};

void TestBuildTools::hints()
{
    QStringList keys;
    for (const BuildTool &t : buildTools("arch")) {
        keys << t.key;
    }
    QCOMPARE(keys, QStringList({"cmake", "cc", "ninja", "arm", "clangd", "clang-format", "cargo", "target",
                                "riscv", "target-riscv", "cargo-pda", "rust-analyzer", "rustfmt", "gdb"}));
    QCOMPARE(tool(buildTools("arch"), "arm").install,
             QString("sudo pacman -S arm-none-eabi-gcc arm-none-eabi-newlib"));
    QCOMPARE(tool(buildTools("debian"), "arm").install,
             QString("sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi"));
    QVERIFY(tool(buildTools("fedora"), "clangd").install.contains("clang-tools-extra"));
    QVERIFY(tool(buildTools("macos"), "arm").install.contains("gcc-arm-embedded"));
    QVERIFY(tool(buildTools("windows"), "cmake").install.startsWith("winget install"));
    QVERIFY(tool(buildTools("windows"), "cargo").install.contains("Rustup"));
    QVERIFY(tool(buildTools("other"), "cargo").install.contains("sh.rustup.rs"));
    QCOMPARE(tool(buildTools("other"), "target").install,
             QString("rustup target add thumbv8m.main-none-eabihf"));
    QCOMPARE(tool(buildTools("other"), "cargo-pda").install,
             QString("cargo install --path cargo-pda")); // just the command
    QVERIFY(tool(buildTools("other"), "cargo-pda").note.contains("SDK's folder"));
    QVERIFY(tool(buildTools("other"), "cmake").install.isEmpty()); // no one command: words instead
    QVERIFY(!tool(buildTools("other"), "cmake").note.isEmpty());
    QVERIFY(tool(buildTools("arch"), "cmake").note.isEmpty());
    QVERIFY(tool(buildTools("other"), "ninja").optional);
    QVERIFY(!tool(buildTools("other"), "cmake").optional);
    QVERIFY(QStringList({"arch", "debian", "fedora", "macos", "windows", "other"})
                .contains(buildToolsSystem()));
}

void TestBuildTools::reading()
{
    BuildTool t = tool(buildTools("other"), "cmake");
    readToolOutput(t, 0, "cmake version 4.1.2\n\nCMake suite maintained...\n");
    QVERIFY(t.found && t.problem.isEmpty());
    QCOMPARE(t.version, QString("cmake version 4.1.2"));
    readToolOutput(t, 127, "error while loading shared libraries\n");
    QVERIFY(!t.found);
    QVERIFY(t.problem.contains("did not run"));

    BuildTool target = tool(buildTools("other"), "target");
    readToolOutput(target, 0, "x86_64-unknown-linux-gnu\nthumbv8m.main-none-eabihf\n");
    QVERIFY(target.found);
    readToolOutput(target, 0, "x86_64-unknown-linux-gnu\n");
    QVERIFY(!target.found);
    QCOMPARE(target.problem, QString("not added"));

    BuildTool rv = tool(buildTools("other"), "target-riscv");
    QVERIFY(rv.optional);
    readToolOutput(rv, 0, "thumbv8m.main-none-eabihf\n");
    QVERIFY(!rv.found);
    readToolOutput(rv, 0, "riscv32imac-unknown-none-elf\nthumbv8m.main-none-eabihf\n");
    QVERIFY(rv.found);

    BuildTool pda = tool(buildTools("other"), "cargo-pda");
    readToolOutput(pda, 0, "/home/me/Almanac-Rust\n");
    QVERIFY(pda.found);
    QVERIFY(pda.version.contains("Almanac-Rust"));
    readToolOutput(pda, 1, "error: no such command\n");
    QVERIFY(!pda.found);

    BuildTool ra = tool(buildTools("other"), "rust-analyzer");
    readToolOutput(ra, 1, "error: Unknown binary 'rust-analyzer' in official toolchain\n");
    QVERIFY(!ra.found);
    QVERIFY(ra.problem.contains("stand-in"));

    BuildTool cargo = tool(buildTools("other"), "cargo");
    cargo.program = "/usr/bin/cargo";
    readToolOutput(cargo, 0, "cargo 1.80.0\n");
    QVERIFY(cargo.found); // a distribution's cargo: a problem only when there is no rustup either
}

void TestBuildTools::realCheck()
{
    BuildToolsDialog d;
    QSignalSpy done(d.check(), &BuildToolsCheck::done);
    QVERIFY(done.wait(30000));
    QList<BuildTool> tools = d.check()->tools();
    for (const BuildTool &t : tools) {
        QVERIFY2(t.checked, qPrintable(t.key));
        QVERIFY2(t.found || !t.problem.isEmpty(), qPrintable(t.key)); // missing says why
    }
    // this computer builds C and Rust apps (os/CLAUDE.md): these are here
    QVERIFY(tool(tools, "cmake").found);
    QVERIFY(tool(tools, "cmake").version.startsWith("cmake version"));
    QVERIFY(tool(tools, "cc").found);
    d.show();
    QTest::qWait(100);
    bool summary = false;
    for (QLabel *l : d.findChildren<QLabel *>()) {
        summary = summary || l->text().contains("missing") || l->text().contains("Everything");
    }
    QVERIFY(summary);
    if (qEnvironmentVariableIsSet("STUDIO_SHOT_DIR")) {
        d.grab().save(qEnvironmentVariable("STUDIO_SHOT_DIR") + "/buildtools.png");
    }
}

QTEST_MAIN(TestBuildTools)
#include "test_buildtools.moc"
