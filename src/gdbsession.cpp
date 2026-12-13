// gdbsession.cpp — see gdbsession.h.
#include "gdbsession.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

#include "nativebuild.h"
#include "simlib.h"

namespace
{
constexpr int kMaxFrames = 16; // as the Lua debugger
constexpr int kMaxVars = 48;
constexpr int kMaxHops = 200;   // steps through a library before giving up
constexpr int kMaxTemps = 600;  // functions a pause watches
constexpr int kMaxValue = 1000; // characters of a value

// gdb's MI values: "text", {name=value,...}, [value,...] or [name=value,...].
struct Mi {
    const QByteArray &s;
    qsizetype at;

    char peek() const
    {
        return at < s.size() ? s[at] : '\0';
    }
    bool eat(char c)
    {
        if (peek() != c) {
            return false;
        }
        at++;
        return true;
    }
    QString name()
    {
        const qsizetype from = at;
        while (at < s.size() && s[at] != '=' && s[at] != ',' && s[at] != '}' && s[at] != ']') {
            at++;
        }
        return QString::fromUtf8(s.mid(from, at - from));
    }
    QString text()
    {
        QByteArray out;
        at++; // the opening quote
        while (at < s.size() && s[at] != '"') {
            char c = s[at++];
            if (c == '\\' && at < s.size()) {
                c = s[at++];
                if (c >= '0' && c <= '7') { // a byte in octal
                    int v = c - '0';
                    for (int i = 0; i < 2 && peek() >= '0' && peek() <= '7'; i++) {
                        v = v * 8 + (s[at++] - '0');
                    }
                    c = char(v);
                } else {
                    c = c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c;
                }
            }
            out += c;
        }
        at++;
        return QString::fromUtf8(out);
    }
    QVariant value()
    {
        if (peek() == '"') {
            return text();
        }
        if (eat('{')) {
            QVariantMap m = fields('}');
            eat('}');
            return m;
        }
        if (eat('[')) {
            QVariantList l;
            while (at < s.size() && peek() != ']') {
                const char c = peek();
                if (c != '"' && c != '{' && c != '[') {
                    name();
                    if (!eat('=')) {
                        break;
                    }
                }
                l << value();
                eat(',');
            }
            eat(']');
            return l;
        }
        at = s.size(); // not MI: stop here
        return {};
    }
    QVariantMap fields(char end)
    {
        QVariantMap m;
        while (at < s.size() && peek() != end) {
            const QString n = name();
            if (!eat('=')) {
                break;
            }
            m.insert(n, value());
            eat(',');
        }
        return m;
    }
};

// An argument in MI's own quotes.
QString quoted(const QString &s)
{
    QString q = s;
    q.replace('\\', "\\\\").replace('"', "\\\"");
    return '"' + q + '"';
}

QString tidied(QString v)
{
    v.replace('\n', ' ');
    return v.size() > kMaxValue ? v.left(kMaxValue) + QChar(0x2026) : v;
}

bool isPointer(const QString &v)
{
    static const QRegularExpression re("^(\\([^)]*\\*\\) )?0x[0-9a-f]+$");
    return re.match(v).hasMatch() && !v.endsWith("0x0");
}

// rustc's folder of gdb helpers, which show a String as its text and a Vec as its items.
QString rustPrinters()
{
    static QString found;
    static bool looked = false;
    if (!looked) {
        looked = true;
        const QString rustc = findNativeTool("rustc");
        if (!rustc.isEmpty()) {
            QProcess p;
            p.start(rustc, {"--print", "sysroot"});
            if (p.waitForFinished(5000)) {
                const QString f = QString::fromUtf8(p.readAllStandardOutput()).trimmed() +
                                  "/lib/rustlib/etc/gdb_load_rust_pretty_printers.py";
                found = QFileInfo::exists(f) ? f : QString();
            } else {
                p.kill();
                p.waitForFinished(1000);
            }
        }
    }
    return found;
}
} // namespace

