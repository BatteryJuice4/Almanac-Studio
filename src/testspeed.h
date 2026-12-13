// testspeed.h — what each step of an app's test costs on the device, kept beside the test's
// pictures in tests/ref/<name>.speed, so a change that makes the app slower is noticed.
//
// Two figures for the processor: the device's milliseconds (estimated, os/docs/speed.md; they
// move with what else this computer does) and, on Linux, this computer's instructions, which
// are nearly the same each run. Instructions are compared only on the kind of computer they were
// counted on; elsewhere the milliseconds are, less strictly. The display's and the card's time
// is worked out from what was sent, so it doesn't move.
//
// The file, one step a line, tab-separated: instructions (thousands, 0 = not counted),
// processor ms, display and card ms, the step as in the script. Steps are found again by their
// text, so adding lines to a script doesn't upset the others'. Being slower is a warning, not a
// failure.
#pragma once

#include <QList>
#include <QString>

#include "project.h"

struct TestStep {
    int line = 0;    // in the script; 0: the app's start (not in the file)
    QString step;    // "tap 60 60"; "(start)"
    double kinstr = 0, cpuMs = 0, otherMs = 0;
    double ms() const
    {
        return cpuMs + otherMs;
    }
};

struct TestSpeed {
    QString machine; // where it was measured: "x86_64 linux"
    QList<TestStep> steps;
    bool isEmpty() const
    {
        return steps.isEmpty();
    }
};

struct SlowStep {
    int line = 0;
    QString step;
    double wasMs = 0, nowMs = 0; // on the device
};

QString testSpeedFile(const Project &p, const QString &name); // <project>/tests/ref/<name>.speed
QString thisMachine();
bool readSpeed(const QString &path, TestSpeed *out);
bool writeSpeed(const QString &path, const QString &test, const TestSpeed &s);
// The steps that take clearly longer than they did: 1.3 times (2 times, by the clock) and
// at least 20 ms (50 ms), the slowest first.
QList<SlowStep> slowerSteps(const TestSpeed &was, const TestSpeed &now);
// `was` for the steps it has, `now` for new ones, in now's order: a changed script keeps the
// figures it is compared with. *changed: it is not the same list any more.
TestSpeed mergeSpeed(const TestSpeed &was, const TestSpeed &now, bool *changed);
QString slowText(const SlowStep &s); // "takes 3.1 times as long on the device: 120 -> 372 ms"
