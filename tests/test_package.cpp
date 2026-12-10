// test_package.cpp — icons (PBM read/write as the device reads them), manifests (round
// trip, the device's limits) and the package check.
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include "manifest.h"
#include "packagecheck.h"
#include "pbmicon.h"
#include "project.h"

namespace
{
void write(const QString &path, const QByteArray &data)
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(data);
}
bool has(const QVector<PackageIssue> &v, PackageIssue::Level level, const QString &file,
         const QString &text)
{
    for (const PackageIssue &i : v) {
        if (i.level == level && i.file == file && i.message.contains(text)) {
            return true;
        }
    }
    return false;
}
} // namespace

class TestPackage : public QObject
{
    Q_OBJECT
  private slots:
    void iconRoundTrip()
    {
        PbmIcon a(32, 32);
        for (int i = 0; i < 32; i++) {
            a.set(i, i, true);
            a.set(31 - i, i, true);
        }
        QByteArray pbm = a.toPbm();
        QVERIFY(pbm.size() <= PbmIcon::kFileMax); // a full 32 x 32 fits the device's read
        PbmIcon b;
        QString err;
        QVERIFY2(PbmIcon::parse(pbm, &b, &err), qPrintable(err));
        QVERIFY(a == b);
    }

    void iconFormats()
    {
        PbmIcon i;
        QString err;
        // Plain with spaces and a comment, as hand-written files are.
        QVERIFY(PbmIcon::parse("P1\n# x\n3 2\n1 0 1\n0 1 0\n", &i, &err));
        QCOMPARE(i.width(), 3);
        QVERIFY(i.ink(0, 0) && !i.ink(1, 0) && i.ink(1, 1));
        // Raw P4: 10 x 2, two bytes a row.
        QByteArray raw = "P4\n10 2\n";
        raw += char(0x80);
        raw += char(0x40);
        raw += char(0x00);
        raw += char(0xC0);
        QVERIFY(PbmIcon::parse(raw, &i, &err));
        QVERIFY(i.ink(0, 0) && i.ink(9, 0) && !i.ink(1, 0) && i.ink(8, 1) && i.ink(9, 1));
        // The device's icons from the SDK examples all read.
        for (const char *ex : {"tally", "tiles", "units", "hello"}) {
            QFile f(QString(ALMANAC_OS_DIR "/sdk/examples/%1.pda/icon.pbm").arg(ex));
            if (f.open(QIODevice::ReadOnly)) {
                QVERIFY2(PbmIcon::parse(f.readAll(), &i, &err), ex);
            }
        }
        // What the device refuses.
        QVERIFY(!PbmIcon::parse("P2\n2 2\n", &i, &err));
        QVERIFY(!PbmIcon::parse("P1\n33 1\n", &i, &err));
        QVERIFY(!PbmIcon::parse("P1\n2 2\n1 0 1\n", &i, &err));                    // cut short
        QVERIFY(!PbmIcon::parse("P1\n32 32\n" + QByteArray(1200, '0'), &i, &err)); // too big
    }

    void iconEdits()
    {
        PbmIcon i(4, 4);
        i.set(1, 1, true);
        i.flood(0, 0, true);
        QVERIFY(i.ink(3, 3) && i.ink(1, 1));
        i.invert();
        QVERIFY(!i.ink(0, 0));
        i.clear();
        i.set(0, 0, true);
        i.shift(1, 2);
        QVERIFY(i.ink(1, 2) && !i.ink(0, 0));
        i.resize(8, 8); // stays centred: moves by 2
        QCOMPARE(i.width(), 8);
        QVERIFY(i.ink(3, 4));
        QImage img = i.toImage(true);
        QCOMPARE(img.size(), QSize(32, 32));
        QCOMPARE(img.pixel(12 + 3, 12 + 4), qRgb(255, 255, 255)); // selected: white ink
    }

    void bits()
    {
        PbmIcon a(10, 3);
        a.set(0, 0, true);
        a.set(9, 0, true);
        a.set(8, 2, true);
        QByteArray b = a.toBits();
        QCOMPARE(b.size(), 6); // two bytes a row
        QCOMPARE((uchar)b[0], (uchar)0x80);
        QCOMPARE((uchar)b[1], (uchar)0x40);
        QCOMPARE((uchar)b[5], (uchar)0x80);
        QVERIFY(PbmIcon::fromBits(b, 10, 3) == a);
        QCOMPARE(PbmIcon(100, 100).width(), 100); // images may be bigger than icons
    }

    void manifest()
    {
        QTemporaryDir tmp;
        QString path = tmp.path() + "/manifest.json";
        write(path, R"({"name": "Tally", "version": "1.2", "api": 1, "author": "Me",
                        "categories": ["Utilities", "Games"], "screen": "any",
                        "homepage": "x"})");
        Manifest m;
        QString err;
        QVERIFY2(Manifest::load(path, &m, &err), qPrintable(err));
        QCOMPARE(m.name, QString("Tally"));
        QCOMPARE(m.categories, (QStringList{"Utilities", "Games"}));
        QVERIFY(m.anyScreen);
        QVERIFY(!m.net);
        QVERIFY(m.problems().isEmpty());
        m.name = "Counter";
        m.anyScreen = false;
        QVERIFY(m.save(path, &err));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        QCOMPARE(o.value("name").toString(), QString("Counter"));
        QCOMPARE(o.value("homepage").toString(), QString("x")); // unknown keys kept
        QVERIFY(!o.contains("screen"));
        QVERIFY(!o.contains("net"));
        m.net = true; // revision 29
        QVERIFY(m.save(path, &err));
        Manifest back;
        QVERIFY(Manifest::load(path, &back, &err) && back.net && !back.records);
        m.records = true; // revision 31
        QVERIFY(m.save(path, &err));
        QVERIFY(Manifest::load(path, &back, &err) && back.records && !back.tracks);
        m.tracks = true; // revision 32
        QVERIFY(m.save(path, &err));
        QVERIFY(Manifest::load(path, &back, &err) && back.tracks);
        QCOMPARE(o.value("categories").toArray().size(), 2);

