// test_package.cpp — icons (PBM read/write as the device reads them), manifests (round
// trip, the device's limits) and the package check.
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QComboBox>
#include <QTableWidget>
#include <QtTest>

#include "langfiles.h"
#include "manifest.h"
#include "manifestdialog.h"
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
        QVERIFY(Manifest::load(path, &back, &err) && back.tracks && !back.mic);
        m.mic = true; // revision 39
        QVERIFY(m.save(path, &err));
        QVERIFY(Manifest::load(path, &back, &err) && back.mic && !back.bluetooth);
        m.bluetooth = true; // revision 50
        QVERIFY(m.save(path, &err));
        QVERIFY(Manifest::load(path, &back, &err) && back.bluetooth);
        m.find = {"log.txt", "*.md"}; // revision 41
        QVERIFY2(m.save(path, &err), qPrintable(err));
        QVERIFY(Manifest::load(path, &back, &err) && back.find == m.find);
        QCOMPARE(o.value("categories").toArray().size(), 2);
        // Languages and names (revision 33), kept in order.
        m.languages = QStringList{"en", "de", "fr"};
        m.names = QJsonObject{{"de", "Zähler"}};
        QVERIFY(m.save(path, &err));
        QVERIFY(Manifest::load(path, &back, &err));
        QCOMPARE(back.languages, (QStringList{"en", "de", "fr"}));
        QCOMPARE(back.names.value("de").toString(), QString("Zähler"));
        QVERIFY(back.problems().isEmpty());
        // The device's parts (revision 37).
        m.uses = QJsonObject{{"location", "needed"}, {"camera", "optional"}};
        QVERIFY(m.save(path, &err));
        QVERIFY(Manifest::load(path, &back, &err));
        QCOMPARE(back.uses, m.uses);
        QVERIFY(back.problems().isEmpty());
        {
            ManifestDialog d(path, "counter"); // App Details keeps them, and drops one set to "Not used"
            QCOMPARE(d.current().uses, m.uses);
            auto *t = d.findChild<QTableWidget *>("uses");
            QVERIFY(t && t->rowCount() == Manifest::features().size());
            for (int r = 0; r < t->rowCount(); r++) {
                if (t->item(r, 0)->data(Qt::UserRole) == "camera") {
                    static_cast<QComboBox *>(t->cellWidget(r, 1))->setCurrentIndex(0);
                }
            }
            QCOMPARE(d.current().uses, (QJsonObject{{"location", "needed"}}));
        }
        m.uses = QJsonObject{{"telepathy", "needed"}, {"nfc", "maybe"}};
        const QString parts = m.problems().join("\n");
        QVERIFY(parts.contains("\"telepathy\" in \"uses\" isn't"));
        QVERIFY(parts.contains("neither \"needed\" nor \"optional\" for nfc"));
        m.uses = QJsonObject();
        // Tags as the device reads them (os/lang.c).
        QCOMPARE(Manifest::normTag("DE_ch"), QString("de-CH"));
        QCOMPARE(Manifest::normTag("sr-latn"), QString("sr-Latn"));
        QVERIFY(Manifest::normTag("german").isEmpty());
        back.languages = QStringList{"en", "german", "de", "DE"};
        back.names = QJsonObject{{"en", "Counter"}, {"xx-yyyy-zzzzzzzzz", "X"},
                                 {"fr", QString(40, 'n')}};
        QString langs = back.problems().join("\n");
        QVERIFY(langs.contains("\"german\" isn't a language tag"));
        QVERIFY(langs.contains("de is listed twice"));
        QVERIFY(langs.contains("the default language, is the app's Name"));
        QVERIFY(langs.contains("in \"names\" isn't a language tag"));
        QVERIFY(langs.contains("name for fr is longer"));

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
        // Find in its files (revision 41).
        write(p.path("a/map.lua"), "return pda.find_target()\n");
        v = checkPackage(p);
        QVERIFY(has(v, PackageIssue::Warning, "a/map.lua", "\"find\""));
        // The microphone (revision 39).
        write(p.path("a/map.lua"), "return pda.mic_open()\n");
        v = checkPackage(p);
        QVERIFY(has(v, PackageIssue::Warning, "a/map.lua", "\"mic\": true"));
        // Bluetooth devices (revision 50).
        write(p.path("a/map.lua"), "return pda.ble_scan('180d')\n");
        v = checkPackage(p);
        QVERIFY(has(v, PackageIssue::Warning, "a/map.lua", "\"bluetooth\": true"));
        // Where it is (revision 37): "uses" says so.
        write(p.path("a/map.lua"), "return pda.location()\n");
        v = checkPackage(p);
        QVERIFY(has(v, PackageIssue::Warning, "a/map.lua", "\"location\""));
        write(p.path("manifest.json"), R"({"name": "Check", "version": "1.0", "api": 1, "net": true,)"
                                       R"( "records": true, "uses": {"location": "optional"}})");
        v = checkPackage(p);
        QVERIFY(!has(v, PackageIssue::Warning, "a/map.lua", "location"));
        QFile::remove(p.path("a/map.lua"));

        QFile::remove(p.path("icon.pbm"));
        QFile::remove(p.path("manifest.json"));
        v = checkPackage(p);
        QVERIFY(has(v, PackageIssue::Warning, "icon.pbm", "generic"));
        QVERIFY(has(v, PackageIssue::Error, "manifest.json", "no manifest.json"));
    }

    void strings()
    {
        // String files (revision 33), read with the device's lang.c.
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY(Project::create(tmp.path(), "fruit", "Fruit", &p, &err));
        write(p.path("main.lua"),
              "local a = pda.tr(\"title\")\nlocal b = pda.tr('apples', 2)\n"
              "local c = pda.tr( \"hello\", name)\nlocal d = pda.tr(\"title\")\n");
        QCOMPARE(langfiles::usedKeys(p), (QStringList{"title", "apples", "hello"}));
        QVERIFY(langfiles::hasKey("apples.one = {1} apple\napples.other = x\n", "apples"));
        QVERIFY(langfiles::hasKey("  title =  Fruit \n", "title"));
        QVERIFY(!langfiles::hasKey("# title = x\n", "title"));

        // No languages: English, and pda.tr without lang/en.txt shows keys.
        QVector<PackageIssue> v = checkPackage(p);
        QVERIFY(has(v, PackageIssue::Warning, "lang/en.txt", "shows each key itself"));

        write(p.path("manifest.json"), R"({"name": "Fruit", "version": "1.0", "api": 1,
                                           "languages": ["en", "de", "pl"]})");
        Manifest m;
        QVERIFY(Manifest::load(p.path("manifest.json"), &m, &err));
        QStringList made = langfiles::addFiles(p, m, &err);
        QVERIFY2(err.isEmpty(), qPrintable(err));
        QCOMPARE(made, (QStringList{"lang/en.txt", "lang/de.txt", "lang/pl.txt"}));
        QFile en(p.path("lang/en.txt"));
        QVERIFY(en.open(QIODevice::ReadOnly));
        QByteArray enText = en.readAll();
        QVERIFY(enText.contains("title = title\n") && enText.contains("apples = apples\n"));
        QFile de(p.path("lang/de.txt"));
        QVERIFY(de.open(QIODevice::ReadOnly));
        QByteArray deText = de.readAll();
        QVERIFY(deText.startsWith("# Fruit, Deutsch."));
        QVERIFY(deText.contains("# title = title\n"));
        // The copies are commented out: every key is still missing there.
        v = checkPackage(p);
        QVERIFY(!has(v, PackageIssue::Warning, "lang/en.txt", ""));
        QVERIFY(has(v, PackageIssue::Warning, "lang/de.txt",
                    "No text for title, apples, hello: shown in English"));

        // The default lacks a key, German has its plurals, Polish a stray line.
        write(p.path("lang/en.txt"), "title = Fruit\napples.one = {1} apple\n"
                                     "apples.other = {1} apples\n");
        write(p.path("lang/de.txt"), "title = Obst\napples.one = {1} Apfel\n"
                                     "apples.other = {1} Äpfel\n");
        write(p.path("lang/pl.txt"), "title = Owoce\njabłka\n");
        write(p.path("lang/fr.txt"), "title = Fruits\n");
        write(p.path("lang/DE.txt.bak"), "");
        v = checkPackage(p);
        QVERIFY(has(v, PackageIssue::Warning, "lang/en.txt", "no text for hello"));
        QVERIFY(!has(v, PackageIssue::Warning, "lang/de.txt", ""));
        QVERIFY(has(v, PackageIssue::Warning, "lang/pl.txt", "Line 2 is neither"));
        QVERIFY(has(v, PackageIssue::Warning, "lang/pl.txt", "No text for apples"));
        QVERIFY(has(v, PackageIssue::Warning, "lang/fr.txt", "never reads the file"));
        write(p.path("lang/pl.txt"), "title = \xff\xfe\n");
        v = checkPackage(p);
        QVERIFY(has(v, PackageIssue::Warning, "lang/pl.txt", "isn't UTF-8"));
        QFile::remove(p.path("lang/pl.txt"));
        v = checkPackage(p);
        QVERIFY(has(v, PackageIssue::Warning, "lang/pl.txt", "see the app in English"));

        // Adding again: only the missing key and the missing file.
        made = langfiles::addFiles(p, m, &err);
        QCOMPARE(made, (QStringList{"lang/en.txt", "lang/pl.txt"}));
        QVERIFY(en.seek(0) || (en.close(), en.open(QIODevice::ReadOnly)));
        QVERIFY(en.readAll().endsWith("apples.other = {1} apples\nhello = hello\n"));
        QVERIFY(langfiles::addFiles(p, m, &err).isEmpty());

        // The OS's own example in five languages is clean.
        Project fruit;
        QVERIFY2(Project::open(ALMANAC_OS_DIR "/sdk/examples/fruit.pda", &fruit, &err),
                 qPrintable(err));
        for (const PackageIssue &i : checkPackage(fruit)) {
            QVERIFY2(!i.file.startsWith("lang/") && i.file != "manifest.json",
                     qPrintable(i.file + ": " + i.message));
        }
    }
};

QTEST_MAIN(TestPackage)
#include "test_package.moc"
