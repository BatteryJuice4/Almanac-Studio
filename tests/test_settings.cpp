// test_settings.cpp — Project Settings (projectsettings.h): the app's details and icon on
// one page; a change marks it, Save writes manifest.json and icon.pbm, Revert forgets.
// The Project Manager (projectmanager.h): the recent list and the examples.
#include <QFile>
#include <QSettings>
#include <QStandardPaths>
#include <QLineEdit>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "iconeditor.h"
#include "manifest.h"
#include "project.h"
#include "projectsettings.h"
#include "projectmanager.h"
#include <QListWidget>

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
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true); // QSettings away from the user's
        QCoreApplication::setOrganizationName("AlmanacTest");
        QSettings().clear();
    }

    void recentProjects()
    {
        QTemporaryDir tmp;
        Project a, b;
        QString err;
        QVERIFY(Project::create(tmp.path(), "first", "First", &a, &err));
        QVERIFY(Project::create(tmp.path(), "second", "Second", &b, &err));
        ProjectManager::addRecent(a.dir);
        ProjectManager::addRecent(b.dir);
        ProjectManager::addRecent(a.dir + "/"); // the same, newest again
        QCOMPARE(ProjectManager::recent(), QStringList({QDir::cleanPath(a.dir), QDir::cleanPath(b.dir)}));
        for (int i = 0; i < 40; i++) {
            ProjectManager::addRecent(tmp.path() + QString("/gone%1.pda").arg(i));
        }
        QCOMPARE(ProjectManager::recent().size(), 30);
        ProjectManager::removeRecent(tmp.path() + "/gone39.pda");
        QCOMPARE(ProjectManager::recent().size(), 29);

        ProjectManager m;
        QSignalSpy open(&m, &ProjectManager::openProject);
        auto *list = m.findChild<QListWidget *>();
        QCOMPARE(list->count(), 29); // missing ones are listed, dimmed
        m.showExamples(true);
        QVERIFY(list->count() >= 5);
        if (qEnvironmentVariableIsSet("STUDIO_PM_SHOT")) {
            m.resize(1000, 640);
            m.show();
            QVERIFY(QTest::qWaitForWindowExposed(&m));
            m.grab().save(qEnvironmentVariable("STUDIO_PM_SHOT"));
        }
        QSignalSpy example(&m, &ProjectManager::openExample);
        emit list->itemActivated(list->item(0));
        QCOMPARE(example.size(), 1);
        QVERIFY(example[0][0].toString().endsWith(".pda"));
        QCOMPARE(open.size(), 0);
        QSettings().clear();
    }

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
