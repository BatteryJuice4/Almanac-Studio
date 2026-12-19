// main.cpp — Almanac Studio.
//
//   almanac-studio [PROJECT.pda] [--run] [--panel NAME] [--open FILE]
//                  [--screenshot OUT.png [--wait MS]] [--tap X,Y]... [--show icon|details]
//                  [--break FILE:LINE]... [--guide PAGE.md|pda.CALL] [--theme dark|light|system]
//                  [--workspace design|script|device|guide]
//
//   almanac-studio --run-test SCRIPT --project DIR [--work DIR] [--update-refs] [--panel NAME]
//   almanac-studio --run-plugin-tests DIR
//   almanac-studio --mcp
//
// --mcp is for AI programs: MCP on stdin/stdout, passed to the running Studio when
// Preferences > AI allows it (mcplink.h, docs/ai.md).
//
// --run-test runs one app test with no window (apptests.h: the Tests panel runs each in
// its own process this way) and exits with the failed checks, or 100.
//
// --run-plugin-tests runs a plugin's tests (plugintest.h) and exits with how many failed, or 100.
//
// --screenshot saves the window after --wait milliseconds (default 1500) and quits: with
// QT_QPA_PLATFORM=offscreen it checks the window without a screen.
#include <QApplication>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QCommandLineParser>
#include <QDockWidget>
#include <QSettings>
#include <QTimer>

#include "api_names.h"
#include "apptests.h"
#include "codeeditor.h"
#include "guideview.h"
#include "buildtoolsdialog.h"
#include "findwidgets.h"
#include "formdesigner.h"
#include "mainwindow.h"
#include "mcplink.h"
#include "places.h"
#include "plugintest.h"
#include "screencheck.h"
#include "screensdialog.h"
#include "simdevice.h"
#include "studiolang.h"
#include "theme.h"

static int runTest(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("Almanac");
    QCoreApplication::setApplicationName("Almanac Studio");
    placesInit();
    QCommandLineParser cli;
    cli.addOption({"run-test", "Runs an app test.", "script"});
    cli.addOption({"project", "The app's project folder.", "dir"});
    cli.addOption({"work", "Where the device and what it saw go.", "dir"});
    cli.addOption({"update-refs", "Saves the pictures instead of comparing."});
    cli.addOption({"panel", "The panel.", "name"});
    cli.process(app);
    QString project = cli.value("project");
    if (project.isEmpty()) { // the script's folder is <project>/tests
        project = QFileInfo(cli.value("run-test")).absoluteDir().absolutePath() + "/..";
    }
    Project p;
    QString err;
    if (!Project::open(QDir::cleanPath(QDir(project).absolutePath()), &p, &err)) {
        std::fprintf(stderr, "%s\n", qPrintable(err));
        return 100;
    }
    QString work = cli.value("work");
    if (work.isEmpty()) {
        work = testWorkDir(p);
    }
    return runTestCommand(cli.value("run-test"), p.dir, cli.isSet("update-refs"), cli.value("panel"), work);
}

