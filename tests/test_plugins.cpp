// test_plugins.cpp — plugins: the package, the sandbox and its limits, turning on and off
// with permissions, installing, and the window's menu and manager.
// STUDIO_SHOT_DIR=<folder> saves pictures.
#include <QDir>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include "consoleview.h"
#include "mainwindow.h"
#include "plugins.h"
#include "pluginsdialog.h"
#include "theme.h"

class TestPlugins : public QObject
{
    Q_OBJECT

    static void put(const QString &path, const QByteArray &text)
    {
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(text);
    }
    static QString make(const QString &root, const QString &folder, const QByteArray &lua,
                        const QByteArray &more = "", const QByteArray &id = "words")
    {
        const QString dir = root + '/' + folder;
        put(dir + "/plugin.json",
            "{\"id\": \"" + id + "\", \"name\": \"Word Count\", \"version\": \"1.0.0\", " +
                "\"author\": \"Robin\", \"description\": \"Counts words.\", " + more +
                "\"studio_api\": 1}");
        put(dir + "/main.lua", lua);
        return dir;
    }
    // Runs code as a plugin; what it logged, errors marked with "E:".
    static QStringList run(const QByteArray &lua, int ms = 300, size_t mem = 8u << 20,
                           bool *ok = nullptr)
    {
        QTemporaryDir t;
        PluginInfo p = PluginInfo::read(make(t.path(), "p", lua));
        PluginHost h(p, t.path() + "/data");
        h.setLimits(mem, ms);
        QStringList out;
        connect(&h, &PluginHost::log, &h,
                [&out](int l, const QString &s) { out << (l >= 3 ? "E:" + s : s); });
        const bool started = h.start();
        if (ok) {
            *ok = started;
        }
        return out;
    }

