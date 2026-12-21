// simdevice.cpp — the embedded simulator (sim/simlib.h in the OS repo).
#include "simdevice.h"

#include <QFile>

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMetaObject>
#include <QProcess>
#include <QRandomGenerator>

#include <cstring>

#include "devicelink.h"
#include "gdbsession.h"
#include "simlib.h"

// ---- The device in its own process (devicehost.cpp) -----------------------------------------

struct SimDevice::Away {
    QLocalServer server;
    QLocalSocket *sock = nullptr;
    std::unique_ptr<GdbSession> gdb; // it runs the device, or
    std::unique_ptr<QProcess> proc;  // it runs alone
    DeviceLink::Reader in;
    QString speed;
    QByteArray early; // for it, from before it was there
    bool done = false; // it said it had stopped, or is gone
};

void SimDevice::setNativeApp(const QString &dir, const QString &id, bool rust)
{
    nativeDir_ = dir;
    nativeId_ = id;
    rust_ = rust;
}

bool SimDevice::canDebugNative() const
{
    return !GdbSession::program().isEmpty();
}

void SimDevice::startAway()
{
    away_ = std::make_unique<Away>();
    Away *a = away_.get();
    running_ = true;
    ++runs_;
    emit runningChanged(true);
    a->server.setSocketOptions(QLocalServer::UserAccessOption);
    const QString name = QString("almanac-device-%1-%2")
                             .arg(QCoreApplication::applicationPid())
                             .arg(QRandomGenerator::system()->generate64(), 16, 16, QChar('0'));
    if (!a->server.listen(name)) {
        awayEnded(tr("it can't be started (%1)").arg(a->server.errorString()));
        return;
    }
    connect(&a->server, &QLocalServer::newConnection, this, [this, a]() {
        a->sock = a->server.nextPendingConnection();
        a->server.close(); // only the one
        connect(a->sock, &QLocalSocket::readyRead, this, &SimDevice::readAway);
        tell(DeviceLink::pack(DeviceLink::Start, dataUtf8_, appUtf8_, panelUtf8_, color_, speed_.toUtf8(),
                              !speed_.isEmpty(), builtin_, without_, runCommands_));
        tell(a->early);
        a->early.clear();
    });
#ifdef Q_OS_WIN
    const QString program = QCoreApplication::applicationDirPath() + "/almanac-device.exe";
#else
    const QString program = QCoreApplication::applicationDirPath() + "/almanac-device";
#endif
    const QStringList args{a->server.fullServerName()};
    if (canDebugNative()) {
        a->gdb = std::make_unique<GdbSession>();
        for (const QString &b : std::as_const(breaks_)) {
            const qsizetype colon = b.lastIndexOf(':');
            if (b.startsWith(nativeId_ + '/')) {
                a->gdb->setBreakpoint(b.mid(nativeId_.size() + 1, colon - nativeId_.size() - 1),
                                      b.mid(colon + 1).toInt(), true);
            }
        }
        connect(a->gdb.get(), &GdbSession::paused, this, [this](const DebugStop &stop) {
            paused_ = true;
            emit paused(stop);
        });
        // (queued: awayEnded() deletes the session)
        connect(a->gdb.get(), &GdbSession::ended, this, &SimDevice::awayEnded, Qt::QueuedConnection);
        connect(a->gdb.get(), &GdbSession::failed, this, &SimDevice::awayEnded, Qt::QueuedConnection);
        a->gdb->start(program, args, nativeDir_, nativeId_, rust_);
        return;
    }
    a->proc = std::make_unique<QProcess>();
    a->proc->setProcessChannelMode(QProcess::ForwardedChannels);
    connect(
        a->proc.get(), &QProcess::finished, this,
        [this](int, QProcess::ExitStatus st) {
            awayEnded(st == QProcess::CrashExit ? tr("it crashed (install gdb to see where)") : QString());
        },
        Qt::QueuedConnection);
    connect(
        a->proc.get(), &QProcess::errorOccurred, this,
        [this, a](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart) {
                awayEnded(tr("%1 can't start").arg("almanac-device"));
            }
        },
        Qt::QueuedConnection);
    a->proc->start(program, args);
}

void SimDevice::tell(const QByteArray &message)
{
    if (!away_) {
        return;
    }
    if (away_->sock) {
        away_->sock->write(message);
    } else {
        away_->early += message;
    }
}

