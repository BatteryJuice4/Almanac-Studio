// simdevice.h — the simulated Almanac (the OS repo's sim/simlib.h) on a worker thread:
// frames and log lines come out as signals, input goes in from the GUI thread.
//
// One device per process (the OS has global state): make one SimDevice.
//
// C and Rust apps run in a process of their own instead (setNativeApp, devicehost.cpp),
// under gdb when there is one: they can be debugged, and a crash is only theirs.
#pragma once

#include <QImage>
#include <QMetaType>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <atomic>
#include <memory>
#include <thread>

#include "debugstop.h"

// What a stretch of the device's work costs there (simlib_work_t).
struct DeviceMemory {
    quint32 used = 0, peak = 0, size = 0; // bytes; size 0: none of this memory
};
struct DeviceWork {
    enum Why { Other, Start, PenDown, PenMove, PenUp, Key, Command }; // simlib_why_t
    int run = 0;                                                      // SimDevice::runs()
    QString app;
    Why why = Other;
    double cpuMs = 0, lcdMs = 0, storageMs = 0;
    int draws = 0;
    DeviceMemory lua, heap;
    // what draws current besides the work, as it is now (simlib_work_t; battery.h)
    bool keepsAwake = false, wifi = false, bluetooth = false, background = false;
    int light = 0;           // 0-100
    quint32 netRequests = 0; // card apps' web requests since the start
    int fpsAsked = 0, fps = 0; // a game's frames: asked for, and counted in the last second (0: off)
};
Q_DECLARE_METATYPE(DeviceWork)

// What a Lua app was called with, and its screen and variables after it (history.h).
struct DeviceMoment {
    int run = 0;
    QString app, calls;                   // "app.control(1, true), app.draw()"
    QList<QPair<QString, QString>> vars;  // name, value as text
    QByteArray png;                       // the whole panel
};

class SimDevice : public QObject
{
    Q_OBJECT
  public:
    explicit SimDevice(const QString &dataDir, QObject *parent = nullptr);
    ~SimDevice() override; // stops the device

    QString dataDir() const
    {
        return dataDir_;
    }
    QString cardRoot() const
    {
        return dataDir_ + "/sd";
    } // the simulated microSD card

    // Starts the device on `app` (a built-in app's name or an installed package's id).
    // Stops a running one first. panel: "ls044" (default), "jdi027", "ls032".
    void start(const QString &app, const QString &panel = QString(), bool color = false);
    // The next start() is for a C or Rust app with its project in `dir` (empty: not, the
    // device runs inside Studio).
    void setNativeApp(const QString &dir = QString(), const QString &id = QString(), bool rust = false);
    bool isSeparate() const // running in a process of its own
    {
        return bool(away_);
    }
    bool canDebugNative() const; // there is a gdb
    // Stops it (the app's stop() runs) and waits; may take up to the Lua watchdog's
    // 5 seconds if an app is stuck in a loop.
    void stop();
    bool isRunning() const
    {
        return running_;
    }
    // Empties the device's storage (a fresh device). Stops it first.
    bool erase();

    enum Pen { PenDown, PenMove, PenUp };
    void pen(Pen what, int x, int y);
    void key(int simlibKey, bool down); // SIMLIB_KEY_*
    void command(const QString &line);  // a simulator script command (os/sim/README.md)
    void setColor(bool color);
    // The device's command line (simlib_shell): no bytes and cols > 0 starts it or sets
    // its width; bytes are keys. Its text comes back through shellOutput(). Only while
    // running.
    void shell(const QByteArray &bytes, int cols = 0);

    // Running at a device's speed (os/docs/speed.md): a built-in device's name ("rev1",
    // "rev0", "picoplus2w", "pc") or a profile file; empty = as fast as this computer.
    // Applies at once; the device's PSRAM size at the next start. False if no such device.
    bool setSpeed(const QString &device);
    QString speed() const
    {
        return speed_;
    }
    QString speedText() const; // "rev1: 27.4x slower than this PC (estimate); ..."

    // The simulated device's own parts (os/docs/porting.md), from the next start: what is
    // built in, by the names of `exp insert`, and the features it lacks, by pda.feature's.
    // Simulator script commands run before the first app of the next start (Pretend Web's).
    void setStartCommands(const QStringList &lines) { startCommands_ = lines.join('\n').toUtf8(); }
    void setParts(const QStringList &builtin, const QStringList &without)
    {
        builtin_ = builtin.join(',').toUtf8();
        without_ = without.join(',').toUtf8();
    }

    QImage frame() const; // the panel as last drawn

    // The debugger (os/sim/simlib.h): breakpoints on "<id>/<file>.lua" lines (kept
    // across runs), and what to do when the app is stopped (SIMLIB_DEBUG_*).
    void setBreakpoint(const QString &file, int line, bool on);
    void clearBreakpoints();
    void debug(int simlibDebug);
    int runs() const
    {
        return runs_;
    } // how often it was started
    bool isPaused() const
    {
        return paused_;
    }

  signals:
    void frameReady(); // a new frame (coalesced: read frame())
    void logLine(int level, const QString &tag, const QString &message);
    void runningChanged(bool running);
    void paused(const DebugStop &stop); // the app stopped in the debugger
    void resumed();
    void worked(const DeviceWork &work); // after each stretch of work
    void momentPassed(const DeviceMoment &moment); // a Lua app did something
    void crashed(const QString &why); // a C or Rust app took its device down
    void shellOutput(const QByteArray &bytes);
    // Input that reached the running device (the test recorder listens).
    void penSent(int what, int x, int y); // Pen
    void keySent(int simlibKey, bool down);

  private:
    struct Away; // the device in its own process
    void startAway();
    void stopAway();
    void readAway();
    void awayEnded(const QString &crash);
    void tell(const QByteArray &message);
    void takeFrame(const uint32_t *rgb, int w, int h);
    static void onFrame(void *ctx, const uint32_t *rgb, int w, int h);
    static void onLog(void *ctx, int level, const char *tag, const char *msg);
    static void onPaused(void *ctx, const struct simlib_stop *stop);
    static void onWork(void *ctx, const struct simlib_work *work);
    static void onShell(void *ctx, const char *s, int n);
    static void onMoment(void *ctx, const struct simlib_moment *m);

    QString dataDir_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    int runs_ = 0; // starts (the GUI thread's)
    std::atomic<bool> framePending_{false};
    std::atomic<bool> paused_{false};
    mutable QMutex mutex_;
    QImage frame_;
    bool frameNew_ = false; // since momentPng_
    QByteArray momentPng_;
    QByteArray dataUtf8_, appUtf8_, panelUtf8_, speedUtf8_;
    QByteArray builtin_, without_, runBuiltin_, runWithout_; // the second two: this run's
    QByteArray startCommands_, runCommands_; // script commands before the first app (setStartCommands)
    QString speed_;
    bool color_ = false;
    QString nativeDir_, nativeId_;
    bool rust_ = false;
    QStringList breaks_; // "<id>/<file>:<line>", for the next native run
    std::unique_ptr<Away> away_;
};
