// simdevice.cpp — the embedded simulator (sim/simlib.h in the OS repo).
#include "simdevice.h"

#include <QDir>
#include <QMetaObject>

#include <cstring>

#include "simlib.h"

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
    dataUtf8_ = dataDir_.toUtf8();
    appUtf8_ = app.toUtf8();
    panelUtf8_ = (panel.isEmpty() ? QStringLiteral("ls044") : panel).toUtf8();
    simlib_options_t opt = {};
    opt.data_dir = dataUtf8_.constData();
    opt.app = appUtf8_.constData();
    opt.panel = panelUtf8_.constData();
    opt.color = color;
    speedUtf8_ = speed_.toUtf8();
    opt.device = speed_.isEmpty() ? nullptr : speedUtf8_.constData();
    opt.device_speed = !speed_.isEmpty();
    running_ = true;
    int run = ++runs_;
    emit runningChanged(true);
    thread_ = std::thread([this, opt, run]() {
        simlib_host_t host = {this, &SimDevice::onFrame, &SimDevice::onLog, &SimDevice::onPaused,
                              &SimDevice::onShell, &SimDevice::onWork};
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
    return true;
}

QString SimDevice::speedText() const
{
    char t[200];
    simlib_speed_text(t, sizeof(t));
    return QString::fromUtf8(t);
}

void SimDevice::stop()
{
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
}

void SimDevice::clearBreakpoints()
{
    simlib_break_clear();
}

void SimDevice::debug(int what)
{
    if (what != SIMLIB_DEBUG_PAUSE && paused_.exchange(false)) {
        emit resumed();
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
    QMetaObject::invokeMethod(self, [self, d]() { emit self->worked(d); }, Qt::QueuedConnection);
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
        simlib_key((simlib_key_t)simlibKey, down);
        emit keySent(simlibKey, down);
    }
}

void SimDevice::command(const QString &line)
{
    if (running_) {
        simlib_command(line.toUtf8().constData());
    }
}

void SimDevice::setColor(bool color)
{
    if (running_) {
        simlib_set_color(color);
    }
}

QImage SimDevice::frame() const
{
    QMutexLocker lock(&mutex_);
    return frame_;
}

void SimDevice::onFrame(void *ctx, const uint32_t *rgb, int w, int h)
{
    auto *self = static_cast<SimDevice *>(ctx);
    {
        QMutexLocker lock(&self->mutex_);
        if (self->frame_.width() != w || self->frame_.height() != h) {
            self->frame_ = QImage(w, h, QImage::Format_RGB32);
        }
        for (int y = 0; y < h; y++) {
            memcpy(self->frame_.scanLine(y), rgb + (size_t)y * w, (size_t)w * 4);
        }
    }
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
        simlib_shell(b.isEmpty() ? nullptr : b.constData(), cols);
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
