// test_gdb.cpp — C and Rust apps run in a process of their own (almanac-device) under
// gdb: breakpoints, steps, variables, pausing, crashes, and the same without gdb.
// STUDIO_TEST_RUST_GDB=<Almanac-Rust>/examples/hedgerow.pda also steps through a Rust app
// (built for the simulator). STUDIO_SHOT_DIR=<folder> saves a picture.
#include <QDir>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QFile>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include "codeeditor.h"
#include "consoleview.h"
#include "gdbsession.h"
#include "mainwindow.h"
#include "nativebuild.h"
#include "project.h"
#include "simdevice.h"
#include "simlib.h"
#include "theme.h"

static const char kApp[] = "#include \"pda_native.h\"\n"                   // 1
                           "typedef struct { int x, y; } spot_t;\n"        // 2
                           "static int taps;\n"                            // 3
                           "static int twice(int n)\n"                     // 4
                           "{\n"                                           // 5
                           "    int r = n * 2;\n"                          // 6
                           "    return r;\n"                               // 7
                           "}\n"                                           // 8
                           "static void tapped(const spot_t *s)\n"         // 9
                           "{\n"                                           // 10
                           "    taps++;\n"                                 // 11
                           "    pda_title(\"Tapped\");\n"                  // 12
                           "    int t = twice(s->x);\n"                    // 13
                           "    pda_title(t > 10 ? \"Far\" : \"Near\");\n" // 14
                           "}\n"                                           // 15
                           "static void start(void)\n"                     // 16
                           "{\n"                                           // 17
                           "    pda_title(\"Gdb\");\n"                     // 18
                           "}\n"                                           // 19
                           "static void event(const pda_event_t *e)\n"     // 20
                           "{\n"                                           // 21
                           "    if (e->type != PDA_EVT_PEN_DOWN) {\n"      // 22
                           "        return;\n"                             // 23
                           "    }\n"                                       // 24
                           "    spot_t s = {e->x, e->y};\n"                // 25
                           "    if (s.y < 100) {\n"                        // 26
                           "        tapped(&s);\n"                         // 27
                           "    } else if (s.y < 150) {\n"                 // 28
                           "        volatile int *nowhere = 0;\n"          // 29
                           "        *nowhere = 1;\n"                       // 30
                           "    } else {\n"                                // 31
                           "        volatile int on = 1;\n"                // 32
                           "        while (on) {\n"                        // 33
                           "        }\n"                                   // 34
                           "    }\n"                                       // 35
                           "}\n"                                           // 36
                           "static void stop(void)\n"                      // 37
                           "{\n"                                           // 38
                           "}\n"                                           // 39
                           "PDA_APP(start, event, stop);\n";               // 40

class TestGdb : public QObject
{
    Q_OBJECT

    QTemporaryDir tmp_;
    Project p_;

    static QString var(const DebugStop &s, int frame, const QString &name)
    {
        for (const DebugVar &v : s.frames.value(frame).vars) {
            if (v.name == name) {
                return v.value;
            }
        }
        return "(none)";
    }
    static QString at(const DebugStop &s, int frame = 0)
    {
        const DebugFrame f = s.frames.value(frame);
        return QString("%1 %2 %3:%4").arg(s.reason, f.function, f.file).arg(f.line);
    }
    // Waits for the next stop; an empty one if none comes.
    static DebugStop stopped(QSignalSpy &spy, int ms = 15000)
    {
        if (spy.isEmpty() && !spy.wait(ms)) {
            return {};
        }
        return spy.takeFirst().at(0).value<DebugStop>();
    }
    static void tap(SimDevice &d, int x, int y)
    {
        d.pen(SimDevice::PenDown, x, y);
        d.pen(SimDevice::PenUp, x, y);
    }
    void install(SimDevice &d)
    {
        QString err;
        QVERIFY2(p_.installTo(d.cardRoot(), &err), qPrintable(err));
        d.setNativeApp(p_.dir, p_.id);
    }
    // The app is up once its work is reported.
    static bool up(QSignalSpy &work)
    {
        return QTest::qWaitFor(
            [&work]() {
                for (const auto &w : work) {
                    if (w.at(0).value<DeviceWork>().app == "gdbapp") {
                        return true;
                    }
                }
                return false;
            },
            20000);
    }

