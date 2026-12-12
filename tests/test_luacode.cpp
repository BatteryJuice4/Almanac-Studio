// test_luacode.cpp — luacode.h: laying Lua out, and finding and renaming names.
#include <QDirIterator>
#include <QFile>
#include <QTest>

#include "luacheck.h"
#include "luacode.h"

class TestLuaCode : public QObject
{
    Q_OBJECT

  private slots:
    void format_data()
    {
        QTest::addColumn<QString>("in");
        QTest::addColumn<QString>("out");
        QTest::newRow("blocks")
            << "local function f(a,b)\nif a then\nreturn b\nelseif b then\n  return a\n"
               "      else\nfor i=1,3 do print(i) end\nend\nend\n"
            << "local function f(a, b)\n  if a then\n    return b\n  elseif b then\n"
               "    return a\n  else\n    for i = 1, 3 do print(i) end\n  end\nend\n";
        QTest::newRow("spaces")
            << "x=1\ny  =  x==2   and {1,2}or( -x )\nz=x..'a' -- note   \nf( 1,-2 )\nt[ 1 ]=#t"
            << "x = 1\ny  =  x == 2   and {1, 2} or (-x)\nz = x .. 'a' -- note\nf(1, -2)\n"
               "t[1] = #t\n";
        QTest::newRow("sums") << "a = b*2 + c -1\nb = a+ 1\n"
                              << "a = b*2 + c - 1\nb = a + 1\n";
        QTest::newRow("blank lines") << "\n\na = 1\n\n\n\nb = 2\n\n"
                                     << "a = 1\n\nb = 2\n";
        QTest::newRow("table") << "t = {\na = 1,\n    b = {\n    2 },\n}\n"
                               << "t = {\n  a = 1,\n  b = {\n    2 },\n}\n";
        QTest::newRow("callback") << "run(function()\nprint(1)\nend)\nrun(1, {\nx = 1\n})\n"
                                  << "run(function()\n  print(1)\nend)\nrun(1, {\n  x = 1\n})\n";
        QTest::newRow("lined up") << "if x then\ncall(one,\n     two)\nend\n"
                                  << "if x then\n  call(one,\n       two)\nend\n";
        QTest::newRow("not lined up") << "if x then\ncall(one,\ntwo)\nend\n"
                                      << "if x then\n  call(one,\n       two)\nend\n";
        QTest::newRow("goes on") << "local s = 'a' ..\n    'b'\nlocal t = a\nor b\n"
                                 << "local s = 'a' ..\n    'b'\nlocal t = a\n  or b\n";
        QTest::newRow("strings")
            << "s = [[\n  a  =1\n\t]]\nif s then\n--[[ x\n y ]]\nt = 'a  ,b'\nend\n"
            << "s = [[\n  a  =1\n\t]]\nif s then\n  --[[ x\n y ]]\n  t = 'a  ,b'\nend\n";
        QTest::newRow("four")
            << "if a then\n    b = 1\n    if c then\n        d = 1\n  end\nend\n"
            << "if a then\n    b = 1\n    if c then\n        d = 1\n    end\nend\n";
        QTest::newRow("tabs") << "if a then\n\tb = 1\n\tif c then\n\td = 1\n\tend\nend\n"
                              << "if a then\n\tb = 1\n\tif c then\n\t\td = 1\n\tend\nend\n";
        QTest::newRow("const") << "local n <const> = 5\nlocal a = n<6\n"
                               << "local n <const> = 5\nlocal a = n < 6\n";
        QTest::newRow("repeat")
            << "repeat\nlocal a = f()\nuntil a\nwhile a\nand b do\nc()\nend\n"
            << "repeat\n  local a = f()\nuntil a\nwhile a\n  and b do\n  c()\nend\n";
        QTest::newRow("empty") << "" << "";
        QTest::newRow("windows") << "if a then\r\nb = 1\r\nend\r\n" << "if a then\n  b = 1\nend\n";
    }
    void format()
    {
        QFETCH(QString, in);
        QFETCH(QString, out);
        QString err;
        QCOMPARE(formatLua(in, &err), out);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(formatLua(out, &err), out); // and it stays so
    }
    void formatBroken()
    {
        QString err;
        QVERIFY(formatLua("if a then\n", &err).isEmpty());
        QVERIFY2(err.contains("end"), qPrintable(err));
    }

