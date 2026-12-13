// testspanel.h — the Tests dock (apptests.h): the project's tests with their last
// results, Record / Check Screen / Stop Recording, Run, Run All and Update Pictures, and
// a failed check's pictures side by side (CompareDialog) with "Use the New Picture".
//
// Running and recording need the main window (a native app is built first; a recording
// starts on a fresh device with the app just started), so the panel asks for them with
// runRequested() / recordRequested() and the window calls runTests() / beginRecording().
#pragma once

#include <QDialog>
#include <QHash>
#include <QImage>
#include <QVector>
#include <QWidget>

#include <functional>

#include "apptests.h"

class QLabel;
class QTreeWidget;
class QTreeWidgetItem;
class QToolButton;
class SimDevice;

class TestsPanel : public QWidget
{
    Q_OBJECT
  public:
    explicit TestsPanel(SimDevice *device, QWidget *parent = nullptr);

    void setProject(const Project &p); // a closed project empties the list
    void refresh();                    // the scripts in tests/ again
    void runTests(const QStringList &names, bool updateRefs, const QString &panel);
    void beginRecording(const QString &name, const QString &panel, bool color);
    QString stopRecording(); // saves tests/<name>.txt, then makes its pictures; the name

    TestRunner *runner()
    {
        return runner_;
    }
    TestRecorder *recorder()
    {
        return recorder_;
    }
    QTreeWidget *list()
    {
        return list_;
    }
    QStringList selectedTests() const;
    void askRecord(); // the name, then recordRequested()

    // Whether there is an AI to ask (the AI panel).
    void setAiThere(const std::function<bool()> &there)
    {
        aiThere_ = there;
    }

  signals:
    void askAi(const QString &text, const QVector<QImage> &pictures);
    void runRequested(const QStringList &names, bool updateRefs);
    void recordRequested(const QString &name);
    void openScript(const QString &rel, int line);
    void note(const QString &text); // for the Output tab
    void finished(int passed, int failed);

  private:
    QTreeWidgetItem *itemFor(const QString &name) const;
    void showResult(const TestResult &r);
    void updateButtons();
    void compare(QTreeWidgetItem *it);
    void keepSpeed(const QString &name); // what its last run measured is right now

    SimDevice *device_;
    Project project_;
    TestRunner *runner_;
    TestRecorder *recorder_;
    QTreeWidget *list_;
    QLabel *status_;
    QToolButton *record_, *check_, *run_, *runAll_, *update_, *stop_;
    QString recording_; // its name while recording
    int passed_ = 0, failed_ = 0, slower_ = 0;
    QHash<QString, TestSpeed> speed_; // of the last runs
    bool updating_ = false;
    std::function<bool()> aiThere_;
};

// A failed check: the reference, what the run saw and where they differ.
class CompareDialog : public QDialog
{
    Q_OBJECT
  public:
    CompareDialog(const QString &ref, const QString &actual, QWidget *parent = nullptr);
    static QImage difference(const QImage &a, const QImage &b, int *pixels);
};
