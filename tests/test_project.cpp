// test_project.cpp — projects (template, ids, install), Lua syntax checks with the
// device's Lua, and finding the file and line in error messages.
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include "luacheck.h"
#include "form.h"
#include "formcode.h"
#include "project.h"
#include "projectmap.h"

class TestProject : public QObject
{
    Q_OBJECT
  private slots:
    void ids()
    {
        QVERIFY(Project::validId("tally"));
        QVERIFY(Project::validId("my-app_2"));
        QVERIFY(Project::validId(QString(24, 'a')));
        QVERIFY(!Project::validId(QString(25, 'a')));
        QVERIFY(!Project::validId(""));
        QVERIFY(!Project::validId("Tally"));
        QVERIFY(!Project::validId("my app"));
    }

    void createAndOpen()
    {
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY2(Project::create(tmp.path(), "counter", "My Counter", &p, &err), qPrintable(err));
        QCOMPARE(p.id, QString("counter"));
        QCOMPARE(p.name, QString("My Counter"));
        QVERIFY(QFile::exists(p.path("main.lua")));
        QVERIFY(QFile::exists(p.path("icon.pbm")));
        QFile m(p.path("manifest.json"));
        QVERIFY(m.open(QIODevice::ReadOnly));
        QJsonObject o = QJsonDocument::fromJson(m.readAll()).object();
        QCOMPARE(o.value("api").toInt(), 1);
        QCOMPARE(o.value("name").toString(), QString("My Counter"));
        QCOMPARE(p.luaFiles(), QStringList{"main.lua"});

        // The template compiles with the device's Lua.
        QFile lua(p.path("main.lua"));
        QVERIFY(lua.open(QIODevice::ReadOnly));
        QCOMPARE(luaSyntaxError(lua.readAll(), "counter/main.lua"), QString());

        // Not twice, and not with a bad id.
        QVERIFY(!Project::create(tmp.path(), "counter", "Again", &p, &err));
        QVERIFY(!Project::create(tmp.path(), "Bad Id", "x", &p, &err));
        // Folders that aren't packages.
        QVERIFY(!Project::open(tmp.path(), &p, &err));
        QDir(tmp.path()).mkdir("empty.pda");
        QVERIFY(!Project::open(tmp.path() + "/empty.pda", &p, &err));
    }

