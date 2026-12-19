// test_pretend.cpp — Device ▸ Pretend Web (pretendweb.h): the list's file, the commands for
// the device, the dialog, and a Lua app's fetch answered from a file in its project.
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QPlainTextEdit>
#include <QSettings>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>

#include "mainwindow.h"
#include "pretendweb.h"
#include "project.h"
#include "simdevice.h"
#include "storeclient.h"
#include "storepreview.h"

#include <QAction>
#include <QJsonDocument>
#include <QJsonObject>

class TestPretend : public QObject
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

  private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
    }

    void listFile()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/my app.pda"; // a space in the path
        QDir().mkpath(dir);
        QCOMPARE(PretendWeb::commands(dir), QStringList{"web pretend-clear"});
        QVERIFY(PretendWeb::summary(dir).isEmpty());
        QList<PretendAnswer> list(3);
        list[0].url = "https://api.example.com/v1/forecast";
        list[0].file = "pretend/forecast.json";
        list[1].url = "https://api.example.com/v1/down";
        list[1].file = "-";
        list[1].status = 503;
        list[2].url = "http://files.example.org:8080/pics/*";
        list[2].file = "pretend/a pic.png";
        list[2].type = "image/png";
        QString err;
        QVERIFY2(PretendWeb::save(dir, list, true, &err), qPrintable(err));
        QFile f(PretendWeb::listPath(dir));
        QVERIFY(f.open(QIODevice::ReadOnly | QIODevice::Text)); // (CR LF on Windows)
        const QString text = QString::fromUtf8(f.readAll());
        f.close(); // Windows won't replace a file that is open
        QVERIFY(text.contains("web pretend https://api.example.com/v1/forecast pretend/forecast.json\n"));
        QVERIFY(text.contains("web pretend https://api.example.com/v1/down - 503\n"));
        QVERIFY(text.contains("web pretend http://files.example.org:8080/pics/* pretend/a%20pic.png 200 image/png\n"));
        bool on = false;
        const QList<PretendAnswer> back = PretendWeb::load(dir, &on);
        QVERIFY(on);
        QCOMPARE(back.size(), 3);
        QCOMPARE(back[2].file, QString("pretend/a pic.png"));
        QCOMPARE(back[2].type, QString("image/png"));
        QCOMPARE(back[1].status, 503);
        const QStringList cmds = PretendWeb::commands(dir);
        QCOMPARE(cmds.size(), 5);
        QCOMPARE(cmds[0], QString("web pretend-clear"));
        QVERIFY(cmds[1].startsWith("wifi join "));
        QVERIFY(cmds[2].endsWith("/my%20app.pda/tests/pretend/forecast.json"));
        QCOMPARE(cmds[3], QString("web pretend https://api.example.com/v1/down - 503"));
        QVERIFY(PretendWeb::summary(dir).contains("3 answers for api.example.com, files.example.org"));
        // switched off: kept, not used
        QVERIFY(PretendWeb::save(dir, list, false, &err));
        QCOMPARE(PretendWeb::load(dir, &on).size(), 3);
        QVERIFY(!on);
        QCOMPARE(PretendWeb::commands(dir), QStringList{"web pretend-clear"});
        QVERIFY(PretendWeb::validUrl("https://a.example/x?y=1"));
        QVERIFY(!PretendWeb::validUrl("api.example.com/x"));
        QVERIFY(!PretendWeb::validUrl("https:///x"));
    }

    void dialog()
    {
        QTemporaryDir tmp;
        const QString dir = tmp.path() + "/d.pda";
        QDir().mkpath(dir);
        {
            PretendWebDialog d(dir);
            QVERIFY(d.useBox()->isChecked());
            QVERIFY(!d.body()->isEnabled());
            d.addAnswer("https://api.example.com/v1/forecast", "{\"sky\":\"snow\"}");
            d.addAnswer("https://api.example.com/v2/forecast", "{\"sky\":\"rain\"}");
            QCOMPARE(d.table()->item(1, 2)->text(), QString("pretend/forecast-2.json"));
            d.table()->selectRow(0);
            QCOMPARE(d.body()->toPlainText(), QString("{\"sky\":\"snow\"}"));
            d.body()->setPlainText("{\"sky\":\"fog\"}"); // edited, kept when the row changes
            d.table()->selectRow(1);
            d.table()->item(1, 1)->setText("abc");
            QString err;
            QVERIFY(!d.saveAll(&err));
            QVERIFY(err.contains("Row 2"));
            d.table()->item(1, 1)->setText("500");
            d.resize(720, 520);
            d.show();
            shot(&d, "pretend-dialog.png");
            QVERIFY2(d.saveAll(&err), qPrintable(err));
        }
        QFile f(dir + "/tests/pretend/forecast.json");
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("{\"sky\":\"fog\"}"));
        const QList<PretendAnswer> back = PretendWeb::load(dir);
        QCOMPARE(back.size(), 2);
        QCOMPARE(back[1].status, 500);
        PretendWebDialog again(dir); // opened again: the same rows and answers
        QCOMPARE(again.table()->rowCount(), 2);
        QCOMPARE(again.body()->toPlainText(), QString("{\"sky\":\"fog\"}"));
    }

    void appFetches()
    {
        QSettings().clear();
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY2(Project::create(tmp.path(), "sky", "Sky Test", &p, &err), qPrintable(err));
        QFile m(p.path("manifest.json"));
        QVERIFY(m.open(QIODevice::ReadOnly));
        QByteArray man = m.readAll();
        m.close();
        man.replace("{", "{\n  \"net\": true,");
        QVERIFY(m.open(QIODevice::WriteOnly | QIODevice::Truncate));
        m.write(man);
        m.close();
        QFile f(p.path("main.lua"));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("local app = {}\n"
                "function app.start()\n"
                "  pda.label{id = 1, x = 4, y = 40, w = 230, text = 'Asking...'}\n"
                "  pda.fetch('https://api.example.com/v1/forecast')\n"
                "end\n"
                "function app.fetched(id, a)\n"
                "  pda.set(1, 'Got ' .. tostring(a.status) .. ': ' .. tostring(a.body))\n"
                "  pda.log('answer ' .. tostring(a.status) .. ' ' .. tostring(a.body))\n"
                "end\n"
                "return app\n");
        f.close();
        PretendWebDialog d(p.dir);
        d.addAnswer("https://api.example.com/v1/forecast", "{\"sky\":\"snow\"}");
        QVERIFY(d.saveAll(&err));

        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(w.openProject(p.dir));
        auto *dev = w.findChild<SimDevice *>();
        QDir().mkpath(dev->cardRoot() + "/../flash");
        QFile perm(dev->cardRoot() + "/../flash/netperm.txt"); // asked once already: allowed
        QVERIFY(perm.open(QIODevice::WriteOnly));
        perm.write("sky 1\n");
        perm.close();
        QStringList log;
        connect(dev, &SimDevice::logLine, this,
                [&log](int, const QString &tag, const QString &msg) { log << tag + ": " + msg; });
        QVERIFY(w.run());
        QTRY_VERIFY2_WITH_TIMEOUT(log.join('\n').contains("answer 200 {\"sky\":\"snow\"}"), qPrintable(log.join('\n')), 20000);
        QVERIFY(log.join('\n').contains("pretend: GET api.example.com/v1/forecast: 200"));
        dev->stop();
    }

    void storePreview()
    {
        QSettings().clear();
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY2(Project::create(tmp.path(), "counter", "Counter", &p, &err), qPrintable(err));
        QFile notes(storeNotesPath(p));
        QVERIFY(notes.open(QIODevice::WriteOnly));
        notes.write("Counts things\nfor you.\n\nA longer description, in **Markdown**.\n");
        notes.close();
        QString summary, description;
        StorePreview::splitNotes("One\ntwo\n\nRest\n\nmore", &summary, &description);
        QCOMPARE(summary, QString("One two"));
        QCOMPARE(description, QString("Rest\n\nmore"));

        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(w.openProject(p.dir));
        auto *dev = w.findChild<SimDevice *>();
        QStringList log;
        connect(dev, &SimDevice::logLine, this,
                [&log](int, const QString &tag, const QString &msg) { log << tag + ": " + msg; });
        QAction *act = nullptr;
        for (QAction *a : w.findChildren<QAction *>()) {
            if (a->text() == "Pre&view Store Page") {
                act = a;
            }
        }
        QVERIFY(act);
        act->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(log.join('\n').contains("starting app 'store'"), 20000);
        QTest::qWait(800);
        QVERIFY2(!log.join('\n').contains("isn't signed"), qPrintable(log.join('\n')));
        QVERIFY2(!log.join('\n').contains("not a store list"), qPrintable(log.join('\n')));
        const QJsonObject store =
            QJsonDocument::fromJson([&]() {
                QFile f(dev->dataDir() + "/flash/store.json");
                return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
            }()).object();
        QVERIFY(QJsonDocument(store).toJson().contains("https://www.test/studio-preview/"));
        shot(&w, "storepreview-list.png");
        // its page, fetched from the pretend source and checked against the signed list
        dev->pen(SimDevice::PenDown, 100, 70);
        dev->pen(SimDevice::PenUp, 100, 70);
        QTest::qWait(1500);
        shot(&w, "storepreview-page.png");
        log.clear();
        dev->command("web asked GET /studio-preview/apps/counter.json");
        dev->command("log asked");
        QTRY_VERIFY_WITH_TIMEOUT(log.join('\n').contains("asked"), 5000);
        QVERIFY2(!log.join('\n').contains("lacks"), qPrintable(log.join('\n')));
        dev->stop();
    }
};

QTEST_MAIN(TestPretend)
#include "test_pretend.moc"
