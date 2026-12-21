// apptests.h — an app's tests (user, 2026-12-11): scripts in the SDK's test format
// (os/sdk/docs/src/testing.md) kept in the project's tests/ folder with their pictures
// in tests/ref/ (never installed: Project::packageFiles skips tests/).
//
// A TestRecorder turns what is done on Studio's device (taps, strokes, the buttons,
// pauses) into script lines, and Check Screen into `check` lines. A TestRunner runs
// scripts, each in another Studio process with no window (`almanac-studio --run-test`,
// runTestCommand) on a fresh device with the app installed and started, through the
// OS's simlib_run_script: the same code pda-sim's tests use. Failures come back as
// "script:line: why" with the picture each failed check saw.
#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QPointer>
#include <QProcess>
#include <QStringList>

#include "project.h"
#include "testspeed.h"

// ---- Where things are -----------------------------------------------------------------

QStringList listTests(const Project &p);                   // the names in tests/ (t.txt -> "t")
QString testScript(const Project &p, const QString &name); // <project>/tests/<name>.txt
QString testRefDir(const Project &p);                      // <project>/tests/ref
QString testWorkDir(const Project &p);                     // Studio's cache: devices, what runs saw
bool validTestName(const QString &name);                   // a-z, 0-9, _ and -
QString testPanel(const QString &script);                  // its "# panel: NAME" line, or empty

// The command line's side: runs `script` for the project at `dir` on a fresh device in
// `work` and returns the failed checks (0 passed), or 100 if it couldn't start. Log
// lines go to stdout, failures to stderr.
int runTestCommand(const QString &script, const QString &dir, bool updateRefs, const QString &panel,
                   const QString &work);

// ---- Recording --------------------------------------------------------------------------

class TestRecorder : public QObject
{
    Q_OBJECT
  public:
    explicit TestRecorder(QObject *parent = nullptr);

    // Checks are called <name>_1, <name>_2, ...; the panel and colour the device has.
    void start(const QString &name, const QString &panel = QString(), bool color = false);
    QString stop(); // the script's lines
    bool isRecording() const
    {
        return on_;
    }
    QStringList lines() const
    {
        return lines_;
    }

    // What was done on the device (SimDevice::penSent / keySent), with the time since
    // start in ms (taken from a clock when -1: tests give their own).
    void pen(int what, int x, int y, qint64 ms = -1); // SimDevice::Pen
    void key(int simlibKey, bool down, qint64 ms = -1);
    QString check(qint64 ms = -1); // adds `check <name>_<n>`, returns its name

  signals:
    void lineAdded(const QString &line);

  private:
    qint64 now(qint64 ms) const;
    void add(const QString &line, qint64 ms);
    void flushKey(); // a key held while something else happened: written as held down

    bool on_ = false;
    QString name_, panel_;
    bool color_ = false;
    int checks_ = 0;
    QElapsedTimer clock_;
    qint64 lastEnd_ = 0; // when the last command ended (for `wait`)
    QStringList lines_;
    // a key pressed and not yet let go: written as `key NAME` when let go soon, else held
    // (`key NAME down`, a wait, `key NAME up`), which games need (pda.pad)
    int keyDown_ = -1;
    qint64 keyAt_ = 0;
    QSet<int> keysHeld_; // written as down, not yet up
    // the stroke being drawn
    bool down_ = false;
    qint64 downAt_ = 0;
    QList<QPoint> points_;
};

// ---- Running ------------------------------------------------------------------------------

struct TestFailure {
    int line = 0;
    QString message;
    QString actual; // the picture a failed check saw, or empty
    QString ref;    // the picture it was compared with
};

struct TestResult {
    QString name;
    int failed = -1;      // -1: couldn't run
    bool updated = false; // the run made the pictures
    QList<TestFailure> failures;
    QStringList log;
    TestSpeed speed;       // what this run measured
    QList<SlowStep> slower; // steps clearly slower than tests/ref/<name>.speed says
};

class TestRunner : public QObject
{
    Q_OBJECT
  public:
    explicit TestRunner(QObject *parent = nullptr);
    ~TestRunner() override;

    // Runs the tests one after another; `program` is Studio itself (tests may set
    // another). A run already going is cancelled.
    void run(const Project &p, const QStringList &names, bool updateRefs, const QString &panel);
    void cancel();
    bool isRunning() const
    {
        return proc_ != nullptr;
    }
    void setProgram(const QString &program)
    {
        program_ = program;
    }
    QString program() const
    {
        return program_;
    }
    bool waitForDone(int ms);

  signals:
    void testStarted(const QString &name);
    void testFinished(const TestResult &result);
    void done();

  private:
    void next();
    void compareSpeed(TestResult *r) const;

    QString program_;
    Project project_;
    QStringList queue_;
    bool update_ = false;
    QString panel_;
    QProcess *proc_ = nullptr;
    QString current_;
    bool again_ = false; // the same test once more: some steps were slow
    QList<SlowStep> slowBefore_;
};
