// test_plugins.cpp — plugins: the package, the sandbox and its limits, turning on and off
// with permissions, installing, and the window's menu and manager.
// STUDIO_SHOT_DIR=<folder> saves pictures.
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDockWidget>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QLabel>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>
#include <QTimer>
#include <QTreeWidget>

#include "codeeditor.h"
#include "consoleview.h"
#include "form.h"
#include "formdesigner.h"
#include "examples.h"
#include "mainwindow.h"
#include "packagecheck.h"
#include "plugintest.h"
#include "pluginbrowse.h"
#include "pluginpackage.h"
#include "plugins.h"
#include "pluginsdialog.h"
#include "pluginstore.h"
#include "publishdialog.h"
#include "simdevice.h"
#include "storeclient.h"
#include "theme.h"

// Serves tests/plugins/store (made by mkstore.sh); `change` can spoil an answer.
class ShopServer : public QObject
{
  public:
    QTcpServer server;
    std::function<void(const QString &path, QByteArray &body)> change;

    ShopServer()
    {
        server.listen(QHostAddress::LocalHost);
        connect(&server, &QTcpServer::newConnection, this, [this]() {
            QTcpSocket *s = server.nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, this, [this, s]() {
                if (!s->canReadLine()) {
                    return;
                }
                const QString path = QString::fromUtf8(s->readLine().split(' ').value(1));
                s->readAll();
                QFile f(QFileInfo(__FILE__).path() + "/plugins/store" + path);
                const bool ok = f.open(QIODevice::ReadOnly);
                QByteArray body = f.readAll();
                if (change) {
                    change(path, body);
                }
                s->write(QByteArray("HTTP/1.1 ") + (ok ? "200 OK" : "404 No") + "\r\nConnection: close\r\nContent-Length: " +
                         QByteArray::number(body.size()) + "\r\n\r\n" + body);
                s->disconnectFromHost();
            });
        });
    }
    QString url() const
    {
        return QString("http://127.0.0.1:%1/").arg(server.serverPort());
    }
};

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
    static QByteArray script(const QString &name) // tests/plugins/
    {
        QFile f(QFileInfo(__FILE__).path() + "/plugins/" + name);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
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
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
            const QPointF at(50, 50);
#else
            const QPoint at(50, 50);
#endif
            QDragEnterEvent enter(at, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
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

    // Each call needs its permission, and a Studio to act on.
    void permissions()
    {
        const struct {
            const char *code, *permission;
        } calls[] = {{"studio.project.files()", "project.read"},
                     {"studio.project.read('main.lua')", "project.read"},
                     {"studio.project.open('main.lua')", "project.read"},
                     {"studio.editor.file()", "project.read"},
                     {"studio.editor.selection()", "project.read"},
                     {"studio.project.write('main.lua', '')", "project.write"},
                     {"studio.editor.insert('x')", "project.write"},
                     {"studio.problems.set('a', {})", "problems"},
                     {"studio.device.running()", "device"},
                     {"studio.device.command('x')", "device"},
                     {"studio.device.tap(1, 1)", "device"},
                     {"studio.device.key('home')", "device"},
                     {"studio.on('saved', function() end)", "project.read"},
                     {"studio.on('before_run', function() end)", "build"}};
        for (const auto &c : calls) {
            const QStringList out = run(c.code);
            QCOMPARE(out.size(), 1);
            QVERIFY2(out[0].contains("needs the permission \"" + QString(c.permission) + "\""), qPrintable(out[0]));
        }
        QVERIFY(run("studio.project.info()")[0].contains("no Studio"));
    }

    // A plugin with every permission in the real window, on a real project.
    void acts()
    {
        QSettings().clear();
        Theme::apply(Theme::Dark);
        const QString shots = qEnvironmentVariable("STUDIO_SHOT_DIR");
        const QString root = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QVERIFY(root.contains("qttest"));
        QDir(root + "/plugins").removeRecursively();
        QFile::remove(root + "/plugins.json");
        QTemporaryDir t;
        const QString app = t.path() + "/hello.pda";
        put(app + "/manifest.json", "{\"id\": \"hello\", \"name\": \"Hello\", \"version\": \"1.0\", \"api\": 1}\n");
        put(app + "/main.lua", "function start()\nend\n");
        put(app + "/notes.txt", "one two three\n");
        put(app + "/forms/main.form", "{}");
        put(app + "/forms/main.lua", "-- x\n");
        put(t.path() + "/secret.txt", "secret");
        const QString src = make(t.path(), "src", script("acts.lua"),
                                 "\"permissions\": [\"project.read\", \"project.write\", \"problems\", "
                                 "\"device\", \"build\"], ");
        {
            MainWindow w;
            w.resize(1300, 800);
            w.show();
            QVERIFY(w.openProject(app));
            QString err;
            err = w.plugins()->install(src);
            QVERIFY2(err.isEmpty(), qPrintable(err));
            QStringList out;
            connect(w.plugins(), &Plugins::log, this,
                    [&out](const QString &, int l, const QString &s) { out << (l >= 3 ? "E:" + s : s); });
            w.plugins()->turnOn("words");
            QVERIFY2(w.plugins()->isRunning("words"), qPrintable(out.join('\n')));
            const auto act = [&w](const QString &name) {
                for (QAction *a : w.findChildren<QAction *>()) {
                    if (a->text() == name && a->isVisible()) {
                        a->trigger();
                        return true;
                    }
                }
                return false;
            };
            QVERIFY(act("Test"));
            const QString all = out.join('\n');
            QVERIFY2(out.value(0) == "hello\tHello\tlua", qPrintable(all));
            QVERIFY2(out.value(1).contains("main.lua") && out.value(1).contains("notes.txt"), qPrintable(all));
            QVERIFY2(out.value(2).contains("outside the project"), qPrintable(all));
            QVERIFY2(out.value(3).contains("there is no nothing.txt"), qPrintable(all));
            QVERIFY2(out.value(4).contains("outside the project"), qPrintable(all));
            QVERIFY2(out.value(5).contains("forms/main.form"), qPrintable(all));
            QVERIFY2(out.value(6).contains("hidden"), qPrintable(all));
            QVERIFY2(out.value(7).contains("made/new.txt") && out.value(8) == "true", qPrintable(all));
            QCOMPARE(out.value(9), QString("fresh\n"));
            QCOMPARE(out.value(10), QString("two\t2\tLetters"));
            QCOMPARE(out.value(11), QString("nil"));
            QVERIFY(out.value(12).startsWith("false"));
            QVERIFY2(out.value(13).contains("'kind' is"), qPrintable(all));
            QVERIFY(out.value(14).startsWith("false"));
            QCOMPARE(out.size(), 15);
            {
                QFile f(t.path() + "/secret.txt");
                QVERIFY(f.open(QIODevice::ReadOnly));
                QCOMPARE(f.readAll(), QByteArray("secret"));
            }

            // the panel: it shows, its button and check box call the plugin
            auto *dock = w.findChild<QDockWidget *>("plugin-words-count");
            QVERIFY(dock && dock->isVisible());
            const auto part = [&](const char *id) -> QWidget * {
                for (QWidget *x : dock->widget()->findChildren<QWidget *>()) {
                    if (x->property("plugin-id").toString() == id) {
                        return x;
                    }
                }
                return nullptr;
            };
            qobject_cast<QPushButton *>(part("go"))->click();
            QTRY_COMPARE(qobject_cast<QLabel *>(part("total"))->text(), QString("3 words"));
            out.clear();
            qobject_cast<QCheckBox *>(part("all"))->click();
            QTRY_COMPARE(out, QStringList("check\tfalse\tfalse"));
            out.clear();
            QTest::keyClicks(part("find"), "!");
            QTest::keyClick(part("find"), Qt::Key_Return);
            QTRY_COMPARE(out, QStringList("field\ttwo!"));

            // Problems
            auto *problems = w.findChild<QTreeWidget *>("problems-list");
            QVERIFY(problems);
            const auto has = [&](const QString &text) {
                return !problems->findItems(text, Qt::MatchExactly).isEmpty();
            };
            QTRY_VERIFY(has("Too few words") && has("No title"));
            QCOMPARE(problems->findItems("Too few words", Qt::MatchExactly)[0]->text(1), QString("notes.txt:1"));
            if (!shots.isEmpty()) {
                QTest::qWait(200);
                w.grab().save(shots + "/plugin-panel.png");
            }

            // a page replaced by its own list's function, which opens a file too
            auto *list = qobject_cast<QListWidget *>(part("files"));
            out.clear();
            const QRect row = list->visualItemRect(list->findItems("notes.txt", Qt::MatchExactly)[0]);
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, row.center());
            QTRY_VERIFY(part("files") && qobject_cast<QListWidget *>(part("files"))->count() == 1);
            QTRY_COMPARE(out, QStringList("opened\tnotes.txt"));

            // a tree and pictures
            out.clear();
            put(app + "/art/cross.pbm", "P1\n3 3\n1 0 1\n0 1 0\n1 0 1\n");
            QVERIFY(act("Shapes"));
            QVERIFY2(out.size() == 8, qPrintable(out.join('\n')));
            QCOMPARE(out[0], QString("4\twords.lua"));
            QCOMPARE(out[1], QString("3 x 3\t"));
            QCOMPARE(out[2], QString("5\tREADME.md"));
            QCOMPARE(out[3], QString("2 x 1"));
            QVERIFY2(out[4].contains("outside the project"), qPrintable(out[4]));
            QVERIFY2(out[5].contains("there is no picture"), qPrintable(out[5]));
            QVERIFY2(out[6].contains("not a picture"), qPrintable(out[6]));
            QVERIFY2(out[7].contains("there is no picture none.png"), qPrintable(out[7]));
            dock = w.findChild<QDockWidget *>("plugin-words-shapes");
            QVERIFY(dock);
            dock->raise();
            QTest::qWait(100);
            auto *tree = qobject_cast<QTreeWidget *>(part("tree"));
            QVERIFY(tree && tree->topLevelItemCount() == 2);
            QVERIFY(tree->topLevelItem(0)->isExpanded() && tree->topLevelItem(0)->child(1)->isExpanded());
            out.clear();
            QTest::mouseClick(tree->viewport(), Qt::LeftButton, {},
                              tree->visualItemRect(tree->topLevelItem(0)->child(0)).center());
            QTRY_COMPARE(out, QStringList("tree\t2\tmain.lua"));
            QCOMPARE(part("pic")->size(), QSize(24, 24));
            out.clear();
            QTest::mouseClick(part("pic"), Qt::LeftButton, {}, QPoint(17, 9));
            QTRY_COMPARE(out, QStringList("pixel\t2\t1"));
            if (!shots.isEmpty()) {
                w.grab().save(shots + "/plugin-shapes.png");
            }

            // the editor, and the news of a save
            out.clear();
            QVERIFY(act("Clear"));
            QCOMPARE(out, QStringList({"notes.txt\t", "true"}));
            QTRY_VERIFY(!has("Too few words"));
            auto *ed = qobject_cast<CodeEditor *>(w.currentTab());
            QVERIFY(ed && ed->toPlainText().startsWith("-- hi\n") && ed->isModified());
            QVERIFY(ed->save(&err));
            QTRY_VERIFY(out.contains("saved\tnotes.txt"));

            // a hook stops the first run, not the second
            out.clear();
            QVERIFY(!w.run());
            QVERIFY(!w.device()->isRunning());
            QVERIFY(w.run());
            QTRY_VERIFY_WITH_TIMEOUT(out.contains("started\ttrue"), 20000);
            w.device()->stop();
            QTRY_VERIFY_WITH_TIMEOUT(out.contains("stopped"), 20000);

            w.plugins()->turnOff("words"); // its panel goes with it
            QTRY_VERIFY(!w.findChild<QDockWidget *>("plugin-words-count"));
            w.plugins()->turnOn("words");
            QVERIFY(w.plugins()->isRunning("words")); // closing Studio with one open
        }
        QDir(root + "/plugins").removeRecursively();
        QFile::remove(root + "/plugins.json");
    }

    void json()
    {
        QCOMPARE(run(script("json.lua"), 1000),
                 QStringList({"1\tinteger\t2.5\tx\ttrue\tnil", "{\"a\":[1,2.5,\"x\"],\"b\":{\"c\":true}}",
                              "\"hi\"\t{}\t[{\"k\":1}]", "7\tnil",
                              "false\tstudio.json.encode: it is nested too deep or too big (a table inside itself?)",
                              "false\tstudio.json.encode: it holds something JSON can't, like a function",
                              "false\tstudio.json.encode: a table's keys must be texts, or 1, 2, 3..."}));
    }

    // Questions, files, the web, helper programs, and what a plugin's folder offers.
    void answersAndOffers()
    {
        QSettings().clear();
        const QString shots = qEnvironmentVariable("STUDIO_SHOT_DIR");
        const QString root = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        QVERIFY(root.contains("qttest"));
        QDir(root + "/plugins").removeRecursively();
        QFile::remove(root + "/plugins.json");
        QTemporaryDir t;
        const QString app = t.path() + "/hello.pda";
        put(app + "/manifest.json", "{\"id\": \"hello\", \"name\": \"Hello\", \"version\": \"1.0\", \"api\": 1}\n");
        put(app + "/main.lua", "function start()\nend\n");

        // a web server of our own
        QTcpServer web;
        QVERIFY(web.listen(QHostAddress::LocalHost));
        QByteArray asked;
        connect(&web, &QTcpServer::newConnection, this, [&]() {
            QTcpSocket *c = web.nextPendingConnection();
            connect(c, &QTcpSocket::readyRead, c, [&asked, c]() {
                asked += c->readAll();
                if (asked.contains("\r\n\r\n") && asked.endsWith("four")) {
                    c->write("HTTP/1.1 404 Not Found\r\nContent-Length: 4\r\nConnection: close\r\n\r\ngone");
                    c->disconnectFromHost();
                }
            });
        });
        const QByteArray url = "http://127.0.0.1:" + QByteArray::number(web.serverPort()) + "/x";
        const QString src = make(t.path(), "src", script("answers.lua"),
                                 "\"permissions\": [\"project.write\", \"device\", \"net\", \"helpers\"], "
                                 "\"helpers\": {\"count\": {\"script\": \"helpers/count.py\", \"interpreter\": "
                                 "\"python3\"}, \"outside\": {\"script\": \"../../x.py\", \"interpreter\": "
                                 "\"python3\"}}, ");
        {
            QFile f(src + "/main.lua");
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QByteArray lua = f.readAll().replace("\"URL\"", "\"" + url + "\"");
            f.close();
            put(src + "/main.lua", lua);
        }
        put(src + "/helpers/count.py", script("count.py"));
        put(src + "/templates/projects/Quiz/manifest.json",
            "{\"name\": \"x\", \"version\": \"1.0\", \"api\": 1}\n");
        put(src + "/templates/projects/Quiz/main.lua", "-- %NAME% (%ID%)\nfunction start()\nend\n");
        put(src + "/templates/files/level.txt", "A level of %NAME%\n");
        {
            Form g;
            FormControl a = g.make("label", QPoint(20, 30)), b = g.make("button", QPoint(80, 30));
            a.name = "SCORE";
            g.controls << a;
            b.id = 2;
            b.name = "PLUS1";
            g.controls << b;
            put(src + "/controls/Score Row.form", g.toJson());
        }
        {
            MainWindow w;
            w.resize(1300, 800);
            w.show();
            QVERIFY(w.openProject(app));
            QString err = w.plugins()->install(src);
            QVERIFY2(err.isEmpty(), qPrintable(err));
            QStringList out;
            connect(w.plugins(), &Plugins::log, this,
                    [&out](const QString &, int l, const QString &s) { out << (l >= 3 ? "E:" + s : s); });
            QVERIFY(w.plugins()->offers("controls").isEmpty()); // only while it is on
            w.plugins()->turnOn("words");
            QVERIFY2(w.plugins()->isRunning("words"), qPrintable(out.join('\n')));
            const auto act = [&w](const QString &name) {
                for (QAction *a : w.findChildren<QAction *>()) {
                    if (a->text() == name && a->isVisible()) {
                        a->trigger();
                        return true;
                    }
                }
                return false;
            };

            // a question
            QVERIFY(act("Ask"));
            QVERIFY(out.value(0).contains("one question at a time"));
            QMessageBox *box = nullptr;
            QTRY_VERIFY(box = w.findChild<QMessageBox *>());
            QCOMPARE(box->textFormat(), Qt::PlainText);
            if (!shots.isEmpty()) {
                QTest::qWait(100);
                box->grab().save(shots + "/plugin-question.png");
            }
            for (QAbstractButton *b : box->buttons()) {
                if (b->text() == "That") {
                    b->click();
                }
            }
            QTRY_COMPARE(out.last(), QString("answer\t2\tThat"));
            QTRY_VERIFY(!w.findChild<QMessageBox *>());
            QVERIFY(act("Ask")); // closed without an answer
            QTRY_VERIFY(box = w.findChild<QMessageBox *>());
            box->reject();
            QTRY_COMPARE(out.last(), QString("answer\t0\t"));

            // a file of the user's
            put(t.path() + "/list.txt", "apple\n");
            QVERIFY(act("Choose"));
            QFileDialog *fd = nullptr;
            QTRY_VERIFY(fd = w.findChild<QFileDialog *>());
            fd->selectFile(t.path() + "/list.txt");
            QMetaObject::invokeMethod(fd, "accept");
            QTRY_COMPARE(out.last(), QString("file\tlist.txt\tapple\n"));

            // the web
            PluginHost::plainHttp = true;
            out.clear();
            QVERIFY(act("Web"));
            PluginHost::plainHttp = false;
            QVERIFY(out.value(0).contains("https://"));
            QTRY_COMPARE(out.last(), QString("web\t404\tgone"));
            QVERIFY2(asked.startsWith("POST /x ") && asked.toLower().contains("x-mine: yes"), asked.constData());
            QVERIFY(act("Web")); // an http:// address is refused
            QVERIFY(out.last().contains("https://"));

            // the device's screen
            out.clear();
            QVERIFY(act("Screen"));
            QVERIFY2(out.value(0).contains("not running") && out.value(1).contains(".png"),
                     qPrintable(out.join('\n')));
            // a plugin's commands never reach this computer's files
            QCOMPARE(out.mid(2), QStringList({"true", "false", "false", "false", "false", "false", "false"}));

            // a project and a file from its templates
            const QVector<Plugins::Offer> quiz = w.plugins()->offers("templates/projects");
            QCOMPARE(quiz.size(), 1);
            QCOMPARE(quiz[0].name, QString("Quiz"));
            Project p;
            QVERIFY2(Project::createFrom(quiz[0].path, t.path(), "myquiz", "My \"Best\" Quiz", &p, &err),
                     qPrintable(err));
            QCOMPARE(p.name, QString("My \"Best\" Quiz"));
            QFile lua(p.path("main.lua"));
            QVERIFY(lua.open(QIODevice::ReadOnly) && lua.readLine() == "-- My Best Quiz (myquiz)\n");
            QVERIFY(!Project::createFrom(quiz[0].path, t.path(), "myquiz", "Again", &p, &err));
            QCOMPARE(w.plugins()->offers("templates/files").value(0).name, QString("level.txt"));
            QTimer::singleShot(200, &w, [&]() { // New Project offers it
                auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(d);
                QVERIFY(d->findChild<QComboBox *>("language")->findText("Quiz (template from Word Count)") >= 0);
                d->reject();
            });
            QVERIFY(act("&New Project..."));

            // its group of controls, in the designer
            put(app + "/forms/main.form", Form().toJson());
            FormDesigner *d = w.openForm("forms/main.form");
            QVERIFY(d);
            auto *palette = d->paletteWidget()->findChild<QListWidget *>();
            QListWidgetItem *row = palette->findItems("Score Row", Qt::MatchExactly).value(0);
            QVERIFY(row);
            for (int y : {40, 100}) {
                emit palette->itemClicked(row);
                d->place(QPoint(10, y));
            }
            const Form &f = d->form();
            QCOMPARE(f.controls.size(), 4);
            QCOMPARE(f.controls[0].r.topLeft(), QPoint(10, 40));
            QCOMPARE(f.controls[2].r.topLeft(), QPoint(10, 100));
            QCOMPARE(f.controls[1].r.left() - f.controls[0].r.left(), 60);
            QStringList names;
            QSet<int> ids;
            for (const FormControl &c : f.controls) {
                names << c.name;
                ids << c.id;
            }
            QCOMPARE(names, QStringList({"SCORE", "PLUS1", "SCORE1", "PLUS2"}));
            QCOMPARE(ids.size(), 4);
            QCOMPARE(d->selection().size(), 2);
            QVERIFY2(f.problems().isEmpty(), qPrintable(f.problems().join('\n')));
            d->undo();
            QCOMPARE(d->form().controls.size(), 2); // one step
            if (!shots.isEmpty()) {
                QTest::qWait(300);
                w.grab().save(shots + "/plugin-group.png");
            }
            QVERIFY(d->save(&err));

            // the helper program
            if (QStandardPaths::findExecutable("python3").isEmpty()) {
                QSKIP("no python3 for the helper");
            }
            out.clear();
            QVERIFY(act("Help"));
            QVERIFY(out.value(0).contains("no helper \"nothing\""));
            QVERIFY(out.value(1).contains("has no ../../x.py"));
            QTRY_VERIFY(out.contains("oops\tnil\tno such thing"));
            QVERIFY2(out.contains("progress\t50") && out.contains("count\t3\tnil"), qPrintable(out.join('\n')));
            QTRY_VERIFY(out.contains("count: counting"));
            QVERIFY(act("Stop It"));
            QTRY_VERIFY(out.contains("E:the helper \"count\" stopped: it ended (3)"));
            QTRY_VERIFY(out.contains("sleep\tnil\tthe helper stopped: it ended (3)"));
            QVERIFY(act("Late"));
            QTRY_VERIFY(out.contains("late\tnil\tthe helper isn't running"));
            QVERIFY(act("Help")); // left running, with a question open: off must stop both
            QVERIFY(act("Ask"));
            QTRY_VERIFY(w.findChild<QMessageBox *>());
            w.plugins()->turnOff("words");
            QTRY_VERIFY(!w.findChild<QMessageBox *>());
            QVERIFY(palette->findItems("Score Row", Qt::MatchExactly).isEmpty());
            w.plugins()->turnOn("words");
            QVERIFY(act("Help")); // and closing Studio must too
        }
        QDir(root + "/plugins").removeRecursively();
        QFile::remove(root + "/plugins.json");
    }

    static QString example(const QString &name)
    {
        return QDir::cleanPath(QFileInfo(__FILE__).path() + "/../plugins/examples/" + name);
    }

    // Tests of a plugin: what fails them, and what the pretend Studio does.
    void pluginTests()
    {
        QTemporaryDir t;
        const QString dir = make(t.path(), "p", script("subject.lua"),
                                 "\"permissions\": [\"project.read\", \"project.write\", \"problems\", "
                                 "\"device\", \"build\", \"net\"], ");
        QString error;
        const auto quiet = [](const QString &) {};
        const auto fails = [&](const QByteArray &lua) {
            put(dir + "/tests/x.lua", lua);
            return runPluginTest(dir, "tests/x.lua", &error, quiet) ? QString("passed") : error;
        };
        QCOMPARE(fails("test.equal({a = {1, 2}}, {a = {1, 2}})"), QString("passed"));
        QCOMPARE(fails("\ntest.equal({1, b = 'x'}, {1, b = 'y'}, 'it')"),
                 QString("tests/x.lua:2: it: got {1, b = \"x\"}, wanted {1, b = \"y\"}"));
        QCOMPARE(fails("test.ok(false)"), QString("tests/x.lua:1: this should be true"));
        QVERIFY(fails("test.start(").startsWith("tests/x.lua:1:"));
        QCOMPARE(fails("test.start()\ntest.command('none')"),
                 QString("tests/x.lua:2: the plugin has no command \"none\""));
        // the plugin's own error, at both places
        const QString both = fails("test.start()\ntest.command('fail')");
        QVERIFY2(both.startsWith("tests/x.lua:2: the plugin failed: main.lua:"), qPrintable(both));
        // a test may expect one, and goes on after it
        QCOMPARE(fails("test.start() test.ok(not pcall(test.command, 'fail')) test.command('write')\n"
                       "test.equal(test.file('a/b.txt'), 'hi')"),
                 QString("passed"));
        QVERIFY(fails("while true do end").contains("stopped"));
        QVERIFY(fails("print(io.open)").contains("io"));
        put(dir + "/tests/x.lua", script("subject-test.lua"));
        QVERIFY2(runPluginTest(dir, "tests/x.lua", &error, quiet), qPrintable(error));
        QCOMPARE(listPluginTests(dir), QStringList("tests/x.lua"));

        // every name offered while typing is there, and every call there is offered
        put(dir + "/tests/x.lua", "local function walk(t, at)\n  for k, v in pairs(t) do\n"
                                  "    if type(v) == 'table' then walk(v, at .. '.' .. k) else print(at .. '.' .. k) end\n"
                                  "  end\nend\nwalk(studio, 'studio') walk(test, 'test')");
        QStringList names;
        QVERIFY(runPluginTest(dir, "tests/x.lua", &error, [&names](const QString &l) { names << l; }));
        names.sort();
        QCOMPARE(names, pluginApiNames());
    }

    void examples()
    {
        const QString python = QStandardPaths::findExecutable("python3");
        int seen = 0;
        for (const Example &e : listExamples()) {
            if (!e.plugin) {
                continue;
            }
            seen++;
            QVERIFY2(!e.about.isEmpty(), qPrintable(e.dir));
            Project p;
            QString error;
            QVERIFY(Project::open(e.dir, &p, &error) && p.plugin);
            for (const PackageIssue &i : checkPackage(p)) {
                QFAIL(qPrintable(i.file + ": " + i.message));
            }
            QVERIFY(!listPluginTests(e.dir).isEmpty());
            for (const QString &test : listPluginTests(e.dir)) {
                if (p.id == "image-converter" && python.isEmpty()) {
                    continue;
                }
                QVERIFY2(runPluginTest(e.dir, test, &error, [](const QString &) {}),
                         qPrintable(p.id + " " + test + ": " + error));
            }
        }
        QCOMPARE(seen, 5);
        // both AI examples speak the same way to a service
        QFile a(example("ai-service/chat.lua")), b(example("ai-local/chat.lua"));
        QVERIFY(a.open(QIODevice::ReadOnly) && b.open(QIODevice::ReadOnly));
        QCOMPARE(a.readAll(), b.readAll());
    }

    // The package check of a plugin, and making one.
    void project()
    {
        QTemporaryDir t;
        Project p;
        QString error;
        QVERIFY(!Project::createPlugin(t.path(), "9lives", "Nine", &p, &error));
        QVERIFY2(Project::createPlugin(t.path(), "lines", "Line \"Count\"", &p, &error), qPrintable(error));
        QVERIFY(p.plugin);
        QCOMPARE(p.dir, QFileInfo(t.path() + "/lines").canonicalFilePath());
        QCOMPARE(p.name, QString("Line Count"));
        QVERIFY(checkPackage(p).isEmpty());
        QVERIFY2(runPluginTest(p.dir, "tests/hello.lua", &error, [](const QString &) {}), qPrintable(error));
        QVERIFY(!Project::createPlugin(t.path(), "lines", "Again", &p, &error)); // never over another
        QVERIFY(QFile::exists(t.path() + "/lines/main.lua"));

        put(p.dir + "/plugin.json", "{\"id\": \"lines\", \"studio_api\": 1, \"permissions\": [\"device\"], "
                                    "\"helpers\": {\"go\": {\"script\": \"go.py\", \"interpreter\": \"python3\"}}}");
        put(p.dir + "/main.lua", "studio.on('saved', print)\nstudio.device.tap(1, 1)\nstudio.http('x', {}, print)");
        QStringList said;
        for (const PackageIssue &i : checkPackage(p)) {
            said << i.file + ": " + i.message;
        }
        QCOMPARE(said.size(), 3);
        QVERIFY(said[0].contains("\"project.read\"") && said[1].contains("\"net\"") && said[2].contains("go.py"));
    }

    // Run, Stop, loading again on a change, errors at their line, agreeing, and an app opened
    // meanwhile.
    void making()
    {
        const QString root = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        const QString shots = qEnvironmentVariable("STUDIO_SHOT_DIR");
        QDir(root).removeRecursively();
        QTemporaryDir t;
        Project p, app;
        QString error;
        QVERIFY(Project::createPlugin(t.path(), "greeter", "Greeter", &p, &error));
        QVERIFY(Project::create(t.path(), "myapp", "My App", &app, &error));
        put(p.dir + "/lib.lua", "return 1");
        {
            MainWindow w;
            w.setStudioProgram(STUDIO_BIN);
            w.resize(1300, 800);
            w.show();
            QVERIFY(w.openProject(p.dir));
            QStringList out;
            connect(w.plugins(), &Plugins::log, this,
                    [&out](const QString &, int l, const QString &s) { out << (l >= 3 ? "E:" + s : s); });
            const auto action = [&w](const QString &text) {
                for (QAction *a : w.findChildren<QAction *>()) {
                    if (QString(a->text()).remove('&') == text && a->isVisible()) {
                        return a;
                    }
                }
                return static_cast<QAction *>(nullptr);
            };
            QVERIFY(!action("App Details")->isEnabled());
            QVERIFY(!action("Stop")->isEnabled());
            QVERIFY(w.run()); // it asks for nothing, so there is no question
            QVERIFY(w.plugins()->isRunning("greeter"));
            QVERIFY(!w.plugins()->toApprove(*w.plugins()->find("greeter")).size());
            QVERIFY(action("Stop")->isEnabled());
            QVERIFY(action("Say Hello"));
            QSignalSpy told(w.plugins(), &Plugins::notify);
            action("Say Hello")->trigger();
            QCOMPARE(told.size(), 1);
            QVERIFY(told[0][1].toString().contains("in Greeter"));
            if (!shots.isEmpty()) {
                QTest::qWait(300);
                w.grab().save(shots + "/plugin-making.png");
            }

            // a change loads it again; one to its tests doesn't
            put(p.dir + "/lib.lua", "print('lib again') return 2");
            put(p.dir + "/main.lua", "require('lib')\nprint('again')");
            QTRY_VERIFY(out.contains("again") && out.contains("lib again"));
            out.clear();
            put(p.dir + "/tests/hello.lua", "test.start()");
            QTest::qWait(1200);
            QCOMPARE(out, QStringList());
            // an error is in Problems at its line, once, and the next good version runs
            put(p.dir + "/main.lua", "print('so far')\nlocal x = nil\nx.y = 1");
            QTRY_VERIFY(!w.plugins()->isRunning("greeter"));
            QTest::qWait(800);
            QCOMPARE(out.size(), 2);
            QVERIFY2(out[1].startsWith("E:main.lua:3:"), qPrintable(out[1]));
            auto *problems = w.findChild<QDockWidget *>("problems")->findChild<QTreeWidget *>();
            if (!problems) {
                problems = qobject_cast<QTreeWidget *>(w.findChild<QDockWidget *>("problems")->widget());
            }
            QVERIFY(problems);
            QTRY_COMPARE(problems->topLevelItem(0)->text(1), QString("main.lua:3"));
            QVERIFY(w.plugins()->isOn("greeter"));
            put(p.dir + "/main.lua", "print('fine')\nstudio.command{id = 'a', title = 'Fine', run = print}");
            QTRY_VERIFY(w.plugins()->isRunning("greeter"));
            QTRY_COMPARE(problems->topLevelItem(0)->text(0), QString("No problems found."));

            // it asks for more: it waits until Run agrees
            put(p.dir + "/plugin.json", "{\"id\": \"greeter\", \"name\": \"Greeter\", \"version\": \"0.2\", "
                                        "\"studio_api\": 1, \"permissions\": [\"project.read\"]}");
            QTRY_VERIFY(!w.plugins()->isRunning("greeter"));
            const auto answer = [&w](const QString &button) {
                QTimer::singleShot(200, &w, [button]() {
                    auto *q = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
                    QVERIFY(q);
                    for (QAbstractButton *b : q->buttons()) {
                        if (QString(b->text()).remove('&') == button) {
                            b->click();
                            return;
                        }
                    }
                    q->reject();
                    QFAIL("no such button");
                });
            };
            answer("Cancel");
            QVERIFY(!w.run());
            QVERIFY(!w.plugins()->isRunning("greeter"));
            answer("Run");
            QVERIFY(w.run());
            QVERIFY(w.plugins()->isRunning("greeter"));
            QVERIFY(w.run()); // agreed to already

            // its tests, in a process of their own
            QSignalSpy done(&w, &MainWindow::pluginTestsDone);
            put(p.dir + "/tests/hello.lua", "test.start()\ntest.equal(1, 2)");
            action("Run Tests")->trigger();
            QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 20000);
            QCOMPARE(done[0][0].toInt(), 1);
            QVERIFY2(done[0][1].toString().contains("tests/hello.lua:2: got 1, wanted 2"),
                     qPrintable(done[0][1].toString()));

            // an app is opened: it goes on, and knows the app; Run is the app's again
            QVERIFY(w.openProject(app.dir));
            QVERIFY(w.plugins()->isRunning("greeter"));
            QVERIFY(action("App Details")->isEnabled());
            QVERIFY(!action("Restart"));
            put(p.dir + "/main.lua", "print(studio.project.info().name)\n"
                                     "studio.command{id = 'a', title = 'Fine', run = print}");
            out.clear();
            QTRY_VERIFY(out.contains("My App"));
            QVERIFY(action("Stop This Plugin"));
            action("Stop This Plugin")->trigger();
            QTRY_VERIFY(!w.plugins()->isRunning("greeter"));
            QVERIFY(!w.plugins()->find("greeter"));
            QVERIFY(!action("Fine"));

            // in place of the installed one, which comes back; removing never touches the project
            QVERIFY(w.plugins()->install(p.dir).isEmpty());
            w.plugins()->turnOn("greeter");
            QCOMPARE(w.plugins()->host("greeter")->info().trial, false);
            w.plugins()->tryOut(p.dir, {"project.read"});
            QCOMPARE(w.plugins()->host("greeter")->info().dir, p.dir);
            QVERIFY(w.plugins()->remove("greeter").isEmpty());
            QVERIFY(QFile::exists(p.dir + "/main.lua"));
            QVERIFY(w.plugins()->isRunning("greeter"));
            QCOMPARE(w.plugins()->host("greeter")->info().dir, root + "/plugins/greeter");
            w.plugins()->tryOut(p.dir, {"project.read"});
        }
        {
            Plugins again; // the one being made doesn't start with Studio
            again.refresh();
            QVERIFY(again.isOn("greeter"));
            QVERIFY(again.trialDir().isEmpty());
            QVERIFY(!again.find("greeter")->trial);
            QCOMPARE(again.triedWith(p.dir), QStringList("project.read"));
        }
        QDir(root + "/plugins").removeRecursively();
        QFile::remove(root + "/plugins.json");
    }

    void packing()
    {
        QTemporaryDir t;
        QString error;
        const QString src = make(t.path(), "src", "-- x", "\"helpers\": {\"h\": {\"linux-x86_64\": \"bin/h\", "
                                                          "\"script\": \"h.py\", \"interpreter\": \"python3\"}}, ");
        put(src + "/bin/h", QByteArray(5000, 'h'));
        put(src + "/h.py", "print()");
        put(src + "/tests/a.lua", "");
        put(src + "/.git/config", "");
        put(src + "/__pycache__/h.pyc", "");
        QCOMPARE(pluginFiles(src), QStringList({"bin/h", "h.py", "main.lua", "plugin.json"}));
        const QByteArray zip = packPlugin(src, &error);
        QVERIFY2(!zip.isEmpty(), qPrintable(error));
        const QString to = t.path() + "/to";
        QVERIFY(QDir().mkpath(to));
        QVERIFY2(unpackPlugin(zip, to, &error), qPrintable(error));
        QCOMPARE(pluginFiles(to), pluginFiles(src));
        QFile h(to + "/bin/h");
        QVERIFY(h.open(QIODevice::ReadOnly));
        QCOMPARE(h.readAll(), QByteArray(5000, 'h'));
#ifndef Q_OS_WIN
        QVERIFY(QFileInfo(to + "/bin/h").isExecutable());
        QVERIFY(!QFileInfo(to + "/h.py").isExecutable());
#endif
        // names that lead out, damage, and cut-off files are refused
        int k = 0;
        const auto refuses = [&](QByteArray z) {
            const QString dir = t.path() + QString("/bad%1").arg(k++);
            return QDir().mkpath(dir) && !unpackPlugin(z, dir, &error);
        };
        QVERIFY(refuses(QByteArray(zip).replace("words/h.py", "words/../p")));
        QVERIFY(error.contains("not allowed"));
        QVERIFY(refuses(QByteArray(zip).replace("words/h.py", "/etc/h.txt")));
        QVERIFY(refuses(QByteArray(zip).replace("print()", "PRINT()")));
        for (int n = 0; n < zip.size(); n += 7) {
            QVERIFY(refuses(zip.left(n)));
        }
        for (int n = 0; n < zip.size(); n += 3) { // no crash, whatever it says
            QByteArray z = zip;
            z[n] = char(z[n] ^ 0x55);
            refuses(z);
        }
    }

    void store()
    {
        QTemporaryDir t;
        ShopServer web;
        const QString shots = qEnvironmentVariable("STUDIO_SHOT_DIR");
        Plugins ps(t.path());
        ps.refresh();
        QStringList out;
        connect(&ps, &Plugins::log, this, [&out](const QString &, int, const QString &s) { out << s; });
        QStringList asked; // each question, and "yes" to it
        QTimer answers;
        connect(&answers, &QTimer::timeout, this, [&]() {
            if (auto *q = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                asked << q->text();
                for (QAbstractButton *b : q->buttons()) {
                    if (q->buttonRole(b) == QMessageBox::AcceptRole || q->buttonRole(b) == QMessageBox::YesRole ||
                        q->buttons().size() == 1) {
                        b->click();
                        return;
                    }
                }
            }
        });
        answers.start(50);

        PluginsDialog d(&ps);
        d.show();
        auto *store = d.findChild<PluginStore *>();
        auto *browse = d.findChild<PluginBrowse *>();
        auto *offers = d.findChild<QListWidget *>("offers");
        auto *versions = d.findChild<QComboBox *>("versions");
        auto *install = d.findChild<QPushButton *>("install");
        auto *status = d.findChild<QLabel *>("status");
        auto *page = d.findChild<QTextBrowser *>("page");
        d.findChild<QTabWidget *>()->setCurrentWidget(browse);

        // a store is added after its fingerprint is shown
        browse->addShop(web.url().chopped(1)); // without the final '/'
        QTRY_COMPARE(store->shops().size(), 1);
        QVERIFY(asked.value(0).contains(PluginStore::fingerprint(store->shops()[0].key)));
        QTRY_COMPARE(offers->count(), 2);
        QCOMPARE(store->shops()[0].name, QString("Plugin Test Store"));
        offers->setCurrentRow(1);
        QCOMPARE(offers->currentItem()->text(), QString("Word Marks\nRobin"));
        QTRY_COMPARE(versions->count(), 2);
        QVERIFY(page->toPlainText().contains("can't hold them back"));
        QVERIFY(page->toPlainText().contains("Says its version when it starts."));
        QTRY_VERIFY(!offers->item(1)->icon().isNull());
        if (!shots.isEmpty()) {
            d.grab().save(shots + "/plugin-browse.png");
        }

        // an earlier version asks for nothing; the update asks for more, and waits for a yes
        asked.clear();
        versions->setCurrentIndex(1);
        install->click();
        QTRY_VERIFY(ps.isRunning("marks"));
        QCOMPARE(ps.find("marks")->version, QString("1.0.0"));
        QCOMPARE(ps.origin("marks"), web.url());
        QVERIFY(out.contains("marks 1.0.0"));
        QCOMPARE(asked.size(), 1);
        QVERIFY(store->updateFor("marks"));
        QCOMPARE(offers->item(1)->text(), QString("Word Marks\nupdate to 1.1.0"));
        QCOMPARE(d.findChild<QListWidget *>("plugins")->item(0)->text(), QString("Word Marks\nupdate to 1.1.0"));
        QVERIFY(d.findChild<QLabel *>("details")->text().contains("From Plugin Test Store"));
        if (!shots.isEmpty()) {
            d.findChild<QTabWidget *>()->setCurrentIndex(0);
            d.grab().save(shots + "/plugin-installed.png");
        }
        asked.clear();
        d.findChild<QPushButton *>("updateall")->click();
        QTRY_COMPARE(ps.find("marks")->version, QString("1.1.0"));
        QTRY_VERIFY(ps.isRunning("marks"));
        QCOMPARE(asked.size(), 1);
        QVERIFY(asked[0].contains("Start its own programs"));
#ifndef Q_OS_WIN
        QVERIFY(QFileInfo(ps.folder() + "/marks/helpers/run").isExecutable());
#endif
        QVERIFY(!store->updateFor("marks"));
        QTRY_COMPARE(status->text(), QString("1 plugin updated."));

        // a spoiled package is not installed
        web.change = [](const QString &path, QByteArray &body) {
            if (path.startsWith("/pkg/")) {
                body[40] = char(body[40] ^ 1);
            }
        };
        offers->setCurrentRow(0);
        install->click();
        QTRY_VERIFY(status->text().contains("not the package"));
        QVERIFY(!ps.find("tabs"));
        // a list its key didn't sign is refused and the last one kept
        web.change = [](const QString &path, QByteArray &body) {
            if (path == "/index.json") {
                body.replace("Tab Counter", "Bad Counter");
            }
        };
        store->refresh();
        QTRY_VERIFY(status->text().contains("not signed with its key"));
        QCOMPARE(offers->item(0)->text().section('\n', 0, 0), QString("Tab Counter"));
        // the same address with another key: said so
        web.change = [](const QString &path, QByteArray &body) {
            if (path == "/key.pub") {
                body = QByteArray(64, '1') + '\n';
            }
        };
        asked.clear();
        browse->addShop(web.url());
        QTRY_COMPARE(asked.size(), 1);
        QVERIFY(asked[0].contains("not the one you trusted before"));
        web.change = nullptr;
        QTRY_VERIFY(!store->refreshing());

        // the same from a folder: no longer the store's, so it gets no updates
        const QString mine = make(t.path(), "mine", "print('mine')", "", "marks");
        QVERIFY(PluginsDialog::installFolder(&ps, mine, &d));
        QCOMPARE(ps.origin("marks"), QString());
        QVERIFY(!store->updateFor("marks"));
        // and all of it is remembered
        PluginStore again(t.path(), &ps);
        QCOMPARE(again.shops().size(), 1);
        again.removeShop(web.url());
        QVERIFY(again.offers().isEmpty());
    }

    // Publishing a plugin with the real server (ALMANAC_STORE_URL, ALMANAC_STORE_TOKEN).
    void publishing()
    {
        QTemporaryDir t;
        Project p;
        QString error;
        QVERIFY(Project::createPlugin(t.path(), "greeter-plugin", "Greeter", &p, &error));
        QFile m(p.dir + "/plugin.json");
        QVERIFY(m.open(QIODevice::ReadOnly));
        put(p.dir + "/plugin.json", m.readAll().replace("\"description\": \"\"", "\"description\": \"Says hello.\""));
        PublishDialog d(p, "0.1");
        QVERIFY(d.notes().isEmpty());
        const QString shots = qEnvironmentVariable("STUDIO_SHOT_DIR");
        if (!shots.isEmpty()) {
            d.show();
            QTest::qWait(200);
            d.grab().save(shots + "/plugin-publish.png");
        }
        const QString url = qEnvironmentVariable("ALMANAC_STORE_URL"), token = qEnvironmentVariable("ALMANAC_STORE_TOKEN");
        if (url.isEmpty() || token.isEmpty()) {
            QSKIP("no ALMANAC_STORE_URL / ALMANAC_STORE_TOKEN");
        }
        const QByteArray zip = packPlugin(p.dir, &error);
        const QString file = t.path() + "/greeter.zip";
        put(file, zip);
        StoreClient c;
        QSignalSpy spy(&c, &StoreClient::published);
        c.publish(url, token, file, p.id, "", "First.");
        QVERIFY(spy.wait(10000));
        QVERIFY2(spy[0][0].toBool(), qPrintable(spy[0][3].toString()));
        // and back, as anyone gets it
        Plugins ps(t.path() + "/root");
        PluginStore store(ps.root(), &ps);
        QSignalSpy key(&store, &PluginStore::keyFetched), list(&store, &PluginStore::refreshed), got(&store, &PluginStore::downloaded);
        store.fetchKey(url);
        QVERIFY(key.wait(10000));
        store.addShop({"live", url, key[0][1].toByteArray()});
        store.refresh();
        QVERIFY(list.wait(10000));
        for (const PluginOffer &o : store.offers()) {
            if (o.id == "greeter-plugin") {
                store.download(o, o.newest);
            }
        }
        QVERIFY(got.wait(10000));
        QCOMPARE(got[0][2].toString(), QString());
        QVERIFY(ps.install(got[0][1].toString(), nullptr, url).isEmpty());
        QVERIFY(ps.find("greeter-plugin"));
    }
};

QTEST_MAIN(TestPlugins)
#include "test_plugins.moc"