GdbReply GdbReply::parse(const QByteArray &line)
{
    GdbReply r;
    qsizetype at = 0;
    while (at < line.size() && line[at] >= '0' && line[at] <= '9') {
        at++;
    }
    if (at >= line.size() || !QByteArray("^*=").contains(line[at])) {
        return r;
    }
    if (at > 0) {
        r.token = line.left(at).toInt();
    }
    r.kind = line[at++];
    qsizetype comma = line.indexOf(',', at);
    if (comma < 0) {
        comma = line.size();
    }
    r.what = QString::fromUtf8(line.mid(at, comma - at));
    Mi mi{line, comma + 1};
    r.data = mi.fields('\0');
    return r;
}

GdbSession::GdbSession(QObject *parent) : QObject(parent)
{
    connect(&gdb_, &QProcess::readyReadStandardOutput, this, &GdbSession::read);
    connect(&gdb_, &QProcess::finished, this, [this]() {
        read();
        if (!over_) {
            over_ = true;
            emit ended(QString());
        }
    });
    connect(&gdb_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart && !over_) {
            over_ = true;
            emit failed(tr("gdb can't start: %1").arg(gdb_.errorString()));
        }
    });
}

GdbSession::~GdbSession()
{
    over_ = true;
    if (gdb_.state() != QProcess::NotRunning) {
        gdb_.kill(); // and what it runs with it
        gdb_.waitForFinished(2000);
    }
}

QString GdbSession::program()
{
#ifdef Q_OS_LINUX
    return QStandardPaths::findExecutable("gdb");
#else
    return QString(); // not tried elsewhere yet: the app runs without a debugger
#endif
}

void GdbSession::start(const QString &program, const QStringList &args, const QString &dir,
                       const QString &id, bool rust)
{
    dir_ = QFileInfo(dir).canonicalFilePath();
    id_ = id;
    rust_ = rust;
    gdb_.setStandardErrorFile(QProcess::nullDevice());
#ifdef Q_OS_UNIX
    // no terminal of ours: gdb would take it over
    gdb_.setChildProcessModifier([]() { ::setsid(); });
#endif
    // -iex: before it reads the program, so that it never asks a server for symbols
    gdb_.start(GdbSession::program(),
               {"-nx", "-q", "-iex", "set debuginfod enabled off", "--interpreter=mi2", program});
    send("-gdb-set mi-async on");
    send("-gdb-set confirm off");
    send("-gdb-set startup-with-shell off");
    send("-gdb-set breakpoint pending on");
    send("-gdb-set print elements 100");
    send("-gdb-set print address on");
    send("-inferior-tty-set /dev/null");
    if (rust_ && !rustPrinters().isEmpty()) {
        send("-interpreter-exec console " + quoted("source " + rustPrinters()));
        send("-enable-pretty-printing");
    }
    QStringList a;
    for (const QString &s : args) {
        // quoted only if it must be: without a shell, gdb before 16 or so hands the marks on
        static const QRegularExpression plain("^[A-Za-z0-9_./:=+-]+$");
        a << (plain.match(s).hasMatch() ? s : quoted(s));
    }
    send("-exec-arguments " + a.join(' '));
    const auto asked = wanted_; // before there was a gdb to tell
    wanted_.clear();
    for (const QString &b : asked) {
        const qsizetype colon = b.lastIndexOf(':');
        setBreakpoint(b.left(colon), b.mid(colon + 1).toInt(), true);
    }
    send("-exec-run", [this](const GdbReply &r) {
        if (r.what == "error" && !over_) {
            over_ = true;
            emit failed(tr("gdb can't run the device: %1").arg(r.data.value("msg").toString()));
        }
    });
}

// With STUDIO_GDB_LOG=FILE, everything said to gdb and by it: for finding out why it won't work.
static void keepLog(const QByteArray &line)
{
    static const QString to = qEnvironmentVariable("STUDIO_GDB_LOG");
    if (to.isEmpty()) {
        return;
    }
    QFile f(to);
    if (f.open(QIODevice::Append)) {
        f.write(line + '\n');
    }
}

void GdbSession::send(const QString &command, Done done)
{
    if (over_) {
        return;
    }
    const int t = ++token_;
    if (done) {
        waiting_.insert(t, done);
    }
    const QByteArray line = QByteArray::number(t) + command.toUtf8();
    keepLog("> " + line);
    gdb_.write(line + '\n');
}

