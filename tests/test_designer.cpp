// test_designer.cpp — the form designer driven with the mouse and keys: place, move,
// size, nudge, tabs, undo, rename, save; the saved file reads back the same. Docked (as
// Studio's window shows it): the palette and fields leave it, the Scene tree follows.
#include <QApplication>
#include <QFile>
#include <QWheelEvent>
#include <QListWidget>
#include <QTreeWidget>
#include <QTemporaryDir>
#include <QStandardPaths>
#include <QSettings>
#include <QComboBox>
#include <QtTest>

#include "form.h"
#include "formdesigner.h"
#include "iconeditor.h"
#include "pbmicon.h"
#include "simdevice.h"

class TestDesigner : public QObject
{
    Q_OBJECT
  private:
    // Widget point for an app point on the canvas (its zoom and centring).
    static QPoint at(FormCanvas *c, FormDesigner *d, QPoint app)
    {
        QSize a = d->area();
        int z = qBound(1, qMin((c->width() - 16) / a.width(), (c->height() - 16) / a.height()), 3);
        QPoint o((c->width() - a.width() * z) / 2, (c->height() - a.height() * z) / 2);
        return o + app * z + QPoint(z / 2, z / 2);
    }
    static void pick(FormDesigner *d, const QString &kind)
    {
        auto *pal = d->findChild<QListWidget *>();
        for (int i = 0; i < pal->count(); i++) {
            if (pal->item(i)->data(Qt::UserRole).toString() == kind) {
                QRect r = pal->visualItemRect(pal->item(i));
                QTest::mouseClick(pal->viewport(), Qt::LeftButton, {}, r.center());
                return;
            }
        }
        QFAIL("no such kind in the palette");
    }