    // Every SDK example: the same program after, and laid out once is enough.
    void examples()
    {
        int n = 0;
        // STUDIO_LUA_DIR: other apps, to try it on
        QDirIterator it(qEnvironmentVariable("STUDIO_LUA_DIR", ALMANAC_OS_DIR "/sdk/examples"),
                        {"*.lua"}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            QFile f(it.next());
            QVERIFY(f.open(QIODevice::ReadOnly));
            QString src = QString::fromUtf8(f.readAll()), err;
            if (!luaSyntaxError(src.toUtf8(), "x").isEmpty()) {
                continue; // one is broken on purpose
            }
            n++;
            QString out = formatLua(src, &err);
            QVERIFY2(err.isEmpty(), qPrintable(f.fileName() + ": " + err));
            QVERIFY(luaSyntaxError(out.toUtf8(), "x").isEmpty());
            QCOMPARE(formatLua(out, &err), out);
            if (qEnvironmentVariableIsSet("STUDIO_FORMAT_DIR")) { // to look at what changed
                QString rel = f.fileName().section('/', -2).replace('/', '_');
                QFile a(qEnvironmentVariable("STUDIO_FORMAT_DIR") + "/a/" + rel),
                    b(qEnvironmentVariable("STUDIO_FORMAT_DIR") + "/b/" + rel);
                QVERIFY(a.open(QIODevice::WriteOnly) && b.open(QIODevice::WriteOnly));
                a.write(src.toUtf8());
                b.write(out.toUtf8());
            }
            // every name found is where it says
            LuaSymbol sym;
            QStringList skipped;
            for (const LuaToken &t : luaTokens(src)) {
                if (t.type != LuaToken::Name) {
                    continue;
                }
                err.clear();
                const QList<CodePlace> all =
                    luaPlaces({{"x", src}}, 0, t.pos, &sym, &skipped, &err);
                QVERIFY2(!all.isEmpty() || !err.isEmpty(),
                         qPrintable(f.fileName() + ": " + t.text));
                QVERIFY2(!err.startsWith("Put the cursor"),
                         qPrintable(f.fileName() + ": " + t.text));
                for (const CodePlace &p : all) {
                    QCOMPARE(p.lineText.mid(p.col, p.length), t.text);
                }
                if (t.pos > 1200) {
                    break; // enough of each file
                }
            }
        }
        QVERIFY(n > 5);
    }

    static QList<CodePlace> find(const QList<LuaFile> &files, const QString &what, LuaSymbol *sym,
                                 QString *err)
    {
        QStringList skipped;
        return luaPlaces(files, 0, files[0].text.indexOf(what), sym, &skipped, err);
    }
    static QString lines(const QList<CodePlace> &l)
    {
        QStringList out;
        for (const CodePlace &p : l) {
            out << p.rel + ":" + QString::number(p.line) + (p.sure ? "" : "?");
        }
        return out.join(' ');
    }

    void locals()
    {
        const QString src = "local n = 1\n"                     // 1
                            "local function f(n)\n"             // 2
                            "  return n + 1\n"                  // 3
                            "end\n"                             // 4
                            "local n = n + 1\n"                 // 5: the value is the first n
                            "for i = 1, n do print(i, n) end\n" // 6
                            "repeat local done = f(n) until done\n";
        LuaSymbol sym;
        QString err;
        QList<CodePlace> l = find({{"m", src}}, "n = 1", &sym, &err);
        QCOMPARE(sym.kind, LuaSymbol::Local);
        QCOMPARE(lines(l), QString("m:1 m:5"));
        QCOMPARE(renamePlaces("m", src, l, "first").section('\n', 4, 4),
                 QString("local n = first + 1"));
        QCOMPARE(lines(find({{"m", src}}, "n)\n", &sym, &err)), QString("m:2 m:3"));
        QCOMPARE(lines(find({{"m", src}}, "n do", &sym, &err)), QString("m:5 m:6 m:6 m:7"));
        QCOMPARE(lines(find({{"m", src}}, "done", &sym, &err)), QString("m:7 m:7"));
        // names that are taken
        l = find({{"m", src}}, "n)\n", &sym, &err);
        QCOMPARE(luaRenameProblem({{"m", src}}, sym, l, "count"), QString());
        QVERIFY(!luaRenameProblem({{"m", src}}, sym, l, "2n").isEmpty());
        QVERIFY(!luaRenameProblem({{"m", src}}, sym, l, "end").isEmpty());
        l = find({{"m", src}}, "i = 1", &sym, &err); // "i" to "n": print(n, n) would lose n
        QVERIFY(luaRenameProblem({{"m", src}}, sym, l, "n").contains("another n"));
        l = find({{"m", src}}, "i = 1", &sym, &err); // "print" would no longer be Lua's
        QVERIFY(!luaRenameProblem({{"m", src}}, sym, l, "print").isEmpty());
    }

