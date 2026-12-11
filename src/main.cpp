// main.cpp — Almanac Studio.
//
//   almanac-studio [PROJECT.pda] [--run] [--panel NAME] [--open FILE]
//                  [--screenshot OUT.png [--wait MS]] [--tap X,Y]... [--show icon|details]
//                  [--break FILE:LINE]... [--guide PAGE.md|pda.CALL] [--theme dark|light|system]
//                  [--workspace design|script|device|guide]
//
// --screenshot saves the window after --wait milliseconds (default 1500) and quits: with
// QT_QPA_PLATFORM=offscreen it checks the window without a screen.
#include <QApplication>
#include <cstdio>
#include <cstdlib>
#include <QCommandLineParser>
#include <QDockWidget>
#include <QSettings>
#include <QTimer>

#include "api_names.h"
#include "codeeditor.h"
#include "guideview.h"
#include "formdesigner.h"
#include "mainwindow.h"
#include "simdevice.h"
#include "theme.h"

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName("Almanac");
    QApplication::setApplicationName("Almanac Studio");
    QApplication::setApplicationVersion("0.7");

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
    QCommandLineOption wsOpt("workspace", "Show a workspace: design, script, device or guide.", "name");
    QCommandLineOption themeOpt("theme", "Use this theme for this run: dark, light or system.", "name");
    QCommandLineOption exampleOpt("example", "Open an example's copy (its folder, or tally.pda).", "folder");
    QCommandLineOption showOpt("show", "Show Project Settings (icon, details) for the screenshot.",
                               "dialog");
    QCommandLineOption selectOpt("select", "Choose this control in the form --open opened.", "name");
    QCommandLineOption handlerOpt("handler", "Go to the handler of this control of the form --open opened.",
                                  "name");
    cli.addOptions(
        {selectOpt, handlerOpt, runOpt, panelOpt, openOpt, shotOpt, waitOpt, tapOpt, showOpt, breakOpt, guideOpt, themeOpt, wsOpt, raiseOpt, exampleOpt});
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
    QString project = cli.positionalArguments().value(0);
    if (project.isEmpty() && !cli.isSet(shotOpt) && QSettings().value("ui/openLast", false).toBool()) {
        project = QSettings().value("lastProject").toString();
    }
    bool opened = cli.isSet(exampleOpt) ? w.openExampleNamed(cli.value(exampleOpt))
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
                if (show == "icon") {
                    w.editIcon();
                } else {
                    w.editDetails();
                }
            });
        }
        QTimer::singleShot(wait, &w, [&w, out]() {
            w.grab().save(out);
            w.device()->stop();
            // (no "save changes?": a screenshot run leaves files as they are)
            std::fflush(nullptr);
            std::_Exit(0);
        });
    }
    return app.exec();
}
