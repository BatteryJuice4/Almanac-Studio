// test_starters.cpp — what New Project offers to start from (starters.h): each starter in
// Lua, C and Rust is made, built, passes the package check, runs on the embedded device and
// shows the same screens in all three; the list is saved on the card, the form works its sum
// out again. C and Rust run when their tools are there.
//
// The New Project window's pictures are these first screens: after changing a starter, run
// with ALMANAC_UPDATE_PICTURES=1 and look at starters/*/picture.png.
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "nativebuild.h"
#include "packagecheck.h"
#include "project.h"
#include "simdevice.h"
#include "starters.h"

class TestStarters : public QObject
{
    Q_OBJECT
  private:
    QElapsedTimer clock_;
    QStringList seen_; // what happened when, shown if a test fails
    void saw(const QString &what)
    {
        seen_ << QString("%1 ms %2").arg(clock_.elapsed()).arg(what);
    }
    QImage playing_; // the game's picture: never the same twice
    static QByteArray read(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    void tap(SimDevice &dev, int x, int y)
    {
        saw(QString("tap %1 %2").arg(x).arg(y));
        dev.pen(SimDevice::PenDown, x, y);
        dev.pen(SimDevice::PenUp, x, y);
    }
    // The app's screen once nothing has been drawn for a while.
    QImage settled(SimDevice &dev, QSignalSpy &frames)
    {
        QElapsedTimer all, quiet;
        all.start();
        quiet.start();
        qsizetype n = frames.count();
        const auto blank = [&dev]() { // the first frame, before the app is loaded (slow on a Mac)
            const QImage f = dev.frame();
            for (int y = 0; y < f.height() && y < 240; y++) {
                for (int x = 1; x < f.width(); x++) {
                    if (f.pixel(x, y) != f.pixel(0, 0)) {
                        return false;
                    }
                }
            }
            return true;
        };
        while (all.elapsed() < 15000 && (quiet.elapsed() < 400 || blank())) {
            if (frames.count() != n) {
                n = frames.count();
                quiet.start();
            }
            QTest::qWait(20);
        }
        saw("taken");
        return dev.frame().copy(0, 0, 240, 240);
    }

    // Makes, checks, builds and runs one; its screens, and *file what the list saved.
    void screens(const QString &starter, Project::Lang lang, QVector<QImage> *out, QByteArray *file)
    {
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY2(createFromStarter(starter, tmp.path(), "mine", "My App", &p, &err, lang), qPrintable(err));
        QCOMPARE(p.lang, lang);
        for (const QString &rel : {QString("main.lua"), QString("src/main.c"), QString("src/lib.rs")}) {
            QVERIFY(!read(p.path(rel)).contains("%NAME%"));
        }
        if (p.isNative()) {
            NativeBuild b;
            QStringList said;
            connect(&b, &NativeBuild::line, this, [&said](int level, const QString &l) {
                if (level > 1) {
                    said << l;
                }
            });
            QVERIFY(b.start(p, false));
            QVERIFY2(b.waitForFinished(600000), qPrintable(said.join('\n')));
            QVERIFY2(said.isEmpty(), qPrintable(said.join('\n'))); // no warnings in a new app
        }
        for (const PackageIssue &i : checkPackage(p)) {
            QVERIFY2(i.level != PackageIssue::Error, qPrintable(i.message));
        }
        SimDevice dev(tmp.path() + "/device");
        QStringList log;
        connect(&dev, &SimDevice::logLine, this, [&log](int, const QString &tag, const QString &m) { log << tag + ": " + m; });
        seen_.clear();
        clock_.start();
        connect(&dev, &SimDevice::logLine, this, [this](int, const QString &tag, const QString &m) { saw(tag + ": " + m); });
        connect(&dev, &SimDevice::frameReady, this, [this]() { saw("picture"); });
        QSignalSpy frames(&dev, &SimDevice::frameReady);
        QVERIFY2(p.installTo(dev.cardRoot(), &err), qPrintable(err));
        if (p.isNative()) {
            dev.setNativeApp(p.dir, p.id, lang == Project::Lang::Rust);
        }
        dev.start(p.id);
        QTRY_VERIFY2_WITH_TIMEOUT(frames.count() > 0, qPrintable(log.join('\n')), 30000);
        *out << settled(dev, frames);
        if (starter == "list") {
            const QString saved = dev.cardRoot() + "/PDA/appdata/mine/list.txt";
            tap(dev, 25, 227); // New
            QTest::qWait(200);
            dev.command("type Milk\\n");
            settled(dev, frames);
            tap(dev, 25, 227);
            QTest::qWait(200);
            dev.command("type Bread\\n");
            *out << settled(dev, frames);
            *file = read(saved).trimmed();
            QCOMPARE(*file, QByteArray("Milk\nBread"));
            tap(dev, 60, 30); // Milk
            tap(dev, 85, 227); // Edit
            QTest::qWait(200);
            dev.command("type , 2\\n");
            *out << settled(dev, frames);
            QCOMPARE(read(saved).trimmed(), QByteArray("Milk, 2\nBread"));
            tap(dev, 146, 227); // Delete
            *out << settled(dev, frames); // asks
            tap(dev, 30, 220);
            *out << settled(dev, frames);
            QCOMPARE(read(saved).trimmed(), QByteArray("Bread"));
        } else if (starter == "form") {
            tap(dev, 78, 121); // Round up
            *out << settled(dev, frames);
            tap(dev, 150, 37); // the bill's end
            dev.command("type 1");
            *out << settled(dev, frames);
            tap(dev, 224, 65); // the tip
            *out << settled(dev, frames);
        } else if (starter == "game") {
            const QImage before = out->last();
            tap(dev, 120, 100);
            QTest::qWait(300);
            playing_ = dev.frame().copy(0, 0, 240, 240);
            if (playing_ == before) {
                before.save(qEnvironmentVariable("ALMANAC_TEST_PICTURES", QDir::tempPath()) + "/starter-game-before.png");
            }
            if (playing_ == before) {
                QTest::qWait(3000);
            }
            QVERIFY(playing_ != before); // the dot is somewhere
        } else if (starter == "platformer" || starter == "adventure") {
            // they move by the clock: the titles are compared, then the game must move
            const QImage before = out->last();
            tap(dev, 120, 170); // the title's tap, or its New Game
            QTest::qWait(800);
            playing_ = dev.frame().copy(0, 0, 240, 240);
            QVERIFY2(playing_ != before, "the game did not start");
            dev.command("key app2 down"); // right
            QTest::qWait(1200);
            dev.command("key app2 up");
            QTest::qWait(300);
            QVERIFY2(dev.frame().copy(0, 0, 240, 240) != playing_, "nothing moved");
        } else if (starter == "puzzle") {
            tap(dev, 120, 100); // Room 1
            *out << settled(dev, frames);
            tap(dev, 104, 120); // a step left
            *out << settled(dev, frames);
            tap(dev, 104, 104); // and up
            *out << settled(dev, frames);
        }
        QVERIFY2(!log.join('\n').contains("App Error"), qPrintable(log.join('\n')));
        QTest::qWait(1000);
        saw("a second later");
        dev.stop();
    }

  private slots:
    void cleanup()
    {
        if (QTest::currentTestFailed()) {
            qInfo("%s", qPrintable(seen_.join("\n")));
        }
    }
    void same_data()
    {
        QTest::addColumn<QString>("starter");
        for (const Starter &s : starters()) {
            QTest::newRow(qPrintable(s.id.isEmpty() ? "empty" : s.id)) << s.id;
        }
    }
    void same()
    {
        QFETCH(QString, starter);
        QVector<QImage> lua;
        QByteArray luaFile;
        screens(starter, Project::Lang::Lua, &lua, &luaFile);
        if (QTest::currentTestFailed()) {
            return;
        }
        const QString pic = QStringLiteral(ALMANAC_STUDIO_DIR "/starters/%1/picture.png").arg(starter.isEmpty() ? "empty" : starter);
        const bool moving = starter == "game" || starter == "platformer" || starter == "adventure";
        const QImage shown = moving ? playing_ : lua[starter == "list" || starter == "puzzle" ? 1 : 0];
        if (qEnvironmentVariableIsSet("ALMANAC_UPDATE_PICTURES")) {
            QDir().mkpath(QFileInfo(pic).path());
            QVERIFY(shown.save(pic));
        }
        QVERIFY(QFileInfo::exists(pic));
        QVERIFY2(moving || QImage(pic).convertToFormat(QImage::Format_RGB32) ==
                                          shown.convertToFormat(QImage::Format_RGB32),
                 "the starter looks different from its picture: see the top of this file");
        for (int i = 1; i < lua.size(); i++) {
            QVERIFY2(lua[i] != lua[i - 1], qPrintable(QString("screen %1 is the one before").arg(i)));
        }
        for (Project::Lang l : {Project::Lang::C, Project::Lang::Rust}) {
            const Starter *st = findStarter(starter);
            if (st && !st->madeIn(l)) {
                continue; // the game starters: Lua and Rust
            }
            if (l == Project::Lang::Rust && cargoPdaPath().isEmpty()) {
                qInfo("no cargo-pda: Rust left out");
                continue;
            }
            QVector<QImage> other;
            QByteArray file;
            screens(starter, l, &other, &file);
            if (QTest::currentTestFailed() || starter.isEmpty()) { // (the empty apps differ)
                continue;
            }
            QCOMPARE(other.size(), lua.size());
            for (int i = 0; i < lua.size(); i++) {
                if (other[i] != lua[i]) {
                    const QString to = qEnvironmentVariable("ALMANAC_TEST_PICTURES", QDir::tempPath()) +
                                       QString("/starter-%1-%2-%3").arg(starter).arg(int(l)).arg(i);
                    lua[i].save(to + "-lua.png");
                    other[i].save(to + ".png");
                    QFAIL(qPrintable(QString("screen %1 differs from Lua's: %2.png").arg(i).arg(to)));
                }
            }
            QCOMPARE(file, luaFile);
        }
    }

    void refuses()
    {
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY(!createFromStarter("nothing", tmp.path(), "mine", "Mine", &p, &err, Project::Lang::Lua));
        QVERIFY(!err.isEmpty());
        QVERIFY(!QFileInfo::exists(tmp.path() + "/mine.pda")); // nothing half made
        QVERIFY(createFromStarter("form", tmp.path(), "mine", "Say \"Hi\"", &p, &err, Project::Lang::Lua));
        QVERIFY(!createFromStarter("list", tmp.path(), "mine", "Mine", &p, &err, Project::Lang::Lua));
        QVERIFY(QFileInfo::exists(p.path("forms/main.form"))); // the one that is there stays
        QVERIFY(!createFromStarter("puzzle", tmp.path(), "boxes", "Boxes", &p, &err, Project::Lang::C));
        QVERIFY(!QFileInfo::exists(tmp.path() + "/boxes.pda"));
    }
};

QTEST_MAIN(TestStarters)
#include "test_starters.moc"
