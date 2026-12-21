// apptests.cpp — see apptests.h.
#include "apptests.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>
#include <cstdio>
#include <utility>

extern "C" {
#include "simlib.h"
}

// ---- Where things are -----------------------------------------------------------------

QStringList listTests(const Project &p)
{
    QStringList out;
    for (const QFileInfo &f :
         QDir(p.path("tests")).entryInfoList({"*.txt"}, QDir::Files, QDir::Name)) {
        out << f.completeBaseName();
    }
    return out;
}

QString testScript(const Project &p, const QString &name)
{
    return p.path("tests/" + name + ".txt");
}

QString testRefDir(const Project &p)
{
    return p.path("tests/ref");
}

QString testWorkDir(const Project &p)
{
    // one folder per project, named by its path (two projects may share an id)
    QByteArray h =
        QCryptographicHash::hash(QDir::cleanPath(p.dir).toUtf8(), QCryptographicHash::Sha1)
            .toHex()
            .left(10);
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/tests/" + p.id +
           "-" + QString::fromLatin1(h);
}

bool validTestName(const QString &name)
{
    static const QRegularExpression re("^[a-z0-9_][a-z0-9_-]{0,39}$");
    return re.match(name).hasMatch();
}

QString testPanel(const QString &script)
{
    QFile f(script);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString();
    }
    for (int i = 0; i < 12 && !f.atEnd(); i++) {
        QString l = QString::fromUtf8(f.readLine()).trimmed();
        if (l.startsWith("# panel:")) {
            return l.mid(8).trimmed();
        }
    }
    return QString();
}

namespace
{
// What each line of the script cost (testspeed.h).
struct Costs {
    QStringList script;
    TestSpeed speed;
};

void onWork(void *ctx, const simlib_work_t *w)
{
    auto *c = static_cast<Costs *>(ctx);
    QString step = w->line >= 1 && w->line <= c->script.size()
                       ? c->script[w->line - 1].section(" #", 0, 0).simplified()
                       : QStringLiteral("(start)");
    if (c->speed.steps.isEmpty() || c->speed.steps.last().line != w->line) {
        c->speed.steps << TestStep{w->line, step};
    }
    TestStep &s = c->speed.steps.last();
    s.kinstr += w->kinstr;
    s.cpuMs += w->cpu_ms;
    s.otherMs += w->lcd_ms + w->storage_ms;
}

void onLog(void *, int level, const char *tag, const char *msg)
{
    std::fprintf(stdout, "%d %s: %s\n", level, tag, msg);
    std::fflush(stdout);
}
} // namespace

int runTestCommand(const QString &script, const QString &dir, bool updateRefs, const QString &panel,
                   const QString &work)
{
    Project p;
    QString err;
    if (!Project::open(dir, &p, &err)) {
        std::fprintf(stderr, "%s\n", qPrintable(err));
        return 100;
    }
    // a fresh device with the app on its card
    QString data = work + "/device";
    QDir(data).removeRecursively();
    QDir().mkpath(data + "/sd");
    if (!p.installTo(data + "/sd", &err)) {
        std::fprintf(stderr, "%s\n", qPrintable(err));
        return 100;
    }
    QString refs = testRefDir(p), out = work + "/seen";
    QDir().mkpath(refs);
    QDir().mkpath(out);
    for (const QFileInfo &f :
         QDir(out).entryInfoList({QFileInfo(script).completeBaseName() + "_*.actual.png"})) {
        QFile::remove(f.absoluteFilePath()); // what an earlier run saw
    }
    QFile::remove(out + "/" + QFileInfo(script).completeBaseName() + ".speed");
    QByteArray dataU = data.toUtf8(), appU = p.id.toUtf8(), panelU = panel.toUtf8();
    QByteArray scriptU = QFileInfo(script).absoluteFilePath().toUtf8(), refsU = refs.toUtf8(),
               outU = out.toUtf8();
    simlib_options_t opt = {};
    opt.data_dir = dataU.constData();
    opt.app = appU.constData();
    opt.panel = panel.isEmpty() ? nullptr : panelU.constData();
    simlib_script_t sc = {};
    sc.path = scriptU.constData();
    sc.ref_dir = refsU.constData();
    sc.out_dir = outU.constData();
    sc.update_refs = updateRefs;
    Costs costs;
    QFile text(script);
    if (text.open(QIODevice::ReadOnly | QIODevice::Text)) {
        costs.script = QString::fromUtf8(text.readAll()).split('\n');
    }
    costs.speed.machine = thisMachine();
    simlib_host_t host = {&costs, nullptr, &onLog, nullptr, nullptr, &onWork};
    int failed = simlib_run_script(&opt, &sc, &host);
    const QString name = QFileInfo(script).completeBaseName();
    writeSpeed(out + "/" + name + ".speed", name, costs.speed);
    return failed < 0 ? 100 : qMin(failed, 99);
}

