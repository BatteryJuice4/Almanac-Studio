// simdevice.h — the simulated Almanac (the OS repo's sim/simlib.h) on a worker thread:
// frames and log lines come out as signals, input goes in from the GUI thread.
//
// One device per process (the OS has global state): make one SimDevice.
#pragma once

#include <QImage>
#include <QMetaType>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QVector>

#include <atomic>
#include <thread>

// Where an app stopped in the debugger: the call stack, each frame with its variables.
struct DebugVar {
    QString name, value;
    bool upvalue = false;
};
struct DebugFrame {
    QString function, file; // file: "<id>/main.lua"
    int line = 0;
    QVector<DebugVar> vars;
};
struct DebugStop {
    QString reason; // "breakpoint", "step", "pause"
    QVector<DebugFrame> frames;
};
Q_DECLARE_METATYPE(DebugStop)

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
};
Q_DECLARE_METATYPE(DeviceWork)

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
    void shellOutput(const QByteArray &bytes);
    // Input that reached the running device (the test recorder listens).
    void penSent(int what, int x, int y); // Pen
    void keySent(int simlibKey, bool down);

  private:
    static void onFrame(void *ctx, const uint32_t *rgb, int w, int h);
    static void onLog(void *ctx, int level, const char *tag, const char *msg);
    static void onPaused(void *ctx, const struct simlib_stop *stop);
    static void onWork(void *ctx, const struct simlib_work *work);
    static void onShell(void *ctx, const char *s, int n);

    QString dataDir_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    int runs_ = 0; // starts (the GUI thread's)
    std::atomic<bool> framePending_{false};
    std::atomic<bool> paused_{false};
    mutable QMutex mutex_;
    QImage frame_;
    QByteArray dataUtf8_, appUtf8_, panelUtf8_, speedUtf8_;
    QString speed_;
};
