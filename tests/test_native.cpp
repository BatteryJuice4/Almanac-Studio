// test_native.cpp — C and Rust projects: made from their templates, built (os/tools/
// pdabuild.sh) for the simulator and the device, a compiler error found in its file,
// installed without sources or build output, and run on the embedded device. The Rust
// part runs when the Almanac Rust SDK's cargo-pda is installed, the device builds when
// their toolchains are.
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include "nativebuild.h"
#include "packagecheck.h"
#include "project.h"
#include "simdevice.h"

class TestNative : public QObject
{
    Q_OBJECT
  private:
    QStringList log_;
    bool waitLog(const QString &text, int ms = 8000)
    {
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < ms) {
            for (const QString &l : log_) {
                if (l.contains(text)) {
                    return true;
                }
            }
            QTest::qWait(20);
        }
        return false;
    }

    // Builds and returns the output; QVERIFY-style result in *ok.
    QStringList build(const Project &p, bool forDevice, bool *ok, int ms = 240000)
    {
        NativeBuild b;
        QStringList out;
        connect(&b, &NativeBuild::line, this,
                [&out](int level, const QString &l) { out << QString::number(level) + " " + l; });
        *ok = b.start(p, forDevice) && b.waitForFinished(ms);
        return out;
    }

    // Runs an installed app on a fresh device: it starts natively and taps "Tap me".
    void runOnDevice(const Project &p, const QString &tmp)
    {
        SimDevice dev(tmp + "/device-" + p.id);
        log_.clear();
        connect(&dev, &SimDevice::logLine, this,
                [this](int, const QString &tag, const QString &m) { log_ << tag + ": " + m; });
        QSignalSpy frames(&dev, &SimDevice::frameReady);
        QString err;
        QVERIFY2(p.installTo(dev.cardRoot(), &err), qPrintable(err));
        QVERIFY(QFileInfo::exists(dev.cardRoot() + "/PDA/apps/" + p.id + ".pda/" + p.hostBinary()));
        QVERIFY(!QFileInfo::exists(dev.cardRoot() + "/PDA/apps/" + p.id + ".pda/src"));
        dev.start(p.id);
        QVERIFY(waitLog("native: starting " + p.id));
        QTRY_VERIFY_WITH_TIMEOUT(frames.count() > 0, 5000);
        QImage before = dev.frame();
        dev.pen(SimDevice::PenDown, 120, 185);
        dev.pen(SimDevice::PenUp, 120, 185);
        QTest::qWait(300);
        QVERIFY(dev.frame() != before); // "Tapped 1 times"
        QVERIFY(!waitLog("App Error", 100));
        dev.stop();
    }

  private slots:
    void findsCompilerPlaces()
    {
        QTemporaryDir tmp;
        QDir().mkpath(tmp.path() + "/src");
        QFile f(tmp.path() + "/src/main.c");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        QFile r(tmp.path() + "/src/lib.rs");
        QVERIFY(r.open(QIODevice::WriteOnly));
        r.close();
        SourceLocation l =
            findBuildLocation(tmp.path() + "/src/main.c:12:5: error: 'x' undeclared", tmp.path());
        QCOMPARE(l.file, QString("src/main.c"));
        QCOMPARE(l.line, 12);
        QCOMPARE(l.message, QString("'x' undeclared"));
        l = findBuildLocation("src/main.c:3: warning: unused", tmp.path());
        QCOMPARE(l.line, 3);
        l = findBuildLocation("   --> src/lib.rs:40:9", tmp.path());
        QCOMPARE(l.file, QString("src/lib.rs"));
        QCOMPARE(l.line, 40);
        // Not the project's: the SDK's headers, missing files, other text.
        QCOMPARE(findBuildLocation("/usr/include/stdio.h:1:1: error: x", tmp.path()).line, 0);
        QCOMPARE(findBuildLocation("src/nope.c:1:1: error: x", tmp.path()).line, 0);
        QCOMPARE(findBuildLocation("Compiling pda v0.1.0", tmp.path()).line, 0);
    }

    void cProject()
    {
        if (!NativeBuild::missingTool(Project{{}, {}, {}, Project::Lang::C, {}}, false).isEmpty()) {
            QSKIP("no CMake");
        }
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY2(Project::create(tmp.path(), "hello", "Hello C", &p, &err, Project::Lang::C),
                 qPrintable(err));
        QCOMPARE(int(p.lang), int(Project::Lang::C));
        QCOMPARE(p.name, QString("Hello C"));
        QCOMPARE(p.native, QString("app.bin"));
        QCOMPARE(p.mainFile(), QString("src/main.c"));
        QCOMPARE(p.sourceFiles(), QStringList({"src/main.c", "CMakeLists.txt"}));
        QFile main(p.path("src/main.c"));
        QVERIFY(main.open(QIODevice::ReadOnly));
        QByteArray src = main.readAll();
        QVERIFY(src.contains("pda_title(\"Hello C\")"));
        QVERIFY(!src.contains("%NAME%"));
        main.close();
        // Before a build the package check says so.
        QVector<PackageIssue> issues = checkPackage(p);
        QVERIFY(std::any_of(issues.begin(), issues.end(), [](const PackageIssue &i) {
            return i.level == PackageIssue::Error && i.file == "app.so";
        }));

        bool ok = false;
        QStringList out = build(p, false, &ok);
        QVERIFY2(ok, qPrintable(out.join('\n')));
        QVERIFY(QFileInfo::exists(p.path("app.so")));
        for (const PackageIssue &i : checkPackage(p)) {
            QVERIFY2(i.level != PackageIssue::Error, qPrintable(i.file + ": " + i.message));
        }
        QStringList files = p.packageFiles(false);
        QCOMPARE(files, QStringList({"app.so", "icon.pbm", "manifest.json"}));
        runOnDevice(p, tmp.path());

        // A compiler error: the build fails and names the file and line.
        QVERIFY(main.open(QIODevice::WriteOnly | QIODevice::Truncate));
        main.write(src.replace("taps++;", "taps++\n    nope();"));
        main.close();
        out = build(p, false, &ok);
        QVERIFY(!ok);
        bool found = false;
        for (const QString &l : out) {
            SourceLocation loc = findBuildLocation(l.mid(2), p.dir);
            if (l.startsWith("3 ") && loc.file == "src/main.c" && loc.line > 0) {
                found = true;
            }
        }
        QVERIFY2(found, qPrintable(out.join('\n')));

        // A copy (Open Example's way) has the sources and no build output.
        QVERIFY(main.open(QIODevice::WriteOnly | QIODevice::Truncate));
        main.write(src.replace("taps++\n    nope();", "taps++;"));
        main.close();
        QDir().mkpath(tmp.path() + "/copies");
        QVERIFY2(p.copyTo(tmp.path() + "/copies", &err), qPrintable(err));
        QVERIFY(QFileInfo::exists(tmp.path() + "/copies/hello.pda/src/main.c"));
        QVERIFY(QFileInfo::exists(tmp.path() + "/copies/hello.pda/CMakeLists.txt"));
        QVERIFY(!QFileInfo::exists(tmp.path() + "/copies/hello.pda/app.so"));
        QVERIFY(!QFileInfo::exists(tmp.path() + "/copies/hello.pda/build"));

        // For the device: app.bin, and only it installs.
        if (!NativeBuild::missingTool(p, true).isEmpty()) {
            return;
        }
        out = build(p, true, &ok);
        QVERIFY2(ok, qPrintable(out.join('\n')));
        QVERIFY(QFileInfo::exists(p.path("app.bin")));
        QCOMPARE(p.packageFiles(true), QStringList({"app.bin", "icon.pbm", "manifest.json"}));
        for (const PackageIssue &i : checkPackage(p, true)) {
            QVERIFY2(i.level != PackageIssue::Error, qPrintable(i.file + ": " + i.message));
        }

        // With RISC-V devices too: both files, until it is turned off again.
        p.setRiscv(true);
        Project again;
        QVERIFY(Project::open(p.dir, &again, &err));
        QVERIFY(again.riscv);
        if (NativeBuild::missingTool(p, true).isEmpty()) {
            out = build(p, true, &ok);
            QVERIFY2(ok, qPrintable(out.join('\n')));
            QCOMPARE(p.packageFiles(true), QStringList({"app.bin", "app.riscv32.bin", "icon.pbm", "manifest.json"}));
            QCOMPARE(p.packageFiles(false), QStringList({"app.so", "icon.pbm", "manifest.json"}));
        }
        p.setRiscv(false);
        QCOMPARE(p.packageFiles(true), QStringList({"app.bin", "icon.pbm", "manifest.json"}));
    }

    void rustProject()
    {
        if (cargoPdaPath().isEmpty()) {
            QSKIP("the Almanac Rust SDK (cargo-pda) is not installed");
        }
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY2(
            Project::create(tmp.path(), "hello-rs", "Hello Rust", &p, &err, Project::Lang::Rust),
            qPrintable(err));
        QCOMPARE(int(p.lang), int(Project::Lang::Rust));
        QCOMPARE(p.name, QString("Hello Rust"));
        QCOMPARE(p.mainFile(), QString("src/lib.rs"));
        QFile lib(p.path("src/lib.rs"));
        QVERIFY(lib.open(QIODevice::ReadOnly));
        QVERIFY(lib.readAll().contains("pda::title(\"Hello Rust\")"));
        lib.close();

        bool ok = false;
        QStringList out = build(p, false, &ok, 600000);
        QVERIFY2(ok, qPrintable(out.join('\n')));
        QVERIFY(QFileInfo::exists(p.path("app.so")));
        QCOMPARE(p.packageFiles(false), QStringList({"app.so", "icon.pbm", "manifest.json"}));
        runOnDevice(p, tmp.path());

        out = build(p, true, &ok, 600000);
        QVERIFY2(ok, qPrintable(out.join('\n')));
        QCOMPARE(p.packageFiles(true), QStringList({"app.bin", "icon.pbm", "manifest.json"}));

        // With RISC-V devices too: both files, until it is turned off again.
        p.setRiscv(true);
        Project again;
        QVERIFY(Project::open(p.dir, &again, &err));
        QVERIFY(again.riscv);
        if (NativeBuild::missingTool(p, true).isEmpty()) {
            out = build(p, true, &ok, 600000);
            QVERIFY2(ok, qPrintable(out.join('\n')));
            QCOMPARE(p.packageFiles(true), QStringList({"app.bin", "app.riscv32.bin", "icon.pbm", "manifest.json"}));
            QCOMPARE(p.packageFiles(false), QStringList({"app.so", "icon.pbm", "manifest.json"}));
        }
        p.setRiscv(false);
        QCOMPARE(p.packageFiles(true), QStringList({"app.bin", "icon.pbm", "manifest.json"}));
    }
};

QTEST_MAIN(TestNative)
#include "test_native.moc"
