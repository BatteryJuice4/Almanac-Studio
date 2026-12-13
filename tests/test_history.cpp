// test_history.cpp — going back to an earlier moment (history.h): the list on its own, and an app
// in the window that counts, ticks and then fails.
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeWidget>

#include "codeeditor.h"
#include "history.h"
#include "mainwindow.h"
#include "simdevice.h"
#include "theme.h"

class TestHistory : public QObject
{
    Q_OBJECT
  private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();
    }
    void cleanupTestCase()
    {
        QSettings().clear();
    }
    void kept();
    void inTheWindow();
};

void TestHistory::kept()
{
    HistoryPanel h;
    h.begin("a", false);
    auto add = [&](const QString &calls, const QString &n, const QByteArray &png = "p") {
        h.add(DeviceMoment{1, "a", calls, {{"n", n}, {"s", "\"x\""}}, png});
    };
    h.add(DeviceMoment{1, "other", "app.start()", {}, {}});
    QVERIFY(h.moments().isEmpty());
    add("app.start(), app.draw()", "0");
    add("app.timer()", "0"); // another call: kept
    add("app.timer()", "0"); // the same with nothing new: counted
    add("app.timer()", "0");
    QCOMPARE(h.moments().size(), 2);
    QCOMPARE(h.moments()[1].times, 3);
    add("app.timer()", "0", "q"); // the screen changed
    QCOMPARE(h.moments().size(), 3);
    add("app.timer()", "5", "q");
    QCOMPARE(h.moments().last().changed, QStringList{"n: 0 → 5"});
    QCOMPARE(h.current(), 3); // it follows
    h.pick(1);
    add("app.timer()", "6", "q");
    QCOMPARE(h.current(), 1); // not while looking back
    h.stopped("boom");
    QVERIFY(h.moments().last().error);
    QCOMPARE(h.moments().last().m.vars[0].second, QString("6"));
    // the bar finds its marks again, crowded or not
    h.bar()->resize(300, 18);
    for (int i = 0; i < h.moments().size(); i++) {
        QCOMPARE(h.bar()->at(h.bar()->xOf(i)), i);
    }
    h.pick(5);
    for (int i = 0; i < HistoryPanel::kMoments + 20; i++) {
        add("app.timer()", QString::number(100 + i));
    }
    QCOMPARE(h.moments().size(), int(HistoryPanel::kMoments));
    QCOMPARE(h.findChild<QTreeWidget *>("history-list")->topLevelItemCount(), int(HistoryPanel::kMoments));
    QCOMPARE(h.moments().last().m.vars[0].second, QString::number(100 + HistoryPanel::kMoments + 19));
    h.begin("b", true);
    QVERIFY(h.moments().isEmpty());
}

void TestHistory::inTheWindow()
{
    Theme::apply(Theme::Dark);
    QTemporaryDir tmp;
    Project p;
    QString err;
    QVERIFY(Project::create(tmp.path(), "ducks", "Ducks", &p, &err));
    QFile f(p.path("main.lua"));
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("local ducks, names = 0, {'Ada', 'Bo', 'Cy'}\n"
            "local last\n"
            "local app = {}\n"
            "function app.start()\n"
            "  pda.title('Ducks')\n"
            "  pda.button{id = 1, x = 70, y = 170, w = 100, h = 40, text = 'A duck'}\n"
            "end\n"
            "function app.draw()\n"
            "  pda.fill_rect(0, 40, 240, 100, pda.BG)\n"
            "  pda.text(90, 80, tostring(ducks), 'large')\n"
            "end\n"
            "function app.control(id)\n"
            "  ducks = ducks + 1\n"
            "  last = names[ducks]:upper()\n"
            "  app.draw()\n"
            "end\n"
            "return app\n");
    f.close();
    MainWindow w;
    w.resize(1366, 768);
    w.show();
    QVERIFY(w.openProject(p.dir));
    auto *h = w.findChild<HistoryPanel *>();
    QVERIFY(h && !h->bar()->isVisible());
    QVERIFY(w.run());
    QTRY_VERIFY(!h->moments().isEmpty());
    QVERIFY(h->bar()->isVisible());
    auto last = [h](const QString &name) {
        for (const auto &v : h->moments().last().m.vars) {
            if (v.first == name) {
                return v.second;
            }
        }
        return QString("?");
    };
    for (int i = 1; i <= 3; i++) {
        w.device()->pen(SimDevice::PenDown, 120, 190);
        w.device()->pen(SimDevice::PenUp, 120, 190);
        QTRY_COMPARE(last("ducks"), QString::number(i));
    }
    QCOMPARE(last("last"), QString("\"CY\""));
    w.device()->pen(SimDevice::PenDown, 120, 190); // there is no fourth name
    w.device()->pen(SimDevice::PenUp, 120, 190);
    QTRY_VERIFY(h->moments().last().error);
    // a click on the bar: the moment when there were two
    int two = -1;
    for (int i = 0; i < h->moments().size(); i++) {
        if (h->moments()[i].changed.contains("ducks: 1 → 2")) {
            two = i;
        }
    }
    QVERIFY(two > 0);
    QTest::mouseClick(h->bar(), Qt::LeftButton, {}, {h->bar()->xOf(two), 8});
    QCOMPARE(h->current(), two);
    QVERIFY(h->isVisible());
    auto *vars = h->findChild<QTreeWidget *>("history-vars");
    const auto found = vars->findItems("ducks", Qt::MatchExactly, 0);
    QCOMPARE(found.size(), 1);
    QCOMPARE(found[0]->text(1), QString("2"));
    QVERIFY(found[0]->font(0).bold());
    QImage then, now;
    QVERIFY(then.loadFromData(h->moments()[two].m.png) && now.loadFromData(h->moments().last().m.png));
    QCOMPARE(then.width(), 240);
    QVERIFY(then != now);
    QVERIFY(h->moments()[two].m.png.size() < 12000);
    if (qEnvironmentVariableIsSet("STUDIO_SHOT_DIR")) {
        QTest::qWait(300);
        w.grab().save(qEnvironmentVariable("STUDIO_SHOT_DIR") + "/history.png");
    }
    QVERIFY(w.run()); // the next run starts with none
    QTRY_VERIFY(!h->moments().isEmpty());
    QVERIFY(!h->moments().first().error && h->moments().size() < 4);
}

QTEST_MAIN(TestHistory)
#include "test_history.moc"
