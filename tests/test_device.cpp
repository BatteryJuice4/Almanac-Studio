// test_device.cpp — the embedded device: a project installed on its card runs, draws,
// takes a tap, reports an app's error with its file and line, and stops.
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "form.h"
#include "pbmicon.h"
#include "project.h"
#include "simdevice.h"

class TestDevice : public QObject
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

  private slots:
    void packageFile()
    {
        // Project > Make Package File: a .pda file the device installs when it is dropped
        // into PDA/apps/ (os/pkgzip.c), and that then runs.
        QTemporaryDir tmp;
        SimDevice dev(tmp.path() + "/device");
        connect(&dev, &SimDevice::logLine, this,
                [this](int, const QString &tag, const QString &m) { log_ << tag + ": " + m; });
        Project tally;
        QString err;
        QVERIFY2(Project::open(ALMANAC_OS_DIR "/sdk/examples/tally.pda", &tally, &err),
                 qPrintable(err));
        QCOMPARE(tally.packageFileName().section('.', 0, 0), QString("tally"));
        QDir().mkpath(dev.cardRoot() + "/PDA/apps");
        QString file = dev.cardRoot() + "/PDA/apps/" + tally.packageFileName();
        QVERIFY2(tally.writePackageFile(file, &err), qPrintable(err));
        dev.start("tally");
        QVERIFY(waitLog("pkgzip: installed tally"));
        QVERIFY(waitLog("os: starting app 'tally'"));
        dev.stop();
        QVERIFY(!QFileInfo::exists(file));
        QVERIFY(QFileInfo::exists(dev.cardRoot() + "/PDA/apps/tally.pda/manifest.json"));
    }

    void deviceSpeed()
    {
        // os/docs/speed.md: a wrong device is refused; a known one slows the device down
        QTemporaryDir tmp;
        SimDevice dev(tmp.path() + "/device");
        QVERIFY(!dev.setSpeed("no-such-device"));
        QVERIFY(dev.setSpeed("rev1"));
        QCOMPARE(dev.speed(), QString("rev1"));
        dev.start("launcher");
        QTRY_VERIFY_WITH_TIMEOUT(dev.speedText().contains("slower than this PC"), 5000);
        dev.stop();
        QVERIFY(dev.setSpeed(QString()));
    }

    void parts()
    {
        // Built-in parts and missing features (os/docs/porting.md), from the next start.
        QTemporaryDir tmp;
        SimDevice dev(tmp.path() + "/device");
        connect(&dev, &SimDevice::logLine, this,
                [this](int, const QString &tag, const QString &m) { log_ << tag + ": " + m; });
        Project app;
        QString err;
        QVERIFY2(Project::open(ALMANAC_OS_DIR "/tests/ui/parts/parttest.pda", &app, &err), qPrintable(err));
        QVERIFY(QDir().mkpath(dev.cardRoot() + "/PDA/apps/parttest.pda"));
        for (const char *f : {"main.lua", "manifest.json"}) {
            QVERIFY(QFile::copy(app.path(f), dev.cardRoot() + "/PDA/apps/parttest.pda/" + f));
        }
        QImage shots[2];
        for (int i = 0; i < 2; i++) {
            log_.clear();
            dev.setParts(i ? QStringList{"gps"} : QStringList(), i ? QStringList{"nfc"} : QStringList());
            dev.start("parttest");
            QVERIFY(waitLog("os: starting app 'parttest'"));
            QTest::qWait(700);
            shots[i] = dev.frame();
            dev.stop();
            QVERIFY2(log_.filter("unknown part").isEmpty(), qPrintable(log_.join('\n')));
        }
        QVERIFY(shots[0] != shots[1]); // "needs GPS" over the app, then not
    }

    void soundOutputs()
    {
        // Device > Parts' "Speaker and Headphone Jack" and Device > Sound's headphones
        // (os/docs/audio-out.md): plugging them in moves the sound there, unplugging back.
        QTemporaryDir tmp;
        SimDevice dev(tmp.path() + "/device");
        connect(&dev, &SimDevice::logLine, this,
                [this](int, const QString &tag, const QString &m) { log_ << tag + ": " + m; });
        log_.clear();
        dev.setParts({"speaker"}, {});
        dev.start("memo");
        QVERIFY(waitLog("os: starting app 'memo'"));
        QVERIFY2(log_.filter("unknown part").isEmpty(), qPrintable(log_.join('\n')));
        log_.clear();
        dev.command("jack in");
        QVERIFY2(waitLog("aout: sound now goes to Headphones"), qPrintable(log_.join('\n')));
        log_.clear();
        dev.command("jack out");
        QVERIFY2(waitLog("aout: sound now goes to Speaker"), qPrintable(log_.join('\n')));
        dev.stop();
    }

    void handsThingsOver()
    {
        // Device > Hand to the Device (os/sim/README.md: open, share): an app's "opens" and
        // "receives" (revision 45) tried without a second app; Skip Ahead's `skip`.
        QTemporaryDir tmp;
        SimDevice dev(tmp.path() + "/device");
        connect(&dev, &SimDevice::logLine, this,
                [this](int, const QString &tag, const QString &m) { log_ << tag + ": " + m; });
        Project postcard;
        QString err;
        QVERIFY2(Project::open(ALMANAC_OS_DIR "/sdk/examples/postcard.pda", &postcard, &err), qPrintable(err));
        QVERIFY2(postcard.installTo(dev.cardRoot(), &err), qPrintable(err));
        log_.clear();
        dev.start("memo");
        QVERIFY(waitLog("os: starting app 'memo'"));
        log_.clear();
        dev.command("open postcard:hello");
        QVERIFY2(waitLog("open: link to 'postcard'"), qPrintable(log_.join('\n')));
        QVERIFY(waitLog("os: starting app 'postcard'"));
        log_.clear();
        dev.command("skip 2h");
        QVERIFY2(waitLog("sim: clock skipped ahead 7200 s"), qPrintable(log_.join('\n')));
        dev.stop();
    }

    void runsAnApp()
    {
        QTemporaryDir tmp;
        SimDevice dev(tmp.path() + "/device");
        connect(&dev, &SimDevice::logLine, this,
                [this](int, const QString &tag, const QString &m) { log_ << tag + ": " + m; });
        QSignalSpy frames(&dev, &SimDevice::frameReady);

        Project tally;
        QString err;
        QVERIFY2(Project::open(ALMANAC_OS_DIR "/sdk/examples/tally.pda", &tally, &err),
                 qPrintable(err));
        QVERIFY2(tally.installTo(dev.cardRoot(), &err), qPrintable(err));
        dev.start("tally");
        QVERIFY(dev.isRunning());
        QVERIFY(waitLog("os: starting app 'tally'"));
        QTRY_VERIFY_WITH_TIMEOUT(frames.count() > 0, 5000);
        QImage f = dev.frame();
        QCOMPARE(f.size(), QSize(240, 320));

        // Tap + three times: the count is drawn; the app saves it when stopped.
        for (int i = 0; i < 3; i++) {
            dev.pen(SimDevice::PenDown, 175, 190);
            dev.pen(SimDevice::PenUp, 175, 190);
        }
        QTest::qWait(300);
        dev.stop();
        QVERIFY(!dev.isRunning());
        QFile saved(dev.cardRoot() + "/PDA/appdata/tally/tally.txt");
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QVERIFY(saved.readAll().startsWith("3 "));
    }

    void reportsErrors()
    {
        QTemporaryDir tmp;
        SimDevice dev(tmp.path() + "/device");
        log_.clear();
        connect(&dev, &SimDevice::logLine, this,
                [this](int, const QString &tag, const QString &m) { log_ << tag + ": " + m; });
        Project p;
        QString err;
        QVERIFY(Project::create(tmp.path(), "oops", "Oops", &p, &err));
        QFile lua(p.path("main.lua"));
        QVERIFY(lua.open(QIODevice::WriteOnly | QIODevice::Truncate));
        lua.write("local app = {}\nfunction app.start()\n  local n = nil\n  print('starting')\n"
                  "  return n + 1\nend\nreturn app\n");
        lua.close();
        QVERIFY(p.installTo(dev.cardRoot(), &err));
        dev.start("oops", "jdi027");
        QVERIFY(waitLog("lua: oops: starting")); // print() output
        QVERIFY(waitLog("oops stopped: "));
        QString line;
        for (const QString &l : log_) {
            if (l.contains("oops stopped: ")) {
                line = l;
            }
        }
        SourceLocation loc = findLocation(line, "oops");
        QCOMPARE(loc.file, QString("main.lua"));
        QCOMPARE(loc.line, 5);
        dev.stop();
        QCOMPARE(dev.frame().height(), 400); // the panel asked for
    }

    void runsAGeneratedForm()
    {
        // A form from the designer, used by an app as the generated header says.
        QTemporaryDir tmp;
        SimDevice dev(tmp.path() + "/device");
        log_.clear();
        connect(&dev, &SimDevice::logLine, this,
                [this](int, const QString &tag, const QString &m) { log_ << tag + ": " + m; });
        Project p;
        QString err;
        QVERIFY(Project::create(tmp.path(), "formy", "Formy", &p, &err));
        Form f;
        f.title = "Formy";
        for (const FormControl &k : {f.make("tabs", {4, 18}), f.make("button", {8, 50}),
                                     f.make("slider", {8, 80}), f.make("gadget", {170, 100}),
                                     f.make("table", {8, 100}), f.make("image", {200, 200})}) {
            f.controls << k;
            f.controls.last().id = f.controls.size(); // make() already picks these
        }
        f.controls[1].tabs = f.controls[0].name;
        PbmIcon dot(8, 8);
        dot.flood(0, 0, true);
        f.controls[5].props["bits"] = dot.toBits();
        f.controls[5].props["width"] = 8;
        f.controls[5].props["height"] = 8;
        f.controls[1].v = FormControl::Bottom;
        // Revision 8 styles are taken by the device as the designer writes them.
        f.controls[1].props["style"] = "default";
        f.controls[2].props["style"] = "vertical ticks value";
        f.controls[2].r.setSize({24, 100});
        QDir(p.dir).mkpath("forms");
        QFile out(p.path("forms/main.lua"));
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write(f.toLua("main"));
        out.close();
        QFile lua(p.path("main.lua"));
        QVERIFY(lua.open(QIODevice::WriteOnly | QIODevice::Truncate));
        lua.write("local form = require(\"forms.main\")\nlocal app = {}\n"
                  "local on = {draw_gadget1 = function(id, x, y, w, h) pda.rect(x, y, w, h) end,\n"
                  "            cell_table1 = function() end}\n"
                  "function app.start() form.create(on) print('made ' .. form.BUTTON1) end\n"
                  "return app\n");
        lua.close();
        QVERIFY(p.installTo(dev.cardRoot(), &err));
        dev.start("formy");
        QVERIFY(waitLog("lua: formy: made 2"));
        QTest::qWait(200);
        for (const QString &l : log_) {
            QVERIFY2(!l.contains("stopped"), qPrintable(l));
        }
        dev.stop();
    }

    void debugs()
    {
        QTemporaryDir tmp;
        SimDevice dev(tmp.path() + "/device");
        QSignalSpy paused(&dev, &SimDevice::paused);
        QSignalSpy resumed(&dev, &SimDevice::resumed);
        log_.clear();
        connect(&dev, &SimDevice::logLine, this,
                [this](int, const QString &tag, const QString &m) { log_ << tag + ": " + m; });
        Project tally;
        QString err;
        QVERIFY(Project::open(ALMANAC_OS_DIR "/sdk/examples/tally.pda", &tally, &err));
        QVERIFY(tally.installTo(dev.cardRoot(), &err));
        // A breakpoint on the first line of Tally's start().
        QFile f(tally.path("main.lua"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QStringList lines = QString::fromUtf8(f.readAll()).split('\n');
        int startLine = lines.indexOf(QRegularExpression("^function app\\.start\\(\\).*")) + 1;
        QVERIFY(startLine > 0);
        dev.clearBreakpoints();
        dev.setBreakpoint("tally/main.lua", startLine + 1, true);
        dev.start("tally");
        QTRY_COMPARE_WITH_TIMEOUT(paused.count(), 1, 5000);
        QVERIFY(dev.isPaused());
        DebugStop st = paused.at(0).at(0).value<DebugStop>();
        QCOMPARE(st.reason, QString("breakpoint"));
        QCOMPARE(st.frames.value(0).file, QString("tally/main.lua"));
        QCOMPARE(st.frames.value(0).line, startLine + 1);
        QCOMPARE(st.frames.value(0).function, QString("app.start"));
        dev.debug(2 /* SIMLIB_DEBUG_STEP_OVER */);
        QCOMPARE(resumed.count(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(paused.count(), 2, 5000);
        st = paused.at(1).at(0).value<DebugStop>();
        QCOMPARE(st.reason, QString("step"));
        QVERIFY(st.frames.value(0).line > startLine + 1);
        dev.clearBreakpoints();
        dev.debug(0 /* SIMLIB_DEBUG_CONTINUE */);
        QVERIFY(!dev.isPaused());
        QVERIFY(waitLog("os: starting app 'tally'"));
        // Stopping while paused works too.
        dev.setBreakpoint("tally/main.lua", startLine + 1, true);
        dev.start("tally");
        QTRY_COMPARE_WITH_TIMEOUT(paused.count(), 3, 5000);
        dev.stop();
        QVERIFY(!dev.isRunning());
        dev.clearBreakpoints();
    }
};

QTEST_MAIN(TestDevice)
#include "test_device.moc"
