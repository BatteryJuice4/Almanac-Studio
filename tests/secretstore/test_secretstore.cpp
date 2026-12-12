// The system's real password store, with made-up keys. Only when ALMANAC_TEST_SECRETS=1.
#include "secretstore.h"

#include <QTest>
#include <QUuid>

class TestSecretStore : public QObject
{
    Q_OBJECT
    const QString id_ = "test-" + QUuid::createUuid().toString(QUuid::WithoutBraces);

    QString set(const QString &owner, const QString &name, const QString &value)
    {
        QString why = "no answer";
        bool over = false;
        SecretStore::set(owner, name, value, this, [&](const QString &e) {
            why = e;
            over = true;
        });
        return QTest::qWaitFor([&]() { return over; }, 20000) ? why : "no answer";
    }
    // the value, or "! " and what failed
    QString get(const QString &owner, const QString &name)
    {
        QString got;
        bool over = false;
        SecretStore::get(owner, name, this, [&](const QString &v, const QString &e) {
            got = e.isEmpty() ? v : "! " + e;
            over = true;
        });
        return QTest::qWaitFor([&]() { return over; }, 20000) ? got : "! no answer";
    }

private slots:
    void initTestCase()
    {
        if (qEnvironmentVariable("ALMANAC_TEST_SECRETS") != "1") {
            QSKIP("ALMANAC_TEST_SECRETS is not 1: the real password store is left alone");
        }
    }

    void cleanupTestCase()
    {
        SecretStore::clear(id_);
        SecretStore::clear(id_ + "/b");
    }

    void keeps()
    {
        QCOMPARE(get(id_, "key"), QString()); // none: no value, and no failure
        QCOMPARE(set(id_, "key", QString::fromUtf8("sécret 1\n✓")), QString());
        QCOMPARE(get(id_, "key"), QString::fromUtf8("sécret 1\n✓"));
        QCOMPARE(set(id_, "key", "two"), QString()); // in place of the first
        QCOMPARE(get(id_, "key"), QString("two"));
        QCOMPARE(set(id_, "long", QString(2000, 'x')), QString());
        QCOMPARE(get(id_, "long").size(), 2000);
        // each owner has its own, even one whose name starts the same
        QCOMPARE(set(id_ + "/b", "key", "other"), QString());
        QCOMPARE(get(id_, "key"), QString("two"));
        QCOMPARE(set(id_, "long", QString()), QString()); // forgotten
        QCOMPARE(get(id_, "long"), QString());
        QCOMPARE(set(id_, "long", QString()), QString()); // and again: nothing to do
        // a plugin is removed: all of its keys, nobody else's
        QCOMPARE(set(id_, "second", "2"), QString());
        SecretStore::clear(id_);
        QTRY_COMPARE_WITH_TIMEOUT(get(id_, "second"), QString(), 10000);
        QCOMPARE(get(id_, "key"), QString());
        QCOMPARE(get(id_ + "/b", "key"), QString("other"));
    }

    void contextGone() // no answer to somebody who is no longer there
    {
        bool called = false;
        auto *gone = new QObject;
        SecretStore::get(id_, "key", gone, [&](const QString &, const QString &) { called = true; });
        delete gone;
        QTest::qWait(1500);
        QVERIFY(!called);
    }
};

QTEST_GUILESS_MAIN(TestSecretStore)
#include "test_secretstore.moc"
