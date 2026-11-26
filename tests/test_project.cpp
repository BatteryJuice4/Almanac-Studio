// test_project.cpp — projects (template, ids, install), Lua syntax checks with the
// device's Lua, and finding the file and line in error messages.
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include "luacheck.h"
#include "project.h"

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
};

QTEST_GUILESS_MAIN(TestProject)
#include "test_project.moc"