// ---- Recording --------------------------------------------------------------------------

namespace
{
// The script's names for SIMLIB_KEY_* (os/sim/simlib.h order).
const char *const kKeyNames[] = {"power", "app1",  "app2", "app3", "app4", "up",  "down",
                                 "left",  "right", "home", "menu", "calc", "find"};
// Held this long, a key is a held key: `key NAME down`, a wait, `key NAME up`.
constexpr qint64 kHeldMs = 300;
} // namespace

TestRecorder::TestRecorder(QObject *parent) : QObject(parent) {}

void TestRecorder::start(const QString &name, const QString &panel, bool color)
{
    name_ = name;
    panel_ = panel.isEmpty() ? QStringLiteral("ls044") : panel;
    color_ = color;
    checks_ = 0;
    lines_.clear();
    down_ = false;
    points_.clear();
    clock_.start();
    lastEnd_ = 0;
    keyDown_ = -1;
    keysHeld_.clear();
    on_ = true;
}

QString TestRecorder::stop()
{
    if (on_) { // a key still down: let go, so the test ends as it began
        const qint64 ms = clock_.elapsed();
        if (keyDown_ >= 0 && ms - keyAt_ < kHeldMs) {
            add(QString("key %1").arg(kKeyNames[keyDown_]), ms);
            keyDown_ = -1;
        }
        flushKey();
        for (int k : std::as_const(keysHeld_)) {
            add(QString("key %1 up").arg(kKeyNames[k]), ms);
        }
        keysHeld_.clear();
    }
    on_ = false;
    QString head =
        QString("# %1: recorded in Almanac Studio on %2.\n"
                "# Studio installs the app on a fresh device and starts it before the first line\n"
                "# (Tests > Run). With pda-sim, put these two lines first:\n"
                "#   copydir .. /sd/PDA/apps/<the app's id>.pda\n"
                "#   app <the app's id>\n"
                "# panel: %3\n"
                "%4"
                "wait 100\n")
            .arg(name_, QDate::currentDate().toString(Qt::ISODate), panel_,
                 color_ ? QStringLiteral("mode color\n") : QString());
    return head + lines_.join('\n') + (lines_.isEmpty() ? "" : "\n");
}

qint64 TestRecorder::now(qint64 ms) const
{
    return ms >= 0 ? ms : clock_.elapsed();
}

void TestRecorder::add(const QString &line, qint64 ms)
{
    // A pause of a second or more is kept (timers, a countdown), to a tenth of a second.
    // Each command waits for the device to finish the last one anyway.
    qint64 gap = ms - lastEnd_;
    if (!lines_.isEmpty() && gap >= 1000) {
        QString w = QString("wait %1").arg(qMin<qint64>((gap + 50) / 100 * 100, 60000));
        lines_ << w;
        emit lineAdded(w);
    }
    lines_ << line;
    lastEnd_ = ms;
    emit lineAdded(line);
}

