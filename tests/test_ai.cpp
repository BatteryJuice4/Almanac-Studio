// test_ai.cpp — the AI panel (docs/ai.md): the files kept from AIs, a whole conversation
// with the "AI on This Computer" example plugin and a pretend service, its tools and the
// user's say over changes, stopping, limits, and the passwords plugins keep.
#include <QComboBox>
#include <QDockWidget>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>

#include "aichat.h"
#include "aiignore.h"
#include "aipanel.h"
#include "mainwindow.h"
#include "mcpserver.h"
#include "mcptools.h"
#include "plugins.h"
#include "project.h"
#include "secretstore.h"

// Speaks just enough "chat completions": each question gets the next answer in line.
class FakeService : public QObject
{
  public:
    QTcpServer server;
    QVector<QJsonObject> asked;
    QList<QByteArrayList> answers; // the parts of each, sent one after another
    bool hang = false;             // says the first part, then nothing
    int gone = 0;                  // connections the other side closed meanwhile

    FakeService()
    {
        server.listen(QHostAddress::LocalHost);
        connect(&server, &QTcpServer::newConnection, this, [this]() {
            QTcpSocket *s = server.nextPendingConnection();
            auto in = std::make_shared<QByteArray>();
            connect(s, &QTcpSocket::disconnected, this, [this, s]() {
                gone++;
                s->deleteLater();
            });
            connect(s, &QTcpSocket::readyRead, this, [this, s, in]() {
                *in += s->readAll();
                const qsizetype end = in->indexOf("\r\n\r\n");
                if (end < 0) {
                    return;
                }
                qsizetype n = 0;
                for (const QByteArray &l : in->left(end).split('\n')) {
                    if (l.toLower().startsWith("content-length:")) {
                        n = l.mid(15).trimmed().toLongLong();
                    }
                }
                if (in->size() < end + 4 + n) {
                    return;
                }
                const QByteArray head = in->left(end), body = in->mid(end + 4, n);
                in->clear();
                if (head.startsWith("GET /v1/models")) {
                    const QByteArray list = R"({"data":[{"id":"tiny"},{"id":"huge"}]})";
                    s->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " +
                             QByteArray::number(list.size()) + "\r\n\r\n" + list);
                    s->disconnectFromHost();
                    return;
                }
                asked << QJsonDocument::fromJson(body).object();
                s->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Type: "
                         "text/event-stream\r\n\r\n");
                const QByteArrayList parts =
                    answers.isEmpty() ? QByteArrayList() : answers.takeFirst();
                for (const QByteArray &p : parts) {
                    s->write("data: " + p + "\n\n");
                    s->flush();
                    if (hang) {
                        return;
                    }
                }
                s->write("data: [DONE]\n\n");
                s->disconnectFromHost();
            });
        });
    }
    static QByteArray text(const QString &t)
    {
        return QJsonDocument(
                   QJsonObject{{"choices", QJsonArray{QJsonObject{
                                               {"delta", QJsonObject{{"content", t}}}}}}})
            .toJson(QJsonDocument::Compact);
    }
    static QByteArray call(int i, const QString &name, const QJsonObject &args)
    {
        const QJsonObject f{
            {"name", name},
            {"arguments",
             QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact))}};
        const QJsonObject t{{"index", i}, {"id", QString("c%1").arg(i)}, {"function", f}};
        return QJsonDocument(QJsonObject{{"choices", QJsonArray{QJsonObject{{"delta", QJsonObject{{"tool_calls", QJsonArray{t}}}}}}}})
            .toJson(QJsonDocument::Compact);
    }
    static QByteArray usage(int in, int out)
    {
        return QString(R"({"choices":[],"usage":{"prompt_tokens":%1,"completion_tokens":%2}})")
            .arg(in)
            .arg(out)
            .toUtf8();
    }
    // The last question's messages of one role.
    QList<QJsonObject> last(const QString &role) const
    {
        QList<QJsonObject> out;
        for (const QJsonValue &m : asked.last()["messages"].toArray()) {
            if (m.toObject()["role"] == role) {
                out << m.toObject();
            }
        }
        return out;
    }
};

class TestAi : public QObject
{
    Q_OBJECT

    QMap<QString, QString> secrets_;

    static QString example(const QString &name)
    {
        return QDir::cleanPath(QFileInfo(__FILE__).path() + "/../plugins/examples/" + name);
    }
    static void put(const QString &path, const QByteArray &text)
    {
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(text);
    }

