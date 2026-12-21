// test_apptests.cpp — an app's tests (apptests.h, testspanel.h): the recorder's script
// lines, runs in Studio's own --run-test processes (pictures made, a pass, a failure
// with what it saw), and a recording made on a real device and played back.
// STUDIO_SHOT_DIR=<folder> saves the Tests panel and the compare dialog as pictures.
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QComboBox>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QTreeWidget>

#include "apptests.h"
#include "fillcard.h"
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
    void speedFigures();
    void slowerApp();
    void heldKeys();
    void fullCard();
    void compareViews();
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

// Held keys (games read them with pda.pad): held, written down and up with the time between;
// a tap while one is held comes after its down; a key still down when recording stops is let go.
void TestAppTests::heldKeys()
{
    TestRecorder r;
    r.start("g");
    r.key(SIMLIB_KEY_RIGHT, true, 100);
    r.key(SIMLIB_KEY_RIGHT, false, 1600); // held 1.5 s
    r.key(SIMLIB_KEY_APP4, true, 1700);
    r.key(SIMLIB_KEY_APP4, false, 1800); // a press
    r.key(SIMLIB_KEY_LEFT, true, 2000);
    r.pen(0, 120, 100, 2100); // a tap while it is held
    r.pen(2, 120, 100, 2150);
    r.key(SIMLIB_KEY_LEFT, false, 2600);
    r.key(SIMLIB_KEY_UP, true, 2700); // still down at the end
    QStringList want{"key right down", "wait 1500", "key right up", "key app4", "key left down", "tap 120 100",
                     "wait 500", "key left up"};
    QCOMPARE(r.lines(), want);
    QString text = r.stop();
    QVERIFY2(text.endsWith("key left up\nkey up\n") || text.endsWith("key left up\nkey up down\nkey up up\n"),
             qPrintable(text));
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

// testspeed.h on its own: the file, steps found again, what counts as slower.
void TestAppTests::speedFigures()
{
    QTemporaryDir tmp;
    TestSpeed was{"x", {{0, "(start)", 1000, 100, 40}, {2, "tap 1 1", 100, 10, 5}, {3, "tap 1 1", 900, 90, 0}}};
    QVERIFY(writeSpeed(tmp.path() + "/a.speed", "a", was));
    TestSpeed back;
    QVERIFY(readSpeed(tmp.path() + "/a.speed", &back));
    QCOMPARE(back.machine, QString("x"));
    QCOMPARE(back.steps.size(), 3);
    QCOMPARE(back.steps[2].step, QString("tap 1 1"));
    QCOMPARE(back.steps[2].kinstr, 900.0);
    QVERIFY(slowerSteps(back, was).isEmpty());

    // the clock says slower, the instructions don't: not slower
    TestSpeed now = was;
    now.steps[0].cpuMs = 400;
    QVERIFY(slowerSteps(was, now).isEmpty());
    now.machine = "y"; // another computer: only the clock is left
    QCOMPARE(slowerSteps(was, now).size(), 1);
    // the second of two same steps; a line put between doesn't matter
    now = was;
    now.steps.insert(2, {3, "key down", 5000, 500, 0});
    now.steps[3].kinstr = 2700;
    now.steps[3].line = 4;
    QList<SlowStep> s = slowerSteps(was, now);
    QCOMPARE(s.size(), 1);
    QCOMPARE(s[0].line, 4);
    QCOMPARE(qRound(s[0].nowMs), 270);
    QVERIFY(slowText(s[0]).contains("3.0 times") && slowText(s[0]).contains("270 ms instead of 90 ms"));
    now.steps[1].kinstr = 250; // 10 -> 25 ms: nobody notices
    QCOMPARE(slowerSteps(was, now).size(), 1);
    now.steps[1].otherMs = 100; // the card
    QCOMPARE(slowerSteps(was, now).size(), 2);
    bool changed = false;
    TestSpeed m = mergeSpeed(was, now, &changed);
    QVERIFY(changed);
    QCOMPARE(m.steps.size(), 4);
    QCOMPARE(m.steps[3].kinstr, 900.0); // the old figure is kept
    QCOMPARE(m.steps[2].kinstr, 5000.0);
    mergeSpeed(was, was, &changed);
    QVERIFY(!changed);
}

// A test notices that the app became slower; the panel says so and can keep the new figures.
void TestAppTests::slowerApp()
{
    QTemporaryDir tmp;
    Project p;
    QVERIFY(tally(tmp.path(), &p));
    QVERIFY(writeAll(testScript(p, "plus"), "# panel: ls044\nwait 100\ntap 175 190   # plus\ncheck plus_1\n"));
    TestRunner r;
    r.setProgram(STUDIO_BIN);
    QList<TestResult> res = runAndWait(r, p, {"plus"}, true);
    QCOMPARE(res[0].failed, 0);
    TestSpeed kept;
    QVERIFY(readSpeed(testSpeedFile(p, "plus"), &kept));
    QCOMPARE(kept.machine, thisMachine());
    QVERIFY(kept.steps.size() >= 2);
    QCOMPARE(kept.steps[0].step, QString("(start)"));
    QVERIFY(kept.steps[0].ms() > 0);
    QByteArray file = readAll(testSpeedFile(p, "plus")).toUtf8();
    QVERIFY(file.contains("\ttap 175 190\n"));
    // again, unchanged: nothing is slower and the file stays as it is
    res = runAndWait(r, p, {"plus"}, false);
    // (without instruction counts, as on Windows, it goes by the clock, which a busy computer can double)
    QVERIFY2(res[0].slower.isEmpty() || kept.steps[0].kinstr <= 0,
             qPrintable(res[0].slower.isEmpty() ? QString() : res[0].slower.first().step));
    QCOMPARE(readAll(testSpeedFile(p, "plus")).toUtf8(), file);
    // the app does a lot more at each tap
    QString lua = readAll(p.path("main.lua"));
    int end = lua.lastIndexOf("return app");
    QVERIFY(end > 0);
    lua.insert(end, "for k, f in pairs(app) do\n  if type(f) == 'function' and k ~= 'start' then\n"
                    "    app[k] = function(...)\n      local n = 0\n      for i = 1, 5000000 do n = n + i end\n"
                    "      return f(...)\n    end\n  end\nend\n");
    QVERIFY(writeAll(p.path("main.lua"), lua));
    SimDevice dev(tmp.path() + "/device");
    TestsPanel panel(&dev);
    panel.runner()->setProgram(STUDIO_BIN);
    panel.setProject(p);
    QSignalSpy done(&panel, &TestsPanel::finished);
    panel.runTests({"plus"}, false, QString());
    QVERIFY(done.wait(60000));
    QCOMPARE(done.last().at(0).toInt(), 1); // it passes all the same
    QTreeWidgetItem *it = panel.list()->topLevelItem(0);
    QVERIFY2(it->text(1).startsWith("passed, ") && it->text(1).contains("slower"), qPrintable(it->text(1)));
    QVERIFY(it->childCount() >= 1);
    bool tap = false;
    for (int i = 0; i < it->childCount(); i++) {
        tap |= it->child(i)->text(0) == "line 3" && it->child(i)->text(1).startsWith("tap 175 190 takes ");
    }
    QVERIFY(tap);
    if (qEnvironmentVariableIsSet("STUDIO_SHOT_DIR")) {
        panel.resize(760, 200);
        panel.show();
        QTest::qWait(100);
        panel.grab().save(qEnvironmentVariable("STUDIO_SHOT_DIR") + "/testsslow.png");
    }
}

// Device > Fill the Card: the device's own apps read all of it.
void TestAppTests::fullCard()
{
    QTemporaryDir tmp;
    Project p;
    QVERIFY(tally(tmp.path(), &p));
    QString card = tmp.path() + "/sd", err;
    QVERIFY(!cardHasRecords(card));
    QVERIFY2(fillCard(card, CardFill(), &err), qPrintable(err));
    QVERIFY(cardHasRecords(card));
    QByteArray one = readAll(card + "/PDA/contacts.vcf").toUtf8();
    QVERIFY(fillCard(card, CardFill(), &err));
    QCOMPARE(readAll(card + "/PDA/contacts.vcf").toUtf8(), one); // always the same
    QVERIFY(writeAll(tmp.path() + "/s.txt", "app address\nwait 50\napp datebook\nwait 50\napp todo\nwait 50\n"
                                            "app memo\nwait 50\n"));
    QByteArray dir = tmp.path().toUtf8(), script = (tmp.path() + "/s.txt").toUtf8();
    static QStringList log;
    simlib_options_t opt = {};
    opt.data_dir = dir.constData();
    simlib_script_t sc = {};
    sc.path = script.constData();
    simlib_host_t host = {};
    host.log = [](void *, int level, const char *tag, const char *msg) {
        log << QString("%1 %2: %3").arg(level).arg(tag, msg);
    };
    QCOMPARE(simlib_run_script(&opt, &sc, &host), 0);
    QString l = log.join('\n');
    QVERIFY2(l.contains("address: 2000 cards (read)"), qPrintable(l.right(3000)));
    QVERIFY2(l.contains("datebook: 3000 events (read)"), qPrintable(l.right(3000)));
    QCOMPARE(QJsonDocument::fromJson(readAll(card + "/PDA/todo.json").toUtf8()).array().size(), 800);
    QVERIFY(!l.contains("read-only"));
    if (qEnvironmentVariableIsSet("STUDIO_SHOT_DIR")) { // to look at by hand
        QDir().mkpath(qEnvironmentVariable("STUDIO_SHOT_DIR") + "/fullcard");
        QProcess::execute("cp", {"-r", card, qEnvironmentVariable("STUDIO_SHOT_DIR") + "/fullcard/"});
    }
    QVERIFY(QDir(card + "/PDA/memos").entryList({"*.md"}).size() == 500);
}

QTEST_MAIN(TestAppTests)
#include "test_apptests.moc"

// The comparison dialog on made pictures: the changed area, its views, and keeping new
// pictures one at a time or all at once.
void TestAppTests::compareViews()
{
    QTemporaryDir tmp;
    QImage ref(240, 320, QImage::Format_RGB32);
    ref.fill(Qt::white);
    {
        QPainter p(&ref);
        p.fillRect(20, 40, 200, 20, Qt::black);
        p.fillRect(60, 200, 30, 30, Qt::black);
    }
    QImage seen = ref;
    {
        QPainter p(&seen);
        p.fillRect(60, 200, 30, 30, Qt::white); // the box moved right by 10 and down by 4
        p.fillRect(70, 204, 30, 30, Qt::black);
    }
    QCOMPARE(CompareDialog::changedArea(ref, seen), QRect(60, 200, 40, 34));
    QVERIFY(CompareDialog::changedArea(ref, ref).isNull());
    QVERIFY(CompareDialog::changedArea(ref, QImage(240, 400, QImage::Format_RGB32)).isNull());
    QList<ComparePair> pairs;
    for (int i = 0; i < 3; i++) {
        const QString r = tmp.path() + QString("/ref%1.png").arg(i), a = tmp.path() + QString("/seen%1.png").arg(i);
        QVERIFY(ref.save(r));
        QVERIFY((i == 1 ? ref : seen).save(a));
        pairs << ComparePair{r, a, QString("moved, line %1").arg(i + 4)};
    }
    {
        CompareDialog d(pairs, 0);
        QVERIFY(d.info()->text().contains("in a 40 × 34 area at 60, 200"));
        d.setView(CompareDialog::Slide);
        QCOMPARE(d.picture()->mode(), ComparePicture::Slide);
        d.picture()->setSplit(0.3);
        d.show();
        if (qEnvironmentVariableIsSet("STUDIO_SHOT_DIR")) {
            QTest::qWait(100);
            d.grab().save(qEnvironmentVariable("STUDIO_SHOT_DIR") + "/compare-slide.png");
        }
        d.setView(CompareDialog::Zoom);
        if (qEnvironmentVariableIsSet("STUDIO_SHOT_DIR")) {
            QTest::qWait(100);
            d.grab().save(qEnvironmentVariable("STUDIO_SHOT_DIR") + "/compare-zoom.png");
        }
        d.setView(CompareDialog::Blink);
        const bool first = d.picture()->showingNew();
        QTRY_VERIFY_WITH_TIMEOUT(d.picture()->showingNew() != first, 2000);
        d.showPair(1);
        QVERIFY(d.info()->text().contains("No pixel differs"));
        d.showPair(0);
        d.keepThis(); // on to the next one not kept
        QCOMPARE(d.current(), 1);
        d.showPair(2);
        d.keepThis();
        QCOMPARE(d.kept(), (QList<int>{0, 2}));
        d.setView(CompareDialog::SideBySide);
        if (qEnvironmentVariableIsSet("STUDIO_SHOT_DIR")) {
            QTest::qWait(100);
            d.grab().save(qEnvironmentVariable("STUDIO_SHOT_DIR") + "/compare.png");
        }
    }
    CompareDialog all(pairs, 1);
    QVERIFY(all.findChild<QComboBox *>("compareView"));
    all.keepAll();
    QCOMPARE(all.result(), int(QDialog::Accepted));
    QCOMPARE(all.kept().size(), 3);
    CompareDialog one(pairs[0].ref, pairs[0].actual); // a single pair: no Previous, Next or Use All
    one.show();
    const auto buttons = one.findChildren<QPushButton *>();
    for (QPushButton *b : buttons) {
        if (b->text().contains("All") || b->text().contains("Next")) {
            QVERIFY(!b->isVisible());
        }
    }
}
