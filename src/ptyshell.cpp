// ptyshell.cpp — see ptyshell.h.
#include "ptyshell.h"

#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QSocketNotifier>

#if defined(Q_OS_UNIX)
#include <cerrno>
#include <cstring>
#include <vector>
#include <csignal>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#if defined(Q_OS_MACOS)
#include <util.h>
#else
#include <pty.h>
#endif
#endif

PtyShell::PtyShell(QObject *parent) : QObject(parent) {}

PtyShell::~PtyShell()
{
    stop();
}

bool PtyShell::available()
{
#if defined(Q_OS_UNIX)
    return true;
#else
    return false;
#endif
}

bool PtyShell::start(const QString &dir, int cols, int rows, QString *error)
{
#if defined(Q_OS_UNIX)
    stop();
    QByteArray shell = qgetenv("SHELL");
    if (shell.isEmpty() || !QFileInfo(QString::fromLocal8Bit(shell)).isExecutable()) {
        shell = "/bin/sh";
    }
    QByteArray where = QFileInfo(dir).isDir() ? QFile::encodeName(dir) : QFile::encodeName(QDir::homePath());
    // the child's environment, made here: after fork only async-signal-safe calls
    QList<QByteArray> env;
    const QStringList vars = QProcessEnvironment::systemEnvironment().toStringList();
    for (const QString &v : vars) {
        if (!v.startsWith("TERM=") && !v.startsWith("COLORTERM=") && !v.startsWith("TERM_PROGRAM")) {
            env << v.toLocal8Bit();
        }
    }
    env << "TERM=xterm" << "ALMANAC_STUDIO=1";
    std::vector<char *> envp;
    for (QByteArray &e : env) {
        envp.push_back(e.data());
    }
    envp.push_back(nullptr);
    const char *name = strrchr(shell.constData(), '/');
    QByteArray argv0 = name ? QByteArray(name + 1) : shell;
    char *const argv[] = {argv0.data(), const_cast<char *>("-i"), nullptr};
    struct winsize ws = {};
    ws.ws_col = (unsigned short)cols;
    ws.ws_row = (unsigned short)rows;
    int fd = -1;
    pid_t pid = forkpty(&fd, nullptr, nullptr, &ws);
    if (pid < 0) {
        if (error) {
            *error = tr("Cannot open a terminal: %1").arg(QString::fromLocal8Bit(strerror(errno)));
        }
        return false;
    }
    if (pid == 0) { // the child: only async-signal-safe calls from here
        if (chdir(where.constData()) != 0) {
            (void)chdir("/");
        }
        execve(shell.constData(), argv, envp.data());
        _exit(127);
    }
    fd_ = fd;
    pid_ = pid;
    fcntl(fd_, F_SETFL, fcntl(fd_, F_GETFL) | O_NONBLOCK);
    fcntl(fd_, F_SETFD, FD_CLOEXEC);
    notifier_ = new QSocketNotifier(fd_, QSocketNotifier::Read, this);
    connect(notifier_, &QSocketNotifier::activated, this, &PtyShell::readMore);
    return true;
#else
    Q_UNUSED(dir);
    Q_UNUSED(cols);
    Q_UNUSED(rows);
    if (error) {
        *error = tr("The terminal is not there yet on Windows.");
    }
    return false;
#endif
}

void PtyShell::readMore()
{
#if defined(Q_OS_UNIX)
    char buf[16384];
    for (;;) {
        ssize_t n = ::read(fd_, buf, sizeof(buf));
        if (n > 0) {
            emit output(QByteArray(buf, int(n)));
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) {
            return;
        }
        reap(); // EOF or EIO: the shell has gone
        return;
    }
#endif
}

void PtyShell::reap()
{
#if defined(Q_OS_UNIX)
    if (notifier_) {
        notifier_->setEnabled(false);
        notifier_->deleteLater();
        notifier_ = nullptr;
    }
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
    int status = 0;
    if (pid_ > 0) {
        waitpid(pid_t(pid_), &status, 0);
        pid_ = -1;
        emit finished(WIFEXITED(status) ? WEXITSTATUS(status) : -1);
    }
#endif
}

void PtyShell::write(const QByteArray &bytes)
{
#if defined(Q_OS_UNIX)
    const char *p = bytes.constData();
    qsizetype left = bytes.size();
    while (fd_ >= 0 && left > 0) {
        ssize_t n = ::write(fd_, p, size_t(left));
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN) {
                continue;
            }
            return;
        }
        p += n;
        left -= n;
    }
#else
    Q_UNUSED(bytes);
#endif
}

void PtyShell::resize(int cols, int rows)
{
#if defined(Q_OS_UNIX)
    if (fd_ >= 0) {
        struct winsize ws = {};
        ws.ws_col = (unsigned short)cols;
        ws.ws_row = (unsigned short)rows;
        ioctl(fd_, TIOCSWINSZ, &ws);
    }
#else
    Q_UNUSED(cols);
    Q_UNUSED(rows);
#endif
}

void PtyShell::stop()
{
#if defined(Q_OS_UNIX)
    // closed first: on macOS a process can't end while its terminal holds output nobody read
    if (notifier_) {
        delete notifier_;
        notifier_ = nullptr;
    }
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
    if (pid_ > 0) {
        kill(pid_t(pid_), SIGHUP);
        for (int i = 0; i < 50; i++) { // up to half a second
            if (waitpid(pid_t(pid_), nullptr, WNOHANG) == pid_) {
                pid_ = -1;
                break;
            }
            usleep(10000);
        }
        if (pid_ > 0) {
            kill(pid_t(pid_), SIGKILL);
            waitpid(pid_t(pid_), nullptr, 0);
            pid_ = -1;
        }
    }
#endif
}
