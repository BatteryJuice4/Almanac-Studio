// test_publish.cpp — Publish to Store's client (storeclient.h) against a fake store: a
// local server answering as ../Almanac-Store's almanac-server does.
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

#include "project.h"
#include "publishdialog.h"
#include "storeclient.h"

// Answers each request with `reply` (status and JSON), keeping what was asked.
class FakeStore : public QObject
{
    Q_OBJECT
  public:
    QTcpServer server;
    QByteArray lastRequest;
    int status = 200;
    QByteArray reply;

    FakeStore()
    {
        server.listen(QHostAddress::LocalHost);
        connect(&server, &QTcpServer::newConnection, this, [this]() {
            QTcpSocket *s = server.nextPendingConnection();
            auto *buf = new QByteArray;
            connect(s, &QTcpSocket::readyRead, this, [this, s, buf]() {
                buf->append(s->readAll());
                int end = buf->indexOf("\r\n\r\n");
                if (end < 0) {
                    return;
                }
                int len = 0;
                for (const QByteArray &line : buf->left(end).split('\n')) {
                    if (line.toLower().startsWith("content-length:")) {
                        len = line.mid(15).trimmed().toInt();
                    }
                }
                if (buf->size() < end + 4 + len) {
                    return;
                }
                lastRequest = *buf;
                delete buf;
                QByteArray head = "HTTP/1.1 " + QByteArray::number(status) + " X\r\nContent-Type: "
                                  "application/json\r\nConnection: close\r\nContent-Length: " +
                                  QByteArray::number(reply.size()) + "\r\n\r\n";
                s->write(head + reply);
                s->disconnectFromHost();
            });
        });
    }
    QString url() const
    {
        return QString("http://127.0.0.1:%1/").arg(server.serverPort());
    }
};

class TestPublish : public QObject
{
    Q_OBJECT
  private slots:
    void addresses()
    {
        QCOMPARE(StoreAddress::normalize(" store.example "), QString("https://store.example/"));
        QCOMPARE(StoreAddress::normalize("http://127.0.0.1:8080"), QString("http://127.0.0.1:8080/"));
        QCOMPARE(StoreAddress::normalize("https://a.example/apps/"), QString("https://a.example/apps/"));
        QCOMPARE(StoreAddress::normalize(""), QString());
        QCOMPARE(StoreAddress::normalize("a.example/?q=1"), QString());
        Project p;
        const QString top = QDir::rootPath() + "x/projects/"; // ("C:/" on Windows)
        p.dir = top + "tally.pda";
        p.id = "tally";
        QCOMPARE(storeNotesPath(p), top + "tally.md");
        QCOMPARE(storeChangesPath(p, "1.2"), top + "tally.1.2.changes.md");
    }

    void whoami()
    {
        FakeStore f;
        f.reply = R"({"name": "Ann", "store": "Test Store", "url": "x"})";
        StoreClient c;
        QSignalSpy spy(&c, &StoreClient::whoamiDone);
        c.whoami(f.url(), "alm_abc");
        QVERIFY(spy.wait(5000));
        QCOMPARE(spy[0][0].toBool(), true);
        QCOMPARE(spy[0][1].toString(), QString("Ann"));
        QCOMPARE(spy[0][2].toString(), QString("Test Store"));
        QVERIFY(f.lastRequest.startsWith("GET /api/whoami "));
        QVERIFY(f.lastRequest.contains("Authorization: Bearer alm_abc"));
        // a refused token
        f.status = 401;
        f.reply = R"({"error": "a valid API token is needed"})";
        c.whoami(f.url(), "alm_nope");
        QVERIFY(spy.wait(5000));
        QCOMPARE(spy[1][0].toBool(), false);
        QVERIFY(spy[1][3].toString().contains("token"));
    }

