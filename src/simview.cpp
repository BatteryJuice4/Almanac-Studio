// simview.cpp — the device's screen in Studio.
#include "simview.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include "simdevice.h"
#include "simlib.h"

SimView::SimView(SimDevice *device, QWidget *parent) : QWidget(parent), device_(device)
{
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(240, 240);
    connect(device_, &SimDevice::frameReady, this, [this]() {
        QImage f = device_->frame();
        if (!f.isNull() && f.size() != panel_) {
            panel_ = f.size();
            updateGeometry();
        }
        update();
    });
}

QSize SimView::sizeHint() const
{
    return panel_ * 2 + QSize(16, 16);
}

void SimView::setPanelSize(QSize size)
{
    panel_ = size;
    updateGeometry();
    update();
}

// Whole-number zoom so the 1-bit pixels stay sharp; centred.
QRect SimView::panelRect() const
{
    int zx = (width() - 8) / panel_.width(), zy = (height() - 8) / panel_.height();
    int z = qMax(1, qMin(zx, zy));
    QSize s = panel_ * z;
    return QRect((width() - s.width()) / 2, (height() - s.height()) / 2, s.width(), s.height());
}

void SimView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), palette().window());
    QRect r = panelRect();
    QImage f = device_->frame();
    p.fillRect(r.adjusted(-3, -3, 3, 3), hasFocus() ? palette().highlight() : palette().mid());
    if (f.isNull() || !device_->isRunning()) {
        p.fillRect(r, QColor(0xd8, 0xd8, 0xd0));
        p.setPen(QColor(0x50, 0x50, 0x48)); // on the blank panel's grey, in either theme
        p.drawText(r, Qt::AlignCenter | Qt::TextWordWrap,
                   device_->isRunning() ? tr("Starting…") : tr("Not running.\nPress Run (F5)."));
        return;
    }
    p.drawImage(r, f);
}

bool SimView::toPanel(QPoint pt, int *x, int *y) const
{
    QRect r = panelRect();
    double z = (double)r.width() / panel_.width();
    *x = qBound(0, (int)((pt.x() - r.x()) / z), panel_.width() - 1);
    *y = qBound(0, (int)((pt.y() - r.y()) / z), panel_.height() - 1);
    return r.contains(pt);
}

void SimView::mousePressEvent(QMouseEvent *e)
{
    int x, y;
    if (e->button() != Qt::LeftButton || !toPanel(e->position().toPoint(), &x, &y)) {
        return;
    }
    setFocus();
    down_ = true;
    last_ = {x, y};
    device_->pen(SimDevice::PenDown, x, y);
}

void SimView::mouseMoveEvent(QMouseEvent *e)
{
    int x, y;
    if (!down_) {
        return;
    }
    toPanel(e->position().toPoint(), &x, &y);
    if (QPoint(x, y) != last_) {
        last_ = {x, y};
        device_->pen(SimDevice::PenMove, x, y);
    }
}

void SimView::mouseReleaseEvent(QMouseEvent *e)
{
    int x, y;
    if (e->button() != Qt::LeftButton || !down_) {
        return;
    }
    down_ = false;
    toPanel(e->position().toPoint(), &x, &y);
    device_->pen(SimDevice::PenUp, x, y);
}

int SimView::keyFor(int k) const
{
    switch (k) {
    case Qt::Key_P:
        return SIMLIB_KEY_POWER;
    case Qt::Key_1:
        return SIMLIB_KEY_APP1;
    case Qt::Key_2:
        return SIMLIB_KEY_APP2;
    case Qt::Key_3:
        return SIMLIB_KEY_APP3;
    case Qt::Key_4:
        return SIMLIB_KEY_APP4;
    case Qt::Key_Up:
        return SIMLIB_KEY_UP;
    case Qt::Key_Down:
        return SIMLIB_KEY_DOWN;
    case Qt::Key_Left:
        return SIMLIB_KEY_LEFT;
    case Qt::Key_Right:
        return SIMLIB_KEY_RIGHT;
    case Qt::Key_H:
        return SIMLIB_KEY_HOME;
    case Qt::Key_Tab:
        return SIMLIB_KEY_MENU;
    case Qt::Key_C:
        return SIMLIB_KEY_CALC;
    case Qt::Key_F:
        return SIMLIB_KEY_FIND;
    default:
        return -1;
    }
}

void SimView::keyPressEvent(QKeyEvent *e)
{
    int k = keyFor(e->key());
    if (k < 0 || e->isAutoRepeat()) {
        QWidget::keyPressEvent(e);
        return;
    }
    device_->key(k, true);
}

void SimView::keyReleaseEvent(QKeyEvent *e)
{
    int k = keyFor(e->key());
    if (k < 0 || e->isAutoRepeat()) {
        QWidget::keyReleaseEvent(e);
        return;
    }
    device_->key(k, false);
}
