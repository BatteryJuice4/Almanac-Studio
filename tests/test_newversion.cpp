// test_newversion.cpp — the weekly look for a newer Studio (newversion.h), against a fake
// GitHub on this computer: what counts as newer, what is sent (a name, nothing else), when
// it asks, and that it never does before the user said yes.
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest>

#include "newversion.h"

class TestNewVersion : public QObject
{
    Q_OBJECT
    QTcpServer server_;
    QByteArray asked_, answer_;
    int times_ = 0;

    QUrl url() const
    {
        return QUrl(QString("http://127.0.0.1:%1/latest").arg(server_.serverPort()));
    }
    void answer(const QByteArray &status, const QByteArray &body)
    {
        answer_ = "HTTP/1.1 " + status + "\r\nContent-Length: " + QByteArray::number(body.size()) +
                  "\r\nConnection: close\r\n\r\n" + body;
    }

  private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName("almanac-test");
        QCoreApplication::setApplicationName("newversion");
        QCoreApplication::setApplicationVersion("0.7.0");
        QVERIFY(server_.listen(QHostAddress::LocalHost));
        connect(&server_, &QTcpServer::newConnection, this, [this]() {
            QTcpSocket *s = server_.nextPendingConnection();
            connect(s, &QTcpSocket::readyRead, s, [this, s]() {
                asked_ += s->readAll();
                if (asked_.contains("\r\n\r\n")) {
                    times_++;
                    s->write(answer_);
                    s->disconnectFromHost();
                }
            });
        });
    }
    void init()
    {
        QSettings().clear();
        asked_.clear();
        times_ = 0;
    }
    void cleanupTestCase()
    {
        QSettings().clear();
    }

    void versions()
    {
        QVERIFY(NewVersion::newer("v0.8", "0.7.0"));
        QVERIFY(NewVersion::newer("0.10", "0.9.2"));
        QVERIFY(NewVersion::newer("1.0.0", "0.9"));
        QVERIFY(!NewVersion::newer("0.7", "0.7.0"));
        QVERIFY(!NewVersion::newer("0.6.9", "0.7.0"));
        QVERIFY(!NewVersion::newer("0.8-test", "0.7.0"));
        QVERIFY(!NewVersion::newer("nightly", "0.7.0"));
        QVERIFY(!NewVersion::newer("", "0.7.0"));
    }

    void onlyIfWanted()
    {
        answer("404 Not Found", "{}");
        NewVersion v(nullptr, url());
        QSignalSpy none(&v, &NewVersion::none);
        QVERIFY(!NewVersion::asked());
        v.lookIfDue();
        NewVersion::setWanted(false);
        QVERIFY(NewVersion::asked());
        v.lookIfDue();
        QTest::qWait(200);
        QCOMPARE(times_, 0);
        NewVersion::setWanted(true);
        v.lookIfDue();
        QVERIFY(none.wait(5000)); // no release yet
        QCOMPARE(times_, 1);
        v.lookIfDue(); // this week already
        QTest::qWait(200);
        QCOMPARE(times_, 1);
        QSettings().setValue("updates/last", QDateTime::currentDateTimeUtc().addDays(-7));
        v.lookIfDue();
        QVERIFY(none.wait(5000));
        QCOMPARE(times_, 2);
    }

    void finds()
    {
        NewVersion v(nullptr, url());
        QSignalSpy found(&v, &NewVersion::found), none(&v, &NewVersion::none), failed(&v, &NewVersion::failed);
        answer("200 OK", "{\"tag_name\": \"v0.8.1\", \"html_url\": \"https://github.com/BatteryJuice4/Almanac-Studio/releases/tag/v0.8.1\"}");
        v.look();
        QVERIFY(found.wait(5000));
        QCOMPARE(found[0][0].toString(), QString("0.8.1"));
        QVERIFY(found[0][1].toUrl().toString().endsWith("/tag/v0.8.1"));
        // what was sent: no version, no language of the user's
        QVERIFY(asked_.startsWith("GET /latest HTTP/1.1\r\n"));
        QVERIFY(asked_.toLower().contains("user-agent: almanac-studio\r\n"));
        QVERIFY(asked_.toLower().contains("accept-language: en\r\n"));
        QVERIFY(!asked_.contains("0.7"));
        // a page somewhere else isn't opened
        answer("200 OK", "{\"tag_name\": \"v0.9\", \"html_url\": \"https://example.org/get\"}");
        v.look();
        QVERIFY(found.wait(5000));
        QCOMPARE(found[1][1].toUrl(), QUrl("https://github.com/BatteryJuice4/Almanac-Studio/releases"));
        answer("200 OK", "{\"tag_name\": \"v0.7.0\"}");
        v.look();
        QVERIFY(none.wait(5000));
        // trouble: said to who asked, and not counted as this week's look
        QSettings().remove("updates/last");
        answer("500 Oops", "");
        v.look();
        QVERIFY(failed.wait(5000));
        QVERIFY(failed[0][0].toString().contains("500"));
        QVERIFY(!QSettings().contains("updates/last"));
    }
};

QTEST_GUILESS_MAIN(TestNewVersion)
#include "test_newversion.moc"
