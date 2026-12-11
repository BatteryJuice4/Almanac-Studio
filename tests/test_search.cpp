// test_search.cpp — finding text (search.h, findwidgets.h): patterns and matches, the
// project's text files, replacing with groups, the palette's fuzzy matching; the find
// bar on an editor, Find in Files with Replace All, the palette choosing and running.
// STUDIO_SHOT_DIR=<folder> saves pictures of the three.
#include <QDir>
#include <QFile>
#include <QLineEdit>
#include <QListWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "codeeditor.h"
#include "findwidgets.h"
#include "search.h"

namespace
{
bool writeAll(const QString &path, const QByteArray &text)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(text) >= 0;
}

QString readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

void shot(QWidget *w, const char *name)
{
    if (qEnvironmentVariableIsSet("STUDIO_SHOT_DIR")) {
        w->grab().save(qEnvironmentVariable("STUDIO_SHOT_DIR") + "/" + name);
    }
}
} // namespace

class TestSearch : public QObject
{
    Q_OBJECT
  private slots:
    void matching();
    void files();
    void fuzzy();
    void findBar();
    void searchPanel();
    void palette();
};

void TestSearch::matching()
{
    const QString text = "local count = 0\nfunction add(n)\n  count = count + n -- Count\nend\n";
    QString err;
    QRegularExpression re = searchPattern("count", {}, &err);
    QVERIFY(err.isEmpty());
    QList<SearchHit> h = searchText("main.lua", text, re);
    QCOMPARE(h.size(), 4); // case ignored: "Count" too
    QCOMPARE(h[0].line, 1);
    QCOMPARE(h[0].col, 6);
    QCOMPARE(h[1].line, 3);
    QCOMPARE(h[1].col, 2);
    QCOMPARE(h[1].text, QString("  count = count + n -- Count"));
    QCOMPARE(h[3].col, 23);
    QCOMPARE(searchText("m", text, searchPattern("count", {true, false, false})).size(), 3);
    QCOMPARE(searchText("m", "counter count", searchPattern("count", {false, true, false})).size(),
             1);
    QCOMPARE(searchText("m", "a.b axb", searchPattern("a.b", {})).size(),
             1); // plain text: "." is a dot
    QCOMPARE(searchText("m", "a.b axb", searchPattern("a.b", {false, false, true})).size(), 2);
    QVERIFY(!searchPattern("(", {false, false, true}, &err).isValid());
    QVERIFY(!err.isEmpty());
    QCOMPARE(searchText("m", text, searchPattern("count", {}), 2).size(), 2);
    QCOMPARE(searchText("m", "x\r\ny x\r\n", searchPattern("x", {}))[1].text,
             QString("y x")); // CRLF

    int n = 0;
    QCOMPARE(replaceAll("count = count + 1", searchPattern("count", {}), "total", false, &n),
             QString("total = total + 1"));
    QCOMPARE(n, 2);
    QCOMPARE(replaceAll("f(a, b)", searchPattern("(\\w), (\\w)", {false, false, true}), "\\2, \\1",
                        true),
             QString("f(b, a)"));
    QCOMPARE(replaceAll("a\\1", searchPattern("a", {}), "\\1", false),
             QString("\\1\\1")); // plain: as typed
}

void TestSearch::files()
{
    QTemporaryDir tmp;
    QVERIFY(writeAll(tmp.path() + "/main.lua", "x"));
    QVERIFY(writeAll(tmp.path() + "/src/lib.rs", "x"));
    QVERIFY(writeAll(tmp.path() + "/build/sim/out.c", "x"));
    QVERIFY(writeAll(tmp.path() + "/target/debug/a.rs", "x"));
    QVERIFY(writeAll(tmp.path() + "/.git/config", "x"));
    QVERIFY(writeAll(tmp.path() + "/icon.png", QByteArray("\x89PNG\r\n\x1a\n\0\0\0", 11)));
    QCOMPARE(searchableFiles(tmp.path()), QStringList({"main.lua", "src/lib.rs"}));
}

