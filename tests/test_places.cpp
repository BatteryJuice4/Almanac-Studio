// test_places.cpp: where Studio finds its files when it was downloaded (places.h).
#include <QtTest>

#include "places.h"

class TestPlaces : public QObject
{
    Q_OBJECT

  private slots:
    void fromSource();
    void packaged();
    void copied();
};

static void put(const QString &path, const QByteArray &text)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(text);
}

static QByteArray get(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// Not packaged: the checkout it was built from.
void TestPlaces::fromSource()
{
    placesInit();
    QVERIFY(QFileInfo::exists(osDir() + "/sdk/include/pda.h"));
    QVERIFY(QFileInfo::exists(studioDir() + "/lessons"));
    QCOMPARE(qEnvironmentVariable("PDA_SIM_ROOT"), osDir());
}

void TestPlaces::packaged()
{
    for (const char *where : {"app|app/share/almanac-studio", "app/usr/bin|app/usr/share/almanac-studio",
                              "A.app/Contents/MacOS|A.app/Contents/Resources/almanac-studio"}) {
        QTemporaryDir t;
        const QStringList w = QString(where).split('|');
        const QString exe = t.path() + '/' + w[0], share = t.path() + '/' + w[1];
        QDir().mkpath(exe);
        QCOMPARE(shareDirOf(exe), QString());
        put(share + "/os/sdk/include/pda.h", "x");
        QCOMPARE(shareDirOf(exe), QString()); // some other folder of that name
        put(share + "/made-from.txt", "1 2\n");
        QCOMPARE(shareDirOf(exe), share);
    }
}

// An AppImage's copy: made once, and again for another version, without what that one no longer has.
void TestPlaces::copied()
{
    QTemporaryDir t;
    const QString from = t.path() + "/from", to = t.path() + "/data/files";
    put(from + "/made-from.txt", "1\n");
    put(from + "/a/b.txt", "one");
    put(from + "/old.txt", "old");
    QFile::setPermissions(from + "/old.txt", QFile::ReadOwner);
    QVERIFY(refreshCopy(from, to));
    QCOMPARE(get(to + "/a/b.txt"), QByteArray("one"));
    put(to + "/a/b.txt", "the user's hand");
    QVERIFY(refreshCopy(from, to)); // the same version: left alone
    QCOMPARE(get(to + "/a/b.txt"), QByteArray("the user's hand"));
    put(from + "/made-from.txt", "2\n");
    QFile::setPermissions(from + "/old.txt", QFile::ReadOwner | QFile::WriteOwner);
    QVERIFY(QFile::remove(from + "/old.txt"));
    QVERIFY(refreshCopy(from, to));
    QCOMPARE(get(to + "/a/b.txt"), QByteArray("one"));
    QVERIFY(!QFileInfo::exists(to + "/old.txt"));
    QVERIFY(!QFileInfo::exists(to + ".new"));
}

QTEST_GUILESS_MAIN(TestPlaces)
#include "test_places.moc"
