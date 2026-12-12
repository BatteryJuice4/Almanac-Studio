// test_examples.cpp — the examples list (examples.h) and the Project Manager's language
// filter, with a fake Rust SDK ($ALMANAC_RUST_SDK).
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QListWidget>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include "examples.h"
#include "projectmanager.h"

namespace
{
void write(const QString &path, const QByteArray &text)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(text);
}

const QByteArray kMemberToml = "[package]\n"
                               "name = \"birds\"\n"
                               "description = \"Birds in Rust\"\n"
                               "version.workspace = true\n"
                               "edition.workspace = true\n"
                               "license.workspace = true\n"
                               "publish = false\n\n"
                               "[lib]\npath = \"src/lib.rs\"\n\n"
                               "[dependencies]\npda = { path = \"../../pda\" }\n";

// A Rust app in the fake SDK.
void rustApp(const QString &dir, const QByteArray &name, const QByteArray &about)
{
    write(dir + "/Cargo.toml", kMemberToml);
    write(dir + "/manifest.json",
          "{\"name\": \"" + name + "\", \"version\": \"1.0\", \"native\": \"app.bin\"}");
    write(dir + "/src/lib.rs", "//! " + name + ": " + about + "\n//! More words.\n#![no_std]\n");
}
} // namespace

class TestExamples : public QObject
{
    Q_OBJECT
    QTemporaryDir sdk_;