void GdbSession::read()
{
    buf_ += gdb_.readAllStandardOutput();
    qsizetype nl;
    while ((nl = buf_.indexOf('\n')) >= 0) {
        const QByteArray line = buf_.left(nl).trimmed();
        buf_.remove(0, nl + 1);
        keepLog(line);
        const GdbReply r = GdbReply::parse(line);
        if (r.kind == '^') {
            if (Done d = waiting_.take(r.token)) {
                d(r);
            }
        } else if (r.kind == '*' && r.what == "stopped") {
            onStopped(r.data);
        } else if (r.kind == '=' && r.what == "library-loaded" &&
                   r.data.value("target-name").toString().contains("pda-native-")) {
            statics_ = false; // the app, loaded again
        }
    }
}

void GdbSession::setBreakpoint(const QString &rel, int line, bool on)
{
    const QString key = rel + ':' + QString::number(line);
    if (!on) {
        wanted_.remove(key);
        if (const int n = breaks_.take(key); n > 0) {
            send("-break-delete " + QString::number(n));
        }
        return;
    }
    if (wanted_.contains(key)) {
        return;
    }
    wanted_.insert(key);
    if (gdb_.state() == QProcess::NotRunning) {
        return; // start() sets them
    }
    breaks_.insert(key, 0);
    send("-break-insert -f --source " + quoted(dir_ + '/' + rel) + " --line " +
             QString::number(line),
         [this, key](const GdbReply &r) {
             const int n = r.data.value("bkpt").toMap().value("number").toInt();
             if (n <= 0) {
                 return;
             }
             if (wanted_.contains(key) && breaks_.value(key) == 0) {
                 breaks_[key] = n;
             } else {
                 send("-break-delete " + QString::number(n)); // taken away meanwhile
             }
         });
}

void GdbSession::clearBreakpoints()
{
    const auto all = wanted_;
    for (const QString &b : all) {
        const qsizetype colon = b.lastIndexOf(':');
        setBreakpoint(b.left(colon), b.mid(colon + 1).toInt(), false);
    }
}

void GdbSession::goOn(const char *command)
{
    stopped_ = false;
    send(command, [this](const GdbReply &r) {
        if (r.what == "error" && !over_) { // e.g. nothing to finish: let the app run
            step_ = -1;
            send("-exec-continue");
        }
    });
}

void GdbSession::debug(int what)
{
    if (over_) {
        return;
    }
    if (what == SIMLIB_DEBUG_PAUSE) {
        if (!stopped_ && !pausing_) {
            pausing_ = true;
            send("-exec-interrupt");
        }
        return;
    }
    if (!stopped_) {
        return;
    }
    hops_ = 0;
    step_ = what == SIMLIB_DEBUG_CONTINUE || crashed_ ? -1 : what;
    if (what == SIMLIB_DEBUG_STEP_OUT && frames_.size() > 1) {
        // to the app's own caller, past any library code between
        send(QString("-stack-select-frame %1").arg(frames_[1].level - 1));
        goOn("-exec-finish");
    } else if (what == SIMLIB_DEBUG_STEP_OVER && !crashed_) {
        goOn("-exec-next --thread 1");
    } else if (what == SIMLIB_DEBUG_STEP_IN && !crashed_) {
        goOn("-exec-step --thread 1");
    } else {
        step_ = -1; // continue; or out of the app's outermost function: the same
        goOn("-exec-continue");
    }
}

void GdbSession::end(const QString &crash)
{
    if (!over_) {
        send("-gdb-exit"); // kills what is left of the app
        over_ = true;
        emit ended(crash);
    }
}

void GdbSession::quitApp()
{
    quitting_ = true;
    if (crashed_) {
        end(QString());
        return;
    }
    if (stopped_) {
        send("-break-delete");
        stopped_ = false;
        send("-exec-continue");
    } else {
        send("-break-delete");
    }
}

QString GdbSession::relOf(const QString &fullname) const
{
    if (fullname.isEmpty()) {
        return QString();
    }
    const QString f = QDir::cleanPath(fullname);
    const QString rel = f.startsWith(dir_ + '/') ? f.mid(dir_.size() + 1) : QString();
    return rel.startsWith("build/") || rel.startsWith("target/") ? QString() : rel;
}