void SimDevice::readAway()
{
    if (!away_ || !away_->sock) {
        return;
    }
    away_->in.add(away_->sock->readAll());
    QByteArray m;
    bool drew = false;
    while (away_ && away_->in.next(&m)) {
        QDataStream s(m);
        s.setVersion(DeviceLink::kVersion);
        quint8 type = 0;
        s >> type;
        switch (type) {
        case DeviceLink::Frame: {
            qint32 w = 0, h = 0;
            QByteArray px;
            s >> w >> h >> px;
            px = qUncompress(px);
            if (w > 0 && h > 0 && px.size() == qsizetype(w) * h * 4) {
                takeFrame(reinterpret_cast<const uint32_t *>(px.constData()), w, h);
                drew = true;
            }
            break;
        }
        case DeviceLink::Log: {
            qint32 level = 0;
            QByteArray tag, text;
            s >> level >> tag >> text;
            emit logLine(level, QString::fromUtf8(tag), QString::fromUtf8(text));
            break;
        }
        case DeviceLink::ShellOut: {
            QByteArray b;
            s >> b;
            emit shellOutput(b);
            break;
        }
        case DeviceLink::Work: {
            DeviceWork d;
            QByteArray app, speed;
            qint32 why = 0, draws = 0;
            s >> app >> why >> d.cpuMs >> d.lcdMs >> d.storageMs >> draws >> d.lua.used >> d.lua.peak >> d.lua.size >>
                d.heap.used >> d.heap.peak >> d.heap.size >> speed >> d.keepsAwake >> d.wifi >> d.bluetooth >>
                d.background >> d.light >> d.netRequests >> d.fpsAsked >> d.fps;
            d.run = runs_;
            d.app = QString::fromUtf8(app);
            d.why = DeviceWork::Why(why);
            d.draws = draws;
            away_->speed = QString::fromUtf8(speed);
            emit worked(d);
            break;
        }
        case DeviceLink::Ended:
            away_->done = true;
            break;
        default:
            break;
        }
    }
    if (drew) {
        emit frameReady();
    }
}

// The process is gone (why, if it crashed), and with it the run.
void SimDevice::awayEnded(const QString &crash)
{
    if (!away_) {
        return;
    }
    readAway(); // what it said last
    const std::unique_ptr<Away> old = std::move(away_);
    if (old->sock) {
        old->sock->disconnect(this);
    }
    running_ = false;
    if (paused_.exchange(false)) {
        emit resumed();
    }
    if (!crash.isEmpty()) {
        emit crashed(crash);
    }
    emit runningChanged(false);
}

void SimDevice::stopAway()
{
    Away *a = away_.get();
    if (a->gdb) {
        a->gdb->disconnect(this); // the rest is seen to here
        a->gdb->quitApp();
    }
    if (a->proc) {
        a->proc->disconnect(this);
    }
    tell(DeviceLink::pack(DeviceLink::Quit));
    QProcess *p = a->gdb ? a->gdb->process() : a->proc.get();
    QElapsedTimer t;
    t.start();
    // its stop() runs; one stuck in a loop has three seconds
    while (a->sock && !a->done && p->state() != QProcess::NotRunning && t.elapsed() < 3000) {
        a->sock->waitForReadyRead(20);
        p->waitForReadyRead(5);
    }
    p->waitForFinished(a->done ? 1500 : 50);
    if (p->state() != QProcess::NotRunning) {
        p->kill();
        p->waitForFinished(2000);
    }
    awayEnded(QString());
}

SimDevice::SimDevice(const QString &dataDir, QObject *parent) : QObject(parent), dataDir_(dataDir)
{
    QDir().mkpath(dataDir_);
}

SimDevice::~SimDevice()
{
    stop();
}

void SimDevice::start(const QString &app, const QString &panel, bool color)
{
    stop();
    // Studio stops the device by ending it, and an app being made crashes now and then: the
    // OS would count those as starts that went wrong and come up in safe mode (os/safe.c, no
    // card apps) after two. Each Run here is a fresh start.
    QFile::remove(dataDir_ + "/flash/starting.txt");
    dataUtf8_ = dataDir_.toUtf8();
    appUtf8_ = app.toUtf8();
    panelUtf8_ = (panel.isEmpty() ? QStringLiteral("ls044") : panel).toUtf8();
    simlib_options_t opt = {};
    opt.data_dir = dataUtf8_.constData();
    opt.app = appUtf8_.constData();
    opt.panel = panelUtf8_.constData();
    opt.color = color;
    speedUtf8_ = speed_.toUtf8();
    color_ = color;
    runCommands_ = startCommands_;
    if (!nativeDir_.isEmpty()) {
        startAway();
        return;
    }
    opt.device = speed_.isEmpty() ? nullptr : speedUtf8_.constData();
    opt.device_speed = !speed_.isEmpty();
    runBuiltin_ = builtin_;
    runWithout_ = without_;
    opt.commands = runCommands_.isEmpty() ? nullptr : runCommands_.constData();
    opt.builtin = runBuiltin_.isEmpty() ? nullptr : runBuiltin_.constData();
    opt.without = runWithout_.isEmpty() ? nullptr : runWithout_.constData();
    running_ = true;
    int run = ++runs_;
    emit runningChanged(true);
    thread_ = std::thread([this, opt, run]() {
        simlib_host_t host = {this, &SimDevice::onFrame, &SimDevice::onLog, &SimDevice::onPaused,
                              &SimDevice::onShell, &SimDevice::onWork, &SimDevice::onMoment};
        simlib_run(&opt, &host);
        running_ = false;
        // not if it was started again meanwhile (it arrives after the new start)
        QMetaObject::invokeMethod(
            this,
            [this, run]() {
                if (run == runs_ && !running_) {
                    emit runningChanged(false);
                }
            },
            Qt::QueuedConnection);
    });
}

