// test_lsp.cpp — code help (lsp.h) against the real servers: clangd on a C project before
// its first build (the SDK's headers as fallback flags): an error found as you type,
// completions, a definition in pda.h, hover text. rust-analyzer on a Rust project when
// STUDIO_TEST_RUST_ANALYZER=1 (it loads the whole Cargo workspace: slow, and it builds).
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <QAbstractItemView>
#include <QCompleter>
#include <QPainter>
#include <QTextBlock>

#include "codeeditor.h"
#include "lsp.h"
#include "nativebuild.h"
#include "project.h"

class TestLsp : public QObject
{
    Q_OBJECT
  private:
    template <typename T> static bool waitFor(T &&cond, int ms)
    {
        return QTest::qWaitFor(std::forward<T>(cond), ms);
    }
    static void write(const QString &path, const QByteArray &data)
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(data);
    }

  private slots:
    void clangd()
    {
        QString tool = findNativeTool("clangd");
        if (tool.isEmpty()) {
            QSKIP("clangd is not installed");
        }
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY2(Project::create(tmp.path(), "help", "Help", &p, &err, Project::Lang::C),
                 qPrintable(err));
        const QString main = p.path("src/main.c");
        QByteArray src = "#include \"pda_native.h\"\n"
                         "\n"
                         "static void start(void)\n"
                         "{\n"
                         "    pda_ctl_add(1, PDA_CTL_BUTTON, 70, 170, 100, 30, \"Tap\", 0);\n"
                         "    int n = nope;\n"
                         "    pda_ctl_ad\n"
                         "}\n";
        write(main, src);

        LspClient lsp;
        QHash<QString, QList<LspDiagnostic>> diags;
        connect(&lsp, &LspClient::diagnostics, this,
                [&diags](const QString &path, const QList<LspDiagnostic> &l) { diags[path] = l; });
        QJsonObject init{
            {"fallbackFlags",
             QJsonArray{"-std=c11", "-I" + QStringLiteral(ALMANAC_OS_DIR "/sdk/include")}}};
        QVERIFY(lsp.start(tool, {"--background-index=false", "--log=error"}, p.dir, init));
        lsp.open(main, "c", QString::fromUtf8(src));
        QVERIFY2(waitFor([&]() { return !diags.value(main).isEmpty(); }, 20000), "no diagnostics");
        QVERIFY(lsp.isReady());
        bool nope = false;
        for (const LspDiagnostic &d : diags.value(main)) {
            if (d.line == 6 && d.severity == 1 && d.message.contains("nope")) {
                nope = true;
                QCOMPARE(d.col, 12);
            }
        }
        QVERIFY2(nope, "the undeclared name isn't reported on line 6");

        // completions for "pda_ctl_ad" (line 7, after it)
        QList<LspCompletion> got;
        bool answered = false;
        lsp.complete(main, 7, 14, [&](const QList<LspCompletion> &l) {
            got = l;
            answered = true;
        });
        QVERIFY(waitFor([&]() { return answered; }, 10000));
        QVERIFY(std::any_of(got.begin(), got.end(),
                            [](const LspCompletion &c) { return c.insert == "pda_ctl_add"; }));

        // the definition of pda_ctl_add (line 5): in the SDK's pda.h
        QList<LspLocation> where;
        answered = false;
        lsp.definition(main, 5, 8, [&](const QList<LspLocation> &l) {
            where = l;
            answered = true;
        });
        QVERIFY(waitFor([&]() { return answered; }, 10000));
        QVERIFY(!where.isEmpty());
        QVERIFY2(where[0].path.endsWith("/pda.h"), qPrintable(where[0].path));
        QVERIFY(where[0].line > 1);

        QString tip;
        answered = false;
        lsp.hover(main, 5, 8, [&](const QString &t) {
            tip = t;
            answered = true;
        });
        QVERIFY(waitFor([&]() { return answered; }, 10000));
        QVERIFY2(tip.contains("pda_ctl_add"), qPrintable(tip));

        // fixed: the error goes
        src.replace("int n = nope;", "int n = 1;\n    (void)n;");
        src.replace("    pda_ctl_ad\n", "");
        lsp.change(main, QString::fromUtf8(src));
        QVERIFY(waitFor(
            [&]() {
                const QList<LspDiagnostic> l = diags.value(main);
                return std::none_of(l.begin(), l.end(),
                                    [](const LspDiagnostic &d) { return d.severity == 1; });
            },
            20000));
        lsp.stop();
        QVERIFY(!lsp.isRunning());
    }

    // The editor's side, with a stand-in server: typing three letters asks for completions,
    // the list narrows as you type, Enter puts the chosen one in; F12 asks for a definition
    // at the cursor; diagnostics underline.
    void editorCompletion()
    {
        QTemporaryDir tmp;
        write(tmp.path() + "/a.c", "int main(void)\n{\n    \n}\n");
        CodeEditor ed(tmp.path() + "/a.c");
        QString err;
        QVERIFY(ed.load(&err));
        int asked = 0, defLine = 0, defCol = -1;
        CodeHelp h;
        h.complete = [&](int, int, std::function<void(const QList<LspCompletion> &)> done) {
            asked++;
            QTimer::singleShot(10, [done]() {
                done({{"pda_ctl_add(uint16_t id, ...)", "pda_ctl_add", "int"},
                      {"pda_ctl_draw(uint16_t id)", "pda_ctl_draw", "void"},
                      {"pda_title(const char *s)", "pda_title", "void"}});
            });
        };
        h.definition = [&](int line, int col) {
            defLine = line;
            defCol = col;
        };
        ed.setCodeHelp(h);
        ed.resize(500, 300);
        ed.show();
        QVERIFY(QTest::qWaitForWindowExposed(&ed));
        ed.goToLine(3);
        QTextCursor c = ed.textCursor();
        c.movePosition(QTextCursor::EndOfLine);
        ed.setTextCursor(c);
        QTest::keyClicks(&ed, "pda");
        QCOMPARE(asked, 1);
        auto *popup = ed.findChild<QCompleter *>()->popup();
        QTRY_VERIFY(popup->isVisible());
        if (qEnvironmentVariableIsSet("STUDIO_SHOT_DIR")) { // to look at it
            QImage shot = ed.grab().toImage();
            QPainter p(&shot);
            p.drawPixmap(popup->mapTo(&ed, QPoint(0, 0)) - ed.mapTo(&ed, QPoint(0, 0)),
                         popup->grab());
            p.end();
            shot.save(qEnvironmentVariable("STUDIO_SHOT_DIR") + "/completion.png");
        }
        QTest::keyClicks(&ed, "_ctl_d");
        QTRY_COMPARE(ed.findChild<QCompleter *>()->completionCount(), 1);
        QTest::keyClick(popup, Qt::Key_Return);
        QCOMPARE(ed.document()->findBlockByNumber(2).text(), QString("    pda_ctl_draw"));
        QVERIFY(!popup->isVisible());
        QTest::keyClick(&ed, Qt::Key_F12);
        QCOMPARE(defLine, 3);
        QCOMPARE(defCol, 16);
        LspDiagnostic d;
        d.line = 3;
        d.col = 4;
        d.endLine = 3;
        d.endCol = 16;
        d.message = "too few arguments";
        ed.setDiagnostics({d});
        bool wavy = false;
        for (const QTextEdit::ExtraSelection &s : ed.extraSelections()) {
            wavy = wavy || (s.format.underlineStyle() == QTextCharFormat::WaveUnderline &&
                            s.cursor.selectedText() == "pda_ctl_draw");
        }
        QVERIFY(wavy);
    }

    // Rename, on a crate with no dependencies (much lighter than an app's).
    void rustRename()
    {
        if (qEnvironmentVariable("STUDIO_TEST_RUST_ANALYZER") != "1" ||
            findNativeTool("rust-analyzer").isEmpty()) {
            QSKIP("set STUDIO_TEST_RUST_ANALYZER=1 to run it");
        }
        QTemporaryDir tmp;
        QDir(tmp.path()).mkpath("src");
        write(tmp.path() + "/Cargo.toml",
              "[package]\nname = \"tiny\"\nversion = \"0.1.0\"\nedition = \"2021\"\n");
        const QString lib = QDir::cleanPath(tmp.path() + "/src/lib.rs"),
                      other = QDir::cleanPath(tmp.path() + "/src/score.rs");
        const QString src = "mod score;\npub fn f(size: u32) -> score::Box { score::make(size) }\n";
        const QString two = "pub struct Box { pub size: u32 }\n"
                            "pub fn make(size: u32) -> Box { Box { size } }\n";
        write(lib, src.toUtf8());
        write(other, two.toUtf8());
        LspClient lsp;
        QVERIFY(lsp.start(findNativeTool("rust-analyzer"), {}, tmp.path(),
                          QJsonObject{{"checkOnSave", false}, {"cachePriming", QJsonObject{{"enable", false}}}}));
        lsp.open(lib, "rust", src);
        QList<LspEdit> got;
        QString why;
        auto rename = [&](const QString &path, int line, int col, const QString &name) {
            bool answered = false;
            lsp.rename(path, line, col, name, [&](const QList<LspEdit> &e, const QString &error) {
                got = e;
                why = error;
                answered = true;
            });
            return waitFor([&]() { return answered; }, 30000) && !got.isEmpty();
        };
        QVERIFY2(waitFor([&]() { return rename(lib, 2, src.section('\n', 1, 1).indexOf("make"), "build"); }, 90000),
                 qPrintable(why));
        QVERIFY(applyLspEdits(src, lib, got).contains("score::build(size)"));
        QVERIFY(applyLspEdits(two, other, got).contains("pub fn build(size"));
        // a field written short: "Box { size }" keeps its meaning
        QVERIFY2(rename(other, 1, two.indexOf("size"), "width"), qPrintable(why));
        QVERIFY2(applyLspEdits(two, other, got).contains("Box { width: size }"),
                 qPrintable(applyLspEdits(two, other, got)));
        lsp.stop();
    }

    void rustAnalyzer()
    {
        if (qEnvironmentVariable("STUDIO_TEST_RUST_ANALYZER") != "1") {
            QSKIP("set STUDIO_TEST_RUST_ANALYZER=1 to run it (slow; builds the crates)");
        }
        QString tool = findNativeTool("rust-analyzer");
        if (tool.isEmpty() || cargoPdaPath().isEmpty()) {
            QSKIP("rust-analyzer or the Almanac Rust SDK is not installed");
        }
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY2(Project::create(tmp.path(), "help-rs", "Help", &p, &err, Project::Lang::Rust),
                 qPrintable(err));
        const QString lib = p.path("src/lib.rs");
        QFile f(lib);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QString src = QString::fromUtf8(f.readAll());
        f.close();
        src += "\nfn broken() -> u32 { nope_value }\n";
        write(lib, src.toUtf8()); // cargo check (on save) reads the file
        LspClient lsp;
        QHash<QString, QList<LspDiagnostic>> diags;
        connect(&lsp, &LspClient::diagnostics, this,
                [&diags](const QString &path, const QList<LspDiagnostic> &l) { diags[path] = l; });
        QStringList said;
        connect(&lsp, &LspClient::log, this, [&said](const QString &l) { said << l; });
        QVERIFY(lsp.start(tool, {}, p.dir));
        lsp.open(lib, "rust", src);
        // the type error: from rust-analyzer itself or cargo check on save
        lsp.save(lib);
        QVERIFY2(waitFor(
                     [&]() {
                         const QList<LspDiagnostic> l = diags.value(lib);
                         return std::any_of(l.begin(), l.end(),
                                            [](const LspDiagnostic &d) { return d.severity == 1; });
                     },
                     240000),
                 qPrintable("no error for broken(); its log:\n" + said.join('\n').right(3000)));
        int line = src.left(src.indexOf("Rect::new(")).count('\n') + 1;
        int col = src.split('\n')[line - 1].indexOf("Rect::new(") + 1;
        QList<LspLocation> where;
        bool answered = false;
        lsp.definition(lib, line, col, [&](const QList<LspLocation> &l) {
            where = l;
            answered = true;
        });
        QVERIFY(waitFor([&]() { return answered; }, 60000));
        QVERIFY(!where.isEmpty());
        QVERIFY2(where[0].path.endsWith("ctl.rs"), qPrintable(where[0].path));
        lsp.stop();
    }
};

QTEST_MAIN(TestLsp)
#include "test_lsp.moc"
