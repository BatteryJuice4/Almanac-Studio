// test_mcp.cpp — AI programs' access (docs/ai.md): the MCP messages, and a program
// talking to the window through `almanac-studio --mcp` as an AI program would.
#include <QElapsedTimer>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTabWidget>
#include <QTimer>

#include "apptests.h"
#include "changereview.h"
#include "codeeditor.h"
#include "form.h"
#include "formdesigner.h"
#include "mainwindow.h"
#include "mcplink.h"
#include "mcpserver.h"
#include "project.h"
#include "textdiff.h"

class TestMcp : public QObject
{
    Q_OBJECT

    // One exchange with a server, no socket: the replies sent for `msg`.
    static QList<QJsonObject> ask(McpServer &srv, McpServer::Session &s, const QJsonObject &msg)
    {
        QList<QJsonObject> out;
        s.send = [&out](const QByteArray &line) { out << QJsonDocument::fromJson(line).object(); };
        srv.handle(s, QJsonDocument(msg).toJson(QJsonDocument::Compact));
        return out;
    }
    static QJsonObject request(int id, const QString &method, const QJsonObject &params = {})
    {
        return {{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}};
    }

    // A program on the other end of `almanac-studio --mcp`.
    struct Program {
        QProcess p;
        int id = 0;
        QByteArray buf;
        QList<QJsonObject> notes;
        QJsonObject call(const QString &method, const QJsonObject &params = {}, int ms = 30000)
        {
            int want = ++id;
            p.write(QJsonDocument(request(want, method, params)).toJson(QJsonDocument::Compact) +
                    "\n");
            QElapsedTimer t;
            t.start();
            while (t.elapsed() < ms) {
                int nl;
                while ((nl = buf.indexOf('\n')) >= 0) {
                    QJsonObject o = QJsonDocument::fromJson(buf.left(nl)).object();
                    buf.remove(0, nl + 1);
                    if (o.value("id").toInt() == want) {
                        return o;
                    }
                    notes << o;
                }
                QTest::qWait(20);
                buf += p.readAllStandardOutput();
            }
            return {};
        }
        QJsonObject tool(const QString &name, const QJsonObject &args = {})
        {
            return call("tools/call", {{"name", name}, {"arguments", args}})
                .value("result")
                .toObject();
        }
    };
    static QString textOf(const QJsonObject &result)
    {
        for (const QJsonValue &c : result.value("content").toArray()) {
            if (c.toObject().value("type") == "text") {
                return c.toObject().value("text").toString();
            }
        }
        return QString();
    }