void TestSearch::fuzzy()
{
    QVERIFY(fuzzyScore("rt", "Run ▸ Run Tests") > 0);
    QCOMPARE(fuzzyScore("xyz", "Run Tests"), -1);
    QCOMPARE(fuzzyScore("", "anything"), 0);
    // word starts and runs of letters beat scattered letters
    QVERIFY(fuzzyScore("run", "Run ▸ Run") > fuzzyScore("run", "Debug ▸ Return now"));
    QVERIFY(fuzzyScore("main", "src/main.c") > fuzzyScore("main", "src/forms/mainly_other.rs"));
    QVERIFY(fuzzyScore("ff", "Edit ▸ Find in Files...") >
            fuzzyScore("ff", "File ▸ Preferences..."));
}

void TestSearch::findBar()
{
    QWidget box;
    auto *lay = new QVBoxLayout(&box);
    auto *ed = new CodeEditor(QStringLiteral("/nowhere/main.lua"));
    ed->setPlainText("local count = 0\nfunction add(n)\n  count = count + n\nend\n");
    auto *bar = new FindBar;
    lay->addWidget(ed);
    lay->addWidget(bar);
    box.resize(560, 260);
    box.show();
    bar->setEditor(ed);
    bar->open(false);
    QVERIFY(bar->isVisible());
    bar->query()->setText("count"); // as typed: the first match chosen
    QCOMPARE(ed->textCursor().selectedText(), QString("count"));
    QCOMPARE(ed->textCursor().selectionStart(), 6);
    QCOMPARE(bar->countText(), QString("1 of 3"));
    QVERIFY(bar->find());
    QCOMPARE(bar->countText(), QString("2 of 3"));
    QVERIFY(bar->find(true));
    QVERIFY(bar->find(true)); // wraps to the last
    QCOMPARE(bar->countText(), QString("3 of 3"));
    // the highlights: one extra selection per match (plus the current line)
    int marks = 0;
    for (const auto &s : ed->extraSelections()) {
        marks += s.cursor.selectedText() == "count";
    }
    QCOMPARE(marks, 3);
    shot(&box, "findbar.png");

    bar->open(true);
    bar->replacement()->setText("total");
    bar->query()->setText("count");
    ed->moveCursor(QTextCursor::Start);
    QVERIFY(bar->find()); // the first
    bar->replaceOne();    // the chosen one, then on to the next
    QCOMPARE(ed->toPlainText(),
             QString("local total = 0\nfunction add(n)\n  count = count + n\nend\n"));
    QCOMPARE(bar->replaceAll(), 2);
    QCOMPARE(ed->toPlainText(),
             QString("local total = 0\nfunction add(n)\n  total = total + n\nend\n"));
    ed->undo(); // Replace All is one step
    QCOMPARE(ed->toPlainText(),
             QString("local total = 0\nfunction add(n)\n  count = count + n\nend\n"));
    bar->query()->setText("(");
    bar->toggles()->setOptions({false, false, true});
    QCOMPARE(bar->countText(), QString("bad pattern"));
    bar->close();
    QVERIFY(!bar->isVisible());
}

