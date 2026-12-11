// gdbsession.h — the debugger for C and Rust apps: gdb running almanac-device
// (devicehost.cpp), spoken to in its machine interface (MI). Gives Studio the same stops
// as the Lua debugger (simdevice.h's DebugStop): only the project's own files count, and
// stepping never ends in the SDK's or the language's library.
//
// gdb runs without the user's .gdbinit and never fetches debug symbols from the network.
#pragma once

#include <QMap>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QStringList>
#include <QVariantMap>

#include <functional>

#include "debugstop.h"

// One line of gdb's output, taken apart. (Lists of "name=value" keep only the values.)
struct GdbReply {
    int token = -1;
    char kind = 0; // '^' a command's result, '*' ran or stopped, '=' news, 0 anything else
    QString what;  // "done", "error", "stopped", ...
    QVariantMap data;
    static GdbReply parse(const QByteArray &line);
};

class GdbSession : public QObject
{
    Q_OBJECT
  public:
    explicit GdbSession(QObject *parent = nullptr);
    ~GdbSession() override;

    static QString program(); // gdb's path, or empty

    // Runs `program` with `args` in gdb. `dir` is the app's project: its files are named
    // "<id>/<path in the project>" as the device names a Lua app's.
    void start(const QString &program, const QStringList &args, const QString &dir,
               const QString &id, bool rust);
    void setBreakpoint(const QString &rel, int line, bool on);
    void clearBreakpoints();
    void debug(int simlibDebug); // SIMLIB_DEBUG_*
    void quitApp();              // lets a stopped app run on, with nothing to stop for
    bool isStopped() const
    {
        return stopped_;
    }
    bool hasCrashed() const
    {
        return crashed_;
    }
    QProcess *process()
    {
        return &gdb_;
    }

  signals:
    void paused(const DebugStop &stop);
    void ended(const QString &crash); // the program is gone; why, if it crashed
    void failed(const QString &why);  // gdb can't run it

  private:
    using Done = std::function<void(const GdbReply &)>;
    struct Frame {
        int level = 0, line = 0;
        QString function, rel; // rel: the project's file, or empty
    };
    void end(const QString &crash);
    void send(const QString &command, Done done = nullptr);
    void read();
    void onStopped(const QVariantMap &m);
    void withFrames(std::function<void(const QVector<Frame> &)> use);
    void look(const QString &reason); // the stop's frames, or on past code that isn't the app's
    void report(const QString &reason, const QVector<Frame> &frames);
    void readVars(int k);
    void addVars(int k, const QVariantList &vars, int from);
    void addStatics(int k, int from);
    void goOn(const char *command);
    void breakEverywhere();
    void dropTemps();
    QString relOf(const QString &fullname) const;
    QString nameOf(QString function) const;

    QProcess gdb_;
    QByteArray buf_;
    QMap<int, Done> waiting_;
    int token_ = 0;
    QString dir_, id_;
    bool rust_ = false, stopped_ = false, crashed_ = false, quitting_ = false, over_ = false;
    QMap<QString, int> breaks_; // "rel:line" -> gdb's number (0: not answered yet)
    QSet<QString> wanted_;
    int step_ = -1; // the step under way (SIMLIB_DEBUG_STEP_*), or -1
    int hops_ = 0;  // how often it went on by itself
    bool pausing_ = false;
    QSet<int> temps_;      // breakpoints a pause put on the app's functions
    bool statics_ = false; // read for this load of the app
    QMap<QString, QStringList> staticNames_;
    DebugStop stop_;
    QVector<Frame> frames_;
    int frameCount_ = 0; // how deep the last stop was
};
