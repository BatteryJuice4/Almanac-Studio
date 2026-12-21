// test_perf.cpp — the Performance dock: what a running app does shows with its time
// on the device and its memory. STUDIO_SHOT_DIR=<folder> saves pictures.
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QLabel>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeWidget>

#include "mainwindow.h"
#include "perfpanel.h"
#include "project.h"
#include "simdevice.h"
#include "theme.h"

class TestPerf : public QObject
{
    Q_OBJECT

    static void shot(QWidget *w, const char *name)
    {
        const QString dir = qEnvironmentVariable("STUDIO_SHOT_DIR");
        if (!dir.isEmpty()) {
            QTest::qWait(100);
            w->grab().save(dir + "/" + name);
        }
    }
    // The newest row of this kind, or null.
    static QTreeWidgetItem *row(PerfPanel *p, const QString &what)
    {
        QTreeWidgetItem *best = nullptr;
        for (int i = 0; i < p->list()->topLevelItemCount(); i++) {
            auto *it = p->list()->topLevelItem(i);
            if (it->text(1).startsWith(what) &&
                (!best || it->text(0).toInt() > best->text(0).toInt())) {
                best = it;
            }
        }
        return best;
    }
    static void tap(SimDevice *d, int x, int y)
    {
        d->pen(SimDevice::PenDown, x, y);
        d->pen(SimDevice::PenUp, x, y);
    }