  private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true); // the zoom is kept in the settings
        QSettings().clear();
    }
    void cleanupTestCase()
    {
        QSettings().clear();
    }

    // Zoom: fit by default, a chosen size scrolls, Ctrl+wheel and Ctrl+0, kept.
    void zoom()
    {
        QTemporaryDir tmp;
        QString path = tmp.path() + "/main.lua";
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(Form().toLua("main"));
        f.close();
        SimDevice dev(tmp.path() + "/device");
        FormDesigner d(path, &dev);
        QString err;
        QVERIFY2(d.load(&err), qPrintable(err));
        d.resize(1000, 700);
        d.show();
        QVERIFY(QTest::qWaitForWindowExposed(&d));
        FormCanvas *c = d.canvas();
        QCOMPARE(c->userZoom(), 0);
        int fit = c->zoom();
        QVERIFY(fit >= 1 && fit <= 3);
        QComboBox *box = nullptr;
        for (QComboBox *b : d.findChildren<QComboBox *>()) {
            if (b->count() == 5 && b->itemText(0) == "Fit") {
                box = b;
            }
        }
        QVERIFY(box);
        box->setCurrentIndex(4); // 400%
        QCOMPARE(c->zoom(), 4);
        QCOMPARE(c->minimumSizeHint(), d.area() * 4 + QSize(16, 16));
        QTest::qWait(50);
        QVERIFY(c->height() >= d.area().height() * 4); // taller than the view: it scrolls
        QCOMPARE(QSettings().value("designer/zoom").toInt(), 4);
        QWheelEvent wheel(QPointF(10, 10), c->mapToGlobal(QPointF(10, 10)), QPoint(), QPoint(0, -120), Qt::NoButton,
                          Qt::ControlModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(c, &wheel);
        QCOMPARE(c->zoom(), 3);
        QCOMPARE(box->currentText(), QString("300%"));
        QTest::keyClick(c, Qt::Key_0, Qt::ControlModifier);
        QCOMPARE(c->userZoom(), 0);
        QTest::qWait(50); // laid out in the view again
        QCOMPARE(c->zoom(), fit);
        QCOMPARE(box->currentText(), QString("Fit"));
    }

    void designAForm()
    {
        QTemporaryDir tmp;
        QString path = tmp.path() + "/main.lua";
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(Form().toLua("main"));
        f.close();

        SimDevice dev(tmp.path() + "/device"); // not started: the canvas draws outlines
        FormDesigner d(path, &dev);
        QString err;
        QVERIFY2(d.load(&err), qPrintable(err));
        d.resize(1000, 700);
        d.show();
        QVERIFY(QTest::qWaitForWindowExposed(&d));
        FormCanvas *c = d.canvas();

        // Place a button at (20, 200).
        pick(&d, "button");
        QCOMPARE(d.placing(), QString("button"));
        QTest::mouseClick(c, Qt::LeftButton, {}, at(c, &d, {20, 200}));
        QCOMPARE(d.form().controls.size(), 1);
        QCOMPARE(d.selected(), 0);
        QCOMPARE(d.form().controls[0].r.topLeft(), QPoint(20, 200));
        QVERIFY(d.isModified());

        // Drag it by (+30, -50).
        QPoint from = at(c, &d, {25, 205});
        QTest::mousePress(c, Qt::LeftButton, {}, from);
        QTest::mouseMove(c, at(c, &d, {40, 180}));
        QTest::mouseMove(c, at(c, &d, {55, 155}));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(c, &d, {55, 155}));
        QCOMPARE(d.form().controls[0].r.topLeft(), QPoint(50, 150));

        // Size it from the bottom-right handle.
        QRect r = d.form().controls[0].r;
        QTest::mousePress(c, Qt::LeftButton, {}, at(c, &d, r.bottomRight()));
        QTest::mouseMove(c, at(c, &d, r.bottomRight() + QPoint(20, 6)));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(c, &d, r.bottomRight() + QPoint(20, 6)));
        QCOMPARE(d.form().controls[0].r.size(), r.size() + QSize(20, 6));

        // Nudge with the keys; undo takes back the whole nudge, then the size.
        QTest::keyClick(c, Qt::Key_Right);
        QTest::keyClick(c, Qt::Key_Right, Qt::ShiftModifier);
        QCOMPARE(d.form().controls[0].r.x(), 55);
        d.undo();
        QCOMPARE(d.form().controls[0].r.x(), 50);
        d.undo();
        QCOMPARE(d.form().controls[0].r.size(), r.size());
        d.redo();

        // A tab row, and a list placed below it goes on the tab shown.
        pick(&d, "tabs");
        QTest::mouseClick(c, Qt::LeftButton, {}, at(c, &d, {4, 18}));
        QCOMPARE(d.form().controls.size(), 2);
        pick(&d, "list");
        QTest::mouseClick(c, Qt::LeftButton, {}, at(c, &d, {10, 50}));
        QCOMPARE(d.form().controls[2].tabs, QString("TABS1"));
        QCOMPARE(d.form().controls[2].tab, 1);
        // Clicking the second tab shows it: the list is hidden and can't be hit.
        QTest::mouseClick(c, Qt::LeftButton, {}, at(c, &d, {4 + 228 * 3 / 4, 26}));
        QCOMPARE(d.shownTab(d.form().controls[1]), 2);
        QVERIFY(!d.isShown(d.form().controls[2]));
        QTest::mouseClick(c, Qt::LeftButton, {}, at(c, &d, {30, 80}));
        QCOMPARE(d.selected(), -1);
        // The preview draws the tab shown, but the file keeps the row's own choice.
        QCOMPARE(d.previewForm().controls[1].prop("sel").toInt(), 2);
        QCOMPARE(d.form().controls[1].prop("sel").toInt(), 1);

        // Copy and remove.
        d.select(0);
        QTest::keyClick(c, Qt::Key_D, Qt::ControlModifier);
        QCOMPARE(d.form().controls.size(), 4);
        QCOMPARE(d.form().controls[3].name, QString("BUTTON2"));
        QTest::keyClick(c, Qt::Key_Delete);
        QCOMPARE(d.form().controls.size(), 3);
        QVERIFY(d.form().problems().isEmpty());

        if (qEnvironmentVariableIsSet("STUDIO_SHOT")) {
            d.showTab("TABS1", 1);
            d.select(2);
            QTest::qWait(50); // new child widgets are shown on the next pass
            d.grab().save(qEnvironmentVariable("STUDIO_SHOT"));
        }

        // Save, and the file reads back as designed.
        QVERIFY(d.save(&err));
        QVERIFY(!d.isModified());
        QFile saved(path);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        Form back;
        QVERIFY2(Form::fromLua(saved.readAll(), &back, &err), qPrintable(err));
        QCOMPARE(back.controls.size(), 3);
        QCOMPARE(back.controls[back.indexOf("BUTTON1")].r,
                 QRect(QPoint(50, 150), r.size() + QSize(20, 6)));
        QCOMPARE(back.controls[back.indexOf("LIST1")].tabs, QString("TABS1"));
    }

    void severalAtOnce()
    {
        QTemporaryDir tmp;
        QString path = tmp.path() + "/main.lua";
        Form start;
        for (QPoint p : {QPoint(10, 20), QPoint(60, 80), QPoint(120, 140), QPoint(200, 200)}) {
            FormControl c = start.make("button", p);
            c.r.setSize({30, 15});
            start.controls << c;
        }
        start.controls[3].r = QRect(180, 200, 50, 20);
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(start.toLua("main"));
        f.close();

        SimDevice dev(tmp.path() + "/device");
        FormDesigner d(path, &dev);
        QString err;
        QVERIFY2(d.load(&err), qPrintable(err));
        d.resize(1000, 700);
        d.show();
        QVERIFY(QTest::qWaitForWindowExposed(&d));
        FormCanvas *c = d.canvas();
        auto rect = [&](int i) { return d.form().controls[i].r; };

        // Click one, Shift+click another: both chosen, the last is the main one.
        QTest::mouseClick(c, Qt::LeftButton, {}, at(c, &d, {15, 25}));
        QTest::mouseClick(c, Qt::LeftButton, Qt::ShiftModifier, at(c, &d, {65, 85}));
        QCOMPARE(d.selection(), QList<int>({0, 1}));
        QCOMPARE(d.selected(), 1);
        // Shift+click again takes it away.
        QTest::mouseClick(c, Qt::LeftButton, Qt::ShiftModifier, at(c, &d, {65, 85}));
        QCOMPARE(d.selection(), QList<int>({0}));
        QCOMPARE(d.selected(), 0);

        // A rubber band from empty space around the first three.
        QTest::mousePress(c, Qt::LeftButton, {}, at(c, &d, {2, 2}));
        QTest::mouseMove(c, at(c, &d, {100, 100}));
        QTest::mouseMove(c, at(c, &d, {150, 160}));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(c, &d, {150, 160}));
        QCOMPARE(d.selection().size(), 3);
        QVERIFY(!d.selection().contains(3));

        // Align left with the main one (the last chosen: index 2, x 120).
        int ref = d.selected();
        d.align(Align::Left);
        for (int i : d.selection()) {
            QCOMPARE(rect(i).x(), rect(ref).x());
        }
        d.undo();
        QCOMPARE(rect(0).x(), 10);
        QCOMPARE(d.selection().size(), 3); // still chosen after undo

        // The panel offers the align buttons.
        if (qEnvironmentVariableIsSet("STUDIO_MULTI_SHOT")) {
            QTest::qWait(50);
            d.grab().save(qEnvironmentVariable("STUDIO_MULTI_SHOT"));
        }

        // Dragging one drags them all; the group stops at the edge.
        QTest::mousePress(c, Qt::LeftButton, {}, at(c, &d, {65, 85}));
        QTest::mouseMove(c, at(c, &d, {70, 90}));
        QTest::mouseMove(c, at(c, &d, {75, 95}));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(c, &d, {75, 95}));
        QCOMPARE(rect(0).topLeft(), QPoint(20, 30));
        QCOMPARE(rect(2).topLeft(), QPoint(130, 150));
        QCOMPARE(rect(3).topLeft(), QPoint(180, 200)); // not chosen
        QCOMPARE(d.selected(), 1);                     // the one dragged became the main one
        c->setFocus();
        for (int k = 0; k < 40; k++) {
            QTest::keyClick(c, Qt::Key_Left, Qt::ShiftModifier);
        }
        QCOMPARE(rect(0).x(), 0);
        QCOMPARE(rect(1).x(), 50); // kept their distance
        d.undo();                  // the nudges are one step
        QCOMPARE(rect(0).x(), 20);

        // Copy them all, then delete the copies.
        int n = d.form().controls.size();
        QTest::keyClick(c, Qt::Key_D, Qt::ControlModifier);
        QCOMPARE(d.form().controls.size(), n + 3);
        QCOMPARE(d.selection().size(), 3);
        QSet<QString> names;
        for (const FormControl &fc : d.form().controls) {
            names << fc.name;
        }
        QCOMPARE(names.size(), n + 3);
        QTest::keyClick(c, Qt::Key_Delete);
        QCOMPARE(d.form().controls.size(), n);
        QVERIFY(d.selection().isEmpty());

        // Ctrl+A chooses every control.
        QTest::keyClick(c, Qt::Key_A, Qt::ControlModifier);
        QCOMPARE(d.selection().size(), n);
    }

    void panes()
    {
        // Revision 11: controls placed in a pane go in its content; the wheel scrolls it.
        QTemporaryDir tmp;
        QString path = tmp.path() + "/main.lua";
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(Form().toLua("main"));
        f.close();
        SimDevice dev(tmp.path() + "/device");
        FormDesigner d(path, &dev);
        QString err;
        QVERIFY2(d.load(&err), qPrintable(err));
        d.resize(1000, 700);
        d.show();
        QVERIFY(QTest::qWaitForWindowExposed(&d));
        FormCanvas *c = d.canvas();

        pick(&d, "pane");
        QTest::mouseClick(c, Qt::LeftButton, {}, at(c, &d, {0, 20}));
        QString pane = d.form().controls[0].name;
        QCOMPARE(d.form().controls[0].r, QRect(0, 20, 232, 180));
        pick(&d, "checkbox");
        QTest::mouseClick(c, Qt::LeftButton, {}, at(c, &d, {10, 40}));
        QCOMPARE(d.form().controls[1].pane, pane);
        QCOMPARE(d.form().controls[1].r.topLeft(), QPoint(10, 20)); // in its content
        QCOMPARE(d.rectOf(1).topLeft(), QPoint(10, 40));

        // Far down its content (past the pane's bottom): out of sight until scrolled.
        d.edit([](Form &f) { f.controls[1].r.moveTop(300); });
        QVERIFY(!d.isShown(d.form().controls[1]));
        for (int k = 0; k < 20; k++) { // the wheel, a notch at a time
            QPoint w = at(c, &d, {100, 100});
            QWheelEvent e(w, c->mapToGlobal(w), QPoint(), QPoint(0, -120), Qt::NoButton,
                          Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(c, &e);
        }
        int most = d.form().paneContent(pane) - 180;
        QCOMPARE(d.paneScroll(pane), most); // no further than its content
        QVERIFY(d.isShown(d.form().controls[1]));
        QCOMPARE(d.rectOf(1).y(), 20 + 300 - most);
        QVERIFY(d.previewForm().toLua("main").contains(
            QString("pda.set(F.%1, %2)").arg(pane).arg(most).toUtf8()));
        QVERIFY(!d.form().toLua("main").contains("pda.set(")); // the saved file: never

        // A control placed now goes where it shows, down the content.
        pick(&d, "label");
        QTest::mouseClick(c, Qt::LeftButton, {}, at(c, &d, {10, 60}));
        QCOMPARE(d.form().controls[2].r.topLeft(), QPoint(10, 60 - 20 + most));

        // Saved and read back the same.
        QVERIFY2(d.save(&err), qPrintable(err));
        FormDesigner d2(path, &dev);
        QVERIFY2(d2.load(&err), qPrintable(err));
        QCOMPARE(d2.form().controls.size(), 3);
        QCOMPARE(d2.form().controls[1].pane, pane);
        QCOMPARE(d2.form().controls[1].r.topLeft(), QPoint(10, 300));

        // Removing the pane removes what is in it.
        d.select(0);
        d.removeSelected();
        QCOMPARE(d.form().controls.size(), 0);
    }

    void tabOrder()
    {
        // Revision 28: the controls the keyboard reaches, in the order the device makes them
        // (tab rows before the rest; labels, read-only fields and path bars passed over),
        // and moving one earlier or later in it, as one undo step.
        Form f;
        FormControl lab = f.make("label", {4, 30});
        lab.name = "LABEL1";
        f.controls << lab;
        FormControl b1 = f.make("button", {4, 200});
        b1.name = "OK";
        b1.id = 2;
        f.controls << b1;
        FormControl fld = f.make("field", {60, 30});
        fld.name = "NAME";
        fld.id = 3;
        f.controls << fld;
        FormControl ro = f.make("field", {60, 60});
        ro.name = "SHOWN";
        ro.id = 4;
        ro.props["readonly"] = true;
        f.controls << ro;
        FormControl t = f.make("tabs", {4, 100});
        t.name = "TABS1";
        t.id = 5;
        f.controls << t;
        QCOMPARE(f.tabOrder(), (QVector<int>{4, 1, 2}));
        t.props["style"] = "path";
        f.controls[4] = t;
        QCOMPARE(f.tabOrder(), (QVector<int>{1, 2}));

        QTemporaryDir tmp;
        QString path = tmp.path() + "/main.lua";
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(f.toLua("main"));
        file.close();
        SimDevice dev(tmp.path() + "/device");
        FormDesigner d(path, &dev);
        QString err;
        QVERIFY2(d.load(&err), qPrintable(err));
        int ok = d.form().indexOf("OK"), name = d.form().indexOf("NAME");
        QVERIFY(ok >= 0 && name >= 0 && ok < name); // the button first, as written
        d.select(ok);
        QVERIFY(!d.canMoveInTabOrder(-1)); // already first
        QVERIFY(d.canMoveInTabOrder(1));
        d.moveInTabOrder(1);
        QCOMPARE(d.form().controls[d.selected()].name, QString("OK"));
        QVERIFY(d.form().indexOf("NAME") < d.form().indexOf("OK"));
        QVERIFY(!d.canMoveInTabOrder(1)); // the read-only field is not a stop
        QByteArray lua = d.form().toLua("main");
        QVERIFY(lua.indexOf("F.NAME") < lua.indexOf("F.OK"));
        d.undo();
        QVERIFY(d.form().indexOf("OK") < d.form().indexOf("NAME"));
        d.select(d.form().indexOf("LABEL1"));
        QVERIFY(!d.canMoveInTabOrder(1)); // labels take no focus
        d.setShowTabOrder(true);
        QVERIFY(d.showTabOrder());
    }

    void docked()
    {
        QTemporaryDir tmp;
        QString path = tmp.path() + "/main.lua";
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(Form().toLua("main"));
        f.close();
        SimDevice dev(tmp.path() + "/device");
        auto *d = new FormDesigner(path, &dev);
        QString err;
        QVERIFY2(d->load(&err), qPrintable(err));
        d->setDocked(true);
        QVERIFY(!d->isAncestorOf(d->paletteWidget()));
        QVERIFY(!d->isAncestorOf(d->inspectorWidget()));
        QWidget host; // stands in for the window's docks
        d->paletteWidget()->setParent(&host);
        d->inspectorWidget()->setParent(&host);
        d->sceneWidget()->setParent(&host);
        d->resize(800, 600);
        d->show();
        QVERIFY(QTest::qWaitForWindowExposed(d));
        FormCanvas *c = d->canvas();

        // the palette still places controls
        auto *pal = d->paletteWidget()->findChild<QListWidget *>();
        auto place = [&](const QString &kind, QPoint app) {
            for (int i = 0; i < pal->count(); i++) {
                if (pal->item(i)->data(Qt::UserRole).toString() == kind) {
                    pal->setCurrentRow(i);
                    emit pal->itemClicked(pal->item(i));
                }
            }
            QTest::mouseClick(c, Qt::LeftButton, {}, at(c, d, app));
        };
        place("button", {20, 40});
        place("checkbox", {20, 100});
        QCOMPARE(d->form().controls.size(), 2);

        // the Scene tree lists them; choosing one there selects it on the canvas
        auto *tree = d->sceneWidget()->findChild<QTreeWidget *>();
        QTest::qWait(10);
        QTreeWidgetItem *root = tree->topLevelItem(0);
        QCOMPARE(root->childCount(), 2);
        QCOMPARE(d->selected(), 1);
        QVERIFY(root->child(1)->isSelected());
        tree->setCurrentItem(root->child(0));
        QCOMPARE(d->selected(), 0);
        QTest::qWait(10);
        QVERIFY(tree->topLevelItem(0)->child(0)->isSelected());
        // and deleting the designer deletes its docked panels
        QPointer<QWidget> palW = d->paletteWidget(), scene = d->sceneWidget();
        delete d;
        QVERIFY(!palW && !scene);
    }

    void imageEditor()
    {
        PbmIcon img(60, 20);
        for (int x = 0; x < 60; x++) {
            img.set(x, 0, true);
            img.set(x, 19, true);
        }
        IconEditor dlg(img, nullptr);
        dlg.show();
        QTest::qWait(50);
        QCOMPARE(dlg.canvas()->icon().width(), 60); // wider than an icon may be
        if (qEnvironmentVariableIsSet("STUDIO_IMG_SHOT")) {
            dlg.grab().save(qEnvironmentVariable("STUDIO_IMG_SHOT"));
        }
    }
};

QTEST_MAIN(TestDesigner)
#include "test_designer.moc"
