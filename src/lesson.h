// lesson.h — a first app, step by step (Project Manager ▸ Your First App, Help ▸ First App Lesson;
// user, 2026-12-13): a panel that says what to do next, looks whether it is done, and goes on.
//
// lessons/first-app/steps.md: "# Title", the text (Markdown; guide:PAGE.md links open the guide)
// and what has to be true before the next step, one a line, in order:
//   @code REGEX :: text    main.lua (comments left out) matches
//   @run text              the app was started with that code and still runs a moment later
//   @error text            a run ended with a mistake shown
//   @tap text              the device's screen was tapped
// What happens on the device counts only once everything above it is done. N.lua beside it is
// main.lua as it is after step N (0: how it starts); "Do It for Me" puts it in.
#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QRegularExpression>
#include <QWidget>
#include <functional>

#include "project.h"

class QLabel;
class QPushButton;
class QTextBrowser;
class QTimer;

struct LessonCheck {
    enum Kind { Code, Run, Error, Tap } kind = Code;
    QString text;
    QRegularExpression re;
};

struct LessonStep {
    QString title, text;
    QList<LessonCheck> checks;
};

QList<LessonStep> lessonSteps(); // empty if the file can't be read
QString lessonCode(int step);    // main.lua after step N, from 1; 0: at the start
QString withoutComments(const QString &lua);

class LessonPanel : public QWidget
{
    Q_OBJECT
  public:
    explicit LessonPanel(QWidget *parent = nullptr);
    // The project a lesson was begun in and is still there, or "".
    static QString begunIn();
    // A new project for it in `parent`.
    static bool create(const QString &parent, Project *out, QString *error);
    void setProject(const Project &p); // goes on where it was, if it is the lesson's
    bool isOn() const
    {
        return on_;
    }
    int step() const
    {
        return step_;
    } // from 0
    QList<bool> done() const
    {
        return done_;
    }
    void setSource(std::function<QString()> f) // main.lua as it is in the editor
    {
        source_ = std::move(f);
    }
    // What happens in the window.
    void appStarted();
    void appFailed();
    void deviceTapped();

  public slots:
    void look(); // at the code again

  signals:
    void showGuide(const QString &page);
    void useCode(const QString &lua); // Do It for Me

  private:
    void go(int step);
    void tick(LessonCheck::Kind kind);
    void show();
    bool allDone() const;

    QList<LessonStep> steps_;
    int step_ = 0, reached_ = 0; // steps before reached_ were done once: Next works there
    bool on_ = false;
    QList<bool> done_;
    std::function<QString()> source_;
    QLabel *title_, *checks_;
    QTextBrowser *text_;
    QPushButton *back_, *next_, *forMe_;
    QTimer *looking_, *running_;
};
