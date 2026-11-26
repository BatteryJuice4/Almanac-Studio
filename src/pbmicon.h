// pbmicon.h — a launcher icon: 1-bit, up to 32 x 32, stored as icon.pbm (plain P1 or raw
// P4, 1 = ink), read the way the device reads it (os/firmware/os/pkg.c load_icon()).
#pragma once

#include <QByteArray>
#include <QImage>
#include <QString>
#include <QVector>

class PbmIcon
{
  public:
    static constexpr int kMax = 32;       // the device's largest icon
    static constexpr int kMaxImage = 160; // bitmaps for the image control (pda.image)
    static constexpr int kFileMax = 1200; // the device reads at most this many bytes

    PbmIcon(int w = 24, int h = 24);
    int width() const
    {
        return w_;
    }
    int height() const
    {
        return h_;
    }
    bool ink(int x, int y) const;
    void set(int x, int y, bool ink);
    void clear();
    void invert();
    void shift(int dx, int dy); // pixels moved off an edge are lost
    void resize(int w, int h);  // keeps the drawing centred
    void flood(int x, int y, bool ink);
    bool operator==(const PbmIcon &o) const
    {
        return w_ == o.w_ && h_ == o.h_ && bits_ == o.bits_;
    }
    bool operator!=(const PbmIcon &o) const
    {
        return !(*this == o);
    }

    // false and *error if the data isn't an icon the device would show.
    static bool parse(const QByteArray &data, PbmIcon *out, QString *error);
    // Plain P1, each row's digits without spaces (the smallest plain form: 32 x 32 is
    // about 1,070 bytes, under the device's 1,200).
    QByteArray toPbm() const;
    // The icon as the launcher draws it: centred in 32 x 32, ink black (or white on black
    // when selected).
    QImage toImage(bool selected = false) const;

    // pda.bitmap / pda.image bits: rows of (w + 7) / 8 bytes, most significant bit first.
    QByteArray toBits() const;
    static PbmIcon fromBits(const QByteArray &bits, int w, int h);

  private:
    int w_, h_;
    QVector<bool> bits_;
};