// "hedgerow::{impl#3}::event" -> "event"
QString GdbSession::nameOf(QString f) const
{
    if (rust_) {
        static const QRegularExpression impl("\\{impl#\\d+\\}::"), crate("^[A-Za-z0-9_]+::");
        f.remove(impl);
        f.remove(crate);
    }
    return f;
}

void GdbSession::withFrames(std::function<void(const QVector<Frame> &)> use)
{
    send("-stack-list-frames --thread 1 0 199", [this, use](const GdbReply &r) {
        QVector<Frame> out;
        for (const QVariant &v : r.data.value("stack").toList()) {
            const QVariantMap m = v.toMap();
            out.append({m.value("level").toInt(), m.value("line").toInt(),
                        m.value("func").toString(), relOf(m.value("fullname").toString())});
        }
        use(out);
    });
}

void GdbSession::onStopped(const QVariantMap &m)
{
    const QString reason = m.value("reason").toString();
    if (reason.startsWith("exited")) {
        if (!over_) {
            QString crash;
            if (reason == "exited-signalled") {
                crash = m.value("signal-meaning").toString();
            }
            end(crash);
        }
        return;
    }
    stopped_ = true;
    if (quitting_) {
        stopped_ = false;
        if (reason == "signal-received" && m.value("signal-name").toString() != "SIGINT") {
            end(QString()); // it crashed while stopping: nothing more to wait for
        } else {
            send("-exec-continue");
        }
        return;
    }
    if (reason == "signal-received") {
        const QString sig = m.value("signal-name").toString();
        if (sig == "SIGINT" || sig == "0") {
            if (!pausing_) {
                goOn("-exec-continue"); // a pause that came too late
                return;
            }
            withFrames([this](const QVector<Frame> &fr) {
                for (const Frame &f : fr) {
                    if (!f.rel.isEmpty()) {
                        look("pause"); // in the middle of the app's code
                        return;
                    }
                }
                breakEverywhere(); // waiting: the next thing the app does
            });
            return;
        }
        crashed_ = true;
        stop_.detail = m.value("signal-meaning").toString();
        look("crash");
        return;
    }
    if (reason == "breakpoint-hit") {
        step_ = -1;
        look(temps_.contains(m.value("bkptno").toInt()) ? "pause" : "breakpoint");
        return;
    }
    look("step");
}

// A pause while the app waits: a breakpoint on each of its functions, gone at the first.
void GdbSession::breakEverywhere()
{
    send("-symbol-info-functions", [this](const GdbReply &r) {
        int n = 0;
        for (const QVariant &f : r.data.value("symbols").toMap().value("debug").toList()) {
            const QVariantMap file = f.toMap();
            const QString rel = relOf(file.value("fullname").toString());
            if (rel.isEmpty()) {
                continue;
            }
            for (const QVariant &s : file.value("symbols").toList()) {
                const int line = s.toMap().value("line").toInt();
                if (line < 1 || ++n > kMaxTemps) {
                    continue;
                }
                send("-break-insert --source " + quoted(dir_ + '/' + rel) + " --line " +
                         QString::number(line),
                     [this](const GdbReply &b) {
                         if (const int at = b.data.value("bkpt").toMap().value("number").toInt();
                             at > 0) {
                             temps_.insert(at);
                         }
                     });
            }
        }
        goOn("-exec-continue");
    });
}

void GdbSession::dropTemps()
{
    pausing_ = false;
    if (temps_.isEmpty()) {
        return;
    }
    QStringList n;
    for (int t : std::as_const(temps_)) {
        n << QString::number(t);
    }
    temps_.clear();
    send("-break-delete " + n.join(' '));
}