    void install()
    {
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY(Project::create(tmp.path(), "inst", "", &p, &err));
        QDir(p.dir).mkpath("lib");
        QFile f(p.path("lib/util.lua"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("return {}\n");
        f.close();
        QFile hidden(p.path(".editor-state"));
        QVERIFY(hidden.open(QIODevice::WriteOnly));
        hidden.close();

        QString card = tmp.path() + "/card";
        QDir(card).mkpath("PDA/appdata/inst");
        QFile data(card + "/PDA/appdata/inst/save.txt");
        QVERIFY(data.open(QIODevice::WriteOnly));
        data.write("kept");
        data.close();
        QVERIFY2(p.installTo(card, &err), qPrintable(err));
        QString at = card + "/PDA/apps/inst.pda";
        QVERIFY(QFile::exists(at + "/main.lua"));
        QVERIFY(QFile::exists(at + "/lib/util.lua"));
        QVERIFY(!QFile::exists(at + "/.editor-state"));
        QCOMPARE(p.luaFiles(), (QStringList{"main.lua", "lib/util.lua"}));

        // Installing again replaces the copy (a file gone from the project goes) and
        // keeps the app's data.
        QFile::remove(p.path("lib/util.lua"));
        QVERIFY(p.installTo(card, &err));
        QVERIFY(!QFile::exists(at + "/lib/util.lua"));
        QVERIFY(QFile::exists(card + "/PDA/appdata/inst/save.txt"));
    }

    void syntax()
    {
        QString err = luaSyntaxError("local x = \nfunction app.start()\n", "demo/main.lua");
        QVERIFY(!err.isEmpty());
        SourceLocation loc = findLocation(err, "demo");
        QCOMPARE(loc.file, QString("main.lua"));
        QVERIFY(loc.line >= 2);
        QVERIFY(!loc.message.isEmpty());
        QCOMPARE(luaSyntaxError("\xEF\xBB\xBFreturn 1\n", "demo/main.lua"), QString()); // BOM
        QVERIFY(!luaSyntaxError("\x1bLua", "demo/main.lua").isEmpty()); // no binary chunks
    }

    void locations()
    {
        SourceLocation a = findLocation(
            "tally stopped: tally/main.lua:42: attempt to add a nil value (global 'cuont')\n"
            "stack traceback:\n\t[C]: in ?",
            "tally");
        QCOMPARE(a.file, QString("main.lua"));
        QCOMPARE(a.line, 42);
        QCOMPARE(a.message, QString("attempt to add a nil value (global 'cuont')"));
        SourceLocation b = findLocation("x stopped: x/lib/util.lua:7: boom", "x");
        QCOMPARE(b.file, QString("lib/util.lua"));
        QCOMPARE(b.line, 7);
        QCOMPARE(findLocation("other/main.lua:3: not this app's", "tally").line, 0);
        QCOMPARE(findLocation("tally stopped: not responding", "tally").line, 0);
    }

    // The Map dock's reading of a project: screens and handlers, functions, calls, files.
    void projectMap()
    {
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY2(Project::create(tmp.path(), "scores", "Scores", &p, &err), qPrintable(err));
        Form form;
        form.title = "Scores";
        FormControl add = form.make("button", QPoint(10, 10));
        add.name = "ADD";
        FormControl clear = form.make("button", QPoint(10, 50));
        clear.name = "CLEAR";
        form.controls << add << clear;
        QVERIFY2(saveForm(p, "main", form, &err), qPrintable(err));
        QFile f(p.path("main.lua"));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write("local app = {}\n"
                "-- pda.fetch in a comment is not a call\n"
                "local function total(t) return #t end\n"
                "function app.start()\n"
                "  pda.write('scores.txt', '0')\n"
                "end\n"
                "app.add_tapped = function()\n"
                "  pda.fetch('https://example.test/', function() end)\n"
                "  pda.log(pda.read(\"scores.txt\"))\n"
                "  pda.log('again')\n"
                "end\n"
                "return app\n");
        f.close();
        QVERIFY(Project::open(p.dir, &p, &err));
        const QList<MapNode> map = ProjectMap::build(p);
        QCOMPARE(map.size(), 4);
        auto texts = [](const MapNode &n) {
            QStringList out;
            for (const MapNode &c : n.children) {
                out << c.text;
            }
            return out;
        };
        // Screens: each control and its handler; the written one points at its line
        const MapNode &screens = map[0];
        QCOMPARE(screens.children.size(), 1);
        QCOMPARE(screens.children[0].text, QString("main — Scores"));
        const QStringList controls = texts(screens.children[0]);
        QVERIFY2(controls.contains("button ADD  →  app.add_tapped"), qPrintable(controls.join('|')));
        const MapNode &addNode = screens.children[0].children[controls.indexOf("button ADD  →  app.add_tapped")];
        QCOMPARE(addNode.rel, QString("main.lua"));
        QCOMPARE(addNode.line, 7);
        const MapNode &clearNode = screens.children[0].children[controls.indexOf("button CLEAR  →  app.clear_tapped")];
        QVERIFY(clearNode.tip.contains("isn't written yet"));
        // Code: functions, forms' own Lua left out
        QCOMPARE(map[1].children.size(), 1);
        QCOMPARE(map[1].children[0].rel, QString("main.lua"));
        QCOMPARE(texts(map[1].children[0]), (QStringList{"total", "app.start", "app.add_tapped"}));
        // Device calls: counted, the comment ignored, the permission missing flagged
        const QStringList calls = texts(map[2]);
        QVERIFY2(calls.contains("pda.log  ×2"), qPrintable(calls.join('|')));
        QVERIFY(calls.contains("pda.fetch  [net]"));
        const MapNode &fetch = map[2].children[calls.indexOf("pda.fetch  [net]")];
        QVERIFY(fetch.warn);
        QCOMPARE(fetch.line, 8);
        // Files: by name, where first used
        QCOMPARE(texts(map[3]), QStringList{"scores.txt"});
        QCOMPARE(map[3].children[0].line, 5);
        // with "net": true the warning goes
        QFile mf(p.path("manifest.json"));
        QVERIFY(mf.open(QIODevice::ReadOnly));
        QJsonObject m = QJsonDocument::fromJson(mf.readAll()).object();
        mf.close();
        m["net"] = true;
        QVERIFY(mf.open(QIODevice::WriteOnly | QIODevice::Truncate));
        mf.write(QJsonDocument(m).toJson());
        mf.close();
        const QList<MapNode> again = ProjectMap::build(p);
        QVERIFY(!again[2].children[texts(again[2]).indexOf("pda.fetch  [net]")].warn);
        // the names the permissions go by
        QCOMPARE(ProjectMap::permissionFor("pda_http_request"), QString("net"));
        QCOMPARE(ProjectMap::permissionFor("pda::ble::scan"), QString("bluetooth"));
        QCOMPARE(ProjectMap::permissionFor("pda.records"), QString("records"));
        QCOMPARE(ProjectMap::permissionFor("pda.mic_open"), QString("mic"));
        QCOMPARE(ProjectMap::permissionFor("pda.log"), QString());
    }

    // C: functions by their lines, pda_* calls, handlers as on_<name>.
    void projectMapC()
    {
        QTemporaryDir tmp;
        QDir().mkpath(tmp.path() + "/cmap.pda/src");
        QFile m(tmp.path() + "/cmap.pda/manifest.json");
        QVERIFY(m.open(QIODevice::WriteOnly));
        m.write(R"({"name": "C Map", "version": "1.0", "native": "app.bin"})");
        m.close();
        QFile cm(tmp.path() + "/cmap.pda/CMakeLists.txt");
        QVERIFY(cm.open(QIODevice::WriteOnly));
        cm.write("pda_native_app(cmap src/main.c)\n");
        cm.close();
        QFile c(tmp.path() + "/cmap.pda/src/main.c");
        QVERIFY(c.open(QIODevice::WriteOnly));
        c.write("#include \"pda.h\"\n"
                "/* pda_mic_open() in a comment\n"
                "   over lines */\n"
                "static int count;\n"
                "static void bump(void)\n"
                "{\n"
                "    if (count < 3) {\n"
                "        pda_file_write(\"n.txt\", \"1\", 1);\n"
                "    }\n"
                "}\n"
                "int pda_app_main(pda_app_t *app)\n"
                "{\n"
                "    pda_ble_scan(5);\n"
                "    return 0;\n"
                "}\n");
        c.close();
        Project p;
        QString err;
        QVERIFY2(Project::open(tmp.path() + "/cmap.pda", &p, &err), qPrintable(err));
        QCOMPARE(p.lang, Project::Lang::C);
        const QList<MapNode> map = ProjectMap::build(p);
        QStringList fns, calls;
        for (const MapNode &n : map[1].children.value(0).children) {
            fns << n.text;
        }
        for (const MapNode &n : map[2].children) {
            calls << n.text;
        }
        QCOMPARE(fns, (QStringList{"bump", "pda_app_main"}));
        QCOMPARE(calls, (QStringList{"pda_ble_scan  [bluetooth]", "pda_file_write"}));
        QCOMPARE(map[3].children.value(0).text, QString("n.txt"));
    }
};

QTEST_GUILESS_MAIN(TestProject)
#include "test_project.moc"