        // The device's limits and checks (pkg_category_ok from the OS itself).
        m.name = QString(40, 'n');
        m.api = Manifest::currentApi() + 1;
        m.categories = QStringList{"All", " Pad", "Games", "games", "A", "B"};
        QString all = m.problems().join("\n");
        QVERIFY(all.contains("name is longer"));
        QVERIFY(all.contains("won't list"));
        QVERIFY(all.contains("\"All\" can't be"));
        QVERIFY(all.contains("\" Pad\" can't be"));
        QVERIFY(all.contains("\"games\" is listed twice"));
        QVERIFY(all.contains("first 4"));
        write(path, "[1, 2]");
        QVERIFY(!Manifest::load(path, &m, &err));
    }

    void check()
    {
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY(Project::create(tmp.path(), "chk", "Check", &p, &err));
        QVERIFY(checkPackage(p).isEmpty()); // the template is clean

        write(p.path("icon.pbm"), "P1\n8 8\n" + QByteArray(64, '0'));
        write(p.path("manifest.json"), R"({"name": "Check", "version": "1.0"})");
        QDir(p.dir).mkpath("a/b/c/d");
        write(p.path("a/b/c/ok.lua"), "return {}\n"); // 3 levels: fine
        write(p.path("a/b/c/d/deep.lua"), "return {}\n");
        write(p.path("a/bad.lua"), "local = 1\n");
        QVector<PackageIssue> v = checkPackage(p);
        QVERIFY(has(v, PackageIssue::Warning, "icon.pbm", "24 x 24"));
        QVERIFY(has(v, PackageIssue::Error, "manifest.json", "won't list"));
        QVERIFY(has(v, PackageIssue::Error, "a/b/c/d/deep.lua", "3 levels"));
        QVERIFY(!has(v, PackageIssue::Error, "a/b/c/ok.lua", "levels"));
        QVERIFY(has(v, PackageIssue::Error, "a/bad.lua", "chk/a/bad.lua:1:"));

        // A settings page (revision 19): a good one passes, a broken one is an error.
        write(p.path("manifest.json"),
              R"({"name": "Check", "version": "1.0", "api": 1, "settings": [)"
              R"({"key": "on", "label": "On", "type": "switch", "default": true}]})");
        v = checkPackage(p);
        QVERIFY(!has(v, PackageIssue::Error, "manifest.json", "settings"));
        write(p.path("manifest.json"),
              R"({"name": "Check", "version": "1.0", "api": 1, "settings": [)"
              R"({"key": "c", "label": "C", "type": "choice", "items": ["one"]}]})");
        v = checkPackage(p);
        QVERIFY(has(v, PackageIssue::Error, "manifest.json", "settings"));

        // The network (revision 29): calls without "net": true are a warning.
        write(p.path("a/web.lua"), "return pda.fetch('https://example.org')\n");
        write(p.path("manifest.json"), R"({"name": "Check", "version": "1.0", "api": 1})");
        v = checkPackage(p);
        QVERIFY(has(v, PackageIssue::Warning, "a/web.lua", "\"net\": true"));
        write(p.path("manifest.json"),
              R"({"name": "Check", "version": "1.0", "api": 1, "net": true})");
        v = checkPackage(p);
        QVERIFY(!has(v, PackageIssue::Warning, "a/web.lua", "net"));
        // The records (revision 31): the same.
        write(p.path("a/sync.lua"), "return pda.records('contact')\n");
        v = checkPackage(p);
        QVERIFY(has(v, PackageIssue::Warning, "a/sync.lua", "\"records\": true"));
        write(p.path("manifest.json"),
              R"({"name": "Check", "version": "1.0", "api": 1, "net": true, "records": true})");
        v = checkPackage(p);
        QVERIFY(!has(v, PackageIssue::Warning, "a/sync.lua", "records"));
        QFile::remove(p.path("a/sync.lua"));
        // The GPS tracks (revision 32): only the "track" kind needs it.
        write(p.path("a/map.lua"),
              "local m = pda.documents('map')\nlocal t = pda.read_document( \"track\", n)\n");
        v = checkPackage(p);
        QVERIFY(has(v, PackageIssue::Warning, "a/map.lua", "\"tracks\": true"));
        write(p.path("a/map.lua"), "local m = pda.documents('map')\n");
        v = checkPackage(p);
        QVERIFY(!has(v, PackageIssue::Warning, "a/map.lua", "tracks"));
        QFile::remove(p.path("a/map.lua"));

        QFile::remove(p.path("icon.pbm"));
        QFile::remove(p.path("manifest.json"));
        v = checkPackage(p);
        QVERIFY(has(v, PackageIssue::Warning, "icon.pbm", "generic"));
        QVERIFY(has(v, PackageIssue::Error, "manifest.json", "no manifest.json"));
    }
};

QTEST_GUILESS_MAIN(TestPackage)
#include "test_package.moc"
