// test_device.cpp — the embedded device: a project installed on its card runs, draws,
// takes a tap, reports an app's error with its file and line, and stops.
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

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
};

QTEST_MAIN(TestDevice)
#include "test_device.moc"
