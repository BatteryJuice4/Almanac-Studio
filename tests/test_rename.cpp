// test_rename.cpp — Format Document and Rename in the window: the editor's text changed in
// one Undo step with its breakpoints kept, a Lua name changed in several files, the names a
// form owns refused, clang-format and rustfmt, and a C function renamed by clangd.
// STUDIO_SHOT_DIR=<folder> saves a picture of the Rename window.
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBlock>
#include <QTimer>
#include <QTreeWidget>

#include "codeeditor.h"
#include "codeformat.h"
#include "formcode.h"
#include "mainwindow.h"
#include "nativebuild.h"
#include "renamedialog.h"

class TestRename : public QObject
{
    Q_OBJECT

    static void write(const QString &path, const QByteArray &data)
    {
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(data);
    }
    static QAction *action(MainWindow &w, const QString &text)
    {
        for (QAction *a : w.findChildren<QAction *>()) {
            if (a->text().remove('&') == text) {
                return a;
            }
        }
        return nullptr;
    }
    static void putCursor(CodeEditor *ed, const QString &at)
    {
        QTextCursor c(ed->document());
        c.setPosition(ed->toPlainText().indexOf(at));
        ed->setTextCursor(c);
    }
    // Answers the Rename window when it comes: `use` sets it up, then Rename is pressed.
    static void answer(std::function<void(RenameDialog *)> use, bool *came)
    {
        auto *t = new QTimer(qApp);
        t->setInterval(20);
        QObject::connect(t, &QTimer::timeout, t, [t, use, came]() {
            if (auto *d = qobject_cast<RenameDialog *>(QApplication::activeModalWidget())) {
                t->stop();
                t->deleteLater();
                *came = true;
                use(d);
                d->accept();
            }
        });
        t->start();
    }

