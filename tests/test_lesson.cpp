// test_lesson.cpp — the first-app lesson (lesson.h): its text, its finished code, and the whole of
// it in the window, each step done with "Do It for Me", F5 and the pen.
#include <QDockWidget>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>

#include "codeeditor.h"
#include "guide.h"
#include "lesson.h"
#include "luacheck.h"
#include "mainwindow.h"
#include "simdevice.h"
#include "theme.h"

class TestLesson : public QObject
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
    void text();
    void comments();
    void wholeLesson();
};

void TestLesson::comments()
{
    QCOMPARE(withoutComments("a = \"--b\" -- c\n--pda.button\nx = 'it\\'s--' --"), QString("a = \"--b\" \n\nx = 'it\\'s--' \n"));
}

// Every line it tells people to write is in the step's finished code, which does what is asked;
// the code before it does not.
void TestLesson::text()
{
    const QList<LessonStep> steps = lessonSteps();
    QVERIFY(steps.size() >= 8);
    Guide guide{QStringLiteral(ALMANAC_OS_DIR)};
    for (int i = 0; i < steps.size(); i++) {
        const QString code = lessonCode(i + 1), before = lessonCode(i);
        QVERIFY2(!code.isEmpty(), qPrintable(steps[i].title));
        QCOMPARE(luaSyntaxError(code.toUtf8(), "main.lua"), QString());
        bool in = false;
        for (const QString &l : steps[i].text.split('\n')) {
            if (l.startsWith("```")) {
                in = !in;
            } else if (in && l != "  pda.title(\"Tally\")") {
                QVERIFY2(code.contains(l + "\n"), qPrintable(l));
            }
        }
        QVERIFY(!in);
        bool any = false, all = true;
        for (const LessonCheck &c : steps[i].checks) {
            QVERIFY2(!c.text.isEmpty() && c.re.isValid(), qPrintable(steps[i].title));
            if (c.kind == LessonCheck::Code) {
                QVERIFY2(c.re.match(withoutComments(code)).hasMatch(), qPrintable(c.text));
                any = true;
                all &= c.re.match(withoutComments(before)).hasMatch();
            }
        }
        QVERIFY2(!any || !all, qPrintable(steps[i].title));
        static const QRegularExpression link("\\(guide:([^)]*)\\)");
        for (auto it = link.globalMatch(steps[i].text); it.hasNext();) {
            QVERIFY(QFile::exists(QStringLiteral(ALMANAC_OS_DIR "/sdk/docs/src/") + it.next().captured(1)));
        }
    }
    QVERIFY(steps.last().checks.isEmpty());
}

void TestLesson::wholeLesson()
{
    Theme::apply(Theme::Dark);
    QTemporaryDir tmp;
    MainWindow w;
    w.resize(1366, 768);
    w.show();
    QVERIFY(w.startLesson(tmp.path()));
    LessonPanel *l = w.lesson();
    QVERIFY(l->isOn() && l->isVisible());
    auto *next = l->findChild<QPushButton *>("lesson-next");
    auto *forMe = l->findChild<QPushButton *>("lesson-forme");
    const QList<LessonStep> steps = lessonSteps();
    const auto shot = [&](const QString &name) {
        if (qEnvironmentVariableIsSet("STUDIO_SHOT_DIR")) {
            QTest::qWait(200);
            w.grab().save(qEnvironmentVariable("STUDIO_SHOT_DIR") + "/lesson-" + name + ".png");
        }
    };
    shot("start");
    for (int i = 0; i < steps.size() - 1; i++) {
        QCOMPARE(l->step(), i);
        QVERIFY(!next->isEnabled());
        auto *ed = qobject_cast<CodeEditor *>(w.currentTab());
        QVERIFY(ed);
        for (int c = 0; c < steps[i].checks.size(); c++) {
            switch (steps[i].checks[c].kind) {
            case LessonCheck::Code:
                if (!l->done()[c]) {
                    forMe->click();
                }
                break;
            case LessonCheck::Error: {
                const QString good = ed->toPlainText();
                QString bad = good;
                bad.remove(bad.lastIndexOf('}'), 1);
                ed->replaceText(bad);
                QVERIFY(!w.run());
                shot("mistake");
                ed->replaceText(good);
                break;
            }
            case LessonCheck::Run:
                QVERIFY(w.run());
                break;
            case LessonCheck::Tap:
                w.device()->pen(SimDevice::PenDown, 170, 190);
                w.device()->pen(SimDevice::PenUp, 170, 190);
                break;
            }
            QTRY_VERIFY2(l->done()[c], qPrintable(steps[i].checks[c].text));
        }
        QVERIFY(next->isEnabled());
        if (i == 6) { // counted, run again, remembered
            shot("remember");
        }
        next->click();
    }
    QCOMPARE(l->step(), int(steps.size()) - 1);
    QVERIFY(!next->isVisible());
    shot("end");
    // the name given to the app stays with Do It for Me; a step done once can be passed again
    for (QPushButton *b : l->findChildren<QPushButton *>()) {
        if (b->text() == "Back") {
            b->click();
        }
    }
    QVERIFY(next->isEnabled());
    auto *ed = qobject_cast<CodeEditor *>(w.currentTab());
    ed->replaceText(ed->toPlainText().replace("My Tally", "Birds"));
    forMe->click();
    QVERIFY(ed->toPlainText().contains("pda.title(\"Birds\")"));
    QVERIFY(w.run());
    w.device()->stop();
    // another project: the lesson waits; asked for again, it goes on where it was
    Project other;
    QString err;
    QVERIFY(Project::create(tmp.path(), "other", "Other", &other, &err));
    QVERIFY(w.openProject(other.dir));
    QVERIFY(!l->isOn() && !l->isVisible());
    QVERIFY(w.startLesson(tmp.path()));
    QVERIFY(l->isOn());
    QCOMPARE(l->step(), int(steps.size()) - 2);
}

QTEST_MAIN(TestLesson)
#include "test_lesson.moc"
