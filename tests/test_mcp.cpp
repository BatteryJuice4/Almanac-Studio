// test_mcp.cpp — AI programs' access (docs/ai.md): the MCP messages, and a program
// talking to the window through `almanac-studio --mcp` as an AI program would.
#include <QElapsedTimer>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include "mainwindow.h"
#include "mcplink.h"
#include "mcpserver.h"
#include "project.h"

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
        QVERIFY(textOf(ai.tool("device_command", {{"command", "power battery 3500"}}))
                    .contains("3500"));
        QVERIFY(textOf(ai.tool("output", {{"lines", 50}})).contains("3500"));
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
};

QTEST_MAIN(TestMcp)
#include "test_mcp.moc"