// `--draw-screen OUT.png`: a package's first screen on one panel (screencheck.h).
static int drawScreen(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("Almanac");
    QCoreApplication::setApplicationName("Almanac Studio");
    placesInit();
    QCommandLineParser cli;
    cli.addOption({"draw-screen", "Draws a package's first screen.", "png"});
    cli.addOption({"project", "The package's folder.", "dir"});
    cli.addOption({"work", "Where the device goes.", "dir"});
    cli.addOption({"panel", "The panel.", "name"});
    cli.addOption({"color", "In color."});
    cli.addOption({"lang", "In this language, telling what is cut short.", "tag"});
    cli.process(app);
    return drawScreenCommand(cli.value("project"), cli.value("panel"), cli.isSet("color"), cli.value("draw-screen"),
                             cli.value("work"), cli.value("lang"));
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "--mcp") == 0) {
            return runMcpBridge(argc, argv); // for AI programs (mcplink.h), no window
        }
        if (std::strcmp(argv[i], "--run-test") == 0) {
            return runTest(argc, argv);
        }
        if (std::strcmp(argv[i], "--run-plugin-tests") == 0) {
            QCoreApplication app(argc, argv);
            QCoreApplication::setOrganizationName("Almanac");
            QCoreApplication::setApplicationName("Almanac Studio");
            placesInit();
            return runPluginTestsCommand(QString::fromLocal8Bit(i + 1 < argc ? argv[i + 1] : "."));
        }
        if (std::strcmp(argv[i], "--draw-screen") == 0) {
            return drawScreen(argc, argv);
        }
    }
    QApplication app(argc, argv);
    QApplication::setOrganizationName("Almanac");
    QApplication::setApplicationName("Almanac Studio");
    QApplication::setApplicationVersion(STUDIO_VERSION);
    QApplication::setWindowIcon(QIcon(":/icon.png"));
    placesInit();
    QString language; // --language TAG: this once (a screenshot in a language), else Preferences'
    for (int i = 1; i + 1 < argc; i++) {
        if (std::strcmp(argv[i], "--language") == 0) {
            language = QString::fromLocal8Bit(argv[i + 1]);
        }
    }
    StudioLang::install(&app, language);

    QCommandLineParser cli;
    cli.setApplicationDescription("The app-making tool for the Almanac handheld.");
    cli.addHelpOption();
    cli.addPositionalArgument("project", "An app project: a folder named <id>.pda.");
    QCommandLineOption runOpt("run", "Run the project on the simulated device.");
    QCommandLineOption panelOpt("panel", "Screen: ls044 (default), jdi027, ls032.", "name");
    QCommandLineOption openOpt("open", "Also open this file of the project.", "file");
    QCommandLineOption shotOpt("screenshot", "Save the window as a PNG and quit.", "file");
    QCommandLineOption waitOpt("wait", "Milliseconds before --screenshot (1500).", "ms", "1500");
    QCommandLineOption tapOpt("tap", "Tap the device at X,Y before the screenshot.", "x,y");
    QCommandLineOption guideOpt(
        "guide", "Show the guide: a page (tutorial.md) or a call (pda.button).", "page|call");
    QCommandLineOption breakOpt("break", "Set a breakpoint before --run.", "file:line");
    QCommandLineOption raiseOpt("raise", "Bring a dock to the front (files, problems, ...).", "dock");
    QCommandLineOption langOpt("language", "Studio's language this time: en, es, fr, de, ja, it, pt_BR, pl, uk, el.",
                               "tag");
    QCommandLineOption wsOpt("workspace", "Show a workspace: design, script, device or guide.", "name");
    QCommandLineOption themeOpt("theme", "Use this theme for this run: dark, light or system.", "name");
    QCommandLineOption exampleOpt("example", "Open an example's copy (its folder, or tally.pda).", "folder");
    QCommandLineOption showOpt("show", "Show Project Settings (icon, details), Build Tools (buildtools), On Every Screen (screens) New Project (newproject) or Preferences (preferences) for the screenshot.",
                               "dialog");
    QCommandLineOption selectOpt("select", "Choose this control in the form --open opened.", "name");
    QCommandLineOption handlerOpt("handler", "Go to the handler of this control of the form --open opened.",
                                  "name");
    QCommandLineOption findOpt("find", "Find this in the open file and in the project's files.", "text");
    QCommandLineOption paletteOpt("palette", "Open the command palette with this typed (\">\" for commands).",
                                  "text");
    cli.addOptions({findOpt, paletteOpt});
    cli.addOptions(
        {selectOpt, handlerOpt, runOpt, panelOpt, openOpt, shotOpt, waitOpt, tapOpt, showOpt, breakOpt, guideOpt, themeOpt, wsOpt, langOpt, raiseOpt, exampleOpt});
    cli.process(app);
    if (cli.isSet(themeOpt)) {
        QString t = cli.value(themeOpt);
        Theme::apply(t == "light" ? Theme::Light : t == "system" ? Theme::System : Theme::Dark);
    } else {
        Theme::applySaved();
    }

    QStringList api;
    for (const char *n : kApiNames) {
        api << QString::fromLatin1(n);
    }
    api.sort();
    CodeEditor::setApiNames(api);

    MainWindow w;
    if (cli.isSet(panelOpt)) {
        w.setPanel(cli.value(panelOpt));
    }
    w.show();
    if (!cli.isSet(shotOpt)) {
        w.lookForNewVersion(); // if the user wants that
    }
    QString project = cli.positionalArguments().value(0);
    if (project.isEmpty() && !cli.isSet(shotOpt) && QSettings().value("ui/openLast", false).toBool()) {
        project = QSettings().value("lastProject").toString();
    }
    bool opened = cli.isSet(exampleOpt) ? w.openExampleNamed(cli.value(exampleOpt), false)
                                        : !project.isEmpty() && w.openProject(project);
    if (!opened) {
        w.showManager();
    }
    if (opened) {
        if (cli.isSet(openOpt)) {
            w.openFile(cli.value(openOpt));
            auto *d = qobject_cast<FormDesigner *>(w.currentTab());
            QString name = cli.isSet(handlerOpt) ? cli.value(handlerOpt) : cli.value(selectOpt);
            int i = d && !name.isEmpty() ? d->form().indexOf(name) : -1;
            if (i >= 0) {
                d->select(i);
                if (cli.isSet(handlerOpt)) {
                    w.goToHandler(d, i);
                }
            }
        }
        if (cli.isSet(findOpt)) {
            w.findText(cli.value(findOpt));
        }
        if (cli.isSet(paletteOpt)) {
            QString typed = cli.value(paletteOpt);
            QTimer::singleShot(300, &w, [&w, typed]() { w.openPalette(typed); });
        }
        if (cli.isSet(guideOpt)) {
            QString g = cli.value(guideOpt);
            if (g.endsWith(".md")) {
                w.showGuide(g);
            } else {
                w.showGuide()->showApi(g);
            }
        }
        for (const QString &b : cli.values(breakOpt)) {
            w.addBreakpoint(b.section(':', 0, 0), b.section(':', 1, 1).toInt());
        }
        if (cli.isSet(runOpt)) {
            w.run();
        }
    }
    for (const QString &d : cli.values(raiseOpt)) {
        QTimer::singleShot(0, &w, [&w, d]() {
            if (auto *dock = w.findChild<QDockWidget *>(d)) {
                dock->show();
                dock->raise();
            }
        });
    }
    if (cli.isSet(wsOpt)) {
        QString n = cli.value(wsOpt);
        if (n == "guide") {
            w.showGuide();
        } else {
            w.setWorkspace(n == "design" ? MainWindow::Design : n == "device" ? MainWindow::Device : MainWindow::Script);
        }
    }
    if (cli.isSet(shotOpt)) {
        int wait = cli.value(waitOpt).toInt();
        QStringList taps = cli.values(tapOpt);
        QTimer::singleShot(wait / 2, &w, [&w, taps]() {
            for (const QString &t : taps) {
                int x = t.section(',', 0, 0).toInt(), y = t.section(',', 1, 1).toInt();
                w.device()->pen(SimDevice::PenDown, x, y);
                w.device()->pen(SimDevice::PenUp, x, y);
            }
        });
        QString out = cli.value(shotOpt), show = cli.value(showOpt);
        if (!show.isEmpty()) {
            // Project Settings on its Icon or App section
            QTimer::singleShot(wait / 2, &w, [&w, show]() {
                if (show == "buildtools") {
                    w.showBuildTools(false);
                } else if (show == "screens") {
                    w.showScreens();
                } else if (show == "preferences") {
                    w.showPreferences(); // modal: the screenshot is taken while it's open
                } else if (show == "lesson") {
                    w.startLesson();
                } else if (show == "newproject") {
                    w.newProject();
                } else if (show == "icon") {
                    w.editIcon();
                } else {
                    w.editDetails();
                }
            });
        }
        QTimer::singleShot(wait, &w, [&w, out]() {
            w.grab().save(out);
            // popups are windows of their own: the palette goes beside (OUT-palette.png)
            if (auto *pal = w.findChild<CommandPalette *>(); pal && pal->isVisible()) {
                QString o = out;
                pal->grab().save(o.insert(o.lastIndexOf('.'), "-palette"));
            }
            if (QWidget *modal = QApplication::activeModalWidget()) { // OUT-dialog.png
                QString o = out;
                modal->grab().save(o.insert(o.lastIndexOf('.'), "-dialog"));
            }
            if (auto *bt = w.findChild<BuildToolsDialog *>(); bt && bt->isVisible()) {
                QString o = out;
                bt->grab().save(o.insert(o.lastIndexOf('.'), "-buildtools"));
            }
            if (auto *sc = w.findChild<ScreensDialog *>()) {
                QString o = out;
                sc->grab().save(o.insert(o.lastIndexOf('.'), "-screens"));
            }
            w.device()->stop();
            // (no "save changes?": a screenshot run leaves files as they are)
            std::fflush(nullptr);
            std::_Exit(0);
        });
    }
    return app.exec();
}