bool SimDevice::setSpeed(const QString &device)
{
    QByteArray d = device.toUtf8();
    if (!simlib_set_speed(device.isEmpty() ? nullptr : d.constData())) {
        return false;
    }
    speed_ = device;
    if (away_) {
        tell(DeviceLink::pack(DeviceLink::Command, device.isEmpty() ? QByteArray("speed full") : "speed device " + d));
    }
    return true;
}

QString SimDevice::speedText() const
{
    if (away_ && !away_->speed.isEmpty()) {
        return away_->speed;
    }
    char t[200];
    simlib_speed_text(t, sizeof(t));
    return QString::fromUtf8(t);
}

void SimDevice::stop()
{
    if (away_) {
        stopAway();
        return;
    }
    if (thread_.joinable()) {
        simlib_quit(); // also lets a paused app go on
        thread_.join();
    }
    running_ = false;
    if (paused_.exchange(false)) {
        emit resumed();
    }
}

void SimDevice::setBreakpoint(const QString &file, int line, bool on)
{
    simlib_break(file.toUtf8().constData(), line, on);
    const QString key = file + ':' + QString::number(line);
    breaks_.removeAll(key);
    if (on) {
        breaks_ << key;
    }
    if (away_ && away_->gdb && file.startsWith(nativeId_ + '/')) {
        away_->gdb->setBreakpoint(file.mid(nativeId_.size() + 1), line, on);
    }
}

void SimDevice::clearBreakpoints()
{
    simlib_break_clear();
    breaks_.clear();
    if (away_ && away_->gdb) {
        away_->gdb->clearBreakpoints();
    }
}

void SimDevice::debug(int what)
{
    if (what != SIMLIB_DEBUG_PAUSE && paused_.exchange(false)) {
        emit resumed();
    }
    if (away_) {
        if (away_->gdb) {
            away_->gdb->debug(what);
        }
        return;
    }
    simlib_debug((simlib_debug_t)what);
}

void SimDevice::onPaused(void *ctx, const simlib_stop_t *st)
{
    auto *self = static_cast<SimDevice *>(ctx);
    DebugStop ds;
    ds.reason = QString::fromUtf8(st->reason);
    for (int f = 0; f < st->nframes; f++) {
        const simlib_frame_t &fr = st->frames[f];
        DebugFrame df;
        df.function = QString::fromUtf8(fr.function);
        df.file = QString::fromUtf8(fr.file);
        df.line = fr.line;
        for (int v = 0; v < fr.nvars; v++) {
            df.vars.append({QString::fromUtf8(fr.vars[v].name), QString::fromUtf8(fr.vars[v].value),
                            fr.vars[v].upvalue});
        }
        ds.frames.append(df);
    }
    self->paused_ = true;
    QMetaObject::invokeMethod(self, [self, ds]() { emit self->paused(ds); }, Qt::QueuedConnection);
}

void SimDevice::onWork(void *ctx, const simlib_work_t *w)
{
    auto *self = static_cast<SimDevice *>(ctx);
    DeviceWork d;
    d.run = self->runs_; // set before this thread started, and not while it runs
    d.app = QString::fromUtf8(w->app);
    d.why = DeviceWork::Why(w->why);
    d.cpuMs = w->cpu_ms;
    d.lcdMs = w->lcd_ms;
    d.storageMs = w->storage_ms;
    d.draws = w->draws;
    d.lua = {w->lua.used, w->lua.peak, w->lua.size};
    d.heap = {w->heap.used, w->heap.peak, w->heap.size};
    d.keepsAwake = w->keeps_awake;
    d.wifi = w->wifi;
    d.bluetooth = w->bluetooth;
    d.background = w->background;
    d.light = w->light;
    d.netRequests = w->net_requests;
    d.fpsAsked = w->fps_asked;
    d.fps = w->fps;
    QMetaObject::invokeMethod(self, [self, d]() { emit self->worked(d); }, Qt::QueuedConnection);
}

