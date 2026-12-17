// test_languages.cpp — In Every Language (languagesdialog.h): the device's cut lines read, and
// the OS's test app (tests/data/cuts.pda: English fits, German does not) drawn in each.
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include "languagesdialog.h"
#include "project.h"

class TestLanguages : public QObject
{
    Q_OBJECT

  private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();
    }

    void lines()
    {
        LanguageCut c;
        QVERIFY(parseLanguageCut("cut 8,32 100 \"Änderungen speichern\"", &c));
        QCOMPARE(c.x, 8);
        QCOMPARE(c.y, 32);
        QCOMPARE(c.width, 100);
        QCOMPARE(c.text, QString("Änderungen speichern"));
        QCOMPARE(describeLanguageCut("de", c),
                 QString("de: “Änderungen speichern” is cut short (100 pixels at 8, 32)"));
        QVERIFY(parseLanguageCut("cut 8,140 -1 \"a \"quoted\" one\"", &c));
        QCOMPARE(c.width, -1);
        QCOMPARE(c.text, QString("a \"quoted\" one"));
        QVERIFY(describeLanguageCut("de", c).contains("longer than a control holds"));
        QVERIFY(!parseLanguageCut("cut: 5 cut", &c));
        QVERIFY(!parseLanguageCut("[ 400] I lua: hello", &c));
    }

    void app()
    {
        QTemporaryDir tmp;
        Project src, p;
        QString err;
        QVERIFY2(Project::open(QStringLiteral(ALMANAC_OS_DIR "/tests/data/cuts.pda"), &src, &err),
                 qPrintable(err));
        QVERIFY(src.copyTo(tmp.path(), &err));
        QVERIFY(Project::open(tmp.path() + "/cuts.pda", &p, &err));
        LanguagesDialog d;
        d.setProgram(STUDIO_BIN);
        d.setProject(p);
        QSignalSpy done(&d, &LanguagesDialog::done);
        d.draw();
        QVERIFY(done.wait(120000));
        const QString all = d.issues().join('\n');
        QVERIFY2(all.contains("de: “Änderungen speichern” is cut short (100 pixels at 8, 32)"),
                 qPrintable(all));
        QVERIFY(all.contains("de: “Fertigstellen” is cut short"));
        QVERIFY(all.contains("de: “Eine Notiz, zu lang für die zwei Zeilen ihres Platzes.”"));
        QVERIFY(all.contains("longer than a control holds"));
        QVERIFY2(!all.contains("en:"), qPrintable(all)); // English fits
        QVERIFY2(!all.contains("224 pixels"), qPrintable(all)); // too long: told once
    }
};

QTEST_MAIN(TestLanguages)
#include "test_languages.moc"
