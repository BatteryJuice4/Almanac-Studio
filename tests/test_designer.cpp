// test_designer.cpp — the form designer driven with the mouse and keys: place, move,
// size, nudge, tabs, undo, rename, save; the saved file reads back the same.
#include <QFile>
#include <QListWidget>
#include <QTemporaryDir>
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
