// test_window.cpp — the whole window, briefly: a project opens and runs, the Device dock's
// screenshot is saved and copied (never installed), finding works on the open file and the
// project, the palette lists the menus' commands, and the docks are all there.
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QTimer>
#include <QListWidget>
#include <QPushButton>
#include <QTreeWidget>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTabWidget>
#include <QFileSystemModel>
#include <QPlainTextEdit>
#include <QMenuBar>
#include <QTest>
#include <QTranslator>
#include <QTreeView>

#include "applogpanel.h"
#include "cardpanel.h"
#include "codeeditor.h"
#include "consoleview.h"
#include "findwidgets.h"
#include "formdesigner.h"
#include "mainwindow.h"
#include <QDialogButtonBox>
#include <functional>
#include "sheeteditor.h"
#include "tuneeditor.h"
#include "mapeditor.h"
#include "project.h"
#include "studiolang.h"
#include "runjournal.h"
#include "simdevice.h"
#include "theme.h"

class TestWindow : public QObject
{
    Q_OBJECT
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
    void starter();
    void window();
    void newcomer();
    void appLog();
    void tabsKept();
    void reloadKeepingState();
    void cardPanel();
    void commandErrors();
    void mapDock();
    void languages();
    void gameTools();
    void runFromScene();
    void tunes();
};

// The first minutes: the start page, the guide from it, a project and a mistake in it.
void TestWindow::newcomer()
{
    Theme::apply(Theme::Dark);
    CodeEditor::setApiNames({"pda.set", "pda.time", "pda.title"});
    QTemporaryDir tmp;
    Project p;
    QString err;
    QVERIFY(Project::create(tmp.path(), "birds", "Birds", &p, &err));
    MainWindow w;
    w.resize(1366, 768); // a small laptop
    w.show();
    w.showManager();
    auto *learn = w.findChild<QPushButton *>("first-app");
    auto *back = w.findChild<QPushButton *>("manager-back");
    QVERIFY(learn && back && learn->isVisible());
    w.showGuide("tutorial.md"); // without a project
    QVERIFY(back->isVisible());
    back->click();
    QVERIFY(learn->isVisible() && !back->isVisible());
    QVERIFY(w.openProject(p.dir));
    QTest::qWait(50);
    QCOMPARE(w.size(), QSize(1366, 768)); // it doesn't outgrow the screen
    auto *ed = qobject_cast<CodeEditor *>(w.currentTab());
    QVERIFY(ed);
    QString t = ed->toPlainText().replace("pda.title", "pda.titel");
    ed->selectAll();
    ed->insertPlainText(t);
    QVERIFY(w.run());
    auto *problems = w.findChild<QTreeWidget *>("problems-list");
    QVERIFY(problems);
    const auto said = [problems]() {
        for (int i = 0; i < problems->topLevelItemCount(); i++) {
            if (problems->topLevelItem(i)->text(0).contains("Did you mean pda.title?")) {
                return true;
            }
        }
        return false;
    };
    QTRY_VERIFY_WITH_TIMEOUT(said(), 10000);
}

// File ▸ New Project with a starter: its picture, and its form opened in the designer.
void TestWindow::starter()
{
    QTemporaryDir tmp;
    MainWindow w;
    w.show();
    QTimer::singleShot(200, &w, [&]() {
        auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        QVERIFY(d);
        auto *list = d->findChild<QListWidget *>("starter");
        auto *picture = d->findChild<QLabel *>("starter-picture");
        QVERIFY(list && picture && list->count() == 7);
        const QImage first = picture->pixmap().toImage();
        QVERIFY(!first.isNull());
        list->setCurrentRow(2);
        QVERIFY(picture->pixmap().toImage() != first);
        auto *lang = d->findChild<QComboBox *>("language");
        lang->setCurrentIndex(3); // a plugin brings its own files
        QVERIFY(!list->isEnabled());
        lang->setCurrentIndex(0);
        QVERIFY(list->isEnabled());
        auto *create = d->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
        list->setCurrentRow(6); // the puzzle: Lua and Rust only
        lang->setCurrentIndex(1); // C
        QVERIFY(!create->isEnabled());
        QVERIFY(d->findChild<QLabel *>("new-said")->text().contains("Lua and Rust"));
        lang->setCurrentIndex(0);
        QVERIFY(create->isEnabled());
        list->setCurrentRow(2);
        for (QLineEdit *e : d->findChildren<QLineEdit *>()) {
            if (e->text().contains("Almanac Projects")) {
                e->setText(tmp.path());
            }
        }
        d->accept();
    });
    QTimer stuck; // a question nobody expects would hang the test: say which, and close it
    connect(&stuck, &QTimer::timeout, &w, []() {
        if (QWidget *m = QApplication::activeModalWidget()) {
            const auto *box = qobject_cast<QMessageBox *>(m);
            qWarning("still open: %s \"%s\" %s", m->metaObject()->className(), qPrintable(m->windowTitle()),
                     box ? qPrintable(box->text()) : "");
            m->close();
        }
    });
    stuck.start(20000);
    w.newProject();
    QVERIFY(QFileInfo::exists(tmp.path() + "/myapp.pda/forms/main.lua"));
    QVERIFY(qobject_cast<FormDesigner *>(w.currentTab()));
}

