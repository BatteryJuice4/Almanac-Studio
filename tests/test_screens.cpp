// test_screens.cpp — On Every Screen (screencheck.h, screensdialog.h): what is told about a
// form, and the pictures of a form and of an app on each panel.
#include <QDir>
#include <QListWidget>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include "formcode.h"
#include "formdesigner.h"
#include "mainwindow.h"
#include "manifest.h"
#include "screencheck.h"
#include "screensdialog.h"

extern "C" {
#include "simlib.h"
}

class TestScreens : public QObject
{
    Q_OBJECT

    static FormControl put(Form &f, const QString &kind, const QString &name, QRect r)
    {
        FormControl c = f.make(kind, r.topLeft());
        c.name = name;
        c.r = r;
        f.controls << c;
        return c;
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

    // Every app area is as wide as its panel, and square.
    void areas()
    {
        for (const ScreenKind &k : screenKinds()) {
            int w, h, pitch;
            QVERIFY(simlib_panel_size(k.panel.toLatin1().constData(), &w, &h, &pitch));
            QCOMPARE(k.area, QSize(w, w));
        }
    }

    void issues()
    {
        Form f;
        put(f, "label", "TITLE", {4, 20, 60, 16}); // fits, stays top left: fine
        QCOMPARE(screenIssues(f, true), QStringList());
        f.controls[0].props["text"] = "Far too much text for this";
        QVERIFY(screenIssues(f, false).join(' ').contains("TITLE: its text is cut"));
        f.controls[0].props["style"] = "wrap";
        QCOMPARE(screenIssues(f, true), QStringList());

        put(f, "list", "BIRDS", {4, 40, 232, 160});
        put(f, "button", "OK", {4, 220, 40, 16});
        put(f, "button", "CANCEL", {180, 220, 56, 16});
        QCOMPARE(screenIssues(f, false), QStringList()); // it keeps to 240 x 240
        QString all = screenIssues(f, true).join('\n');
        QVERIFY2(
            all.contains(
                "BIRDS stays where it is on a bigger screen: let it stretch to the right edge."),
            qPrintable(all));
        QVERIFY(all.contains(
            "OK stays where it is on a bigger screen: let it follow the bottom edge."));
        QVERIFY(all.contains(
            "CANCEL stays where it is on a bigger screen: let it follow the right edge and "
            "follow the bottom edge."));
        // the list follows, the buttons under it don't: now it covers them
        f.controls[1].h = FormControl::FillW;
        f.controls[1].v = FormControl::FillH;
        all = screenIssues(f, true).join('\n');
        QVERIFY2(all.contains("BIRDS and OK overlap on the"), qPrintable(all));
        f.controls[2].v = f.controls[3].v = FormControl::Bottom;
        f.controls[3].h = FormControl::Right;
        QCOMPARE(screenIssues(f, true), QStringList());
    }

    void pictures()
    {
        QTemporaryDir tmp;
        Project src, p;
        QString err;
        QVERIFY(
            Project::open(QStringLiteral(ALMANAC_OS_DIR "/sdk/examples/tally.pda"), &src, &err));
        QVERIFY(src.copyTo(tmp.path(), &err));
        QVERIFY(Project::open(tmp.path() + "/tally.pda", &p, &err));
        ScreenDrawer d;
        d.setProgram(STUDIO_BIN);
        QSignalSpy done(&d, &ScreenDrawer::done);
        d.drawApp(p);
        QVERIFY(done.wait(60000));
        QCOMPARE(d.pictures().size(), 4);
        for (const ScreenPicture &s : d.pictures()) {
            QVERIFY2(!s.image.isNull() && s.error.isEmpty(), qPrintable(s.error));
        }
        QCOMPARE(d.pictures()[0].image.size(), QSize(240, 320));
        QCOMPARE(d.pictures()[1].image.size(), QSize(240, 400));
        QCOMPARE(d.pictures()[3].image.size(), QSize(336, 536));
        QVERIFY(d.pictures()[1].image != d.pictures()[2].image); // color

        // an app that fails: the picture is the device's message, and why
        QFile f(p.path("main.lua"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("local app = {}\nfunction app.start() error('oops') end\nreturn app\n");
        f.close();
        d.drawApp(p);
        QVERIFY(done.wait(60000));
        QVERIFY2(d.pictures()[0].error.contains("oops"), qPrintable(d.pictures()[0].error));
    }

    // The window: the designer's form as it is now, drawn again when it changes.
    void window()
    {
        QTemporaryDir tmp;
        Project src;
        QString err;
        QVERIFY(
            Project::open(QStringLiteral(ALMANAC_OS_DIR "/sdk/examples/tally.pda"), &src, &err));
        QVERIFY(src.copyTo(tmp.path(), &err));
        MainWindow w;
        w.show();
        QVERIFY(w.openProject(tmp.path() + "/tally.pda"));
        Project p;
        QVERIFY(Project::open(tmp.path() + "/tally.pda", &p, &err));
        Form form;
        put(form, "button", "GO", {20, 200, 60, 16});
        QVERIFY2(saveForm(p, "main", form, &err), qPrintable(err));
        FormDesigner *d = w.openForm("forms/main.form");
        QVERIFY(d);
        w.showScreens();
        auto *s = w.findChild<ScreensDialog *>();
        QVERIFY(s);
        s->drawer()->setProgram(STUDIO_BIN);
        QSignalSpy done(s->drawer(), &ScreenDrawer::done);
        s->draw();
        QVERIFY(done.wait(60000));
        QImage before = s->drawer()->pictures()[0].image;
        QVERIFY2(!before.isNull(), qPrintable(s->drawer()->pictures()[0].error));
        QVERIFY(s->findChild<QListWidget *>()->item(0)->text().contains("No problems"));
        d->edit([](Form &f) { f.controls[0].props["text"] = "A long button's text"; });
        QVERIFY(done.wait(60000));
        QVERIFY(s->drawer()->pictures()[0].image != before);
        QVERIFY(s->findChild<QListWidget *>()->item(0)->text().contains("text is cut"));
    }
};

QTEST_MAIN(TestScreens)
#include "test_screens.moc"
