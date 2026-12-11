// test_settings.cpp — Project Settings (projectsettings.h): the app's details and icon on
// one page; a change marks it, Save writes manifest.json and icon.pbm, Revert forgets.
#include <QFile>
#include <QLineEdit>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "iconeditor.h"
#include "manifest.h"
#include "project.h"
#include "projectsettings.h"

class TestSettings : public QObject
{
    Q_OBJECT
    static QLineEdit *fieldWith(QWidget *w, const QString &text)
    {
        for (QLineEdit *e : w->findChildren<QLineEdit *>()) {
            if (e->text() == text) {
                return e;
            }
        }
        return nullptr;
    }

  private slots:
    void editAndSave()
    {
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY2(Project::create(tmp.path(), "hello", "Hello", &p, &err), qPrintable(err));
        ProjectSettings s(p);
        s.resize(900, 700);
        s.show();
        QVERIFY(QTest::qWaitForWindowExposed(&s));
        QVERIFY(!s.isModified());
        QSignalSpy mod(&s, &ProjectSettings::modificationChanged);
        QSignalSpy saved(&s, &ProjectSettings::saved);

        QLineEdit *name = fieldWith(&s, "Hello");
        QVERIFY(name);
        name->setText("Hello There");
        QTRY_VERIFY(s.isModified());
        QCOMPARE(mod.last()[0].toBool(), true);

        // the icon too
        IconCanvas *c = s.findChild<IconCanvas *>();
        QVERIFY(c);
        c->edit([](PbmIcon &i) { i.set(0, 0, !i.ink(0, 0)); });
        QVERIFY(s.save(&err));
        QVERIFY(!s.isModified());
        QCOMPARE(saved.size(), 1);
        Manifest m;
        QVERIFY(Manifest::load(p.path("manifest.json"), &m, &err));
        QCOMPARE(m.name, QString("Hello There"));
        QFile icon(p.path("icon.pbm"));
        QVERIFY(icon.open(QIODevice::ReadOnly));
        QCOMPARE(icon.readAll(), c->icon().toPbm());

        // Revert reads the files again, forgetting what wasn't saved
        fieldWith(&s, "Hello There")->setText("Something else");
        QTRY_VERIFY(s.isModified());
        s.revert();
        QVERIFY(!s.isModified());
        QVERIFY(fieldWith(&s, "Hello There"));
        QVERIFY(Manifest::load(p.path("manifest.json"), &m, &err));
        QCOMPARE(m.name, QString("Hello There"));
    }
};

QTEST_MAIN(TestSettings)
#include "test_settings.moc"