void TestWindow::window()
{
    QTemporaryDir tmp;
    Project src, p;
    QString err;
    QVERIFY(Project::open(QStringLiteral(ALMANAC_OS_DIR "/sdk/examples/tally.pda"), &src, &err));
    QVERIFY(src.copyTo(tmp.path(), &err));
    MainWindow w;
    w.show();
    QVERIFY(w.openProject(tmp.path() + "/tally.pda"));
    QVERIFY(Project::open(tmp.path() + "/tally.pda", &p, &err));

    // every dock, by name
    for (const char *d : {"files", "output", "problems", "search", "tests", "terminal",
                          "deviceshell", "debugger", "device"}) {
        QVERIFY2(w.findChild<QDockWidget *>(d), d);
    }

    // a screenshot before running: nothing to save
    QVERIFY(w.saveDeviceScreenshot().isEmpty());
    QSignalSpy frames(w.device(), &SimDevice::frameReady);
    QVERIFY(w.run());
    QVERIFY(frames.wait(10000));
    QTest::qWait(300);
    QString shot = w.saveDeviceScreenshot();
    QVERIFY(!shot.isEmpty());
    QVERIFY(shot.startsWith(QFileInfo(tmp.path()).canonicalFilePath() + "/tally.pda/screenshots/tally-"));
    QCOMPARE(QImage(shot).size(), QSize(240, 320));
    QCOMPARE(QApplication::clipboard()->image().size(), QSize(240, 320));
    QString again = w.saveDeviceScreenshot(); // the same second: another name
    QVERIFY(again != shot);
    for (const QString &f : p.packageFiles(false)) {
        QVERIFY2(!f.startsWith("screenshots/"), qPrintable(f)); // never on the card
    }

    // finding: the open main.lua and the project
    w.findText("count");
    auto *bar = w.findChild<FindBar *>();
    QVERIFY(bar && bar->isVisible());
    auto *ed = qobject_cast<CodeEditor *>(w.currentTab());
    QVERIFY(ed);
    QCOMPARE(ed->textCursor().selectedText(), QString("count"));
    auto *panel = w.findChild<SearchPanel *>();
    QVERIFY(panel && !panel->hits().isEmpty());

    // the palette: the menus' commands
    w.openPalette(">run tests");
    auto *pal = w.findChild<CommandPalette *>();
    QVERIFY(pal && pal->isVisible());
    QVERIFY(pal->list()->count() >= 1);
    QVERIFY2(pal->list()->item(0)->text().startsWith(QString::fromUtf8("Run ▸ Run Tests")),
             qPrintable(pal->list()->item(0)->text()));
    pal->hide();
    w.openPalette(">headphones");
    QVERIFY(pal->list()->count() >= 1);
    QVERIFY2(pal->list()->item(0)->text().startsWith(QString::fromUtf8("Device ▸ Sound ▸")),
             qPrintable(pal->list()->item(0)->text()));
    pal->hide();
    w.openPalette(">heart rate");
    QVERIFY(pal->list()->count() >= 1);
    QVERIFY2(pal->list()->item(0)->text().startsWith(QString::fromUtf8("Device ▸ Fitness Band ▸ Heart Rate")),
             qPrintable(pal->list()->item(0)->text()));
    pal->hide();
    w.openPalette("manif");
    QVERIFY(pal->list()->count() >= 1);
    QCOMPARE(pal->list()->item(0)->text(), QString("manifest.json"));
    pal->hide();
    w.device()->stop();
}