  private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
    }

    void package()
    {
        QTemporaryDir t;
        PluginInfo p = PluginInfo::read(
            make(t.path(), "a", "", "\"permissions\": [\"problems\", \"device\"], "));
        QVERIFY2(p.error.isEmpty(), qPrintable(p.error));
        QCOMPARE(p.name, QString("Word Count"));
        QCOMPARE(p.permissions, QStringList({"device", "problems"}));
        QVERIFY(PluginInfo::read(make(t.path(), "b", "", "", "../up")).error.contains("id"));
        QVERIFY(PluginInfo::read(make(t.path(), "c", "", "\"permissions\": [\"everything\"], "))
                    .error.contains("everything"));
        put(t.path() + "/d/plugin.json", "{\"id\": \"d\", \"studio_api\": 99}");
        QVERIFY(PluginInfo::read(t.path() + "/d").error.contains("newer"));
        put(t.path() + "/e/plugin.json", "{oops");
        QVERIFY(!PluginInfo::read(t.path() + "/e").error.isEmpty());
        QVERIFY(!PluginInfo::read(t.path() + "/none").error.isEmpty());
    }

    void sandbox()
    {
        QCOMPARE(run("print(io, os, package, debug, dofile, loadfile, string.dump)"),
                 QStringList("nil\tnil\tnil\tnil\tnil\tnil\tnil"));
        QCOMPARE(run("print(load('return 1 + 1')(), load('\\27Lua'))").size(), 1);
        QVERIFY(run("print(load('\\27Lua'))")[0].contains("attempt to load a binary chunk"));
        QCOMPARE(run("print(load('return x', 'c', 'bt', {x = 5})())"), QStringList("5"));
        bool ok = true;
        QStringList out = run("local x = nil\nx.y = 1", 300, 8u << 20, &ok);
        QVERIFY(!ok);
        QVERIFY2(out[0].startsWith("E:main.lua:2:"), qPrintable(out[0]));
        QVERIFY(run("setmetatable({}, {__gc = function() end})")[0].contains("__gc"));
        QCOMPARE(run("local t = setmetatable({}, {__index = {a = 7}}) print(t.a)"),
                 QStringList("7"));
        for (const char *m : {"../words", "/etc/passwd", "a..b", "nothing"}) {
            QVERIFY(run("require('" + QByteArray(m) + "')")[0].contains("there is no"));
        }
        // a link out of the folder isn't followed
        QTemporaryDir t;
        const QString dir =
            make(t.path(), "p",
                 "print(pcall(require, 'out'))\nprint(require('lib.a').n, require('lib.a').n)");
        put(t.path() + "/out.lua", "return 1");
        put(dir + "/lib/a.lua", "print('once')\nreturn {n = 3}");
        QFile::link(t.path() + "/out.lua", dir + "/out.lua");
        PluginHost h(PluginInfo::read(dir), t.path() + "/data");
        QSignalSpy log(&h, &PluginHost::log);
        QVERIFY(h.start());
        QVERIFY(log[0][1].toString().startsWith("false"));
        QCOMPARE(log[1][1].toString(), QString("once"));
        QCOMPARE(log[2][1].toString(), QString("3\t3"));
        QCOMPARE(log.size(), 3);
    }

    void limits()
    {
        QElapsedTimer t;
        t.start();
        QVERIFY(run("while true do end")[0].contains("300 ms"));
        // catching the error doesn't help
        QVERIFY(
            run("while true do pcall(function() while true do end end) end")[0].contains("300 ms"));
        QVERIFY(run("while true do coroutine.wrap(function() pcall(function() while true do end "
                    "end) end)() end")[0]
                    .contains("300 ms"));
        QVERIFY2(t.elapsed() < 5000, qPrintable(QString::number(t.elapsed())));
        QVERIFY(run("local s = 'x' while true do s = s .. s end", 2000)[0].contains("memory"));
        QVERIFY(run("string.rep('x', 1 << 30)")[0].contains("memory"));
        QVERIFY(run("local function f() return 1 + f() end f()")[0].contains("overflow"));
    }

    void settingsAndLater()
    {
        QTemporaryDir t;
        const PluginInfo p = PluginInfo::read(
            make(t.path(), "p",
                 "print(studio.plugin.id, studio.setting('n', 0), studio.setting('s'))\n"
                 "studio.set_setting('n', studio.setting('n', 0) + 1)\n"
                 "studio.set_setting('s', 'hé')\n"
                 "studio.later(10, function() studio.notify('later') end)\n"));
        for (int k = 0; k < 2; k++) {
            PluginHost h(p, t.path() + "/data");
            QSignalSpy log(&h, &PluginHost::log), note(&h, &PluginHost::notify);
            QVERIFY(h.start());
            QCOMPARE(log[0][1].toString(),
                     k ? QString::fromUtf8("words\t1\thé") : QString("words\t0\tnil"));
            QTRY_COMPARE(note.size(), 1);
        }
        QVERIFY(run("studio.set_setting('t', {})")[0].contains("set_setting"));
        QVERIFY(run("studio.command{id = 'a'}")[0].contains("run"));
    }

    void onAndOff()
    {
        QTemporaryDir t;
        const QByteArray lua =
            "studio.command{id = 'count', title = 'Count', run = function() print('counted') end}\n"
            "studio.command{id = 'bad', title = 'Bad', run = function() error('oh') end}\n";
        Plugins ps(t.path() + "/root");
        QSignalSpy log(&ps, &Plugins::log);
        const QString src = make(t.path(), "src", lua);
        QString id;
        QCOMPARE(ps.install(src, &id), QString());
        QCOMPARE(id, QString("words"));
        QVERIFY(ps.isNew("words"));
        QVERIFY(!ps.isRunning("words")); // nothing runs before the user says so
        ps.turnOn("words");
        QVERIFY(ps.isRunning("words"));
        QCOMPARE(ps.host("words")->commands().size(), 2);
        ps.host("words")->runCommand("count");
        QCOMPARE(log.last()[2].toString(), QString("counted"));

        // a new version that asks for more waits
        make(t.path(), "src", lua, "\"permissions\": [\"problems\"], ");
        QCOMPARE(ps.install(src), QString());
        QVERIFY(ps.isOn("words"));
        QVERIFY(!ps.isRunning("words"));
        QCOMPARE(ps.toApprove(*ps.find("words")), QStringList("problems"));
        ps.turnOn("words");
        QVERIFY(ps.isRunning("words"));

        { // and all of it is remembered
            Plugins again(t.path() + "/root");
            again.refresh();
            QVERIFY(again.isRunning("words"));
        }
        // three failures in a row turn it off, from inside its own call
        for (int k = 0; k < 3; k++) {
            QVERIFY(ps.isRunning("words"));
            ps.host("words")->runCommand("bad");
        }
        QVERIFY(!ps.isRunning("words"));
        QVERIFY(!ps.isOn("words"));

        // folders put in and taken out by hand are noticed
        QSignalSpy changed(&ps, &Plugins::changed);
        make(ps.folder(), "other", lua, "", "other");
        QTRY_VERIFY(ps.find("other"));
        QVERIFY(!ps.isRunning("other"));
        make(ps.folder(), "twice", lua, "", "other");
        ps.refresh();
        int errors = 0;
        for (const PluginInfo &p : ps.list()) {
            errors += !p.error.isEmpty();
        }
        QCOMPARE(errors, 1);
        QVERIFY(QDir(ps.folder() + "/twice").removeRecursively());
        QVERIFY(QDir(ps.folder() + "/other").removeRecursively());
        QTRY_VERIFY(!ps.find("other"));
    }

    void window()
    {
        QSettings().clear();
        Theme::apply(Theme::Dark);
        QTemporaryDir t;
        const QString src = make(t.path(), "src",
                                 "studio.command{id = 'count', title = 'Count Words', key = "
                                 "'Ctrl+Alt+W', run = function() studio.notify('12 words') end}\n"
                                 "studio.command{id = 'p', title = 'In Project', menu = 'Project', "
                                 "key = 'Ctrl+S', run = function() end}\n",
                                 "\"permissions\": [\"project.read\", \"helpers\"], ");
        const QString shots = qEnvironmentVariable("STUDIO_SHOT_DIR");
        const QString root = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QVERIFY(root.contains("qttest"));
        QDir(root + "/plugins").removeRecursively();
        QFile::remove(root + "/plugins.json");
        {
            MainWindow w;
            w.resize(1300, 800);
            w.show();
            // dropped on the window: it asks, then runs
            QTimer::singleShot(300, &w, [&]() {
                auto *q = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                QVERIFY(q);
                QVERIFY(q->text().contains("can do anything you can"));
                if (!shots.isEmpty()) {
                    q->grab().save(shots + "/plugin-ask.png");
                }
                for (QAbstractButton *b : q->buttons()) {
                    if (b->text() == "Turn On") {
                        b->click();
                    }
                }
            });
            QMimeData mime;
            mime.setUrls({QUrl::fromLocalFile(src)});
            QDragEnterEvent enter(QPointF(50, 50), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(&w, &enter); // a drag comes in before it drops
            QVERIFY(enter.isAccepted());
            QDropEvent drop(QPointF(50, 50), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(&w, &drop);
            QVERIFY(drop.isAccepted());
            QTRY_VERIFY(w.plugins()->isRunning("words"));
            QAction *count = nullptr, *inProject = nullptr;
            const auto find = [&]() {
                count = inProject = nullptr;
                for (QAction *a : w.findChildren<QAction *>()) {
                    if (a->isVisible() && a->text() == "Count Words") {
                        count = a;
                    } else if (a->isVisible() && a->text() == "In Project") {
                        inProject = a;
                    }
                }
            };
            find();
            QVERIFY(count && inProject);
            QCOMPARE(count->shortcut(), QKeySequence("Ctrl+Alt+W"));
            QVERIFY(inProject->shortcut().isEmpty()); // Ctrl+S is Studio's
            QSignalSpy note(w.plugins(), &Plugins::notify);
            count->trigger();
            QCOMPARE(note.size(), 1);

            PluginsDialog d(w.plugins(), &w);
            d.show();
            QVERIFY(d.findChild<QLabel *>("details")->text().contains("Count Words"));
            if (!shots.isEmpty()) {
                QTest::qWait(100);
                d.grab().save(shots + "/plugin-manage.png");
            }
            d.findChild<QPushButton *>("onoff")->click();
            QVERIFY(!w.plugins()->isRunning("words"));
            QCOMPARE(d.findChild<QListWidget *>("plugins")->item(0)->text(),
                     QString("Word Count\noff"));
            find();
            QVERIFY(!count && !inProject);
        }
        QDir(root + "/plugins").removeRecursively();
        QFile::remove(root + "/plugins.json");
    }
};

QTEST_MAIN(TestPlugins)
#include "test_plugins.moc"