void TestSearch::searchPanel()
{
    QTemporaryDir tmp;
    QVERIFY(writeAll(tmp.path() + "/main.lua", "local count = 0\nprint(count)\n"));
    QVERIFY(writeAll(tmp.path() + "/lib/util.lua", "-- count things\nreturn {}\n"));
    QVERIFY(writeAll(tmp.path() + "/README.md", "Nothing here.\n"));
    SearchPanel p;
    p.resize(520, 300);
    p.setRoot(tmp.path());
    // main.lua is "open" with an unsaved edit: the search sees the editor's text
    QString openText = "local count = 0\nprint(count)\ncount = 2\n";
    p.setOpenText([&](const QString &rel) { return rel == "main.lua" ? openText : QString(); });
    QMap<QString, QString> written;
    p.setWriter([&](const QString &rel, const QString &text) {
        if (rel == "main.lua") {
            openText = text;
        } else {
            QFile f(tmp.path() + "/" + rel);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                return false;
            }
            f.write(text.toUtf8());
        }
        written[rel] = text;
        return true;
    });
    p.focusQuery("count");
    QCOMPARE(p.hits().size(), 4);
    QCOMPARE(p.results()->topLevelItemCount(), 2);
    QCOMPARE(p.results()->topLevelItem(0)->text(0), QString("lib/util.lua  (1)"));
    QCOMPARE(p.results()->topLevelItem(1)->childCount(), 3);
    QString rel;
    int line = 0, col = 0, len = 0;
    connect(&p, &SearchPanel::openHit, this, [&](const QString &r, int l, int c, int n) {
        rel = r;
        line = l;
        col = c;
        len = n;
    });
    emit p.results()->itemClicked(p.results()->topLevelItem(1)->child(2), 0);
    QCOMPARE(rel, QString("main.lua"));
    QCOMPARE(line, 3);
    QCOMPARE(col, 0);
    QCOMPARE(len, 5);
    p.show();
    QTest::qWait(50);
    shot(&p, "findinfiles.png");

    p.replacement()->setText("total");
    QCOMPARE(p.replaceAll(), 4);
    QCOMPARE(openText, QString("local total = 0\nprint(total)\ntotal = 2\n"));
    QCOMPARE(readAll(tmp.path() + "/lib/util.lua"), QString("-- total things\nreturn {}\n"));
    QVERIFY(!written.contains("README.md"));
    QCOMPARE(p.hits().size(), 0); // searched again: none left

    p.toggles()->setOptions({false, false, true});
    p.query()->setText("(");
    p.search();
    QCOMPARE(p.hits().size(), 0);
}

void TestSearch::palette()
{
    QWidget host;
    host.resize(700, 500);
    host.show();
    CommandPalette pal(&host);
    QString ran;
    int line = 0;
    pal.setEntries({{"Run ▸ Run", "F5", [&]() { ran = "run"; }, true},
                    {"Run ▸ Run Tests", "Ctrl+F5", [&]() { ran = "tests"; }, true},
                    {"Edit ▸ Find in Files...", "Ctrl+Shift+F", [&]() { ran = "fif"; }, true},
                    {"main.lua", QString(), [&]() { ran = "main.lua"; }, false},
                    {"forms/main.form", QString(), [&]() { ran = "form"; }, false}});
    pal.setGoToLine([&](int n) { line = n; });
    pal.popup(">");
    QCOMPARE(pal.list()->count(), 3); // the commands
    pal.filter()->setText(">tests");
    QCOMPARE(pal.list()->count(), 1);
    QVERIFY(pal.list()->item(0)->text().startsWith("Run ▸ Run Tests"));
    shot(&pal, "palette.png");
    QVERIFY(pal.runChosen());
    QCOMPARE(ran, QString("tests"));
    QVERIFY(!pal.isVisible());

    pal.popup(QString()); // files
    QCOMPARE(pal.list()->count(), 2);
    pal.filter()->setText("mlua");
    QCOMPARE(pal.list()->count(), 1);
    QVERIFY(pal.runChosen());
    QCOMPARE(ran, QString("main.lua"));

    pal.popup(":");
    pal.filter()->setText(":42");
    QCOMPARE(pal.list()->count(), 1);
    QVERIFY(pal.runChosen());
    QCOMPARE(line, 42);

    pal.popup(">");
    pal.filter()->setText(">zzz");
    QCOMPARE(pal.list()->count(), 0);
    QVERIFY(!pal.runChosen());
}

QTEST_MAIN(TestSearch)
#include "test_search.moc"