void TestRecorder::pen(int what, int x, int y, qint64 ms)
{
    if (!on_) {
        return;
    }
    ms = now(ms);
    flushKey();
    QPoint p(x, y);
    if (what == 0) { // down
        down_ = true;
        downAt_ = ms;
        points_ = {p};
        return;
    }
    if (!down_) {
        return;
    }
    if (what == 1) { // move: kept when 3 pixels or more from the last point kept
        if ((p - points_.last()).manhattanLength() >= 3) {
            points_ << p;
        }
        return;
    }
    down_ = false; // up
    if ((p - points_.last()).manhattanLength() >= 1) {
        points_ << p;
    }
    int far = 0;
    for (const QPoint &q : points_) {
        far = qMax(far, (q - points_.first()).manhattanLength());
    }
    qint64 held = ms - downAt_;
    if (far <= 3 && held < 600) {
        add(QString("tap %1 %2").arg(points_.first().x()).arg(points_.first().y()), downAt_);
        lastEnd_ = ms;
    } else if (far <= 3) { // held in one place (a row's menu, a hold button)
        QPoint q = points_.first();
        add(QString("down %1 %2").arg(q.x()).arg(q.y()), downAt_);
        QString w = QString("wait %1").arg((held + 50) / 100 * 100);
        lines_ << w;
        emit lineAdded(w);
        QString up = QString("up %1 %2").arg(q.x()).arg(q.y());
        lines_ << up;
        emit lineAdded(up);
        lastEnd_ = ms;
    } else {
        // a stroke: at most 64 points, evenly picked, the ends kept
        QList<QPoint> pts = points_;
        if (pts.size() > 64) {
            QList<QPoint> few;
            for (int i = 0; i < 63; i++) {
                few << pts[i * (pts.size() - 1) / 63];
            }
            few << pts.last();
            pts = few;
        }
        QStringList xy;
        for (const QPoint &q : pts) {
            xy << QString("%1 %2").arg(q.x()).arg(q.y());
        }
        add("stroke " + xy.join(' '), downAt_);
        lastEnd_ = ms;
    }
}

void TestRecorder::flushKey()
{
    if (keyDown_ >= 0) {
        add(QString("key %1 down").arg(kKeyNames[keyDown_]), keyAt_);
        keysHeld_.insert(keyDown_);
        keyDown_ = -1;
    }
}

void TestRecorder::key(int simlibKey, bool down, qint64 ms)
{
    if (!on_ || simlibKey < 0 || simlibKey >= int(std::size(kKeyNames))) {
        return;
    }
    ms = now(ms);
    const QString name = kKeyNames[simlibKey];
    if (down) {
        flushKey(); // another key still down: that one is held
        keyDown_ = simlibKey;
        keyAt_ = ms;
        return;
    }
    if (keyDown_ == simlibKey && ms - keyAt_ < kHeldMs) {
        keyDown_ = -1;
        add("key " + name, ms); // pressed and let go
        return;
    }
    flushKey();
    if (!keysHeld_.remove(simlibKey)) {
        return; // its press came before recording began
    }
    if (ms - lastEnd_ >= 100) { // how long it was held, to a tenth of a second
        const QString w = QString("wait %1").arg(qMin<qint64>((ms - lastEnd_ + 50) / 100 * 100, 60000));
        lines_ << w;
        emit lineAdded(w);
        lastEnd_ = ms;
    }
    add("key " + name + " up", ms);
}

QString TestRecorder::check(qint64 ms)
{
    if (!on_) {
        return QString();
    }
    flushKey();
    QString n = QString("%1_%2").arg(name_).arg(++checks_);
    add("check " + n, now(ms));
    return n;
}

// ---- Running ------------------------------------------------------------------------------

TestRunner::TestRunner(QObject *parent)
    : QObject(parent), program_(QCoreApplication::applicationFilePath())
{
}

TestRunner::~TestRunner()
{
    cancel();
}

void TestRunner::run(const Project &p, const QStringList &names, bool updateRefs,
                     const QString &panel)
{
    cancel();
    project_ = p;
    queue_ = names;
    update_ = updateRefs;
    panel_ = panel;
    next();
}

void TestRunner::cancel()
{
    again_ = false;
    slowBefore_.clear();
    queue_.clear();
    if (proc_) {
        proc_->disconnect(this);
        proc_->kill();
        proc_->waitForFinished(2000);
        delete proc_;
        proc_ = nullptr;
    }
}

bool TestRunner::waitForDone(int ms)
{
    QElapsedTimer t;
    t.start();
    while (proc_ && t.elapsed() < ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    }
    return !proc_;
}