QTEST_MAIN(TestWindow)
// The App Log dock: pda.log lines as they come, and the crash report when the app stops
// (os/sdk/examples/oops.pda: Take a Step logs, Crash stops it with an error).
void TestWindow::appLog()
{
    QTemporaryDir tmp;
    Project src;
    QString err;
    QVERIFY(Project::open(QStringLiteral(ALMANAC_OS_DIR "/sdk/examples/oops.pda"), &src, &err));
    QVERIFY(src.copyTo(tmp.path(), &err));
    MainWindow w;
    w.show();
    QVERIFY(w.openProject(tmp.path() + "/oops.pda"));
    auto *log = w.findChild<AppLogPanel *>();
    QVERIFY(log);
    QSignalSpy crashes(log, &AppLogPanel::crashReport);
    QSignalSpy frames(w.device(), &SimDevice::frameReady);
    QVERIFY(w.run());
    QVERIFY(frames.wait(10000));
    QTest::qWait(500);
    auto tap = [&](int x, int y) {
        w.device()->pen(SimDevice::PenDown, x, y);
        QTest::qWait(60);
        w.device()->pen(SimDevice::PenUp, x, y);
        QTest::qWait(300);
    };
    tap(30, 36); // Take a Step
    QTRY_VERIFY2_WITH_TIMEOUT(log->text().contains("step 1"), qPrintable(log->text()), 5000);
    tap(125, 36); // Crash
    QTRY_VERIFY2_WITH_TIMEOUT(crashes.count() == 1, qPrintable(log->text()), 8000);
    QVERIFY2(log->text().contains("about to crash"), qPrintable(log->text()));
    QVERIFY2(crashes.at(0).at(0).toString().contains("Reason:"), qPrintable(crashes.at(0).at(0).toString()));
    w.device()->stop();
}

// A project's open files, their order and the one shown come back when it opens again.
void TestWindow::tabsKept()
{
    QTemporaryDir tmp;
    Project src;
    QString err;
    for (const char *ex : {"tally", "units"}) {
        QVERIFY(Project::open(QString(ALMANAC_OS_DIR "/sdk/examples/%1.pda").arg(ex), &src, &err));
        QVERIFY(src.copyTo(tmp.path(), &err));
    }
    auto shown = [](MainWindow &w) {
        auto *ed = qobject_cast<CodeEditor *>(w.currentTab());
        return ed ? QFileInfo(ed->path()).fileName() : QString();
    };
    {
        MainWindow w;
        w.show();
        QVERIFY(w.openProject(tmp.path() + "/tally.pda"));
        QCOMPARE(shown(w), QString("main.lua")); // a first opening: the main file
        QVERIFY(w.openFile("manifest.json"));
        QCOMPARE(shown(w), QString("manifest.json"));
        QVERIFY(w.openProject(tmp.path() + "/units.pda")); // tally's tabs are kept
        QCOMPARE(shown(w), QString("main.lua"));
        QVERIFY(w.openProject(tmp.path() + "/tally.pda"));
        QCOMPARE(shown(w), QString("manifest.json"));
        QVERIFY(w.openFile("main.lua"));
        w.close(); // and on closing Studio
    }
    MainWindow w;
    w.show();
    QVERIFY(w.openProject(tmp.path() + "/tally.pda"));
    QCOMPARE(shown(w), QString("main.lua"));
    QVERIFY(w.openFile("manifest.json")); // still open: shown, not opened twice
    auto *tabs = w.findChild<QTabWidget *>("documents");
    QVERIFY(tabs);
    int editors = 0;
    for (int i = 0; i < tabs->count(); i++) {
        editors += qobject_cast<CodeEditor *>(tabs->widget(i)) != nullptr;
    }
    QCOMPARE(editors, 2);
}