  private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
    }
    void cleanup()
    {
        QSettings().clear();
    }

    void times()
    {
        QCOMPARE(PerfPanel::timeText(0.2), QString("< 1 ms"));
        QCOMPARE(PerfPanel::timeText(41.3), QString("41 ms"));
        QVERIFY(PerfPanel::timeText(12340).endsWith(" s"));
    }

    // The battery estimate's arithmetic, from pieces of work made up here.
    void batteryEstimate()
    {
        BatteryEstimate b;
        QVERIFY(b.summary().contains("run the app"));
        DeviceWork w;
        w.why = DeviceWork::Start;
        w.cpuMs = 100;
        b.add(w, 0);
        // a minute: a tap a second costing 10 ms, nothing else on
        for (int s = 1; s <= 60; s++) {
            w.why = DeviceWork::PenUp;
            w.cpuMs = 10;
            b.add(w, s * 1000);
        }
        BatteryEstimate::Parts p = b.average();
        QVERIFY2(qAbs(p.processor - 25.0 * 700 / 60000) < 0.01, qPrintable(QString::number(p.processor)));
        QVERIFY(p.wait > 3.9 && p.wait < 4.0);
        QCOMPARE(p.radios, 0.0);
        QVERIFY(b.advice().isEmpty());
        QVERIFY(b.days(60) > 80 && b.days(60) < 100); // about 4 mA for an hour a day, 0.3 mA the rest
        QVERIFY(b.summary().contains("mA while on screen"));

        // a timer waking it 20 times a second, staying awake, Wi-Fi on and a request a second
        BatteryEstimate busy;
        DeviceWork t;
        t.keepsAwake = true;
        t.wifi = true;
        for (int i = 0; i <= 200; i++) {
            t.why = DeviceWork::Other;
            t.cpuMs = 2;
            t.netRequests = quint32(i / 20);
            busy.add(t, i * 50);
        }
        QVERIFY(busy.wakesPerSecond() > 19);
        BatteryEstimate::Parts q = busy.average();
        QVERIFY(q.radios > 19.9 && q.radios <= 20.0);
        QVERIFY(q.requests > 100); // 120 mA·s each, one a second
        QVERIFY(busy.days(60) < b.days(60));
        const QString advice = busy.advice().join("\n");
        QVERIFY(advice.contains("wakes the device 20 times a second"));
        QVERIFY(advice.contains("keeps the device awake"));
        QVERIFY(advice.contains("web request"));

        // background runs are counted apart, not as time on screen
        BatteryEstimate bg;
        DeviceWork r;
        r.background = true;
        r.cpuMs = 40;
        bg.add(r, 0);
        bg.add(r, 10);
        r.background = false;
        bg.add(r, 20);
        r.background = true;
        bg.add(r, 30);
        QCOMPARE(bg.backgroundRuns(), 2);
        QVERIFY(bg.backgroundMas() > 3 * 25 * 0.04);
        QCOMPARE(bg.seconds(), 0.02);
    }

    // A running app's estimate in the dock: a quick timer is pointed out.
    void batteryWindow()
    {
        QSettings().clear();
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY2(Project::create(tmp.path(), "ticker", "Ticker", &p, &err), qPrintable(err));
        QFile f(p.path("main.lua"));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("local app, n = {}, 0\n"
                "function app.start()\n"
                "  pda.label{id = 1, x = 10, y = 40, text = 'Ticks: 0'}\n"
                "  pda.timer(50)\n"
                "end\n"
                "function app.timer()\n"
                "  n = n + 1\n"
                "  pda.set(1, 'Ticks: ' .. n)\n"
                "  pda.timer(50)\n"
                "end\n"
                "return app\n");
        f.close();
        MainWindow w;
        w.resize(1400, 860);
        w.show();
        QVERIFY(w.openProject(p.dir));
        auto *panel = w.findChild<PerfPanel *>();
        auto *dock = w.findChild<QDockWidget *>("perf");
        dock->show();
        dock->raise();
        QVERIFY(w.run());
        QTRY_VERIFY_WITH_TIMEOUT(panel->battery().seconds() > 4, 30000);
        // 20 a second asked for; a slow or busy computer runs fewer
        QVERIFY2(panel->battery().wakesPerSecond() > 5, qPrintable(QString::number(panel->battery().wakesPerSecond())));
        QTRY_VERIFY(panel->batteryLabel()->text().contains("mA while on screen"));
        QVERIFY(panel->batteryLabel()->text().contains("Its timer wakes the device"));
        QVERIFY(panel->batteryLabel()->toolTip().contains("typical currents"));
        shot(dock, "perf-battery.png");
        w.findChild<SimDevice *>()->stop();
    }

    // A game's frames: the line shows the rate it asked for and the rate counted, and goes when they stop.
    void frames()
    {
        QSettings().clear();
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY2(Project::create(tmp.path(), "spinner", "Spinner", &p, &err), qPrintable(err));
        QFile f(p.path("main.lua"));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("local app = {}\n"
                "function app.start() pda.frames(20) end\n"
                "function app.frame(dt, n)\n"
                "  pda.fill_rect(0, 0, 40, 40, n % 2 == 0 and pda.BLACK or pda.WHITE)\n"
                "end\n"
                "function app.pen_up(x, y) pda.frames(0) end\n"
                "return app\n");
        f.close();
        MainWindow w;
        w.resize(1400, 860);
        w.show();
        QVERIFY(w.openProject(p.dir));
        auto *panel = w.findChild<PerfPanel *>();
        auto *dock = w.findChild<QDockWidget *>("perf");
        dock->show();
        dock->raise();
        auto *line = panel->findChild<QLabel *>("perfFrames");
        QVERIFY(line && !line->isVisible());
        QVERIFY(w.run());
        QTRY_VERIFY_WITH_TIMEOUT(line->isVisible() && line->text().contains("of the 20 asked for"), 20000);
        QTRY_VERIFY_WITH_TIMEOUT(!line->text().startsWith("Frames: 0 "), 5000); // counted after a second
        shot(dock, "perf-frames.png");
        auto *dev = w.findChild<SimDevice *>();
        tap(dev, 120, 120);
        tap(dev, 120, 120); // a piece of work after the frames stopped
        QTRY_VERIFY_WITH_TIMEOUT(!line->isVisible(), 5000);
        dev->stop();
    }

    void graph()
    {
        MemoryGraph g("Lua memory");
        for (int i = 0; i < 10000; i++) { // long runs stay small, the last value stays right
            g.add(i * 10, {quint32(1024 * (i % 50)), 50 * 1024, 3072 * 1024}, 1024 * 1024);
        }
        QVERIFY(g.points() <= 4000);
        QCOMPARE(g.last().used, 49u * 1024u);
        QVERIFY(g.summary().contains("at most 50 KB"));
        g.resize(300, 120);
        QVERIFY(!g.grab().isNull());
    }

    void window()
    {
        QSettings().clear();
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY2(Project::create(tmp.path(), "hungry", "Hungry", &p, &err), qPrintable(err));
        QFile f(p.path("main.lua"));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("local app, keep = {}, {}\n"
                "function app.start()\n"
                "  pda.button{id = 1, x = 10, y = 40, w = 100, h = 24, text = 'Think'}\n"
                "  pda.button{id = 2, x = 10, y = 80, w = 100, h = 24, text = 'Keep'}\n"
                "end\n"
                "function app.control(id)\n"
                "  if id == 1 then\n"
                "    local n = 0\n"
                "    for i = 1, 8000000 do n = n + i % 7 end\n"
                "  else\n"
                "    for i = 1, 500 do keep[#keep + 1] = ('x'):rep(1000) .. i end\n"
                "    pda.set(2, 'Kept ' .. #keep)\n"
                "  end\n"
                "end\n"
                "return app\n");
        f.close();
        Theme::apply(Theme::Dark);
        MainWindow w;
        w.resize(1400, 860);
        w.show();
        QVERIFY(w.openProject(p.dir));
        auto *panel = w.findChild<PerfPanel *>();
        auto *dev = w.findChild<SimDevice *>();
        QVERIFY(panel && dev);
        auto *dock = w.findChild<QDockWidget *>("perf");
        QVERIFY(dock);
        dock->show();
        dock->raise();
        QVERIFY(panel->said().contains("F5"));

        QVERIFY(w.run());
        QTRY_VERIFY_WITH_TIMEOUT(row(panel, "Start"), 20000);
        QVERIFY(panel->memory()->last().size == 3072u * 1024u);
        const quint32 before = panel->memory()->last().used;
        QVERIFY(before > 1000);

        tap(dev, 60, 52); // Think: a long wait
        QTRY_VERIFY_WITH_TIMEOUT(row(panel, "Tap"), 30000);
        QTreeWidgetItem *think = row(panel, "Tap");
        const double thinkMs = think->data(2, Qt::UserRole).toDouble();
        QVERIFY2(thinkMs > 250, qPrintable(think->text(2)));
        QVERIFY(!think->icon(1).isNull()); // marked
        QVERIFY(panel->said().startsWith("Slowest: Tap"));

        for (int i = 0; i < 3; i++) { // Keep: memory that stays
            tap(dev, 60, 92);
            QTRY_VERIFY(panel->memory()->last().used > before + (i + 1) * 480000u);
        }
        QTRY_VERIFY(row(panel, "Tap")->text(6).startsWith("+"));
        const double drew = row(panel, "Tap")->data(4, Qt::UserRole).toDouble();
        QVERIFY2(drew > 1 && drew < 40, qPrintable(QString::number(drew))); // only what changed
        QVERIFY(panel->memory()->last().peak >= panel->memory()->last().used);
        shot(&w, "perf-script.png");

        // by time: the long one first
        panel->list()->sortByColumn(2, Qt::DescendingOrder);
        QCOMPARE(panel->list()->topLevelItem(0)->text(1), QString("Tap"));
        QCOMPARE(panel->list()->topLevelItem(0)->data(2, Qt::UserRole).toDouble(), thinkMs);

        // narrow: the graph above the list
        dock->setFloating(true);
        dock->resize(440, 600);
        QTest::mouseMove(panel->memory(), QPoint(200, 60));
        shot(dock, "perf-narrow.png");

        // running it again starts from nothing; another app's work doesn't count
        QVERIFY(w.run());
        QTRY_VERIFY_WITH_TIMEOUT(row(panel, "Start"), 20000);
        QVERIFY(!row(panel, "Tap"));
        QVERIFY(panel->memory()->last().used < before * 2);
        const int rows = panel->list()->topLevelItemCount();
        dev->command("app memo");
        QTest::qWait(500);
        QCOMPARE(panel->list()->topLevelItemCount(), rows);
        dev->stop();
        Theme::apply(Theme::Light);
        shot(dock, "perf-light.png");
        Theme::apply(Theme::Dark);
    }

    void nativeApp()
    {
        if (QStandardPaths::findExecutable("cmake").isEmpty()) {
            QSKIP("no CMake");
        }
        QSettings().clear();
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY2(Project::create(tmp.path(), "inc", "In C", &p, &err, Project::Lang::C),
                 qPrintable(err));
        MainWindow w;
        w.resize(1400, 860);
        w.show();
        QVERIFY(w.openProject(p.dir));
        auto *panel = w.findChild<PerfPanel *>();
        w.findChild<QDockWidget *>("perf")->raise();
        QVERIFY(w.run()); // builds it first
        QTRY_VERIFY_WITH_TIMEOUT(row(panel, "Start"), 90000);
        QVERIFY(!panel->memory()->isVisible()); // no Lua in it
        QVERIFY(panel->heap()->isVisible());
        QCOMPARE(panel->heap()->last().size, 4096u * 1024u);
        shot(&w, "perf-native.png");
        w.findChild<SimDevice *>()->stop();
    }
};

QTEST_MAIN(TestPerf)
#include "test_perf.moc"