void GdbSession::look(const QString &reason)
{
    withFrames([this, reason](const QVector<Frame> &all) {
        QVector<Frame> own;
        for (const Frame &f : all) {
            if (!f.rel.isEmpty() && own.size() < kMaxFrames) {
                own << f;
            }
        }
        const bool here = !all.isEmpty() && !all[0].rel.isEmpty();
        if (reason == "step" && !here) {
            if (own.isEmpty() || ++hops_ > kMaxHops) { // back in the system: the app waits again
                step_ = -1;
                goOn("-exec-continue");
                return;
            }
            // in a library the line called: back to the app, then on
            send(QString("-stack-select-frame %1").arg(own[0].level - 1));
            goOn("-exec-finish");
            return;
        }
        // Back from a library in the middle of the line: on to the next call or line.
        if (reason == "step" && step_ == SIMLIB_DEBUG_STEP_IN && hops_ > 0 && !frames_.isEmpty() &&
            own[0].line == frames_[0].line && own[0].function == frames_[0].function &&
            all.size() == frameCount_ && ++hops_ <= kMaxHops) {
            goOn("-exec-step --thread 1");
            return;
        }
        step_ = -1;
        frameCount_ = int(all.size());
        dropTemps();
        report(reason, own);
    });
}

void GdbSession::report(const QString &reason, const QVector<Frame> &frames)
{
    frames_ = frames;
    const QString detail = reason == "crash" ? stop_.detail : QString();
    stop_ = {};
    stop_.reason = reason;
    stop_.detail = detail;
    for (const Frame &f : frames) {
        DebugFrame d;
        d.function = nameOf(f.function);
        d.file = id_ + '/' + f.rel;
        d.line = f.line;
        stop_.frames << d;
    }
    if (statics_) {
        readVars(0);
        return;
    }
    // the files' own variables: their names are asked for once per load of the app
    send("-symbol-info-variables", [this](const GdbReply &r) {
        statics_ = r.what == "done";
        staticNames_.clear();
        for (const QVariant &f : r.data.value("symbols").toMap().value("debug").toList()) {
            const QVariantMap file = f.toMap();
            const QString rel = relOf(file.value("fullname").toString());
            for (const QVariant &s : file.value("symbols").toList()) {
                const QVariantMap sym = s.toMap();
                const QString n = sym.value("name").toString(), type = sym.value("type").toString();
                if (!rel.isEmpty() && !type.contains("pda_app_t") &&
                    !staticNames_[rel].contains(n)) {
                    staticNames_[rel] << n;
                }
            }
        }
        readVars(0);
    });
}

void GdbSession::readVars(int k)
{
    if (k >= frames_.size()) {
        send("-stack-select-frame 0");
        emit paused(stop_);
        return;
    }
    send(QString("-stack-list-variables --thread 1 --frame %1 --all-values").arg(frames_[k].level),
         [this, k](const GdbReply &r) { addVars(k, r.data.value("variables").toList(), 0); });
}

// One after another: a pointer is followed by asking for what it points at.
void GdbSession::addVars(int k, const QVariantList &vars, int from)
{
    QVector<DebugVar> &out = stop_.frames[k].vars;
    for (int i = from; i < vars.size() && out.size() < kMaxVars; i++) {
        const QVariantMap m = vars[i].toMap();
        const QString name = m.value("name").toString(), value = m.value("value").toString();
        if (name.isEmpty() || name.startsWith("__")) {
            continue;
        }
        out.append({name, tidied(value), false});
        if (isPointer(value)) {
            send(QString("-data-evaluate-expression --thread 1 --frame %1 %2")
                     .arg(frames_[k].level)
                     .arg(quoted("*" + name)),
                 [this, k, vars, i](const GdbReply &r) {
                     const QString v = r.data.value("value").toString();
                     if (r.what == "done" && !v.isEmpty() && !v.startsWith('{' + QString("void"))) {
                         stop_.frames[k].vars.last().value = tidied(v);
                     }
                     addVars(k, vars, i + 1);
                 });
            return;
        }
    }
    addStatics(k, 0);
}

void GdbSession::addStatics(int k, int from)
{
    const QStringList names = staticNames_.value(frames_[k].rel);
    if (from >= names.size() || stop_.frames[k].vars.size() >= kMaxVars) {
        readVars(k + 1);
        return;
    }
    send(QString("-data-evaluate-expression --thread 1 --frame %1 %2")
             .arg(frames_[k].level)
             .arg(quoted(names[from])),
         [this, k, from, names](const GdbReply &r) {
             if (r.what == "done") {
                 stop_.frames[k].vars.append(
                     {nameOf(names[from]), tidied(r.data.value("value").toString()), true});
             }
             addStatics(k, from + 1);
         });
}