void TestRunner::compareSpeed(TestResult *r) const
{
    const QString kept = testSpeedFile(project_, r->name);
    if (r->failed < 0 || !readSpeed(testWorkDir(project_) + "/seen/" + r->name + ".speed", &r->speed)) {
        return;
    }
    // the lines, which the file doesn't say: in order, as the script has them
    QFile f(testScript(project_, r->name));
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QStringList l = QString::fromUtf8(f.readAll()).split('\n');
        int at = 0;
        for (TestStep &s : r->speed.steps) {
            for (int i = at; i < l.size() && s.step != "(start)"; i++) {
                if (l[i].section(" #", 0, 0).simplified() == s.step) {
                    s.line = at = i + 1;
                    break;
                }
            }
        }
    }
    TestSpeed was;
    readSpeed(kept, &was);
    if (!r->updated) {
        r->slower = slowerSteps(was, r->speed);
    }
    if (r->failed == 0) {
        bool changed = true;
        TestSpeed keep = r->updated ? r->speed : mergeSpeed(was, r->speed, &changed);
        if (changed) { // the first time, or the script has other steps now
            writeSpeed(kept, r->name, keep);
        }
    }
}

void TestRunner::next()
{
    if (queue_.isEmpty()) {
        emit done();
        return;
    }
    current_ = queue_.takeFirst();
    if (!again_) {
        emit testStarted(current_);
    }
    QString panel = testPanel(testScript(project_, current_)); // the panel it was made on
    if (panel.isEmpty()) {
        panel = panel_;
    }
    proc_ = new QProcess(this);
    QStringList args{"--run-test", testScript(project_, current_), "--project", project_.dir,
                     "--work",     testWorkDir(project_)};
    if (update_) {
        args << "--update-refs";
    }
    if (!panel.isEmpty()) {
        args << "--panel" << panel;
    }
    connect(proc_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus st) {
        TestResult r;
        r.name = current_;
        r.updated = update_;
        r.failed = st == QProcess::NormalExit && code < 100 ? code : -1;
        const QString err = QString::fromUtf8(proc_->readAllStandardError());
        for (const QString &l :
             QString::fromUtf8(proc_->readAllStandardOutput()).split('\n', Qt::SkipEmptyParts)) {
            r.log << l.section(' ', 1); // "level tag: message"
        }
        // "<script>:<line>: why", then maybe "    actual image written to <png>"
        static const QRegularExpression where("^(.*\\.txt):(\\d+): (.*)$");
        for (const QString &l : err.split('\n', Qt::SkipEmptyParts)) {
            auto m = where.match(l);
            if (m.hasMatch()) {
                TestFailure f;
                f.line = m.captured(2).toInt();
                f.message = m.captured(3);
                r.failures << f;
            } else if (l.trimmed().startsWith("actual image written to ") &&
                       !r.failures.isEmpty()) {
                TestFailure &f = r.failures.last();
                f.actual = l.trimmed().mid(24);
                QString n = QFileInfo(f.actual).fileName();
                n.chop(QStringLiteral(".actual.png").size());
                f.ref = testRefDir(project_) + "/" + n + ".png";
            } else if (r.failed < 0 && !l.trimmed().isEmpty()) {
                r.failures << TestFailure{0, l.trimmed(), {}, {}};
            }
        }
        if (r.failed < 0 && r.failures.isEmpty()) {
            r.failures << TestFailure{0, tr("The test could not run (%1).").arg(code), {}, {}};
        }
        compareSpeed(&r);
        proc_->deleteLater();
        proc_ = nullptr;
        if (again_) { // only what was slow both times, as slow as the faster of the two
            again_ = false;
            const QList<SlowStep> before = std::exchange(slowBefore_, {});
            QList<SlowStep> both;
            for (SlowStep s : std::as_const(r.slower)) {
                for (const SlowStep &b : before) {
                    if (b.line == s.line && b.step == s.step) {
                        s.nowMs = qMin(s.nowMs, b.nowMs);
                        both << s;
                        break;
                    }
                }
            }
            r.slower = both;
        } else if (r.failed >= 0 && !r.slower.isEmpty()) { // a failed test too
            again_ = true; // measured once more: the computer may only have been busy
            slowBefore_ = r.slower;
            queue_.prepend(current_);
            next();
            return;
        }
        emit testFinished(r);
        next();
    });
    proc_->start(program_, args);
}