  private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();
        write(sdk_.path() + "/Cargo.toml",
              "[workspace]\nmembers = []\n\n[workspace.package]\n"
              "version = \"0.1.0\"\nedition = \"2021\"\nlicense = \"MIT\"\n");
        write(sdk_.path() + "/pda/Cargo.toml", "[package]\nname = \"pda\"\n");
        rustApp(sdk_.path() + "/tests/birds.pda", "Birds",
                "a test app for two sides (pda.h revision 27). Not this.");
        rustApp(sdk_.path() + "/examples/hedge.pda", "Hedge", "an original maze game, in Rust");
        qputenv("ALMANAC_RUST_SDK", sdk_.path().toUtf8());
    }

    void cleanupTestCase()
    {
        QSettings().clear();
    }

    void describes()
    {
        QCOMPARE(describeSource("-- Tiles: slide the numbered tiles into order, 1 at the top left "
                                "and the gap at the\n"
                                "-- bottom right. Tap a tile.\nlocal app = {}\n"),
                 QString("Slide the numbered tiles into order, 1 at the top left and the gap at "
                         "the bottom right."));
        QCOMPARE(
            describeSource(
                "/* Tally in C: the tutorial's app (sdk/examples/tally.pda) as a native app. It\n"
                " * draws.\n */\n#include <pda.h>\n"),
            QString("The tutorial's app (sdk/examples/tally.pda) as a native app."));
        QCOMPARE(
            describeSource("//! Birds: a test app for revision 27 (two sides).\n//!\n//! Later.\n"),
            QString("A test app for revision 27 (two sides)."));
        QCOMPARE(describeSource("local x = 1\n"), QString());
    }

    void standaloneToml()
    {
        QString t = standaloneCargoToml(QString::fromUtf8(kMemberToml),
                                        sdk_.path() + "/tests/birds.pda", sdk_.path());
        QVERIFY(t.contains("version = \"0.1.0\"\n"));
        QVERIFY(t.contains("edition = \"2021\"\n"));
        QVERIFY(t.contains("license = \"MIT\"\n"));
        QVERIFY(!t.contains(".workspace"));
        QVERIFY(t.contains("path = \"src/lib.rs\"")); // the package's own paths stay
        QVERIFY(t.contains("pda = { path = \"" + QDir::cleanPath(sdk_.path() + "/pda") + "\" }"));
        QVERIFY(t.trimmed().endsWith("[workspace]"));
        // made standalone twice: the same
        QCOMPARE(standaloneCargoToml(t, "/elsewhere", sdk_.path()), t);
    }

    void listsAllThree()
    {
        QCOMPARE(rustSdkDir(), QDir::cleanPath(sdk_.path()));
        const QList<Example> all = listExamples();
        int lua = 0, c = 0, rust = 0, plugins = 0;
        int last = 0;
        for (const Example &e : all) {
            int order = e.plugin ? 3 : e.lang == Project::Lang::Lua ? 0 : e.lang == Project::Lang::C ? 1 : 2;
            QVERIFY(order >= last); // Lua, then C, then Rust, then plugins
            last = order;
            if (e.plugin) {
                plugins++;
                continue;
            }
            (e.lang == Project::Lang::Lua ? lua : e.lang == Project::Lang::C ? c : rust)++;
            QVERIFY(!e.dir.endsWith("crash.pda"));
        }
        QVERIFY(lua >= 5);
        QVERIFY(c >= 1);
        QCOMPARE(rust, 2);
        QCOMPARE(plugins, 3);
        Example birds, hedge;
        QVERIFY(exampleAt(sdk_.path() + "/tests/birds.pda", &birds));
        QVERIFY(exampleAt(sdk_.path() + "/examples/hedge.pda", &hedge));
        QCOMPARE(birds.copyId, QString("birds-rs")); // the OS has a Lua Birds
        QCOMPARE(hedge.copyId, QString("hedge"));
        QCOMPARE(birds.about, QString("A test app for two sides (pda.h revision 27)."));
        Example words; // a plugin's copy: its folder has no ".pda"
        QVERIFY(exampleAt(QFileInfo(__FILE__).path() + "/../plugins/examples/wordcount", &words));
        QTemporaryDir made;
        QString target, why;
        for (int i = 0; i < 2; i++) {
            QVERIFY2(copyExample(words, made.path(), &target, &why, i == 1), qPrintable(why));
            QCOMPARE(target, made.path() + (i ? "/wordcount-2" : "/wordcount"));
        }
        QVERIFY(exampleCopied(words, made.path()));
        Example luaBirds;
        QVERIFY(exampleAt(QStringLiteral(ALMANAC_OS_DIR "/sdk/examples/birds.pda"), &luaBirds));
        QCOMPARE(luaBirds.copyId, QString("birds"));
    }

    void copiesRust()
    {
        QTemporaryDir out;
        Example birds;
        QVERIFY(exampleAt(sdk_.path() + "/tests/birds.pda", &birds));
        QString target, err;
        QVERIFY2(copyExample(birds, out.path(), &target, &err), qPrintable(err));
        QCOMPARE(target, out.path() + "/birds-rs.pda");
        Project p;
        QVERIFY(Project::open(target, &p, &err));
        QCOMPARE(p.lang, Project::Lang::Rust);
        QCOMPARE(p.id, QString("birds-rs"));
        QFile f(target + "/Cargo.toml");
        QVERIFY(f.open(QIODevice::ReadOnly));
        QByteArray toml = f.readAll();
        QVERIFY(toml.contains("[workspace]"));
        QVERIFY(!toml.contains("../../pda"));
        f.close();
        // a second time keeps the user's copy
        write(target + "/src/lib.rs", "// changed\n");
        QVERIFY(copyExample(birds, out.path(), &target, &err));
        QFile lib(target + "/src/lib.rs");
        QVERIFY(lib.open(QIODevice::ReadOnly));
        QCOMPARE(lib.readAll(), QByteArray("// changed\n"));
    }

    void filters()
    {
        ProjectManager m;
        auto *list = m.findChild<QListWidget *>();
        m.showExamples(true);
        auto selectable = [list]() {
            int n = 0;
            for (int i = 0; i < list->count(); ++i) {
                n += (list->item(i)->flags() & Qt::ItemIsSelectable) ? 1 : 0;
            }
            return n;
        };
        QCOMPARE(m.language(), -1);
        QVERIFY(!(list->item(0)->flags() & Qt::ItemIsSelectable)); // the "Lua (n)" heading
        int every = selectable();
        QCOMPARE(list->count(), every + 4); // four headings: the languages and plugins
        m.setLanguage(int(Project::Lang::Rust));
        QCOMPARE(list->count(), 2); // no headings when one language is shown
        QCOMPARE(list->currentItem()->data(Qt::UserRole).toString(),
                 QDir::cleanPath(sdk_.path() + "/tests/birds.pda")); // by name
        QCOMPARE(QSettings().value("manager/lang").toInt(), int(Project::Lang::Rust));
        m.setLanguage(int(Project::Lang::Lua));
        QVERIFY(selectable() >= 5 && selectable() < every);
        if (qEnvironmentVariableIsSet("STUDIO_EX_SHOT")) {
            m.setLanguage(-1);
            m.resize(1000, 640);
            m.show();
            QVERIFY(QTest::qWaitForWindowExposed(&m));
            m.grab().save(qEnvironmentVariable("STUDIO_EX_SHOT"));
        }

        // no Rust SDK: Rust shows how to get one
        qputenv("ALMANAC_RUST_SDK", "/no/such/sdk");
        ProjectManager none;
        none.showExamples(true);
        none.setLanguage(int(Project::Lang::Rust));
        auto *list2 = none.findChild<QListWidget *>();
        QCOMPARE(list2->count(), 0);
        bool told = false;
        for (QLabel *l : none.findChildren<QLabel *>()) {
            told = told || l->text().contains("Almanac Rust SDK");
        }
        QVERIFY(told);
        qputenv("ALMANAC_RUST_SDK", sdk_.path().toUtf8());
        QSettings().clear();
    }

    // Copy Again: a fresh copy beside the first, numbered, its name told apart.
    void copyAgain()
    {
        QTemporaryDir parent;
        Example e;
        QVERIFY(exampleAt(QStringLiteral(ALMANAC_OS_DIR "/sdk/examples/tally.pda"), &e));
        QString target, err;
        QVERIFY(!exampleCopied(e, parent.path()));
        QVERIFY2(copyExample(e, parent.path(), &target, &err), qPrintable(err));
        QCOMPARE(target, parent.path() + "/tally.pda");
        QVERIFY(exampleCopied(e, parent.path()));
        write(target + "/main.lua", "-- mine\n"); // the user's changes stay
        QVERIFY(copyExample(e, parent.path(), &target, &err));
        QCOMPARE(target, parent.path() + "/tally.pda");
        QVERIFY(copyExample(e, parent.path(), &target, &err, true));
        QCOMPARE(target, parent.path() + "/tally-2.pda");
        Project two;
        QVERIFY(Project::open(target, &two, &err));
        QCOMPARE(two.name, QString("Tally 2"));
        QVERIFY(QFile(target + "/main.lua").size() > 100); // the example's, not the changed one
        QVERIFY(copyExample(e, parent.path(), &target, &err, true));
        QCOMPARE(target, parent.path() + "/tally-3.pda");
    }

    // Pictures of an example from the tests that run it.
    void previews()
    {
        const QString os = QStringLiteral(ALMANAC_OS_DIR);
        Example e;
        QVERIFY(exampleAt(os + "/sdk/examples/tally.pda", &e));
        QStringList p = examplePictures(e, false);
        QVERIFY(p.size() >= 3);
        QCOMPARE(p[0], os + "/sdk/examples/tests/ref/tally_start.png"); // the SDK's own test first
        QVERIFY(p.contains(os + "/tests/ui/ref/tally_laps_mono.png"));
        QVERIFY(examplePictures(e, true).contains(os + "/tests/ui/ref/tally_laps_color.png"));
        QCOMPARE(examplePictures(e, false, 2).size(), 2);
        QVERIFY(exampleAt(os + "/sdk/examples/tally-c.pda", &e)); // C: tests/ui/tallyc.txt
        p = examplePictures(e, false);
        QVERIFY(!p.isEmpty());
        QCOMPARE(p[0], os + "/tests/ui/ref/tally_start_mono.png");

        // Rust: the SDK's tests/<name>.txt with its own pictures; else the Lua twin's
        write(sdk_.path() + "/tests/hedge.txt",
              "copydir @PKG@ /sd/PDA/apps/hedge.pda\nwait 100\ncheck hedge_x\n"
              "app hedge   # starts\ncheck hedge_a\ncheck hedge_gone\n"
              "key home\ncheck hedge_b\n");
        QImage img(4, 4, QImage::Format_RGB32);
        img.fill(Qt::white);
        QDir().mkpath(sdk_.path() + "/tests/ref");
        for (const char *n : {"hedge_x", "hedge_a", "hedge_b"}) {
            QVERIFY(img.save(sdk_.path() + "/tests/ref/" + n + ".png"));
        }
        QVERIFY(exampleAt(sdk_.path() + "/examples/hedge.pda", &e));
        QCOMPARE(examplePictures(e, false), QStringList{sdk_.path() + "/tests/ref/hedge_a.png"});
        QVERIFY(exampleAt(sdk_.path() + "/tests/birds.pda", &e));
        p = examplePictures(e, false);
        QVERIFY(!p.isEmpty());
        QCOMPARE(p[0], os + "/tests/ui/ref/birds_list_mono.png");

        // shown beside the list
        ProjectManager m;
        m.showExamples(true);
        m.setLanguage(int(Project::Lang::Lua));
        auto *list = m.findChild<QListWidget *>();
        for (int i = 0; i < list->count(); i++) {
            if (list->item(i)->data(Qt::UserRole).toString().endsWith("/tally.pda")) {
                list->setCurrentRow(i);
            }
        }
        bool shown = false;
        for (QLabel *l : m.findChildren<QLabel *>()) {
            shown = shown ||
                    l->text() ==
                        QString("1 of %1").arg(
                            examplePictures(Example{os + "/sdk/examples/tally.pda"}, false).size());
        }
        QVERIFY(shown);
        QSettings().clear();
    }
};

QTEST_MAIN(TestExamples)
#include "test_examples.moc"
