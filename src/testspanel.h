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

class QComboBox;
class QLabel;
class QSlider;
class QStackedWidget;
class QTimer;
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

// A failed check's two pictures: the reference and what the run saw.
struct ComparePair {
    QString ref, actual;
    QString title; // "plus, line 6"
};

// One picture made of the two: a divider to drag between them (Slide), each in turn (Blink), or
// the part that changed, enlarged, old beside new (Zoom).
class ComparePicture : public QWidget
{
    Q_OBJECT
  public:
    enum Mode { Slide, Blink, Zoom };
    explicit ComparePicture(QWidget *parent = nullptr);
    void setImages(const QImage &ref, const QImage &actual, const QRect &changed);
    void setMode(Mode m);
    Mode mode() const { return mode_; }
    void setSplit(double f); // Slide: how much of the width shows the test's picture, 0 to 1
    double split() const { return split_; }
    bool showingNew() const { return blinkNew_; } // Blink
    QSize sizeHint() const override;

  signals:
    void splitMoved(double f); // dragged

  protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;

  private:
    int scale() const;
    QImage ref_, actual_;
    QRect changed_;
    Mode mode_ = Slide;
    double split_ = 0.5;
    bool blinkNew_ = false;
    QTimer *blink_;
};

// Failed checks' pictures, one at a time: side by side with the differences, slid or blinked
// between, or the change enlarged; a box marks the part that changed. "Use the New Picture"
// keeps what the run saw for this one (then the next), "Use All New Pictures" for all of them;
// the caller copies the kept ones over the references.
class CompareDialog : public QDialog
{
    Q_OBJECT
  public:
    CompareDialog(const QString &ref, const QString &actual, QWidget *parent = nullptr);
    CompareDialog(const QList<ComparePair> &pairs, int at, QWidget *parent = nullptr);
    static QImage difference(const QImage &a, const QImage &b, int *pixels);
    // The smallest rectangle holding every pixel that differs (null when none, or the sizes differ).
    static QRect changedArea(const QImage &a, const QImage &b);

    enum View { SideBySide, Slide, Blink, Zoom };
    void setView(View v);
    void showPair(int i);
    int current() const { return at_; }
    QList<int> kept() const { return kept_; } // the pairs whose new picture is to be used
    void keepThis();
    void keepAll();
    QLabel *info() const { return info_; }
    ComparePicture *picture() const { return one_; }

  private:
    void build();
    QList<ComparePair> pairs_;
    int at_ = 0;
    QList<int> kept_;
    QLabel *title_ = nullptr, *info_ = nullptr;
    QLabel *side_[3] = {};
    QStackedWidget *stack_ = nullptr;
    ComparePicture *one_ = nullptr;
    QComboBox *view_ = nullptr;
    QSlider *slider_ = nullptr;
    QPushButton *prev_ = nullptr, *next_ = nullptr, *use_ = nullptr, *useAll_ = nullptr;
};

