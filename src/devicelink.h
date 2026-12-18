// devicelink.h — messages between Studio and almanac-device (devicehost.cpp), the
// simulated device in a process of its own, over a local socket: a length, a type and
// QDataStream fields. Native (C and Rust) apps run there, so that a debugger can stop
// them and a crash doesn't take Studio along.
#pragma once

#include <QByteArray>
#include <QDataStream>
#include <QIODevice>

namespace DeviceLink
{
enum Type : quint8 {
    // Studio -> device
    Start = 1, // data dir, app, panel, color, device ("" = none), slow, builtin, without, commands
    Pen,       // what, x, y
    Key,       // key, down
    Command,   // text
    Color,     // on
    Shell,     // bytes, cols
    Quit,
    // device -> Studio
    // width, height, pixels (0xRRGGBB, this computer's byte order) through qCompress(): a
    // socket on macOS takes 8 KB at a time, so whole ones took 0.2 s each
    Frame = 64,
    Log,        // level, tag, text
    ShellOut,   // bytes
    Work,       // a DeviceWork's fields, then simlib_speed_text()
    Ended,      // simlib_run() returned: its result
};

constexpr QDataStream::Version kVersion = QDataStream::Qt_6_0;

template <typename... A> QByteArray pack(Type type, const A &...fields)
{
    QByteArray body;
    QDataStream s(&body, QIODevice::WriteOnly);
    s.setVersion(kVersion);
    s << quint8(type);
    (void)(s << ... << fields);
    QByteArray out;
    QDataStream h(&out, QIODevice::WriteOnly);
    h << quint32(body.size());
    return out + body;
}

// Takes whole messages out of what has arrived: false when the next isn't complete.
class Reader
{
  public:
    void add(const QByteArray &bytes)
    {
        buf_ += bytes;
    }
    bool next(QByteArray *body)
    {
        if (buf_.size() - at_ < 4) {
            return tidy();
        }
        QDataStream h(buf_.mid(at_, 4));
        quint32 n = 0;
        h >> n;
        if (buf_.size() - at_ - 4 < qsizetype(n)) {
            return tidy();
        }
        *body = buf_.mid(at_ + 4, n);
        at_ += 4 + qsizetype(n);
        return true;
    }

  private:
    bool tidy()
    {
        buf_.remove(0, at_);
        at_ = 0;
        return false;
    }
    QByteArray buf_;
    qsizetype at_ = 0;
};
} // namespace DeviceLink
