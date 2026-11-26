// simdevice.h — the simulated Almanac (the OS repo's sim/simlib.h) on a worker thread:
// frames and log lines come out as signals, input goes in from the GUI thread.
//
// One device per process (the OS has global state): make one SimDevice.
#pragma once

#include <QImage>
#include <QMutex>
#include <QObject>
#include <QString>

#include <atomic>
#include <thread>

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

    QImage frame() const; // the panel as last drawn

  signals:
    void frameReady(); // a new frame (coalesced: read frame())
    void logLine(int level, const QString &tag, const QString &message);
    void runningChanged(bool running);

  private:
    static void onFrame(void *ctx, const uint32_t *rgb, int w, int h);
    static void onLog(void *ctx, int level, const char *tag, const char *msg);

    QString dataDir_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> framePending_{false};
    mutable QMutex mutex_;
    QImage frame_;
    QByteArray dataUtf8_, appUtf8_, panelUtf8_;
};
