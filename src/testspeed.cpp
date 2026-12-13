// testspeed.cpp — see testspeed.h.
#include "testspeed.h"

#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QSysInfo>
#include <algorithm>

#include "apptests.h"

QString testSpeedFile(const Project &p, const QString &name)
{
    return testRefDir(p) + "/" + name + ".speed";
}

QString thisMachine()
{
    return QSysInfo::buildCpuArchitecture() + " " + QSysInfo::kernelType();
}

bool readSpeed(const QString &path, TestSpeed *out)
{
    *out = TestSpeed();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }
    while (!f.atEnd()) {
        QString l = QString::fromUtf8(f.readLine());
        while (l.endsWith('\n') || l.endsWith('\r')) {
            l.chop(1);
        }
        if (l.startsWith("machine\t")) {
            out->machine = l.section('\t', 1);
        } else if (!l.isEmpty() && !l.startsWith('#')) {
            TestStep s;
            bool a = false, b = false, c = false;
            s.kinstr = l.section('\t', 0, 0).toDouble(&a);
            s.cpuMs = l.section('\t', 1, 1).toDouble(&b);
            s.otherMs = l.section('\t', 2, 2).toDouble(&c);
            s.step = l.section('\t', 3);
            if (a && b && c && !s.step.isEmpty()) {
                out->steps << s;
            }
        }
    }
    return true;
}

bool writeSpeed(const QString &path, const QString &test, const TestSpeed &s)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    QString t = QString("# What each step of the test %1 costs on the device (Almanac Studio): a run\n"
                        "# says when one takes clearly longer. Update Pictures measures them again.\n"
                        "# thousand instructions, processor ms, display and card ms, the step\n"
                        "machine\t%2\n")
                    .arg(test, s.machine);
    for (const TestStep &x : s.steps) {
        t += QString("%1\t%2\t%3\t%4\n")
                 .arg(x.kinstr, 0, 'f', 0)
                 .arg(x.cpuMs, 0, 'f', 1)
                 .arg(x.otherMs, 0, 'f', 1)
                 .arg(x.step);
    }
    return f.write(t.toUtf8()) >= 0 && f.flush();
}

namespace
{
// The same step of `was` for each of now's, or -1: the first "tap 60 60" with the first.
QList<int> match(const TestSpeed &was, const TestSpeed &now)
{
    QHash<QString, QList<int>> at;
    for (int i = 0; i < was.steps.size(); i++) {
        at[was.steps[i].step] << i;
    }
    QList<int> out;
    for (const TestStep &s : now.steps) {
        QList<int> &l = at[s.step];
        out << (l.isEmpty() ? -1 : l.takeFirst());
    }
    return out;
}
} // namespace

QList<SlowStep> slowerSteps(const TestSpeed &was, const TestSpeed &now)
{
    QList<SlowStep> out;
    const QList<int> at = match(was, now);
    for (int i = 0; i < at.size(); i++) {
        if (at[i] < 0) {
            continue;
        }
        const TestStep &o = was.steps[at[i]], &n = now.steps[i];
        bool counted = was.machine == now.machine && o.kinstr > 0 && n.kinstr > 0;
        // the old time, and what the new one would have been on that day
        double wasMs = o.ms(), nowMs = (counted ? o.cpuMs * n.kinstr / o.kinstr : n.cpuMs) + n.otherMs;
        if (nowMs - wasMs >= (counted ? 20 : 50) && nowMs >= wasMs * (counted ? 1.3 : 2.0)) {
            out << SlowStep{n.line, n.step, wasMs, nowMs};
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const SlowStep &a, const SlowStep &b) {
        return a.nowMs - a.wasMs > b.nowMs - b.wasMs;
    });
    return out;
}

TestSpeed mergeSpeed(const TestSpeed &was, const TestSpeed &now, bool *changed)
{
    if (was.isEmpty()) {
        *changed = !now.isEmpty();
        return now;
    }
    TestSpeed out;
    out.machine = was.machine;
    const QList<int> at = match(was, now);
    *changed = at.size() != was.steps.size();
    for (int i = 0; i < at.size(); i++) {
        *changed |= at[i] != i;
        TestStep s = at[i] < 0 ? now.steps[i] : was.steps[at[i]];
        s.line = now.steps[i].line;
        if (at[i] < 0 && was.machine != now.machine) {
            s.kinstr = 0; // counted on another kind of computer than the others
        }
        out.steps << s;
    }
    return out;
}

QString slowText(const SlowStep &s)
{
    auto ms = [](double v) {
        return v < 1000 ? QCoreApplication::translate("TestSpeed", "%1 ms").arg(qRound(v))
                        : QCoreApplication::translate("TestSpeed", "%1 s").arg(v / 1000, 0, 'f', 1);
    };
    QString step = s.step == "(start)" ? QCoreApplication::translate("TestSpeed", "Opening the app") : s.step;
    if (s.wasMs < 1) {
        return QCoreApplication::translate("TestSpeed", "%1 is slower on the device: %2 instead of %3")
            .arg(step, ms(s.nowMs), ms(s.wasMs));
    }
    return QCoreApplication::translate("TestSpeed", "%1 takes %2 times as long on the device: %3 instead of %4")
        .arg(step)
        .arg(s.nowMs / s.wasMs, 0, 'f', 1)
        .arg(ms(s.nowMs), ms(s.wasMs));
}