    void publish()
    {
        FakeStore f;
        f.reply = R"({"id": "tally", "version": "1.2", "page": "http://s/app/tally"})";
        QTemporaryDir dir;
        QString file = dir.path() + "/tally.1.2.pda";
        QFile out(file);
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write("PK\x05\x06 package bytes");
        out.close();
        StoreClient c;
        QSignalSpy spy(&c, &StoreClient::published);
        c.publish(f.url(), "alm_abc", file, "tally", "Counts things.\n\nMore.", "  Faster.\n");
        QVERIFY(c.busy());
        QVERIFY(spy.wait(5000));
        QVERIFY(!c.busy());
        QCOMPARE(spy[0][0].toBool(), true);
        QCOMPARE(spy[0][1].toString(), QString("1.2"));
        QCOMPARE(spy[0][2].toString(), QString("http://s/app/tally"));
        const QByteArray &r = f.lastRequest;
        QVERIFY(r.startsWith("POST /api/publish "));
        QVERIFY(r.contains("multipart/form-data; boundary="));
        QVERIFY(r.contains("name=\"id\"\r\n\r\ntally\r\n"));
        QVERIFY(r.contains("name=\"notes\"\r\n\r\nCounts things.\n\nMore.\r\n"));
        QVERIFY(r.contains("name=\"changes\"\r\n\r\nFaster.\r\n"));
        QVERIFY(r.contains("name=\"package\"; filename=\"tally.1.2.pda\""));
        QVERIFY(r.contains("PK\x05\x06 package bytes"));
        // the store refuses it: its reason is passed on; no notes: none are sent
        f.status = 400;
        f.reply = R"({"error": "version 1.2 is not newer than 1.2, the last one published"})";
        c.publish(f.url(), "alm_abc", file, "tally", "  ");
        QVERIFY(spy.wait(5000));
        QCOMPARE(spy[1][0].toBool(), false);
        QVERIFY(spy[1][3].toString().contains("not newer"));
        QVERIFY(!f.lastRequest.contains("name=\"notes\""));
        QVERIFY(!f.lastRequest.contains("name=\"changes\""));
        // nobody there
        f.server.close();
        c.publish(f.url(), "alm_abc", file, "tally", "");
        QVERIFY(spy.wait(5000));
        QCOMPARE(spy[2][0].toBool(), false);
        QVERIFY(spy[2][3].toString().contains("Could not reach"));
    }

    // With ALMANAC_STORE_URL and ALMANAC_STORE_TOKEN (a real almanac-server, made for the
    // test): the SDK's Tally, packed as Make Package File does, published.
    void live()
    {
        QString url = qEnvironmentVariable("ALMANAC_STORE_URL");
        QString token = qEnvironmentVariable("ALMANAC_STORE_TOKEN");
        if (url.isEmpty() || token.isEmpty()) {
            QSKIP("no ALMANAC_STORE_URL / ALMANAC_STORE_TOKEN");
        }
        Project p;
        QString err;
        QVERIFY2(Project::open(ALMANAC_OS_DIR "/sdk/examples/tally.pda", &p, &err), qPrintable(err));
        QTemporaryDir dir;
        QString file = dir.path() + "/" + p.packageFileName();
        QVERIFY2(p.writePackageFile(file, &err), qPrintable(err));
        StoreClient c;
        QSignalSpy who(&c, &StoreClient::whoamiDone);
        c.whoami(url, token);
        QVERIFY(who.wait(10000));
        QVERIFY2(who[0][0].toBool(), qPrintable(who[0][3].toString()));
        QSignalSpy spy(&c, &StoreClient::published);
        c.publish(url, token, file, p.id, "Count things with a tap.\n\nPublished by Studio's test.");
        QVERIFY(spy.wait(10000));
        QVERIFY2(spy[0][0].toBool(), qPrintable(spy[0][3].toString()));
        qInfo() << "published" << spy[0][1].toString() << spy[0][2].toString();
    }

    // With STUDIO_SHOT=FILE.png: the dialog, for looking at.
    void dialog()
    {
        QString shot = qEnvironmentVariable("STUDIO_SHOT");
        if (shot.isEmpty()) {
            QSKIP("no STUDIO_SHOT");
        }
        Project p;
        QString err;
        QVERIFY(Project::open(ALMANAC_OS_DIR "/sdk/examples/tally.pda", &p, &err));
        PublishDialog d(p, "1.0");
        d.show();
        QTest::qWait(200);
        QVERIFY(d.grab().save(shot));
    }
};

QTEST_MAIN(TestPublish)
#include "test_publish.moc"