  private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();
        qputenv("ALMANAC_STUDIO_MCP_NAME",
                "studio-test-" + QByteArray::number(QCoreApplication::applicationPid()));
    }
    void cleanupTestCase()
    {
        QSettings().clear();
    }

    void protocol()
    {
        McpServer srv;
        srv.setInstructions("hello");
        srv.addTool({"echo", "Echo", "Says it back.",
                     QJsonObject{{"type", "object"}, {"required", QJsonArray{"text"}}}, true, false,
                     [](const QJsonObject &a, McpReply r) {
                         r(McpServer::text(a.value("text").toString()));
                     }});
        McpReply later;
        srv.addTool({"slow", "", "Answers later.", QJsonObject{{"type", "object"}}, false, false,
                     [&later](const QJsonObject &, McpReply r) { later = r; }});
        McpServer::Session s;

        QJsonObject init = ask(srv, s,
                               request(1, "initialize",
                                       {{"protocolVersion", "2025-06-18"},
                                        {"clientInfo", QJsonObject{{"name", "tester"}}}}))
                               .first()
                               .value("result")
                               .toObject();
        QCOMPARE(init.value("protocolVersion").toString(), QString("2025-06-18"));
        QCOMPARE(init.value("instructions").toString(), QString("hello"));
        QCOMPARE(s.client, QString("tester"));
        // a version we don't know: ours
        QJsonObject init2 =
            ask(srv, s, request(2, "initialize", {{"protocolVersion", "1999-01-01"}})).first();
        QCOMPARE(init2["result"].toObject()["protocolVersion"].toString(),
                 McpServer::protocolVersions().first());

        QJsonArray tools =
            ask(srv, s, request(3, "tools/list")).first()["result"].toObject()["tools"].toArray();
        QCOMPARE(tools.size(), 2);
        QCOMPARE(tools[0].toObject()["annotations"].toObject()["readOnlyHint"].toBool(), true);
        QCOMPARE(tools[1].toObject()["annotations"].toObject()["readOnlyHint"].toBool(), false);

        QJsonObject r = ask(srv, s,
                            request(4, "tools/call",
                                    {{"name", "echo"}, {"arguments", QJsonObject{{"text", "hi"}}}}))
                            .first();
        QCOMPARE(r["id"].toInt(), 4);
        QCOMPARE(textOf(r["result"].toObject()), QString("hi"));
        r = ask(srv, s, request(5, "tools/call", {{"name", "echo"}})).first();
        QVERIFY(r["result"].toObject()["isError"].toBool()); // a missing argument: the tool's error
        r = ask(srv, s, request(6, "tools/call", {{"name", "nope"}})).first();
        QCOMPARE(r["error"].toObject()["code"].toInt(), -32602);
        QCOMPARE(ask(srv, s, request(7, "what/ever")).first()["error"].toObject()["code"].toInt(),
                 -32601);
        QVERIFY(
            ask(srv, s, {{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}}).isEmpty());
        QVERIFY(s.initialized);

        QList<QJsonObject> out;
        s.send = [&out](const QByteArray &line) { out << QJsonDocument::fromJson(line).object(); };
        srv.handle(s, "{not json");
        QCOMPARE(out.last()["error"].toObject()["code"].toInt(), -32700);
        out.clear();
        srv.handle(s, QJsonDocument(request(8, "tools/call", {{"name", "slow"}}))
                          .toJson(QJsonDocument::Compact));
        QVERIFY(out.isEmpty()); // not yet
        later(McpServer::text("done"));
        later(McpServer::text("twice")); // only once
        QCOMPARE(out.size(), 1);
        QCOMPARE(out[0]["id"].toInt(), 8);
        QCOMPARE(textOf(out[0]["result"].toObject()), QString("done"));

        QImage img(4, 3, QImage::Format_RGB32);
        img.fill(Qt::white);
        QJsonArray content = McpServer::image(img, "a picture")["content"].toArray();
        QCOMPARE(content.size(), 2);
        QCOMPARE(content[1].toObject()["mimeType"].toString(), QString("image/png"));
        QImage back;
        QVERIFY(back.loadFromData(
            QByteArray::fromBase64(content[1].toObject()["data"].toString().toLatin1())));
        QCOMPARE(back.size(), QSize(4, 3));
    }

    // Studio with a project, and a program that came before it and one after.
    void throughTheBridge()
    {
        QTemporaryDir tmp;
        Project src;
        QString err;
        QVERIFY(
            Project::open(QStringLiteral(ALMANAC_OS_DIR "/sdk/examples/tally.pda"), &src, &err));
        QVERIFY(src.copyTo(tmp.path(), &err));

        Program early; // before Studio lets programs in: told so, then told the tools came
        early.p.start(STUDIO_BIN, {"--mcp"});
        QVERIFY(early.p.waitForStarted());
        QJsonObject init =
            early.call("initialize", {{"protocolVersion", "2025-06-18"},
                                      {"clientInfo", QJsonObject{{"name", "early-bird"}}}});
        QVERIFY(init["result"].toObject()["instructions"].toString().contains("isn't running"));
        QCOMPARE(early.call("tools/list")["result"].toObject()["tools"].toArray().size(), 0);
        QVERIFY(early.tool("project_info")["isError"].toBool());

        MainWindow w;
        w.show();
        QVERIFY(w.openProject(tmp.path() + "/tally.pda"));
        QVERIFY(!w.aiAccess());
        QVERIFY(w.setAiAccess(true, &err));
        // a second Studio can't take over
        McpServer other;
        McpListener second(&other);
        QVERIFY(!second.start(&err));

        for (int i = 0; i < 50 && early.notes.isEmpty(); i++) { // it retries every 2 s
            early.call("ping");
            QTest::qWait(200);
        }
        QVERIFY(!early.notes.isEmpty());
        QCOMPARE(early.notes.first()["method"].toString(),
                 QString("notifications/tools/list_changed"));
        QVERIFY(early.call("tools/list")["result"].toObject()["tools"].toArray().size() >= 15);

        Program ai;
        ai.p.start(STUDIO_BIN, {"--mcp"});
        QVERIFY(ai.p.waitForStarted());
        QJsonObject info = ai.call("initialize", {{"protocolVersion", "2025-06-18"},
                                                  {"clientInfo", QJsonObject{{"name", "tester"}}}});
        QCOMPARE(info["result"].toObject()["serverInfo"].toObject()["name"].toString(),
                 QString("almanac-studio"));
        QVERIFY(info["result"].toObject()["instructions"].toString().contains("240 x 320"));

        QJsonObject pi = QJsonDocument::fromJson(textOf(ai.tool("project_info")).toUtf8()).object();
        QCOMPARE(pi["id"].toString(), QString("tally"));
        QCOMPARE(pi["language"].toString(), QString("Lua"));
        QVERIFY(textOf(ai.tool("read_file", {{"path", "main.lua"}, {"lines", 3}}))
                    .contains("1| -- Tally"));
        QVERIFY(ai.tool("read_file", {{"path", "../../etc/passwd"}})["isError"].toBool());
        QVERIFY(ai.tool("read_file", {{"path", "/etc/passwd"}})["isError"].toBool());
        QVERIFY(textOf(ai.tool("search", {{"query", "ID_PLUS"}})).contains("main.lua:6:"));
        QCOMPARE(textOf(ai.tool("problems")), QString("No problems found."));
        QVERIFY(textOf(ai.tool("guide", {{"query", "pda.button"}})).contains("reference.md"));
        QVERIFY(ai.tool("tap", {{"x", 10}, {"y", 10}})["isError"].toBool()); // not running

        QJsonObject run = ai.tool("run");
        QVERIFY2(!run["isError"].toBool(), qPrintable(textOf(run)));
        QVERIFY(textOf(run).contains("starting tally"));
        QJsonObject shot = ai.tool("screenshot", {{"scale", 1}});
        QJsonArray content = shot["content"].toArray();
        QCOMPARE(content.last().toObject()["type"].toString(), QString("image"));
        QImage before;
        QVERIFY(before.loadFromData(
            QByteArray::fromBase64(content.last().toObject()["data"].toString().toLatin1())));
        QCOMPARE(before.size(), QSize(240, 320));
        // tap +: the count changes on the screen
        QJsonObject tap =
            ai.tool("tap", {{"x", 175}, {"y", 190}, {"screenshot", true}, {"scale", 1}});
        QImage after;
        QVERIFY(after.loadFromData(QByteArray::fromBase64(
            tap["content"].toArray().last().toObject()["data"].toString().toLatin1())));
        QVERIFY(after != before);
        QVERIFY(!ai.tool("key", {{"name", "up"}})["isError"].toBool());
        QVERIFY(ai.tool("key", {{"name", "jump"}})["isError"].toBool());
        QVERIFY(textOf(ai.tool("device_command", {{"command", "power battery 3700"}}))
                    .contains("3700"));
        QVERIFY(textOf(ai.tool("output", {{"lines", 50}})).contains("3700"));
        QVERIFY(textOf(ai.tool("stop")).contains("Stopped"));

        // turned off: programs are dropped, and told Studio is gone
        w.setAiAccess(false);
        QVERIFY(!w.aiAccess());
        QVERIFY(ai.tool("project_info")["isError"].toBool());
        ai.p.closeWriteChannel();
        early.p.closeWriteChannel();
        QVERIFY(ai.p.waitForFinished(5000));
        QVERIFY(early.p.waitForFinished(5000));
        QCOMPARE(ai.p.exitCode(), 0);
        QCOMPARE(early.p.exitCode(), 0);
    }

    // Studio closed while a program is still connected: it is dropped, nothing else
    void closedWhileConnected()
    {
        Program ai;
        {
            MainWindow w;
            QString err;
            QVERIFY(w.setAiAccess(true, &err));
            ai.p.start(STUDIO_BIN, {"--mcp"});
            QVERIFY(ai.p.waitForStarted());
            QVERIFY(!ai.call("initialize", {{"protocolVersion", "2025-06-18"},
                                            {"clientInfo", QJsonObject{{"name", "left"}}}})
                         .isEmpty());
            QVERIFY(ai.tool("project_info").contains("content")); // it went through Studio
        }
        QVERIFY(ai.tool("project_info")["isError"].toBool());
        ai.p.closeWriteChannel();
        QVERIFY(ai.p.waitForFinished(5000));
    }

    void diffs()
    {
        int add, rem;
        auto all = diffLines("a\nb\nc\nd\ne\nf\n", "a\nb\nX\nd\ne\nf\ng\n");
        auto h = diffHunks(all, 1, &add, &rem);
        QCOMPARE(add, 2);
        QCOMPARE(rem, 1);
        QString t = diffText(h);
        QVERIFY2(t.startsWith("@@ line 2\n b\n"), qPrintable(t));
        QVERIFY(t.contains("-c") && t.contains("+X") && t.contains("+g"));
        QCOMPARE(diffHunks(diffLines("same\n", "same\n"), 3, &add, &rem).size(), 0);
        QCOMPARE(add + rem, 0);
        // a huge change: no table, all of it
        QString a, b;
        for (int i = 0; i < 5000; i++) {
            a += QString("a%1\n").arg(i);
            b += QString("b%1\n").arg(i);
        }
        diffHunks(diffLines(a, b), 0, &add, &rem);
        QCOMPARE(add, 5000);
        QCOMPARE(rem, 5000);
    }

    // Changing files: asked first, then without asking; forms; undo.
    void changingFiles()
    {
        QTemporaryDir tmp;
        Project src;
        QString err;
        QVERIFY(
            Project::open(QStringLiteral(ALMANAC_OS_DIR "/sdk/examples/tally.pda"), &src, &err));
        QVERIFY(src.copyTo(tmp.path(), &err));
        const QString dir = tmp.path() + "/tally.pda";
        MainWindow w;
        w.show();
        QVERIFY(w.openProject(dir)); // main.lua is open in an editor

        McpServer::Session s, s2;
        s.client = "tester";
        s2.client = "other";
        QMap<int, QJsonObject> got;
        auto sink = [&got](const QByteArray &line) {
            QJsonObject o = QJsonDocument::fromJson(line).object();
            got[o["id"].toInt()] = o["result"].toObject();
        };
        s.send = s2.send = sink;
        int id = 0;
        auto call = [&](McpServer::Session &ses, const QString &tool, const QJsonObject &args) {
            w.mcpServer()->handle(ses, QJsonDocument(request(++id, "tools/call",
                                                             {{"name", tool}, {"arguments", args}}))
                                           .toJson(QJsonDocument::Compact));
            return id;
        };
        auto file = [&dir](const QString &rel) {
            QFile f(dir + "/" + rel);
            return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString("(none)");
        };
        auto isError = [&](int n) { return got.value(n)["isError"].toBool(); };
        const QString was = file("main.lua");
        auto *tabs = w.findChild<QTabWidget *>("documents");
        auto review = [&]() { return w.findChild<ChangeReview *>(); };
        auto press = [&](const char *name) {
            QTest::mouseClick(review()->findChild<QPushButton *>(name), Qt::LeftButton);
        };

        // not the project's, or not a program's to write
        for (const char *bad : {"../x.lua", "/tmp/x.lua", ".git/hooks/pre-commit", "build/x.txt"}) {
            QVERIFY2(isError(call(s, "write_file", {{"path", bad}, {"content", "x"}})), bad);
        }
#ifndef Q_OS_WIN // (there QFile::link makes a shortcut file)
        QVERIFY(QFile::link(tmp.path(), dir + "/out"));
        QVERIFY(isError(call(s, "write_file", {{"path", "out/new/x.txt"}, {"content", "x"}})));
        QFile::remove(dir + "/out");
#endif
        QVERIFY(isError(call(s, "edit_file",
                             {{"path", "main.lua"}, {"old_text", "not there"}, {"new_text", ""}})));
        QVERIFY(isError(call( // in it many times
            s, "edit_file", {{"path", "main.lua"}, {"old_text", "pda."}, {"new_text", ""}})));
        QVERIFY(!review());

        // asked: nothing changes until Accept
        int a = call(s, "edit_file",
                     {{"path", "main.lua"},
                      {"old_text", "-- Tally"},
                      {"new_text", "-- My Tally"},
                      {"reason", "a name of its own"}});
        QVERIFY(!got.contains(a));
        QVERIFY(review());
        QCOMPARE(tabs->currentWidget(), review());
        QCOMPARE(file("main.lua"), was);
        // a second change to the file joins it; another program's may not
        int b =
            call(s, "edit_file",
                 {{"path", "main.lua"}, {"old_text", "-- My Tally"}, {"new_text", "-- Our Tally"}});
        QVERIFY(!got.contains(b));
        QVERIFY(isError(call(s2, "write_file", {{"path", "main.lua"}, {"content", "x"}})));
        QTest::keyClicks(review()->focusProxy(), " \r"); // typing decides nothing
        QCOMPARE(file("main.lua"), was);
        press("accept");
        QVERIFY(got.contains(a) && got.contains(b));
        QVERIFY2(textOf(got[a]).contains("made"), qPrintable(textOf(got[a])));
        QVERIFY(file("main.lua").contains("-- Our Tally"));
        // Undo puts it back
        press("undo");
        QCOMPARE(file("main.lua"), was);

        // declined, with a word; nothing made
        int c = call(s, "write_file", {{"path", "lib/scores.lua"}, {"content", "return {}\n"}});
        review()->findChild<QLineEdit *>()->setText("one file, please");
        press("decline");
        QVERIFY(textOf(got[c]).contains("one file, please"));
        QCOMPARE(file("lib/scores.lua"), QString("(none)"));

        // the user changed the file while it waited
        int d = call(s, "edit_file",
                     {{"path", "main.lua"}, {"old_text", "-- Tally"}, {"new_text", "-- X"}});
        CodeEditor *ed = w.openFile("main.lua");
        ed->moveCursor(QTextCursor::End);
        ed->insertPlainText("-- mine\n");
        press("accept");
        QVERIFY(isError(d));
        QVERIFY(ed->toPlainText().startsWith(was.left(8)));
        // with the user's unsaved text in it, a change stays unsaved beside it
        int e = call(s, "edit_file",
                     {{"path", "main.lua"}, {"old_text", "-- Tally"}, {"new_text", "-- Y"}});
        press("accept");
        QVERIFY(!isError(e));
        QVERIFY(ed->isModified());
        QVERIFY(ed->toPlainText().contains("-- Y") && ed->toPlainText().contains("-- mine"));
        QCOMPARE(file("main.lua"), was);
        ed->undo(); // the AI's change is one step
        QVERIFY(ed->toPlainText().contains("-- Tally") && ed->toPlainText().contains("-- mine"));
        ed->undo();
        QVERIFY(ed->save(&err));

        // closing the page declines what waits; "changes" tells
        int f = call(s, "write_file", {{"path", "a.txt"}, {"content", "x"}});
        emit tabs->tabCloseRequested(tabs->indexOf(review()));
        QVERIFY(textOf(got[f]).contains("declined"));
        QVERIFY(textOf(got[call(s, "changes", {{"wait_seconds", 0}})]).contains("a.txt"));

        // several at once
        int g = call(s, "write_file", {{"path", "a.txt"}, {"content", "A\n"}});
        int h = call(s, "write_file", {{"path", "b.txt"}, {"content", "B\n"}});
        press("acceptAll");
        QVERIFY(!isError(g) && !isError(h) && got.contains(h));
        QCOMPARE(file("a.txt") + file("b.txt"), QString("A\nB\n"));

        // a form, made and changed as controls; the user doesn't want to be asked any more
        emit review() -> askChanged(false);
        QVERIFY(isError(call(s, "form_edit", {{"form", "extra"}, {"title", "No"}})));
        QJsonArray add{QJsonObject{{"kind", "button"},
                                   {"name", "GO"},
                                   {"x", 20},
                                   {"y", 100},
                                   {"props", QJsonObject{{"text", "Go now"}}}},
                       QJsonObject{{"kind", "checkbox"}, {"x", 20}, {"y", 60}, {"text", "Loud"}}};
        int k = call(s, "form_edit",
                     {{"form", "extra"}, {"new", true}, {"title", "More"}, {"add", add}});
        QVERIFY2(!isError(k), qPrintable(textOf(got[k])));
        QVERIFY(textOf(got[k]).contains("GO -> go_tapped()"));
        Form form;
        QVERIFY2(Form::fromJson(file("forms/extra.form").toUtf8(), &form, &err), qPrintable(err));
        QCOMPARE(form.title, QString("More"));
        QCOMPARE(form.controls.size(), 2);
        QCOMPARE(form.controls[0].r.size(), Form::defaultSize(form.controls[0]));
        QCOMPARE(form.controls[1].prop("text").toString(), QString("Loud"));
        QVERIFY(file("forms/extra.lua").contains("Go now"));
        QVERIFY(isError(call(s, "write_file", {{"path", "forms/extra.lua"}, {"content", "x"}})));
        QVERIFY(isError(call(s, "write_file", {{"path", "forms/extra.form"}, {"content", "{}"}})));
        auto change = [&](const QJsonObject &what) {
            return call(s, "form_edit", {{"form", "extra"}, {"change", QJsonArray{what}}});
        };
        QVERIFY(isError(change({{"name", "GO"}, {"props", QJsonObject{{"colour", "red"}}}})));
        QVERIFY(isError(change({{"name", "GO"}, {"props", QJsonObject{{"text", 5}}}})));
        QVERIFY(isError(change({{"name", "NOPE"}, {"x", 5}})));
        // open in the designer: one step for its Undo, saved
        FormDesigner *fd = w.openForm("forms/extra.form");
        QVERIFY(fd);
        int m = change({{"name", "GO"}, {"new_name", "START"}, {"x", 44}});
        QVERIFY2(!isError(m), qPrintable(textOf(got[m])));
        QCOMPARE(fd->form().controls[0].name, QString("START"));
        QCOMPARE(fd->form().controls[0].r.x(), 44);
        QVERIFY(!fd->isModified());
        QVERIFY(file("forms/extra.lua").contains("START"));
        fd->undo();
        QCOMPARE(fd->form().controls[0].name, QString("GO"));
        QVERIFY(fd->save(&err));
        QVERIFY(textOf(got[call(s, "form_read", {{"form", "extra"}})]).contains("\"GO\""));
        QVERIFY(textOf(got[call(s, "form_controls", {{"kind", "button"}})]).contains("\"style\""));

        w.findChild<TestRunner *>()->setProgram(STUDIO_BIN);
        int es = call(s, "every_screen", {{"form", "extra"}});
        QVERIFY(QTest::qWaitFor([&]() { return got.contains(es); }, 60000));
        int images = 0;
        for (const QJsonValue &v : got[es]["content"].toArray()) {
            images += v.toObject()["type"].toString() == "image";
        }
        QCOMPARE(images, 4);

        // tests: written, pictures made once, then compared
        call(s, "write_file",
             {{"path", "tests/first.txt"}, {"content", "wait 200\ncheck first_one\n"}});
        QVERIFY(textOf(got[call(s, "tests", {})]).contains("no pictures yet"));
        auto wait = [&](int n) {
            return QTest::qWaitFor([&]() { return got.contains(n); }, 60000);
        };
        int t1 = call(s, "run_tests", {{"names", QJsonArray{"first"}}, {"make_pictures", true}});
        QVERIFY(wait(t1));
        QVERIFY2(!isError(t1), qPrintable(textOf(got[t1])));
        QVERIFY(QFileInfo::exists(dir + "/tests/ref/first_one.png"));
        QVERIFY(isError(
            call(s, "run_tests", {{"names", QJsonArray{"first"}}, {"make_pictures", true}})));
        int t2 = call(s, "run_tests", {{"names", QJsonArray{"first"}}});
        QVERIFY(wait(t2));
        QVERIFY(textOf(got[t2]).contains("first: passed"));
        call(
            s, "write_file",
            {{"path", "tests/first.txt"}, {"content", "wait 200\ntap 175 190\ncheck first_one\n"}});
        int t3 = call(s, "run_tests", {});
        QVERIFY(wait(t3));
        QVERIFY(isError(t3));
        QVERIFY(textOf(got[t3]).contains("tests/first.txt:3"));
        QCOMPARE(got[t3]["content"].toArray().last().toObject()["type"].toString(),
                 QString("image"));

        // another project: its files are asked about again
        QVERIFY(QDir().mkpath(tmp.path() + "/second") && src.copyTo(tmp.path() + "/second", &err));
        QVERIFY(w.openProject(tmp.path() + "/second/tally.pda"));
        int z = call(s, "write_file", {{"path", "a.txt"}, {"content", "x"}});
        QVERIFY(!got.contains(z));
        QVERIFY(w.openProject(dir)); // left waiting: declined
        QVERIFY(got.contains(z));
    }
};

QTEST_MAIN(TestMcp)
#include "test_mcp.moc"