// Run > Reload Keeping State: the code as it is now, the app's data as the run began, the taps again.
void TestWindow::reloadKeepingState()
{
    QSettings().clear();
    QTemporaryDir tmp;
    Project p;
    QString err;
    QVERIFY2(Project::create(tmp.path(), "taps", "Taps", &p, &err), qPrintable(err));
    auto write = [&](const QString &word) {
        QFile f(p.path("main.lua"));
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(QString("local app, n = {}, 0\n"
                        "function app.start()\n"
                        "  pda.button{id = 1, x = 70, y = 100, w = 100, h = 24, text = 'Tap'}\n"
                        "end\n"
                        "function app.control(id)\n"
                        "  n = n + 1\n"
                        "  pda.log('%1 ' .. n)\n"
                        "end\n"
                        "return app\n")
                    .arg(word)
                    .toUtf8());
    };
    write("count");
    MainWindow w;
    w.resize(1200, 800);
    w.show();
    QVERIFY(w.openProject(p.dir));
    auto *dev = w.findChild<SimDevice *>();
    auto *journal = w.findChild<RunJournal *>();
    QVERIFY(journal);
    QStringList log;
    connect(dev, &SimDevice::logLine, this, [&log](int, const QString &, const QString &m) { log << m; });
    QVERIFY(w.run());
    QTRY_VERIFY_WITH_TIMEOUT(journal->canReload("taps"), 10000);
    QTest::qWait(500);
    for (int i = 0; i < 3; i++) {
        dev->pen(SimDevice::PenDown, 120, 112);
        QTest::qWait(60);
        dev->pen(SimDevice::PenUp, 120, 112);
        QTest::qWait(1500); // a long pause, shortened in the replay
    }
    QTRY_VERIFY_WITH_TIMEOUT(log.join('\n').contains("count 3"), 5000);
    QCOMPARE(journal->inputs(), 6);
    // the app's data changed during the run: put back on reload
    const QString junk = dev->dataDir() + "/sd/PDA/appdata/taps/made-during-the-run.txt";
    QDir().mkpath(QFileInfo(junk).path());
    QFile j(junk);
    QVERIFY(j.open(QIODevice::WriteOnly));
    j.close();
    write("total"); // the code changes, in the editor too (Run saves the editor's copy)
    QVERIFY(w.openFile("main.lua"));
    {
        QFile f(p.path("main.lua"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(f.readAll());
        for (CodeEditor *ed : w.findChildren<CodeEditor *>()) {
            if (QFileInfo(ed->path()).fileName() == "main.lua") {
                ed->setPlainText(text);
            }
        }
    }
    QSignalSpy done(journal, &RunJournal::done);
    QElapsedTimer t;
    t.start();
    QVERIFY(w.reloadKeepingState());
    QVERIFY(done.wait(10000));
    QCOMPARE(done.last().at(0).toInt(), 6);
    QVERIFY2(t.elapsed() < 4000, qPrintable(QString::number(t.elapsed()))); // the pauses were shortened
    QTRY_VERIFY_WITH_TIMEOUT(log.join('\n').contains("total 3"), 5000); // the new code, three taps again
    QVERIFY(!QFile::exists(junk));
    QCOMPARE(journal->inputs(), 6); // the replay is this run's input now: reload again works
    dev->stop();
}

// The Card dock: what the app writes shows; files added, opened, changed and deleted.
void TestWindow::cardPanel()
{
    QSettings().clear();
    QTemporaryDir tmp;
    Project p;
    QString err;
    QVERIFY2(Project::create(tmp.path(), "notes", "Notes", &p, &err), qPrintable(err));
    QFile f(p.path("main.lua"));
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write("local app = {}\n"
            "function app.start()\n"
            "  pda.write('hello.txt', 'Written by the app.')\n"
            "end\n"
            "return app\n");
    f.close();
    MainWindow w;
    w.resize(1200, 800);
    w.show();
    QVERIFY(w.openProject(p.dir));
    auto *card = w.findChild<CardPanel *>();
    QVERIFY(card);
    QVERIFY(w.findChild<QDockWidget *>("card"));
    QVERIFY(card->appFolder().endsWith("/PDA/appdata/notes"));
    // narrow enough for a small laptop whatever the font: its buttons fold away
    QVERIFY2(card->minimumSizeHint().width() < 160, qPrintable(QString::number(card->minimumSizeHint().width())));
    QVERIFY(w.run());
    const QString hello = card->appFolder() + "/hello.txt";
    const auto written = [&hello]() { // whole, not only made: the app may still be writing it
        QFile h(hello);
        return h.open(QIODevice::ReadOnly) && h.readAll() == "Written by the app.";
    };
    QTRY_VERIFY_WITH_TIMEOUT(written(), 10000);
    // the model sees it (it watches the folders), and App's Folder shows it
    card->showPath(card->appFolder());
    QTRY_VERIFY_WITH_TIMEOUT(card->model()->index(hello).isValid(), 5000);
    card->showPath(hello);
    QCOMPARE(card->model()->filePath(card->view()->currentIndex()), hello);
    QVERIFY(CardFileDialog::shownHere(hello));
    {
        CardFileDialog d(hello);
        QVERIFY(d.editor());
        QCOMPARE(d.editor()->toPlainText(), QString("Written by the app."));
        d.editor()->setPlainText("Changed in Studio.");
        QVERIFY(d.save(&err));
    }
    QFile h(hello);
    QVERIFY(h.open(QIODevice::ReadOnly));
    QCOMPARE(h.readAll(), QByteArray("Changed in Studio."));
    h.close();
    // files from the computer copied in, a folder too
    QDir().mkpath(tmp.path() + "/in/deck");
    QFile a(tmp.path() + "/in/deck/one.csv");
    QVERIFY(a.open(QIODevice::WriteOnly));
    a.write("a,b\n");
    a.close();
    QVERIFY(card->addFiles({tmp.path() + "/in/deck"}, card->appFolder(), &err));
    QVERIFY(QFile::exists(card->appFolder() + "/deck/one.csv"));
    QVERIFY(!CardFileDialog::shownHere(card->appFolder() + "/missing.bin"));
    if (qEnvironmentVariableIsSet("STUDIO_SHOT_DIR")) {
        auto *dock = w.findChild<QDockWidget *>("card");
        dock->show();
        dock->raise();
        card->showPath(card->appFolder() + "/deck/one.csv");
        QTest::qWait(300);
        dock->grab().save(qEnvironmentVariable("STUDIO_SHOT_DIR") + "/card-panel.png");
    }
    QVERIFY(!card->removePath(card->pdaDir())); // never PDA/ itself
    QVERIFY(card->removePath(card->appFolder() + "/deck"));
    QVERIFY(!QFile::exists(card->appFolder() + "/deck"));
    w.findChild<SimDevice *>()->stop();
}

// A mistyped simulator command: its error in Output, with where to look.
void TestWindow::commandErrors()
{
    QSettings().clear();
    QTemporaryDir tmp;
    Project p;
    QString err;
    QVERIFY2(Project::create(tmp.path(), "quiet", "Quiet", &p, &err), qPrintable(err));
    MainWindow w;
    w.resize(1200, 800);
    w.show();
    QVERIFY(w.openProject(p.dir));
    auto *dev = w.findChild<SimDevice *>();
    QVERIFY(w.run());
    QTRY_VERIFY_WITH_TIMEOUT(dev->isRunning(), 10000);
    auto *console = w.findChild<ConsoleView *>();
    auto *entry = w.findChild<QLineEdit *>("simCommand");
    QVERIFY(console && entry);
    entry->setText("powr battery 3600");
    QTest::keyClick(entry, Qt::Key_Return);
    QTRY_VERIFY_WITH_TIMEOUT(console->toPlainText().contains("unknown or malformed command 'powr'"), 5000);
    QVERIFY(console->toPlainText().contains("Simulator Commands"));
    entry->setText("power source moon"); // a known command, a wrong value
    QTest::keyClick(entry, Qt::Key_Return);
    QTRY_VERIFY_WITH_TIMEOUT(console->toPlainText().contains("power source: unknown source 'moon'"), 5000);
    dev->stop();
}

// The game tools in Device > Game, on the OS's test game: every item gives the simulator a command
// it knows; a map and a sprite sheet open in their editors in the Design workspace.
void TestWindow::gameTools()
{
    QSettings().clear();
    QTemporaryDir tmp;
    QDir game(QStringLiteral(ALMANAC_OS_DIR "/tests/ui/game/hopper.pda"));
    QDir to(tmp.path());
    QVERIFY(to.mkpath("hopper.pda"));
    for (const QString &f : game.entryList(QDir::Files)) {
        QVERIFY(QFile::copy(game.filePath(f), to.filePath("hopper.pda/" + f)));
    }
    MainWindow w;
    w.resize(1200, 800);
    w.show();
    QVERIFY(w.openProject(to.filePath("hopper.pda")));
    w.openFile("meadow.tmj");
    QVERIFY(qobject_cast<MapEditor *>(w.currentTab()));
    w.openFile("hero.tsj");
    QVERIFY(qobject_cast<SheetEditor *>(w.currentTab()));
    auto *dev = w.findChild<SimDevice *>();
    QVERIFY(w.run());
    QTRY_VERIFY_WITH_TIMEOUT(dev->isRunning(), 10000);
    auto *console = w.findChild<ConsoleView *>();
    auto *menu = w.findChild<QMenu *>("gameMenu");
    QVERIFY(console && menu);
    QStringList done;
    std::function<void(QMenu *)> all = [&](QMenu *m) {
        for (QAction *a : m->actions()) {
            if (a->menu()) {
                all(a->menu());
            } else if (!a->isSeparator()) {
                a->trigger();
                done << a->text();
                QTest::qWait(30);
            }
        }
    };
    all(menu);
    QVERIFY(done.contains(w.tr("One Frame")) && done.contains(w.tr("Collision Boxes")));
    QTest::qWait(300);
    QVERIFY2(!console->toPlainText().contains("game:") && !console->toPlainText().contains("unknown or malformed"),
             qPrintable(console->toPlainText().right(400)));
    dev->stop();
}

// Run > Run from Scene: the project's scenes listed, and a run that starts at the one chosen (a
// scene_start.lua in the installed copy, never in the project).
void TestWindow::runFromScene()
{
    QSettings().clear();
    QTemporaryDir tmp;
    QDir game(QStringLiteral(ALMANAC_OS_DIR "/tests/ui/game/scenes.pda"));
    QDir to(tmp.path());
    QVERIFY(to.mkpath("scenes.pda/scenes"));
    for (const QString &f : {"main.lua", "manifest.json", "icon.pbm", "scenes/title.lua", "scenes/play.lua",
                             "scenes/over.lua"}) {
        QVERIFY(QFile::copy(game.filePath(f), to.filePath("scenes.pda/" + f)));
    }
    QVERIFY(QFile::copy(QStringLiteral(ALMANAC_OS_DIR "/sdk/lua/scene.lua"), to.filePath("scenes.pda/scene.lua")));
    MainWindow w;
    w.resize(1200, 800);
    w.show();
    QVERIFY(w.openProject(to.filePath("scenes.pda")));
    QCOMPARE(w.sceneNames(), QStringList({"over", "play", "title"}));
    auto *dev = w.findChild<SimDevice *>();
    w.runFromScene("play");
    QTRY_VERIFY_WITH_TIMEOUT(dev->isRunning(), 10000);
    QVERIFY(QFileInfo::exists(dev->cardRoot() + "/PDA/apps/scenes.pda/scene_start.lua"));
    QVERIFY(!QFileInfo::exists(to.filePath("scenes.pda/scene_start.lua")));
    auto *console = w.findChild<ConsoleView *>();
    QTRY_VERIFY_WITH_TIMEOUT(console->toPlainText().contains("Starting at the scene play."), 5000);
    QTest::qWait(800);
    // the play scene: "Caught 1 of 3" at the top left, where the title draws nothing
    const QImage shot = dev->frame().copy(0, 0, 240, 240);
    int dark = 0;
    for (int y = 4; y < 16; y++) {
        for (int x = 4; x < 80; x++) {
            dark += shot.pixelColor(x, y).lightness() < 100;
        }
    }
    QVERIFY2(dark > 20, "not the play scene");
    QVERIFY2(!console->toPlainText().contains("App Error"), qPrintable(console->toPlainText().right(400)));
    dev->stop();
    QVERIFY(w.run()); // a plain run starts at the title again
    QTRY_VERIFY_WITH_TIMEOUT(dev->isRunning(), 10000);
    QVERIFY(!QFileInfo::exists(dev->cardRoot() + "/PDA/apps/scenes.pda/scene_start.lua"));
    dev->stop();
}

// The Map dock: the app's screens, code, calls and files; a row opens its line.
void TestWindow::mapDock()
{
    QSettings().clear();
    QTemporaryDir tmp;
    Project src;
    QString err;
    QVERIFY(Project::open(QStringLiteral(ALMANAC_OS_DIR "/sdk/examples/tally.pda"), &src, &err));
    QVERIFY2(src.copyTo(tmp.path(), &err), qPrintable(err));
    MainWindow w;
    w.resize(1200, 800);
    w.show();
    QVERIFY(w.openProject(tmp.path() + "/tally.pda"));
    auto *dock = w.findChild<QDockWidget *>("map");
    QVERIFY(dock);
    dock->show();
    dock->raise();
    auto *tree = w.findChild<QTreeWidget *>("mapTree");
    QVERIFY(tree);
    QVERIFY2(dock->widget()->minimumSizeHint().width() < 160,
             qPrintable(QString::number(dock->widget()->minimumSizeHint().width())));
    QTRY_VERIFY(tree->topLevelItemCount() == 4);
    QTreeWidgetItem *code = tree->topLevelItem(1);
    QVERIFY(code->text(0).startsWith("Code"));
    QVERIFY(code->childCount() >= 1);
    QTreeWidgetItem *fn = code->child(0)->child(0);
    QVERIFY(fn);
    code->child(0)->setExpanded(true);
    tree->setCurrentItem(fn);
    emit tree->itemActivated(fn, 0);
    auto *tabs = w.findChild<QTabWidget *>("documents");
    QTRY_VERIFY(tabs->count() > 0);
    auto *ed = qobject_cast<CodeEditor *>(tabs->currentWidget());
    QVERIFY(ed);
    QCOMPARE(ed->textCursor().blockNumber() + 1, fn->data(0, Qt::UserRole + 1).toInt());
    if (qEnvironmentVariableIsSet("STUDIO_SHOT_DIR")) {
        tree->topLevelItem(2)->setExpanded(true);
        QTest::qWait(200);
        dock->grab().save(qEnvironmentVariable("STUDIO_SHOT_DIR") + "/map-dock.png");
    }
}

// Studio in other languages: every language's file is there, menus translated, Preferences' choice.
void TestWindow::languages()
{
    QSettings().clear();
    const QString dir = QStringLiteral(ALMANAC_STUDIO_DIR "/i18n");
    for (const auto &l : StudioLang::languages()) {
        if (l.first == "en") {
            continue;
        }
        QTranslator t;
        QVERIFY2(t.load("studio_" + l.first, dir), qPrintable(l.first));
        QVERIFY2(!t.translate("MainWindow", "&File").isEmpty(), qPrintable(l.first));
    }
    QTranslator es;
    QVERIFY(es.load("studio_es", dir));
    QCOMPARE(es.translate("MainWindow", "&File"), QString("&Archivo"));
    QCOMPARE(StudioLang::chosen(), QString());
    StudioLang::setChosen("de");
    QCOMPARE(StudioLang::effective(), QString("de"));
    StudioLang::setChosen(QString());
    QVERIFY(!StudioLang::effective().isEmpty());
    // the window in Spanish
    QCoreApplication::installTranslator(&es);
    {
        MainWindow w;
        w.show();
        QStringList menus;
        for (QAction *a : w.menuBar()->actions()) {
            menus << a->text();
        }
        QVERIFY2(menus.contains("&Archivo"), qPrintable(menus.join('|')));
        if (qEnvironmentVariableIsSet("STUDIO_SHOT_DIR")) {
            w.resize(1200, 760);
            QTest::qWait(300);
            w.grab().save(qEnvironmentVariable("STUDIO_SHOT_DIR") + "/studio-es.png");
        }
    }
    QCoreApplication::removeTranslator(&es);
}


// Project > New Tune and New Sound Effect: sounds/<name>.mml in the tune editor, and saving it writes
// the Lua module the app requires.
void TestWindow::tunes()
{
    QSettings().clear();
    QTemporaryDir tmp;
    QDir game(QStringLiteral(ALMANAC_OS_DIR "/tests/ui/game/hopper.pda"));
    QDir to(tmp.path());
    QVERIFY(to.mkpath("hopper.pda"));
    for (const QString &f : game.entryList(QDir::Files)) {
        QVERIFY(QFile::copy(game.filePath(f), to.filePath("hopper.pda/" + f)));
    }
    MainWindow w;
    w.resize(1200, 800);
    w.show();
    QVERIFY(w.openProject(to.filePath("hopper.pda")));
    TuneEditor *ed = w.newTune(false, "theme");
    QVERIFY(ed);
    QCOMPARE(w.currentTab(), static_cast<QWidget *>(ed));
    QVERIFY(ed->problem().isEmpty());
    QString err;
    QVERIFY(ed->save(&err));
    QFile lua(to.filePath("hopper.pda/sounds/theme.lua"));
    QVERIFY(lua.open(QIODevice::ReadOnly));
    QVERIFY(lua.readAll().contains("pda.tune(v, notes, loop)"));
    TuneEditor *fx = w.newTune(true, "coin");
    QVERIFY(fx && fx->voice(1).notes.size() == 2);
    w.openFile("sounds/theme.mml");
    QCOMPARE(w.currentTab(), static_cast<QWidget *>(ed));
}

#include "test_window.moc"