  private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        if (!NativeBuild::missingTool(Project{{}, {}, {}, Project::Lang::C, {}}, false).isEmpty()) {
            QSKIP("no CMake");
        }
        QString err;
        QVERIFY2(Project::create(tmp_.path(), "gdbapp", "Gdb", &p_, &err, Project::Lang::C),
                 qPrintable(err));
        QFile f(p_.path("src/main.c"));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(kApp);
        f.close();
        NativeBuild b;
        QVERIFY(b.start(p_, false));
        QVERIFY(b.waitForFinished(120000));
    }

    void replies()
    {
        GdbReply r = GdbReply::parse("12^done,stack=[frame={level=\"0\",func=\"a\"},frame={level="
                                     "\"1\"}],x=\"q\\\"\\303\\251\\n\"");
        QCOMPARE(r.token, 12);
        QCOMPARE(r.kind, '^');
        QCOMPARE(r.what, QString("done"));
        QCOMPARE(r.data.value("stack").toList().size(), 2);
        QCOMPARE(r.data.value("stack").toList()[0].toMap().value("func").toString(), QString("a"));
        QCOMPARE(r.data.value("x").toString(), QString::fromUtf8("q\"é\n"));
        r = GdbReply::parse("*stopped,reason=\"breakpoint-hit\",l=[],t={},n=[\"1\",\"2\"]");
        QCOMPARE(r.kind, '*');
        QCOMPARE(r.data.value("n").toList().size(), 2);
        QCOMPARE(int(GdbReply::parse("~\"hello\"").kind), 0);
        QCOMPARE(int(GdbReply::parse("(gdb)").kind), 0);
        GdbReply::parse("^done,broken={a=\"1"); // cut off: no crash
    }

    void steps()
    {
        if (GdbSession::program().isEmpty()) {
            QSKIP("no gdb");
        }
        SimDevice d(tmp_.path() + "/dev");
        install(d);
        QSignalSpy stops(&d, &SimDevice::paused), work(&d, &SimDevice::worked);
        d.setBreakpoint("gdbapp/src/main.c", 18, true);
        d.start("gdbapp");
        QVERIFY(d.isSeparate());
        DebugStop s = stopped(stops);
        QCOMPARE(at(s), QString("breakpoint start gdbapp/src/main.c:18"));
        QCOMPARE(s.frames.size(), 1); // only the app's own calls
        QCOMPARE(var(s, 0, "taps"), QString("0"));
        QVERIFY(d.isPaused());
        d.debug(SIMLIB_DEBUG_CONTINUE);
        QVERIFY(up(work));
        QVERIFY(!d.frame().isNull());

        // a breakpoint set while it runs
        d.setBreakpoint("gdbapp/src/main.c", 11, true);
        QTest::qWait(300);
        tap(d, 40, 50);
        s = stopped(stops);
        QCOMPARE(at(s), QString("breakpoint tapped gdbapp/src/main.c:11"));
        QCOMPARE(at(s, 1), QString("breakpoint event gdbapp/src/main.c:27"));
        QCOMPARE(var(s, 0, "s"), QString("{x = 40, y = 50}")); // what it points at
        QCOMPARE(var(s, 1, "s"), QString("{x = 40, y = 50}"));
        d.debug(SIMLIB_DEBUG_STEP_OVER);
        s = stopped(stops);
        QCOMPARE(at(s), QString("step tapped gdbapp/src/main.c:12"));
        QCOMPARE(var(s, 0, "taps"), QString("1"));
        d.debug(SIMLIB_DEBUG_STEP_IN); // pda_title is the system's: not into it
        QCOMPARE(at(stopped(stops)), QString("step tapped gdbapp/src/main.c:13"));
        d.debug(SIMLIB_DEBUG_STEP_IN);
        s = stopped(stops);
        QCOMPARE(at(s), QString("step twice gdbapp/src/main.c:6"));
        QCOMPARE(var(s, 0, "n"), QString("40"));
        d.debug(SIMLIB_DEBUG_STEP_OUT);
        s = stopped(stops);
        QCOMPARE(at(s), QString("step tapped gdbapp/src/main.c:13"));
        d.debug(SIMLIB_DEBUG_STEP_OVER);
        s = stopped(stops);
        QCOMPARE(at(s), QString("step tapped gdbapp/src/main.c:14"));
        QCOMPARE(var(s, 0, "t"), QString("80"));
        d.debug(SIMLIB_DEBUG_STEP_OUT);
        QVERIFY(stopped(stops).frames.value(0).function == "event");
        d.debug(SIMLIB_DEBUG_STEP_OUT); // out of the app: it waits again
        QTRY_VERIFY(!d.isPaused());
        QVERIFY(!stops.wait(500));

        // Pause while it waits: the next thing it does
        d.clearBreakpoints();
        d.debug(SIMLIB_DEBUG_PAUSE);
        QTest::qWait(700);
        tap(d, 40, 50);
        s = stopped(stops);
        QVERIFY2(at(s).startsWith("pause event gdbapp/src/main.c:2"),
                 qPrintable(at(s))); // its first line
        QVERIFY2(var(s, 0, "e").contains("x = 40"), qPrintable(var(s, 0, "e")));
        d.debug(SIMLIB_DEBUG_CONTINUE);
        QVERIFY(!stops.wait(700)); // and only there

        // in a loop: where it is
        tap(d, 40, 200);
        QTest::qWait(300);
        d.debug(SIMLIB_DEBUG_PAUSE);
        s = stopped(stops);
        QVERIFY2(at(s).startsWith("pause event gdbapp/src/main.c:3"), qPrintable(at(s)));
        // stopping while it is stopped there, in a loop that never ends
        QElapsedTimer t;
        t.start();
        d.stop();
        QVERIFY(!d.isRunning());
        QVERIFY(!d.isPaused());
        QVERIFY2(t.elapsed() < 8000, qPrintable(QString::number(t.elapsed())));
    }

    void crash()
    {
        if (GdbSession::program().isEmpty()) {
            QSKIP("no gdb");
        }
        SimDevice d(tmp_.path() + "/dev");
        install(d);
        QSignalSpy stops(&d, &SimDevice::paused), work(&d, &SimDevice::worked),
            gone(&d, &SimDevice::crashed);
        d.start("gdbapp");
        QVERIFY(up(work));
        tap(d, 40, 120);
        DebugStop s = stopped(stops);
        QCOMPARE(at(s), QString("crash event gdbapp/src/main.c:30"));
        QCOMPARE(s.detail, QString("Segmentation fault"));
        QCOMPARE(var(s, 0, "nowhere"), QString("0x0"));
        d.debug(SIMLIB_DEBUG_CONTINUE); // there is no going on
        QTRY_COMPARE(gone.size(), 1);
        QCOMPARE(gone[0][0].toString(), QString("Segmentation fault"));
        QVERIFY(!d.isRunning());
        // and it runs again
        work.clear();
        d.start("gdbapp");
        QVERIFY(up(work));
        d.stop();
        QCOMPARE(gone.size(), 1);
    }

    void withoutGdb()
    {
        const QByteArray path = qgetenv("PATH");
        if (!GdbSession::program().isEmpty()) { // (on Windows the PATH is also where Qt is)
            qputenv("PATH", "/nonexistent");
        }
        SimDevice d(tmp_.path() + "/dev");
        install(d);
        QSignalSpy work(&d, &SimDevice::worked), gone(&d, &SimDevice::crashed);
        QVERIFY(!d.canDebugNative());
        d.start("gdbapp");
        const bool ok = up(work);
        qputenv("PATH", path);
        QVERIFY(ok);
        tap(d, 40, 120);
        QTRY_COMPARE(gone.size(), 1);
        QVERIFY(gone[0][0].toString().contains("crashed"));
        QVERIFY(!d.isRunning());
    }

    void window()
    {
        if (GdbSession::program().isEmpty()) {
            QSKIP("no gdb");
        }
        QSettings().clear();
        Theme::apply(Theme::Dark);
        MainWindow w;
        w.resize(1400, 860);
        w.show();
        QVERIFY(w.openProject(p_.dir));
        CodeEditor *ed = w.openFile("src/main.c");
        QVERIFY(ed);
        w.addBreakpoint("src/main.c", 13);
        QCOMPARE(ed->breakpoints(), QList<int>{13});
        QSignalSpy stops(w.device(), &SimDevice::paused), work(w.device(), &SimDevice::worked);
        QVERIFY(w.run()); // builds it first
        QVERIFY(up(work));
        tap(*w.device(), 40, 50);
        QTRY_COMPARE_WITH_TIMEOUT(stops.size(), 1, 20000);
        if (const QString dir = qEnvironmentVariable("STUDIO_SHOT_DIR"); !dir.isEmpty()) {
            QTest::qWait(200);
            w.grab().save(dir + "/gdb-stop.png");
        }
        w.debugCommand(SIMLIB_DEBUG_CONTINUE);
        QTRY_VERIFY(!w.device()->isPaused());
        tap(*w.device(), 40, 120);
        QTRY_COMPARE_WITH_TIMEOUT(stops.size(), 2, 20000);
        if (const QString dir = qEnvironmentVariable("STUDIO_SHOT_DIR"); !dir.isEmpty()) {
            w.findChild<QDockWidget *>("output")->raise();
            QTest::qWait(200);
            w.grab().save(dir + "/gdb-crash.png");
        }
        w.device()->stop();
    }

    void rust()
    {
        const QString dir = qEnvironmentVariable("STUDIO_TEST_RUST_GDB");
        if (dir.isEmpty() || GdbSession::program().isEmpty()) {
            QSKIP("STUDIO_TEST_RUST_GDB isn't set");
        }
        Project p;
        QString err;
        QVERIFY2(Project::open(dir, &p, &err), qPrintable(err));
        SimDevice d(tmp_.path() + "/devr");
        QVERIFY2(p.installTo(d.cardRoot(), &err), qPrintable(err));
        d.setNativeApp(p.dir, p.id, true);
        QSignalSpy stops(&d, &SimDevice::paused);
        QFile f(p.path("src/lib.rs"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QStringList lines = QString::fromUtf8(f.readAll()).split('\n');
        const int line = int(lines.indexOf(QRegularExpression(".*let best = format!.*"))) + 1;
        QVERIFY(line > 0);
        d.setBreakpoint(p.id + "/src/lib.rs", line, true);
        d.start(p.id);
        DebugStop s = stopped(stops, 30000);
        QCOMPARE(s.frames.value(0).line, line);
        QCOMPARE(s.frames.value(1).function, QString("event"));
        QVERIFY2(var(s, 0, "self").contains("tiles"), qPrintable(var(s, 0, "self")));
        QElapsedTimer t;
        t.start();
        for (int k = 0; k < 3; k++) { // into what the line calls, never into the library
            d.debug(SIMLIB_DEBUG_STEP_IN);
            s = stopped(stops, 30000);
            QVERIFY(!s.frames.isEmpty());
            QCOMPARE(s.frames[0].file, p.id + "/src/lib.rs");
            qInfo() << at(s) << var(s, 0, "best") << var(s, 0, "b") << t.restart() << "ms";
        }
        d.debug(SIMLIB_DEBUG_CONTINUE);
        QTRY_VERIFY(!d.isPaused());
        d.debug(SIMLIB_DEBUG_PAUSE);
        QTest::qWait(2500);
        d.key(SIMLIB_KEY_LEFT, true);
        d.key(SIMLIB_KEY_LEFT, false);
        s = stopped(stops, 30000);
        QCOMPARE(at(s).section(' ', 0, 1), QString("pause event"));
        d.stop();
    }
};

QTEST_MAIN(TestGdb)
#include "test_gdb.moc"