  private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();
    }
    void cleanupTestCase()
    {
        QSettings().clear();
    }

    void replaceText_data()
    {
        QTest::addColumn<QString>("from");
        QTest::addColumn<QString>("to");
        QTest::newRow("same") << "a\nb\n" << "a\nb\n";
        QTest::newRow("in lines") << "a\n b\nc\n" << "a\n  b\nc2\n";
        QTest::newRow("fewer") << "a\n\n\n\nb\n" << "a\n\nb\n";
        QTest::newRow("more") << "a\nb" << "a\nx\ny\nb\nz";
        QTest::newRow("end") << "a\nb\nc\n\n\n" << "a\nb\nc\n";
        QTest::newRow("no newline") << "a\nb" << "a\nb\n";
        QTest::newRow("last line") << "a\nb\nc" << "a";
        QTest::newRow("empty") << "" << "a\nb\n";
        QTest::newRow("to empty") << "a\nb\n" << "";
        QTest::newRow("all") << "1\n2\n3\n4" << "x\n2y\n3\n";
    }
    void replaceText()
    {
        QFETCH(QString, from);
        QFETCH(QString, to);
        CodeEditor ed("/nowhere/a.lua");
        ed.setPlainText(from);
        ed.replaceText(to);
        QCOMPARE(ed.toPlainText(), to);
        if (from != to) {
            ed.undo(); // one step
        }
        QCOMPARE(ed.toPlainText(), from);
    }

    void formatC()
    {
        if (findNativeTool("clang-format").isEmpty()) {
            QSKIP("clang-format is not installed");
        }
        QTemporaryDir tmp;
        QString out, err;
        QVERIFY2(formatSource(tmp.path() + "/a.c",
                              "static int f(void){\nif(x){return 1;}\nreturn 0;}\n", &out, &err),
                 qPrintable(err));
        QCOMPARE(out, QString("static int f(void)\n{\n    if (x) {\n        return 1;\n    }\n    "
                              "return 0;\n}\n"));
        write(tmp.path() + "/.clang-format",
              "BasedOnStyle: LLVM\nIndentWidth: 2\n"); // the app's own
        QVERIFY(formatSource(tmp.path() + "/a.c", "int f(void){\nreturn 0;}\n", &out, &err));
        QCOMPARE(out, QString("int f(void) { return 0; }\n"));
    }
    void formatRust()
    {
        if (findNativeTool("rustfmt").isEmpty()) {
            QSKIP("rustfmt is not installed");
        }
        QTemporaryDir tmp;
        QString out, err;
        QVERIFY2(formatSource(tmp.path() + "/a.rs", "fn f()->u32{1+1}\n", &out, &err),
                 qPrintable(err));
        QCOMPARE(out, QString("fn f() -> u32 {\n    1 + 1\n}\n"));
        QVERIFY(!formatSource(tmp.path() + "/a.rs", "fn f( {\n", &out, &err)); // a syntax error
        QVERIFY(!err.isEmpty());
    }

    void lua()
    {
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY2(Project::create(tmp.path(), "names", "Names", &p, &err), qPrintable(err));
        write(p.path("main.lua"),
              "local ui = require(\"ui\")\nlocal app = {}\nfunction app.start()\n"
              "local n = 1\n  ui.show(n)\n  other.show = n\nend\nreturn app\n");
        write(p.path("ui.lua"),
              "local ui = {}\nfunction ui.show(n) pda.text(1, 20, n) end\nreturn ui\n");
        Form form;
        FormControl c = form.make("button", {20, 200});
        c.name = "GO";
        form.controls << c;
        QVERIFY2(saveForm(p, "main", form, &err), qPrintable(err));
        MainWindow w;
        w.show();
        QVERIFY(w.openProject(p.dir));
        CodeEditor *ed = w.openFile("main.lua");
        QVERIFY(ed);

        ed->setBreakpoints({5});
        action(w, "Format Document")->trigger();
        QCOMPARE(ed->toPlainText().section('\n', 3, 3), QString("  local n = 1"));
        QCOMPARE(ed->breakpoints(), QList<int>{5});

        // a field in two files; the other table's is left alone
        putCursor(ed, "show(n)");
        bool came = false;
        answer(
            [](RenameDialog *d) {
                QCOMPARE(d->places().size(), 2); // the third isn't ticked
                d->edit()->setText("end");
                QPushButton *ok = nullptr;
                for (QPushButton *b : d->findChildren<QPushButton *>()) {
                    ok = b->text() == "Rename" ? b : ok;
                }
                QVERIFY(ok && !ok->isEnabled()); // "end" is Lua's
                d->edit()->setText("display");
                if (qEnvironmentVariableIsSet("STUDIO_SHOT_DIR")) {
                    d->grab().save(qEnvironmentVariable("STUDIO_SHOT_DIR") + "/rename.png");
                }
            },
            &came);
        action(w, "Rename...")->trigger();
        QVERIFY(came);
        QVERIFY(ed->toPlainText().contains("ui.display(n)"));
        QVERIFY(ed->toPlainText().contains("other.show = n"));
        CodeEditor *ui = w.openFile("ui.lua");
        QVERIFY(ui->toPlainText().contains("function ui.display(n)"));
        QVERIFY(ui->isModified()); // the user saves
        QFile f(p.path("ui.lua"));
        QVERIFY(f.open(QIODevice::ReadOnly) && f.readAll().contains("ui.show"));
        ui->undo();
        QVERIFY(ui->toPlainText().contains("function ui.show(n)"));

        // not the app's, or the form's
        w.openFile("main.lua");
        ed->setPlainText(
            "local form = require('forms.main')\nlocal app = {}\nfunction app.go_tapped() end\n"
            "function app.start() pda.title(form.GO) end\nreturn app\n");
        for (auto [at, says] : {std::pair{"go_tapped", "form designer"},
                                {"GO", "form designer"},
                                {"start()", "device"},
                                {"title(", "device"}}) {
            putCursor(ed, at);
            action(w, "Rename...")->trigger();
            QVERIFY2(w.statusBar()->currentMessage().contains(says),
                     qPrintable(w.statusBar()->currentMessage()));
        }

        // tidied as it is saved, when asked to
        ed->replaceText("if a then\nb=1\nend\n");
        QSettings().setValue("editor/formatOnSave", true);
        action(w, "Save All")->trigger();
        QSettings().remove("editor/formatOnSave");
        QCOMPARE(ed->toPlainText(), QString("if a then\n  b = 1\nend\n"));
        QVERIFY(!ed->isModified());
        ui->document()->setModified(false);
    }

    // Two C files, one of them not open: clangd is shown both.
    void c()
    {
        if (findNativeTool("clangd").isEmpty()) {
            QSKIP("clangd is not installed");
        }
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY2(Project::create(tmp.path(), "namesc", "Names", &p, &err, Project::Lang::C),
                 qPrintable(err));
        write(p.path("src/score.h"), "#pragma once\nint score_add(int n);\n");
        write(p.path("src/score.c"),
              "#include \"score.h\"\nint score_add(int n)\n{\n    return n + 1;\n}\n");
        write(p.path("src/main.c"),
              "#include \"pda_native.h\"\n#include \"score.h\"\n\nint twice(void)\n{\n"
              "    pda_beep(440, 100);\n    return score_add(score_add(1));\n}\n");
        MainWindow w;
        w.show();
        QVERIFY(w.openProject(p.dir));
        CodeEditor *ed = w.openFile("src/main.c");
        QVERIFY(ed);
        putCursor(ed, "score_add");
        bool came = false;
        answer(
            [](RenameDialog *d) {
                QCOMPARE(d->places().size(), 4);
                d->edit()->setText("points_add");
            },
            &came);
        QVERIFY(QTest::qWaitFor( // once clangd has started
            [&]() {
                action(w, "Rename...")->trigger();
                return !w.statusBar()->currentMessage().contains("starting");
            },
            20000));
        QVERIFY2(
            QTest::qWaitFor(
                [&]() { return came && ed->toPlainText().contains("points_add(points_add(1))"); },
                40000),
            qPrintable(w.statusBar()->currentMessage()));
        QVERIFY(w.openFile("src/score.c")->toPlainText().contains("int points_add(int n)"));
        QVERIFY(w.openFile("src/score.h")->toPlainText().contains("int points_add(int n);"));

        w.openFile("src/main.c");
        putCursor(ed, "pda_beep"); // the SDK's
        action(w, "Rename...")->trigger();
        QVERIFY2(
            QTest::qWaitFor(
                [&]() { return w.statusBar()->currentMessage().contains("not the app's"); }, 20000),
            qPrintable(w.statusBar()->currentMessage()));
        for (const char *f : {"src/main.c", "src/score.c", "src/score.h"}) {
            w.openFile(f)->document()->setModified(false);
        }
    }
};

QTEST_MAIN(TestRename)
#include "test_rename.moc"
