// ptyshell.h — a shell on this computer in a pseudo-terminal (forkpty), for the Terminal
// dock: the user's $SHELL (else /bin/sh) started in a folder, TERM=xterm. Linux and macOS;
// on Windows start() says it is not there yet.
#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

class QSocketNotifier;

class PtyShell : public QObject
{
    Q_OBJECT
  public:
    explicit PtyShell(QObject *parent = nullptr);
    ~PtyShell() override;

    // Starts the shell in dir at cols x rows; false (and *error) if it cannot.
    bool start(const QString &dir, int cols, int rows, QString *error = nullptr);
    bool isRunning() const
    {
        return pid_ > 0;
    }
    void write(const QByteArray &bytes);
    void resize(int cols, int rows);
    void stop(); // ends the shell (SIGHUP, then SIGKILL)
    static bool available(); // false on Windows

  signals:
    void output(const QByteArray &bytes);
    void finished(int status);

  private:
    void readMore();
    void reap();

    int fd_ = -1;
    long long pid_ = -1;
    QSocketNotifier *notifier_ = nullptr;
};