    void globalsAndFields()
    {
        const QList<LuaFile> files{
            {"main.lua", "local ui = require('ui')\n" // 1
                         "local app = {}\n"           // 2
                         "count = 0\n"                // 3
                         "function app.start()\n"     // 4
                         "  ui.show(count)\n"         // 5
                         "  pda.text(1, 2, app.msg)\n"
                         "end\n"
                         "app.msg = 'count'\n" // 8
                         "return app\n"},
            {"ui.lua", "local ui = {}\n"
                       "function ui.show(n) count = n; local t = {msg = 1, text = 2} end\n"
                       "return ui\n"},
            {"bad.lua", "count = = 1\n"}};
        LuaSymbol sym;
        QString err;
        QStringList skipped;
        QList<CodePlace> l =
            luaPlaces(files, 0, files[0].text.indexOf("count"), &sym, &skipped, &err);
        QCOMPARE(sym.kind, LuaSymbol::Global);
        QCOMPARE(lines(l), QString("main.lua:3 main.lua:5 ui.lua:2"));
        QCOMPARE(skipped, QStringList{"bad.lua"});
        l = find(files, "show", &sym, &err);
        QCOMPARE(sym.kind, LuaSymbol::Field);
        QCOMPARE(lines(l), QString("main.lua:5 ui.lua:2"));
        QCOMPARE(lines(find(files, "msg", &sym, &err)), QString("main.lua:6 main.lua:8 ui.lua:2?"));
        // not the app's own names
        for (const char *s : {"pda", "text(", "start()", "require"}) {
            err.clear();
            QVERIFY(find(files, s, &sym, &err).isEmpty());
            QVERIFY2(err.contains("device"), s);
        }
    }

    // The hints are read off the messages the device's own Lua gives.
    void hints_data()
    {
        QTest::addColumn<QString>("code");
        QTest::addColumn<QString>("hint"); // a part of it; "" for none
        QTest::newRow("fine") << "local a = 1" << "";
        QTest::newRow("after the return") << "local a = {}\nreturn a\nfunction a.b() end" << "after the last";
        QTest::newRow("end too many") << "if x then y() end end" << "too many";
        QTest::newRow("end missing") << "function f()\nif x then\ny()\nend\n" << "\"function\" on line 1 has no \"end\"";
        QTest::newRow("= for ==") << "if x = 1 then end" << "write ==";
        QTest::newRow("quote") << "x = \"abc\ny = 2" << "closing quote";
        QTest::newRow("comma") << "t = {a = 1 b = 2}" << "comma";
        QTest::newRow("half a statement") << "count" << "whole statement";
        QTest::newRow("cut off") << "x = )" << "missing or misspelled";
    }
    void hints()
    {
        QFETCH(QString, code);
        QFETCH(QString, hint);
        const QString err = luaSyntaxError(code.toUtf8(), "a/main.lua");
        const QString got = luaHint(err, {});
        if (hint.isEmpty()) {
            QVERIFY2(got.isEmpty(), qPrintable(got));
        } else {
            QVERIFY2(got.contains(hint), qPrintable(err + " -> " + got));
        }
    }

    void didYouMean()
    {
        const QStringList api{"pda.button", "pda.set", "pda.time", "pda.title"};
        const auto call = [&](const char *name) {
            return luaHint(QString("a/main.lua:3: attempt to call a nil value (field '%1')\nstack").arg(name), api);
        };
        QVERIFY(call("titel").contains("pda.title?"));
        QVERIFY(call("buton").contains("pda.button?"));
        QVERIFY(!call("telephone").contains("mean"));
        QVERIFY(luaHint("a/main.lua:3: attempt to call a nil value (global 'titel')", api).contains("named titel"));
        QVERIFY(luaHint("a/main.lua:3: attempt to index a nil value (local 'bird')", api).contains("bird is nil"));
        QVERIFY(luaHint("a/main.lua:3: attempt to perform arithmetic on a nil value (global 'n')", api).contains("n is nil"));
        QVERIFY(luaHint("a/main.lua:3: no such file", api).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestLuaCode)
#include "test_luacode.moc"
