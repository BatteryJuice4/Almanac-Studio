// test_apptests.cpp — an app's tests (apptests.h, testspanel.h): the recorder's script
// lines, runs in Studio's own --run-test processes (pictures made, a pass, a failure
// with what it saw), and a recording made on a real device and played back.
// STUDIO_SHOT_DIR=<folder> saves the Tests panel and the compare dialog as pictures.
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeWidget>

#include "apptests.h"
#include "simdevice.h"
#include "testspanel.h"

extern "C" {
#include "simlib.h"
}

namespace
{
QString readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

bool writeAll(const QString &path, const QString &text)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(text.toUtf8()) >= 0;
}

// The SDK's Tally, copied into `parent` as a project.
bool tally(const QString &parent, Project *out)
{
    Project src;
    QString err;
    if (!Project::open(QStringLiteral(ALMANAC_OS_DIR "/sdk/examples/tally.pda"), &src, &err) ||
        !src.copyTo(parent, &err)) {
        qWarning() << err;
        return false;
    }
    return Project::open(parent + "/tally.pda", out, &err);
}

QList<TestResult> runAndWait(TestRunner &r, const Project &p, const QStringList &names, bool update)
{
    QList<TestResult> out;
    QObject::connect(&r, &TestRunner::testFinished, &r, [&out](const TestResult &t) { out << t; });
    r.run(p, names, update, QString());
    r.waitForDone(60000);
    QObject::disconnect(&r, &TestRunner::testFinished, nullptr, nullptr);
    return out;
}
} // namespace

class TestAppTests : public QObject
{
    Q_OBJECT
  private slots:
    void recorder();
    void runner();
    void recordAndPlay();
};

void TestAppTests::recorder()
{
    TestRecorder r;
    QSignalSpy lines(&r, &TestRecorder::lineAdded);
    r.pen(0, 1, 1, 0); // not recording: nothing
    QVERIFY(r.lines().isEmpty());
    r.start("t", "ls044", true);
    r.pen(0, 175, 190, 100); // a tap (a wobble of a pixel is still a tap)
    r.pen(1, 176, 190, 120);
    r.pen(2, 176, 191, 150);
    r.key(SIMLIB_KEY_DOWN, true, 290);
    r.key(SIMLIB_KEY_DOWN, false, 300);
    r.pen(0, 10, 10, 2000); // a stroke after a pause
    for (int i = 1; i <= 50; i++) {
        r.pen(1, 10 + i, 10 + i, 2000 + i * 6);
    }
    r.pen(2, 60, 60, 2300);
    r.pen(0, 50, 50, 2500); // held in one place
    r.pen(2, 50, 50, 3400);
    QCOMPARE(r.check(3500), QString("t_1"));
    QStringList want{"tap 175 190", "key down", "wait 1700"};
    QCOMPARE(r.lines().mid(0, 3), want);
    QVERIFY(r.lines()[3].startsWith("stroke 10 10 12 12 14 14 "));
    QVERIFY(r.lines()[3].endsWith(" 60 60"));
    QStringList rest{"down 50 50", "wait 900", "up 50 50", "check t_1"};
    QCOMPARE(r.lines().mid(4), rest);
    QCOMPARE(lines.count(), r.lines().size());
    QString text = r.stop();
    QVERIFY(text.contains("\n# panel: ls044\nmode color\nwait 100\ntap 175 190\n"));
    QVERIFY(!r.isRecording());
    QVERIFY(validTestName("t_1-b") && !validTestName("T") && !validTestName("a b") &&
            !validTestName(""));
}