  private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();
        SecretStore::pretend = &secrets_; // never the user's own
        QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).removeRecursively();
    }
    void cleanupTestCase()
    {
        QSettings().clear();
        QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).removeRecursively();
    }

    void ignoring()
    {
        const AiIgnore none = AiIgnore::parse("");
        QVERIFY(!none.hides("main.lua"));
        QVERIFY(none.hides(".git/config"));
        QVERIFY(none.hides("art/.secret"));
        const AiIgnore i = AiIgnore::parse("# mine\n"
                                           "*.key\r\n"
                                           "/notes.md\n"
                                           "private/\n"
                                           "art/**/raw\n"
                                           "data/*.csv\n"
                                           "!data/open.csv\n"
                                           "log[0-9].txt\n"
                                           "plain ones.txt  \n");
        for (const char *hidden :
             {"a.key", "lib/b.key", "B.KEY", "notes.md", "private/x", "lib/private/y/z.lua",
              "art/raw", "art/a/b/raw/x.png", "data/a.csv", "log3.txt", "plain ones.txt"}) {
            QVERIFY2(i.hides(hidden), hidden);
        }
        for (const char *shown : {"main.lua", "lib/notes.md", "private", "data/open.csv",
                                  "data/in/a.csv", "key", "logs.txt", "a.keys"}) {
            QVERIFY2(!i.hides(shown), shown);
        }
    }

    void conversation()
    {
        QTemporaryDir tmp;
        Project src;
        QString err;
        QVERIFY(
            Project::open(QStringLiteral(ALMANAC_OS_DIR "/sdk/examples/tally.pda"), &src, &err));
        QVERIFY(src.copyTo(tmp.path(), &err));
        const QString dir = tmp.path() + "/tally.pda";
        put(dir + "/secret.txt", "the password is swordfish\n");
        put(dir + "/.aiignore", "secret.txt\n");

        FakeService service;
        MainWindow w;
        w.resize(1300, 900);
        AiPanel *panel = w.aiPanel_;
        AiChat *chat = w.aiChat_;
        QVERIFY(w.docks_.value("ai"));
        QVERIFY(panel->findChild<QLabel *>("ai-none")->isVisibleTo(panel)); // no AI yet
        QVERIFY(w.openProject(dir));

        // the plugin, told where the pretend service is
        put(w.plugins_->root() + "/plugin-data/ai-local/settings.json",
            QJsonDocument(QJsonObject{{"port", service.server.serverPort()}}).toJson());
        QCOMPARE(w.plugins_->install(example("ai-local")), QString());
        w.plugins_->turnOn("ai-local");
        QTRY_VERIFY(chat->current() && chat->current()->status.isEmpty());
        QVERIFY(!panel->findChild<QLabel *>("ai-none")->isVisibleTo(panel));
        QCOMPARE(chat->model(), QString("huge")); // the first, sorted
        chat->chooseModel("tiny");
        QCOMPARE(panel->findChild<QComboBox *>("ai-model")->currentText(), QString("tiny"));
        QVERIFY(panel->findChild<QLabel *>("ai-goes")->text().contains("a program on this computer"));

        // a question, two tools, and an answer
        service.answers = {
            {FakeService::text("Let me **look**."),
             FakeService::call(0, "read_file", {{"path", "main.lua"}, {"lines", 5}}),
             FakeService::call(1, "read_file", {{"path", "secret.txt"}}),
             FakeService::usage(1000, 20)},
            {FakeService::text("It counts "), FakeService::text("things é."),
             FakeService::usage(1500, 30)}};
        panel->suggest("What is this app?");
        panel->findChild<QPushButton *>("ai-send")->click();
        QVERIFY(chat->isBusy());
        QTRY_VERIFY(!chat->isBusy());
        QCOMPARE(service.asked.size(), 2);
        QCOMPARE(service.asked[0]["model"].toString(), QString("tiny"));
        QVERIFY(service.last("system")[0]["content"].toString().contains("Almanac Studio makes apps"));
        QVERIFY(service.asked[0]["tools"].toArray().size() > 15);
        const auto results = service.last("tool");
        QCOMPARE(results.size(), 2);
        QCOMPARE(results[0]["tool_call_id"].toString(), QString("c0"));
        QVERIFY(results[0]["content"].toString().contains("main.lua, lines 1-5"));
        QVERIFY(results[1]["content"].toString().startsWith("Error: The user keeps secret.txt"));
        QVERIFY(!QJsonDocument(service.asked[1]).toJson().contains("swordfish"));
        QTRY_VERIFY(panel->transcript()->toPlainText().contains(QString::fromUtf8("It counts things é.")));
        const QString shown = panel->transcript()->toPlainText();
        QVERIFY(shown.contains("Let me look.")); // Markdown, not its marks
        QVERIFY(shown.contains("Read a file  main.lua"));
        QVERIFY(shown.contains("What is this app?"));
        QVERIFY(!shown.contains(QChar(0x2026))); // each tool is shown as done
        QCOMPARE(chat->used().input, 2500);
        QCOMPARE(AiUsage::thisMonth("ai-local.chat").output, 50);

        if (const QString shots = qEnvironmentVariable("STUDIO_SHOT_DIR"); !shots.isEmpty()) {
            w.show();
            w.showDock("ai");
            QTest::qWait(300);
            w.grab().save(shots + "/ai-panel.png");
        }

        // nor by its other tools
        for (const auto &t : {std::pair{QString("list_files"), QJsonObject()},
                              std::pair{QString("search"), QJsonObject{{"query", "password"}}},
                              std::pair{QString("write_file"), QJsonObject{{"path", "secret.txt"}, {"content", "x"}}},
                              std::pair{QString("edit_file"), QJsonObject{{"path", "secret.txt"}, {"old_text", "fish"}, {"new_text", "x"}}},
                              std::pair{QString("read_file"), QJsonObject{{"path", "./art/../secret.txt"}}},
                              std::pair{QString("read_file"), QJsonObject{{"path", ".aiignore"}}}}) {
            QJsonObject got;
            w.mcp_->run("test", t.first, t.second, true, [&got](const QJsonObject &r) { got = r; });
            const QByteArray said = QJsonDocument(got).toJson();
            QVERIFY2(!said.isEmpty() && !said.contains("swordfish") &&
                         (!said.contains("secret.txt") || got["isError"].toBool()),
                     said.constData());
        }
        QCOMPARE(w.mcpTools_->waiting(), 0);

        // a change waits for the user, as long as it takes; then the AI hears about it
        service.answers = {{FakeService::call(0, "write_file", {{"path", "notes.txt"}, {"content", "hello\n"}})},
                           {FakeService::text("Done.")}};
        chat->send("Write a note");
        QTRY_COMPARE(w.mcpTools_->waiting(), 1);
        QVERIFY(chat->isBusy());
        QVERIFY(panel->findChild<QPushButton *>("ai-accept-all")->isVisibleTo(panel));
        QVERIFY(!QFile::exists(dir + "/notes.txt"));
        panel->findChild<QPushButton *>("ai-accept-all")->click();
        QVERIFY(QFile::exists(dir + "/notes.txt"));
        QVERIFY(!panel->findChild<QPushButton *>("ai-accept-all")->isVisibleTo(panel));
        QTRY_VERIFY(!chat->isBusy());
        QVERIFY(service.last("tool").last()["content"].toString().contains("made"));

        // a picture goes along
        QImage img(4, 4, QImage::Format_RGB32);
        img.fill(Qt::black);
        w.askAi("What is on it?", {img});
        service.answers = {{FakeService::text("Black.")}};
        panel->findChild<QPushButton *>("ai-send")->click();
        QTRY_VERIFY(!chat->isBusy());
        QCOMPARE(chat->messages()[chat->messages().size() - 2].toObject()["content"].toArray()[0].toObject()["type"].toString(),
                 QString("image"));
        QVERIFY(QJsonDocument(service.asked.last()).toJson().contains("which this AI can't see"));

        // stopped in the middle: what was said stays, and the service is left
        service.hang = true;
        service.answers = {{FakeService::text("Once upon")}};
        chat->send("Tell a story");
        QTRY_VERIFY(chat->entries().last().text == "Once upon");
        const int gone = service.gone;
        panel->findChild<QPushButton *>("ai-send")->click(); // Stop now
        QVERIFY(!chat->isBusy());
        QTRY_VERIFY(service.gone > gone);
        QCOMPARE(chat->messages().last().toObject()["role"].toString(), QString("assistant"));
        service.hang = false;

        // the service breaks off; Go On asks again
        service.answers = {};
        chat->send("And now?");
        QTRY_VERIFY(!chat->isBusy());
        QCOMPARE(chat->entries().last().kind, AiEntry::Error);
        QVERIFY(chat->canGoOn());
        service.answers = {{FakeService::text("Now it works.")}};
        panel->findChild<QPushButton *>("ai-go-on")->click();
        QTRY_VERIFY(!chat->isBusy());
        QCOMPARE(chat->entries().last().text, QString("Now it works."));
        QCOMPARE(service.last("user").last()["content"].toArray().size(), 1);

        // an AI that only calls tools is held up
        chat->setRounds(2);
        const QByteArrayList again{FakeService::call(0, "problems", {})};
        service.answers = {again, again, again};
        const int before = int(service.asked.size());
        chat->send("Go round");
        QTRY_VERIFY(!chat->isBusy());
        QCOMPARE(service.asked.size(), before + 2);
        QVERIFY(chat->canGoOn());

        // the month's limit
        AiUsage::setLimits("ai-local.chat", 0, 2000);
        chat->goOn();
        QVERIFY(!chat->isBusy());
        QCOMPARE(service.asked.size(), before + 2);
        QCOMPARE(chat->entries().last().kind, AiEntry::Error);
        AiUsage::setLimits("ai-local.chat", 0, 0);

        // the plugin is turned off during an answer
        service.hang = true;
        service.answers = {{FakeService::text("Hm")}};
        chat->send("Still there?");
        QTRY_VERIFY(chat->entries().last().text == "Hm");
        w.plugins_->turnOff("ai-local");
        QVERIFY(!chat->isBusy());
        QVERIFY(!chat->current());
        QVERIFY(chat->entries().last().text.contains("plugin stopped"));

        // another project: another conversation
        QVERIFY(QDir().mkpath(tmp.path() + "/second") && src.copyTo(tmp.path() + "/second", &err));
        QVERIFY(w.openProject(tmp.path() + "/second/tally.pda"));
        QVERIFY(chat->entries().isEmpty());
        QVERIFY(chat->messages().isEmpty());
        QVERIFY(panel->transcript()->toPlainText().isEmpty());
    }

    // Chats are kept only if the user says so, outside the project, and come back whole.
    void keepingChats()
    {
        QTemporaryDir tmp;
        const QString one = tmp.path() + "/one", two = tmp.path() + "/two";
        McpServer tools;
        AiChat chat(&tools);
        AiPanel panel(&chat);
        panel.resize(700, 500);
        AiKeep keep;
        keep.setProject(one);
        const auto menu = [&panel](const QString &text) -> QAction * {
            auto *m = panel.findChild<QMenu *>("ai-chats-menu");
            emit m->aboutToShow();
            for (QAction *a : m->actions()) {
                if (a->text().contains(text)) {
                    return a;
                }
            }
            return nullptr;
        };
        panel.setProject(one);
        QImage img(4, 4, QImage::Format_RGB32);
        img.fill(Qt::red);
        chat.send("First\nquestion", {img}); // no AI: an error, but a conversation
        QCOMPARE(keep.chats().size(), 0);
        QVERIFY(!keep.isOn());
        menu("Keep This")->trigger(); // the one that is open too
        QVERIFY(keep.isOn());
        QCOMPARE(keep.chats().size(), 1);
        QCOMPARE(keep.chats()[0].title, QString("First question"));
        QVERIFY(!keep.folder().startsWith(tmp.path()));
#ifndef Q_OS_WIN // (there the folder is the user's own)
        QVERIFY(!(QFileInfo(keep.folder() + "/" + keep.chats()[0].id + ".json").permissions() &
                  (QFile::ReadGroup | QFile::ReadOther)));
#endif
        panel.findChild<QToolButton *>("ai-new")->click();
        QVERIFY(chat.entries().isEmpty());
        chat.send("Second & last");
        QCOMPARE(keep.chats().size(), 2);
        const QJsonArray then = keep.load(keep.chats().size() > 1 ? keep.chats()[1].id : "")["messages"].toArray();

        // back to the first: it goes on there, and isn't kept twice
        menu("First question")->trigger();
        QCOMPARE(chat.entries().first().text, QString("First\nquestion"));
        QCOMPARE(chat.entries().first().images.value(0).size(), QSize(4, 4));
        QCOMPARE(chat.messages().size(), 1);
        QVERIFY(panel.transcript()->toPlainText().contains("First"));
        chat.send("More");
        QCOMPARE(keep.chats().size(), 2);

        // another project has its own choice and its own chats
        panel.setProject(two);
        QVERIFY(chat.entries().isEmpty());
        chat.send("About two");
        keep.setProject(two);
        QCOMPARE(keep.chats().size(), 0);
        keep.setProject(one);
        QCOMPARE(keep.chats().size(), 2);

        // Delete This Chat
        panel.setProject(one);
        QVERIFY(!menu("Delete This"));
        menu("First question")->trigger();
        menu("Delete This")->trigger();
        QCOMPARE(keep.chats().size(), 1);
        QVERIFY(chat.entries().isEmpty());

        // a damaged or foreign name opens nothing
        QVERIFY(keep.load("../" + keep.chats()[0].id).isEmpty());
        QVERIFY(!chat.restore({{"version", 2}}));
    }

    // Enter, Up and Down in the question's box.
    void recalling()
    {
        QTemporaryDir tmp;
        put(tmp.path() + "/p/plugin.json", R"({"id": "p", "version": "1", "studio_api": 1, "permissions": ["ai"]})");
        put(tmp.path() + "/p/main.lua",
            "studio.ai_provider{id = 'x', title = 'X', sends_to = 'nobody', "
            "send = function() end, stop = function() end}");
        MainWindow w; // its plugins reach its panel
        AiChat &chat = *w.aiChat_;
        AiPanel &panel = *w.aiPanel_;
        Plugins &plugins = *w.plugins_;
        QCOMPARE(plugins.install(tmp.path() + "/p"), QString());
        plugins.turnOn("p");
        auto *in = panel.input();
        const auto ask = [&](const QString &q) {
            in->setPlainText(q);
            QTest::keyClick(in, Qt::Key_Return);
            chat.stop();
        };
        ask("one");
        ask("two");
        QCOMPARE(in->toPlainText(), QString());
        QTest::keyClick(in, Qt::Key_Up);
        QCOMPARE(in->toPlainText(), QString("two"));
        QTest::keyClick(in, Qt::Key_Up);
        QTest::keyClick(in, Qt::Key_Up);
        QCOMPARE(in->toPlainText(), QString("one"));
        QTest::keyClick(in, Qt::Key_Down);
        QCOMPARE(in->toPlainText(), QString("two"));
        in->setPlainText("my own");
        QTest::keyClick(in, Qt::Key_Up); // moves the cursor, nothing else
        QCOMPARE(in->toPlainText(), QString("my own"));

        // only the newest pictures are sent each time
        QImage img(4, 4, QImage::Format_RGB32);
        img.fill(Qt::red);
        for (int i = 0; i < 6; i++) {
            chat.send(QString("picture %1").arg(i), {img});
            chat.stop();
        }
        const QByteArray sent = QJsonDocument(chat.toSend("p.x")).toJson();
        QCOMPARE(sent.count("\"image\""), 4);
        QCOMPARE(sent.count("not sent again"), 2);
        QCOMPARE(QJsonDocument(chat.messages()).toJson().count("\"image\""), 6);
    }

    // What an AI writes can't make Studio open anything.
    void nothingIsLoaded()
    {
        McpServer tools;
        AiChat chat(&tools);
        AiTranscript t(&chat);
        const QUrl file = QUrl::fromLocalFile(example("ai-local") + "/plugin.json");
        QVERIFY(QFile::exists(file.toLocalFile()));
        QCOMPARE(t.document()->resource(QTextDocument::ImageResource, file).value<QImage>().size(),
                 QSize(1, 1));
        QVERIFY(t.document()->resource(QTextDocument::HtmlResource, file).toByteArray().isEmpty());
    }

    // Keys are a plugin's own, and go with it.
    void passwords()
    {
        QTemporaryDir tmp;
        const auto plugin = [&](const QString &id, const QByteArray &code) {
            const QString d = tmp.path() + "/" + id;
            put(d + "/plugin.json",
                R"({"id": ")" + id.toUtf8() + R"(", "version": "1", "studio_api": 1})");
            put(d + "/main.lua", code);
            return d;
        };
        secrets_.clear();
        MainWindow w;
        QStringList said;
        connect(w.plugins_, &Plugins::log, &w,
                [&said](const QString &name, int, const QString &t) { said << name + ": " + t; });
        Plugins *p = w.plugins_;
        QCOMPARE(p->install(plugin("one", "studio.secret.set('key', 'abc', function(ok) "
                                          "studio.secret.get('key', print) end)")),
                 QString());
        p->turnOn("one");
        QTest::qWait(500);
        QVERIFY2(said.contains("one: abc\tnil"), qPrintable(said.join('\n')));
        QCOMPARE(secrets_.keys(), QStringList{"one/key"});
        QCOMPARE(p->install(plugin("two", "studio.secret.get('key', print)")), QString());
        p->turnOn("two");
        QTRY_VERIFY(said.contains("two: nil\tnil"));
        // the same id in someone's project, being tried: not its key either
        p->tryOut(plugin("one", "studio.secret.get('key', function(v) print('try', v) end)"), {});
        QTRY_VERIFY(said.contains("one: try\tnil"));
        p->endTrial();
        QVERIFY(QFile::exists(p->root() + "/plugin-data/one/.has-secrets"));
        SecretStore::clear("one");
        QVERIFY(secrets_.isEmpty());
        p->turnOff("one");
        p->turnOff("two");
    }
};

QTEST_MAIN(TestAi)
#include "test_ai.moc"
