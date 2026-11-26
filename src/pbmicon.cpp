// pbmicon.cpp — 1-bit launcher icons.
#include "pbmicon.h"

#include <QObject>

PbmIcon::PbmIcon(int w, int h)
    : w_(qBound(1, w, kMaxImage)), h_(qBound(1, h, kMaxImage)), bits_(w_ * h_, false)
{
}

bool PbmIcon::ink(int x, int y) const
{
    return x >= 0 && y >= 0 && x < w_ && y < h_ && bits_[y * w_ + x];
}

void PbmIcon::set(int x, int y, bool ink)
{
    if (x >= 0 && y >= 0 && x < w_ && y < h_) {
        bits_[y * w_ + x] = ink;
    }
}

void PbmIcon::clear()
{
    bits_.fill(false);
}

void PbmIcon::invert()
{
    for (auto &b : bits_) {
        b = !b;
    }
}

void PbmIcon::shift(int dx, int dy)
{
    PbmIcon o(w_, h_);
    for (int y = 0; y < h_; y++) {
        for (int x = 0; x < w_; x++) {
            o.set(x + dx, y + dy, ink(x, y));
        }
    }
    bits_ = o.bits_;
}

void PbmIcon::resize(int w, int h)
{
    PbmIcon o(w, h);
    int dx = (o.w_ - w_) / 2, dy = (o.h_ - h_) / 2;
    for (int y = 0; y < h_; y++) {
        for (int x = 0; x < w_; x++) {
            o.set(x + dx, y + dy, ink(x, y));
        }
    }
    *this = o;
}

void PbmIcon::flood(int x, int y, bool to)
{
    if (x < 0 || y < 0 || x >= w_ || y >= h_ || ink(x, y) == to) {
        return;
    }
    bool from = ink(x, y);
    QVector<QPoint> stack{{x, y}};
    while (!stack.isEmpty()) {
        QPoint p = stack.takeLast();
        if (p.x() < 0 || p.y() < 0 || p.x() >= w_ || p.y() >= h_ || ink(p.x(), p.y()) != from) {
            continue;
        }
        set(p.x(), p.y(), to);
        stack << QPoint(p.x() + 1, p.y()) << QPoint(p.x() - 1, p.y()) << QPoint(p.x(), p.y() + 1)
              << QPoint(p.x(), p.y() - 1);
    }
}

namespace
{
// The next header number, skipping white space and # comments; -1 on error.
int pbmNum(const QByteArray &b, int *pos)
{
    for (;;) {
        while (*pos < b.size() && QByteArray(" \t\r\n").contains(b[*pos])) {
            (*pos)++;
        }
        if (*pos < b.size() && b[*pos] == '#') {
            while (*pos < b.size() && b[*pos] != '\n') {
                (*pos)++;
            }
            continue;
        }
        break;
    }
    int v = 0, digits = 0;
    while (*pos < b.size() && b[*pos] >= '0' && b[*pos] <= '9' && digits < 6) {
        v = v * 10 + (b[*pos] - '0');
        (*pos)++;
        digits++;
    }
    return digits ? v : -1;
}
} // namespace

bool PbmIcon::parse(const QByteArray &data, PbmIcon *out, QString *error)
{
    auto fail = [error](const QString &m) {
        if (error) {
            *error = m;
        }
        return false;
    };
    if (data.size() > kFileMax) {
        return fail(QObject::tr("icon.pbm is %1 bytes; the device reads only the first %2.")
                        .arg(data.size())
                        .arg(kFileMax));
    }
    if (data.size() < 3 || data[0] != 'P' || (data[1] != '1' && data[1] != '4')) {
        return fail(QObject::tr("icon.pbm isn't a 1-bit PBM (it must start with P1 or P4)."));
    }
    int pos = 2;
    int w = pbmNum(data, &pos), h = pbmNum(data, &pos);
    if (w < 1 || h < 1 || w > kMax || h > kMax) {
        return fail(QObject::tr("The icon must be 1 to 32 pixels each way."));
    }
    PbmIcon icon(w, h);
    if (data[1] == '4') {
        pos++;
        int stride = (w + 7) / 8;
        if (pos + stride * h > data.size()) {
            return fail(QObject::tr("icon.pbm is cut short."));
        }
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                icon.set(x, y, (uchar)data[pos + y * stride + x / 8] & (0x80 >> (x % 8)));
            }
        }
    } else {
        for (int i = 0; i < w * h; i++) {
            while (pos < data.size() && data[pos] != '0' && data[pos] != '1') {
                if (data[pos] == '#') {
                    while (pos < data.size() && data[pos] != '\n') {
                        pos++;
                    }
                } else {
                    pos++;
                }
            }
            if (pos >= data.size()) {
                return fail(QObject::tr("icon.pbm is cut short."));
            }
            icon.set(i % w, i / w, data[pos++] == '1');
        }
    }
    *out = icon;
    return true;
}

QByteArray PbmIcon::toPbm() const
{
    QByteArray b = "P1\n" + QByteArray::number(w_) + " " + QByteArray::number(h_) + "\n";
    for (int y = 0; y < h_; y++) {
        for (int x = 0; x < w_; x++) {
            b += ink(x, y) ? '1' : '0';
        }
        b += '\n';
    }
    return b;
}

QByteArray PbmIcon::toBits() const
{
    int stride = (w_ + 7) / 8;
    QByteArray b(stride * h_, '\0');
    for (int y = 0; y < h_; y++) {
        for (int x = 0; x < w_; x++) {
            if (ink(x, y)) {
                b[y * stride + x / 8] = char((uchar)b[y * stride + x / 8] | (0x80 >> (x % 8)));
            }
        }
    }
    return b;
}

PbmIcon PbmIcon::fromBits(const QByteArray &bits, int w, int h)
{
    PbmIcon icon(w, h);
    int stride = (icon.w_ + 7) / 8;
    for (int y = 0; y < icon.h_; y++) {
        for (int x = 0; x < icon.w_; x++) {
            int at = y * stride + x / 8;
            icon.set(x, y, at < bits.size() && ((uchar)bits[at] & (0x80 >> (x % 8))));
        }
    }
    return icon;
}

QImage PbmIcon::toImage(bool selected) const
{
    int side = qMax(kMax, qMax(w_, h_));
    QImage img(side, side, QImage::Format_RGB32);
    QRgb paper = selected ? qRgb(0, 0, 0) : qRgb(255, 255, 255);
    QRgb inkc = selected ? qRgb(255, 255, 255) : qRgb(0, 0, 0);
    img.fill(paper);
    int ox = (side - w_) / 2, oy = (side - h_) / 2;
    for (int y = 0; y < h_; y++) {
        for (int x = 0; x < w_; x++) {
            if (ink(x, y)) {
                img.setPixel(ox + x, oy + y, inkc);
            }
        }
    }
    return img;
}
