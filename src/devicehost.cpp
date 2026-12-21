// devicehost.cpp — almanac-device: the simulated device in a process of its own, for
// Studio (devicelink.h). Studio starts it, through gdb when it has one, with the name of
// a local socket:
//
//   almanac-device SOCKET
//
// The device runs on the main thread, which the debugger relies on (gdb's thread 1);
// another thread reads and writes the socket. It ends when the device is turned off or
// Studio goes away.
#include <QCoreApplication>
#include <QLocalSocket>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <cstdio>
#include <cstdlib>

#include "devicelink.h"
#include "simlib.h"

namespace
{
class Link : public QObject
{
  public:
    explicit Link(const QString &server) : server_(server) {}

    // on the socket's thread
    void open()
    {
        sock_ = new QLocalSocket(this);
        connect(sock_, &QLocalSocket::readyRead, this, &Link::read);
        connect(sock_, &QLocalSocket::disconnected, this, [this]() { gone(); });
        connect(sock_, &QLocalSocket::errorOccurred, this, [this]() { gone(); });
        sock_->connectToServer(server_);
    }

    // from the device's thread
    void send(const QByteArray &m)
    {
        waiting_ += m.size();
        QMetaObject::invokeMethod(
            this,
            [this, m]() {
                waiting_ -= m.size();
                if (sock_ && sock_->state() == QLocalSocket::ConnectedState) {
                    sock_->write(m);
                }
            },
            Qt::QueuedConnection);
    }
    void finish(int result)
    {
        QMetaObject::invokeMethod(
            this,
            [this, result]() {
                if (sock_->state() == QLocalSocket::ConnectedState) {
                    sock_->write(DeviceLink::pack(DeviceLink::Ended, qint32(result)));
                    while (sock_->bytesToWrite() > 0 && sock_->waitForBytesWritten(2000)) {
                    }
                }
            },
            Qt::BlockingQueuedConnection);
    }

    std::atomic<qint64> waiting_{0}; // bytes on their way to the socket's thread
    std::atomic<bool> started_{false}, gone_{false};
    QByteArray data_, app_, panel_, device_, builtin_, without_, commands_;
    bool color_ = false, slow_ = false;

  private:
    void gone()
    {
        if (gone_.exchange(true)) {
            return;
        }
        simlib_quit();
        QTimer::singleShot(4000, this, []() { std::_Exit(1); }); // an app that won't stop
    }
    void read()
    {
        in_.add(sock_->readAll());
        QByteArray m;
        while (in_.next(&m)) {
            QDataStream s(m);
            s.setVersion(DeviceLink::kVersion);
            quint8 type = 0;
            s >> type;
            switch (type) {
            case DeviceLink::Start:
                s >> data_ >> app_ >> panel_ >> color_ >> device_ >> slow_ >> builtin_ >> without_ >> commands_;
                started_ = true;
                break;
            case DeviceLink::Pen: {
                qint32 what = 0, x = 0, y = 0;
                s >> what >> x >> y;
                simlib_pen(simlib_pen_t(what), x, y);
                break;
            }
            case DeviceLink::Key: {
                qint32 key = 0;
                bool down = false;
                s >> key >> down;
                simlib_key(simlib_key_t(key), down);
                break;
            }
            case DeviceLink::Command: {
                QByteArray t;
                s >> t;
                simlib_command(t.constData());
                break;
            }
            case DeviceLink::Color: {
                bool on = false;
                s >> on;
                simlib_set_color(on);
                break;
            }
            case DeviceLink::Shell: {
                QByteArray b;
                qint32 cols = 0;
                s >> b >> cols;
                simlib_shell(b.isEmpty() ? nullptr : b.constData(), cols);
                break;
            }
            case DeviceLink::Quit:
                simlib_quit();
                break;
            default:
                break;
            }
        }
    }

    QString server_;
    QLocalSocket *sock_ = nullptr;
    DeviceLink::Reader in_;
};

void onFrame(void *ctx, const uint32_t *rgb, int w, int h)
{
    auto *l = static_cast<Link *>(ctx);
    const QByteArray px = qCompress(reinterpret_cast<const uchar *>(rgb), qsizetype(w) * h * 4, 1);
    l->send(DeviceLink::pack(DeviceLink::Frame, qint32(w), qint32(h), px));
}

void onLog(void *ctx, int level, const char *tag, const char *msg)
{
    static_cast<Link *>(ctx)->send(
        DeviceLink::pack(DeviceLink::Log, qint32(level), QByteArray(tag), QByteArray(msg)));
}

void onShell(void *ctx, const char *s, int n)
{
    static_cast<Link *>(ctx)->send(DeviceLink::pack(DeviceLink::ShellOut, QByteArray(s, n)));
}

void onWork(void *ctx, const simlib_work_t *w)
{
    char speed[200];
    simlib_speed_text(speed, sizeof(speed));
    static_cast<Link *>(ctx)->send(DeviceLink::pack(
        DeviceLink::Work, QByteArray(w->app), qint32(w->why), w->cpu_ms, w->lcd_ms, w->storage_ms,
        qint32(w->draws), quint32(w->lua.used), quint32(w->lua.peak), quint32(w->lua.size),
        quint32(w->heap.used), quint32(w->heap.peak), quint32(w->heap.size), QByteArray(speed), bool(w->keeps_awake),
        bool(w->wifi), bool(w->bluetooth), bool(w->background), qint32(w->light), quint32(w->net_requests),
        qint32(w->fps_asked), qint32(w->fps)));
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc != 2) {
        std::fprintf(stderr, "almanac-device is started by Almanac Studio.\n");
        return 2;
    }
    QThread io;
    Link link(QString::fromLocal8Bit(argv[1]));
    link.moveToThread(&io);
    io.start();
    QMetaObject::invokeMethod(&link, [&link]() { link.open(); }, Qt::QueuedConnection);
    for (int i = 0; i < 1000 && !link.started_ && !link.gone_; i++) {
        QThread::msleep(10);
    }
    if (!link.started_) {
        std::_Exit(2);
    }
    simlib_options_t opt = {};
    opt.data_dir = link.data_.constData();
    opt.app = link.app_.constData();
    opt.panel = link.panel_.constData();
    opt.color = link.color_;
    opt.device = link.device_.isEmpty() ? nullptr : link.device_.constData();
    opt.device_speed = link.slow_;
    opt.builtin = link.builtin_.isEmpty() ? nullptr : link.builtin_.constData();
    opt.without = link.without_.isEmpty() ? nullptr : link.without_.constData();
    opt.commands = link.commands_.isEmpty() ? nullptr : link.commands_.constData();
    simlib_host_t host = {};
    host.ctx = &link;
    host.frame = onFrame;
    host.log = onLog;
    host.shell_out = onShell;
    host.work = onWork;
    const int result = simlib_run(&opt, &host);
    link.finish(result);
    std::fflush(nullptr);
    std::_Exit(0); // a native app's own exit handlers are not run, as on the device
}