void TestAppTests::runner()
{
    QTemporaryDir tmp;
    Project p;
    QVERIFY(tally(tmp.path(), &p));
    QVERIFY(listTests(p).isEmpty());
    QVERIFY(writeAll(testScript(p, "plus"),
                     "# panel: ls044\nwait 100\ncheck plus_1\ntap 175 190\ntap 175 190\n"
                     "check plus_2\n"));
    QVERIFY(writeAll(testScript(p, "bad"), "wait 100\nfrobnicate\n"));
    QCOMPARE(listTests(p), QStringList({"bad", "plus"}));
    QCOMPARE(testPanel(testScript(p, "plus")), QString("ls044"));
    QVERIFY(!p.packageFiles(false).contains("tests/plus.txt")); // never installed

    TestRunner r;
    r.setProgram(STUDIO_BIN);
    // the first run makes the pictures
    QList<TestResult> res = runAndWait(r, p, {"plus"}, true);
    QCOMPARE(res.size(), 1);
    QCOMPARE(res[0].failed, 0);
    QVERIFY(res[0].updated);
    QVERIFY(QFile::exists(testRefDir(p) + "/plus_1.png"));
    QVERIFY(QFile::exists(testRefDir(p) + "/plus_2.png"));
    QVERIFY(QImage(testRefDir(p) + "/plus_1.png") != QImage(testRefDir(p) + "/plus_2.png"));
    QVERIFY(res[0].log.join('\n').contains("starting app 'tally'"));

    // then it passes, and a script with a bad line fails at it
    res = runAndWait(r, p, {"plus", "bad"}, false);
    QCOMPARE(res.size(), 2);
    QCOMPARE(res[0].failed, 0);
    QCOMPARE(res[1].failed, 1);
    QCOMPARE(res[1].failures.size(), 1);
    QCOMPARE(res[1].failures[0].line, 2);
    QVERIFY(res[1].failures[0].message.contains("frobnicate"));

    // the app changes: both checks fail, with what the run saw
    QString lua = readAll(p.path("main.lua"));
    QVERIFY(lua.contains("local count = 0"));
    QVERIFY(writeAll(p.path("main.lua"), lua.replace("local count = 0", "local count = 40")));
    res = runAndWait(r, p, {"plus"}, false);
    QCOMPARE(res.size(), 1);
    QCOMPARE(res[0].failed, 2);
    QCOMPARE(res[0].failures[1].line, 6);
    QVERIFY(res[0].failures[1].message.contains("pixels differ"));
    QVERIFY2(QFile::exists(res[0].failures[1].actual), qPrintable(res[0].failures[1].actual));
    QCOMPARE(res[0].failures[1].ref, testRefDir(p) + "/plus_2.png");
    int pixels = 0;
    CompareDialog::difference(QImage(res[0].failures[1].actual), QImage(res[0].failures[1].ref),
                              &pixels);
    QVERIFY(pixels > 20);

    // shown in the panel
    SimDevice dev(tmp.path() + "/device");
    TestsPanel panel(&dev);
    panel.runner()->setProgram(STUDIO_BIN);
    panel.setProject(p);
    QCOMPARE(panel.list()->topLevelItemCount(), 2);
    QSignalSpy done(&panel, &TestsPanel::finished);
    panel.runTests({"plus", "bad"}, false, QString());
    QVERIFY(done.wait(60000));
    QCOMPARE(done.last().at(1).toInt(), 2);
    QTreeWidgetItem *plus = panel.list()->topLevelItem(1);
    QCOMPARE(plus->text(1), QString("2 checks failed"));
    QCOMPARE(plus->childCount(), 2);
    if (qEnvironmentVariableIsSet("STUDIO_SHOT_DIR")) {
        panel.resize(640, 220);
        panel.show();
        QTest::qWait(100);
        panel.grab().save(qEnvironmentVariable("STUDIO_SHOT_DIR") + "/testspanel.png");
        CompareDialog d(res[0].failures[1].ref, res[0].failures[1].actual);
        d.show();
        QTest::qWait(100);
        d.grab().save(qEnvironmentVariable("STUDIO_SHOT_DIR") + "/compare.png");
    }
}

void TestAppTests::recordAndPlay()
{
    QTemporaryDir tmp;
    Project p;
    QVERIFY(tally(tmp.path(), &p));
    SimDevice dev(tmp.path() + "/device");
    TestsPanel panel(&dev);
    panel.runner()->setProgram(STUDIO_BIN);
    panel.setProject(p);
    QString err;
    QVERIFY(p.installTo(dev.cardRoot(), &err));
    QSignalSpy frames(&dev, &SimDevice::frameReady);
    dev.start("tally");
    QVERIFY(frames.wait(5000));
    QTest::qWait(300);
    panel.beginRecording("rec", "ls044", false);
    QVERIFY(panel.recorder()->isRecording());
    dev.pen(SimDevice::PenDown, 175, 190); // +
    dev.pen(SimDevice::PenUp, 175, 190);
    QTest::qWait(150);
    dev.key(SIMLIB_KEY_DOWN, true); // and the Down button
    dev.key(SIMLIB_KEY_DOWN, false);
    QTest::qWait(150);
    dev.pen(SimDevice::PenDown, 175, 190);
    dev.pen(SimDevice::PenUp, 175, 190);
    QSignalSpy wants(&panel, &TestsPanel::runRequested);
    QCOMPARE(panel.stopRecording(), QString("rec"));
    QCOMPARE(wants.count(), 1);
    QCOMPARE(wants[0][0].toStringList(), QStringList({"rec"}));
    QVERIFY(wants[0][1].toBool()); // its pictures are made by playing it back
    QString script = readAll(testScript(p, "rec"));
    QVERIFY2(script.contains("\ntap 175 190\nkey down\ntap 175 190\ncheck rec_1\n"),
             qPrintable(script));

    QSignalSpy done(&panel, &TestsPanel::finished);
    panel.runTests({"rec"}, true, QString());
    QVERIFY(done.wait(60000));
    QCOMPARE(done.last().at(1).toInt(), 0);
    QImage ref(testRefDir(p) + "/rec_1.png");
    QVERIFY(!ref.isNull());
    // the device's own screen ended the same way: the count is 1
    QImage seen = dev.frame().convertToFormat(QImage::Format_RGB32);
    if (qEnvironmentVariableIsSet("STUDIO_SHOT_DIR")) {
        seen.save(qEnvironmentVariable("STUDIO_SHOT_DIR") + "/rec_device.png");
        ref.save(qEnvironmentVariable("STUDIO_SHOT_DIR") + "/rec_ref.png");
    }
    int differ = -1; // colours only, as the OS's `check`
    CompareDialog::difference(seen, ref, &differ);
    QCOMPARE(differ, 0);
    panel.runTests({"rec"}, false, QString());
    QVERIFY(done.wait(60000));
    QCOMPARE(done.last().at(0).toInt(), 1);
    QCOMPARE(done.last().at(1).toInt(), 0);
    dev.stop();
}

QTEST_MAIN(TestAppTests)
#include "test_apptests.moc"