void SimDevice::onMoment(void *ctx, const simlib_moment_t *m)
{
    auto *self = static_cast<SimDevice *>(ctx);
    DeviceMoment d;
    d.run = self->runs_;
    d.app = QString::fromUtf8(m->app);
    d.calls = QString::fromUtf8(m->calls);
    for (int i = 0; i < m->nvars; i++) {
        d.vars << qMakePair(QString::fromUtf8(m->vars[i].name), QString::fromUtf8(m->vars[i].value));
    }
    {
        // This thread draws the frames: the last one is what the app's work left. A panel has
        // at most 8 colours, so a fast, small PNG will do (about 2 KB).
        QMutexLocker lock(&self->mutex_);
        if (self->frameNew_) {
            self->frameNew_ = false;
            QBuffer b(&self->momentPng_);
            b.open(QIODevice::WriteOnly | QIODevice::Truncate);
            self->frame_.convertToFormat(QImage::Format_Indexed8, Qt::ThresholdDither).save(&b, "PNG", 85);
        }
        d.png = self->momentPng_;
    }
    QMetaObject::invokeMethod(self, [self, d]() { emit self->momentPassed(d); }, Qt::QueuedConnection);
}

bool SimDevice::erase()
{
    stop();
    QDir d(dataDir_);
    bool ok = d.removeRecursively();
    QDir().mkpath(dataDir_);
    QMutexLocker lock(&mutex_);
    frame_ = QImage();
    return ok;
}

void SimDevice::pen(Pen what, int x, int y)
{
    if (running_) {
        if (away_) {
            tell(DeviceLink::pack(DeviceLink::Pen, qint32(what), qint32(x), qint32(y)));
            emit penSent(int(what), x, y);
            return;
        }
        simlib_pen(what == PenDown   ? SIMLIB_PEN_DOWN
                   : what == PenMove ? SIMLIB_PEN_MOVE
                                     : SIMLIB_PEN_UP,
                   x, y);
        emit penSent(int(what), x, y);
    }
}

void SimDevice::key(int simlibKey, bool down)
{
    if (running_) {
        if (away_) {
            tell(DeviceLink::pack(DeviceLink::Key, qint32(simlibKey), down));
        } else {
            simlib_key((simlib_key_t)simlibKey, down);
        }
        emit keySent(simlibKey, down);
    }
}

void SimDevice::command(const QString &line)
{
    if (running_) {
        if (away_) {
            tell(DeviceLink::pack(DeviceLink::Command, line.toUtf8()));
        } else {
            simlib_command(line.toUtf8().constData());
        }
    }
}

void SimDevice::setColor(bool color)
{
    if (running_) {
        if (away_) {
            tell(DeviceLink::pack(DeviceLink::Color, color));
        } else {
            simlib_set_color(color);
        }
    }
}

QImage SimDevice::frame() const
{
    QMutexLocker lock(&mutex_);
    return frame_;
}

void SimDevice::takeFrame(const uint32_t *rgb, int w, int h)
{
    QMutexLocker lock(&mutex_);
    if (frame_.width() != w || frame_.height() != h) {
        frame_ = QImage(w, h, QImage::Format_RGB32);
    }
    for (int y = 0; y < h; y++) {
        memcpy(frame_.scanLine(y), rgb + (size_t)y * w, (size_t)w * 4);
    }
    frameNew_ = true;
}

void SimDevice::onFrame(void *ctx, const uint32_t *rgb, int w, int h)
{
    auto *self = static_cast<SimDevice *>(ctx);
    self->takeFrame(rgb, w, h);
    if (!self->framePending_.exchange(true)) {
        QMetaObject::invokeMethod(
            self,
            [self]() {
                self->framePending_ = false;
                emit self->frameReady();
            },
            Qt::QueuedConnection);
    }
}

void SimDevice::shell(const QByteArray &bytes, int cols)
{
    if (running_) {
        // simlib takes text: a NUL (Ctrl+@) would end it early, so it is left out
        QByteArray b = bytes;
        b.replace('\0', QByteArray());
        if (away_) {
            tell(DeviceLink::pack(DeviceLink::Shell, b, qint32(cols)));
        } else {
            simlib_shell(b.isEmpty() ? nullptr : b.constData(), cols);
        }
    }
}

void SimDevice::onShell(void *ctx, const char *s, int n)
{
    auto *self = static_cast<SimDevice *>(ctx);
    QByteArray b(s, n);
    QMetaObject::invokeMethod(self, [self, b]() { emit self->shellOutput(b); }, Qt::QueuedConnection);
}

void SimDevice::onLog(void *ctx, int level, const char *tag, const char *msg)
{
    auto *self = static_cast<SimDevice *>(ctx);
    QString t = QString::fromUtf8(tag), m = QString::fromUtf8(msg);
    QMetaObject::invokeMethod(
        self, [self, level, t, m]() { emit self->logLine(level, t, m); }, Qt::QueuedConnection);
}
