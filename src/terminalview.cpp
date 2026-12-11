// terminalview.cpp — see terminalview.h.
#include "terminalview.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QFontDatabase>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>

#include "theme.h"

extern "C" {
#include "os/vt.h"
}

namespace
{
const int kMaxCols = 300, kMaxRows = 120, kScrollback = 3000;

QColor ansi(int c, bool bright)
{
    static const QColor dark[8] = {QColor(0, 0, 0),      QColor(205, 49, 49),  QColor(13, 188, 121),
                                   QColor(229, 229, 16), QColor(36, 114, 200), QColor(188, 63, 188),
                                   QColor(17, 168, 205), QColor(229, 229, 229)};
    static const QColor light[8] = {QColor(102, 102, 102), QColor(241, 76, 76),  QColor(35, 209, 139),
                                    QColor(245, 245, 67),  QColor(59, 142, 234), QColor(214, 112, 214),
                                    QColor(41, 184, 219),  QColor(255, 255, 255)};
    return bright ? light[c & 7] : dark[c & 7];
}

// A cell's character as text (line drawing and blocks as Unicode box characters).
QString cellText(uint16_t ch)
{
    if (ch >= VT_CH_LINE && ch < VT_CH_LINE + 16) {
        int arms = ch - VT_CH_LINE;
        bool u = arms & VT_LINE_U, d = arms & VT_LINE_D, l = arms & VT_LINE_L, r = arms & VT_LINE_R;
        if ((u || d) && !l && !r) return QString(QChar(0x2502));
        if ((l || r) && !u && !d) return QString(QChar(0x2500));
        if (d && r && !u && !l) return QString(QChar(0x250C));
        if (d && l && !u && !r) return QString(QChar(0x2510));
        if (u && r && !d && !l) return QString(QChar(0x2514));
        if (u && l && !d && !r) return QString(QChar(0x2518));
        if (u && d && r && !l) return QString(QChar(0x251C));
        if (u && d && l && !r) return QString(QChar(0x2524));
        if (l && r && d && !u) return QString(QChar(0x252C));
        if (l && r && u && !d) return QString(QChar(0x2534));
        return QString(QChar(0x253C));
    }
    switch (ch) {
    case VT_CH_FULL: return QString(QChar(0x2588));
    case VT_CH_UPPER: return QString(QChar(0x2580));
    case VT_CH_LOWER: return QString(QChar(0x2584));
    case VT_CH_SHADE: return QString(QChar(0x2592));
    }
    if (ch < 0x20 || (ch >= 0x7F && ch < 0xA0)) {
        return QStringLiteral(" ");
    }
    return QString(QChar(ch));
}
} // namespace

TerminalView::TerminalView(QWidget *parent) : QWidget(parent)
{
    size_t n = vt_mem_size(kMaxCols, kMaxRows, kScrollback);
    mem_.reset(new unsigned char[n]);
    vt_ = new vt_t;
    vt_init(vt_, mem_.get(), kMaxCols, kMaxRows, kScrollback, 80, 24);
    vt_->reply = [](void *ctx, const char *s, int len) {
        emit static_cast<TerminalView *>(ctx)->input(QByteArray(s, len));
    };
    vt_->reply_ctx = this;
    font_ = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    font_.setStyleHint(QFont::TypeWriter);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setCursor(Qt::IBeamCursor);
    setMinimumSize(200, 60);
    layoutGrid();
    connect(Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
}

TerminalView::~TerminalView()
{
    delete vt_;
}

int TerminalView::cols() const
{
    return vt_->cols;
}

int TerminalView::rows() const
{
    return vt_->rows;
}

void TerminalView::layoutGrid()
{
    QFontMetrics fm(font_);
    cw_ = qMax(1, fm.horizontalAdvance(QLatin1Char('M')));
    ch_ = qMax(1, fm.height());
    ascent_ = fm.ascent();
    int c = qBound(10, (width() - 4) / cw_, kMaxCols);
    int r = qBound(2, (height() - 4) / ch_, kMaxRows);
    if (c != vt_->cols || r != vt_->rows) {
        vt_resize(vt_, c, r);
        emit resized(c, r);
    }
}

void TerminalView::feed(const QByteArray &bytes)
{
    vt_write(vt_, bytes.constData(), int(bytes.size()));
    back_ = 0;
    update();
}

void TerminalView::note(const QString &text)
{
    feed("\033[2m" + text.toUtf8().replace("\n", "\r\n") + "\033[0m\r\n");
}

void TerminalView::reset()
{
    vt_reset(vt_);
    update();
}

QString TerminalView::screenText() const
{
    QStringList lines;
    for (int y = 0; y < vt_->rows; y++) {
        const vt_cell_t *row = vt_line(vt_, y, 0);
        QString l;
        for (int x = 0; x < vt_->cols; x++) {
            l += cellText(row[x].ch);
        }
        while (l.endsWith(' ')) {
            l.chop(1);
        }
        lines << l;
    }
    while (!lines.isEmpty() && lines.last().isEmpty()) {
        lines.removeLast();
    }
    return lines.join('\n');
}

void TerminalView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const bool dark = Theme::isDark();
    const QColor bg = dark ? QColor(0x16, 0x18, 0x1d) : QColor(0xfb, 0xfb, 0xf8);
    const QColor fg = dark ? QColor(0xd8, 0xdb, 0xe0) : QColor(0x20, 0x22, 0x26);
    p.fillRect(rect(), bg);
    p.setFont(font_);
    QFont bold = font_;
    bold.setBold(true);
    QPoint a = selFrom_, b = selTo_;
    if (b.y() < a.y() || (b.y() == a.y() && b.x() < a.x())) {
        std::swap(a, b);
    }
    auto selected = [&](int x, int y) {
        if (a.x() < 0 || a == b) {
            return false;
        }
        QPoint c(x, y);
        bool afterA = y > a.y() || (y == a.y() && x >= a.x());
        bool beforeB = y < b.y() || (y == b.y() && x < b.x());
        return afterA && beforeB && c.x() >= 0;
    };
    for (int y = 0; y < vt_->rows; y++) {
        const vt_cell_t *row = vt_line(vt_, y, back_);
        for (int x = 0; x < vt_->cols; x++) {
            const vt_cell_t &c = row[x];
            int f = VT_FG(c.color), k = VT_BG(c.color);
            QColor cf = f == VT_C_DEFAULT ? fg : ansi(f, (c.attr & VT_A_BOLD) != 0);
            QColor cb = k == VT_C_DEFAULT ? bg : ansi(k, false);
            if (c.attr & VT_A_REVERSE) {
                std::swap(cf, cb);
            }
            if (selected(x, y)) {
                cb = palette().highlight().color();
                cf = palette().highlightedText().color();
            }
            if (c.attr & VT_A_DIM) {
                cf.setAlphaF(0.55);
            }
            QRect cell(2 + x * cw_, 2 + y * ch_, cw_, ch_);
            if (cb != bg) {
                p.fillRect(cell, cb);
            }
            if (c.ch > 0x20) {
                p.setFont((c.attr & VT_A_BOLD) ? bold : font_);
                p.setPen(cf);
                p.drawText(cell.x(), cell.y() + ascent_, cellText(c.ch));
            }
            if (c.attr & VT_A_UNDER) {
                p.setPen(cf);
                p.drawLine(cell.left(), cell.bottom() - 1, cell.right(), cell.bottom() - 1);
            }
        }
    }
    if (back_ == 0 && vt_->cursor_on) {
        QRect cur(2 + vt_->x * cw_, 2 + vt_->y * ch_, cw_, ch_);
        if (hasFocus()) {
            QColor cc = fg;
            cc.setAlphaF(0.6);
            p.fillRect(cur, cc);
        } else {
            p.setPen(fg);
            p.drawRect(cur.adjusted(0, 0, -1, -1));
        }
    }
}

void TerminalView::resizeEvent(QResizeEvent *)
{
    layoutGrid();
}

void TerminalView::sendKey(int vtKey)
{
    char out[8];
    int n = vt_key(vt_, vtKey, out);
    if (n > 0) {
        emit input(QByteArray(out, n));
    }
}

void TerminalView::keyPressEvent(QKeyEvent *e)
{
    const auto mods = e->modifiers();
    if (mods == (Qt::ControlModifier | Qt::ShiftModifier)) {
        if (e->key() == Qt::Key_C) {
            copy();
            return;
        }
        if (e->key() == Qt::Key_V) {
            paste();
            return;
        }
    }
    if (mods & Qt::ShiftModifier && (e->key() == Qt::Key_PageUp || e->key() == Qt::Key_PageDown)) {
        int page = qMax(1, vt_->rows - 1);
        back_ = qBound(0, back_ + (e->key() == Qt::Key_PageUp ? page : -page), vt_->sb_count);
        update();
        return;
    }
    switch (e->key()) {
    case Qt::Key_Up: sendKey(VT_KEY_UP); return;
    case Qt::Key_Down: sendKey(VT_KEY_DOWN); return;
    case Qt::Key_Left: sendKey(VT_KEY_LEFT); return;
    case Qt::Key_Right: sendKey(VT_KEY_RIGHT); return;
    case Qt::Key_Home: sendKey(VT_KEY_HOME); return;
    case Qt::Key_End: sendKey(VT_KEY_END); return;
    case Qt::Key_PageUp: sendKey(VT_KEY_PGUP); return;
    case Qt::Key_PageDown: sendKey(VT_KEY_PGDN); return;
    case Qt::Key_Insert: sendKey(VT_KEY_INSERT); return;
    case Qt::Key_Delete: sendKey(VT_KEY_DELETE); return;
    case Qt::Key_Return:
    case Qt::Key_Enter: emit input("\r"); return;
    case Qt::Key_Backspace: emit input("\x7f"); return;
    case Qt::Key_Tab: emit input("\t"); return;
    case Qt::Key_Backtab: emit input("\033[Z"); return;
    case Qt::Key_Escape: emit input("\033"); return;
    }
    if ((mods & Qt::ControlModifier) && e->key() >= Qt::Key_A && e->key() <= Qt::Key_Z) {
        emit input(QByteArray(1, char(e->key() - Qt::Key_A + 1)));
        return;
    }
    QString t = e->text();
    if (!t.isEmpty() && t[0].isPrint()) {
        QByteArray bytes = t.toUtf8();
        if (mods & Qt::AltModifier) {
            bytes.prepend('\033');
        }
        emit input(bytes);
        back_ = 0;
        return;
    }
    QWidget::keyPressEvent(e);
}

void TerminalView::wheelEvent(QWheelEvent *e)
{
    int lines = e->angleDelta().y() / 40;
    back_ = qBound(0, back_ + lines, vt_->sb_count);
    update();
}

QPoint TerminalView::cellAt(QPoint pos) const
{
    return QPoint(qBound(0, (pos.x() - 2 + cw_ / 2) / cw_, vt_->cols), qBound(0, (pos.y() - 2) / ch_, vt_->rows - 1));
}

void TerminalView::mousePressEvent(QMouseEvent *e)
{
    setFocus();
    if (e->button() == Qt::LeftButton) {
        selFrom_ = selTo_ = cellAt(e->pos());
        selecting_ = true;
        update();
    } else if (e->button() == Qt::MiddleButton) {
        QString t = QApplication::clipboard()->text(QClipboard::Selection);
        if (!t.isEmpty()) {
            emit input(t.toUtf8());
        }
    }
}

void TerminalView::mouseMoveEvent(QMouseEvent *e)
{
    if (selecting_) {
        selTo_ = cellAt(e->pos());
        update();
    }
}

void TerminalView::mouseReleaseEvent(QMouseEvent *)
{
    selecting_ = false;
    QString t = selectedText();
    if (!t.isEmpty() && QApplication::clipboard()->supportsSelection()) {
        QApplication::clipboard()->setText(t, QClipboard::Selection);
    }
}

QString TerminalView::selectedText() const
{
    QPoint a = selFrom_, b = selTo_;
    if (a.x() < 0 || a == b) {
        return QString();
    }
    if (b.y() < a.y() || (b.y() == a.y() && b.x() < a.x())) {
        std::swap(a, b);
    }
    QStringList out;
    for (int y = a.y(); y <= b.y(); y++) {
        const vt_cell_t *row = vt_line(vt_, y, back_);
        int x0 = y == a.y() ? a.x() : 0, x1 = y == b.y() ? b.x() : vt_->cols;
        QString l;
        for (int x = x0; x < x1; x++) {
            l += cellText(row[x].ch);
        }
        while (l.endsWith(' ')) {
            l.chop(1);
        }
        out << l;
    }
    return out.join('\n');
}

void TerminalView::copy()
{
    QString t = selectedText();
    if (!t.isEmpty()) {
        QApplication::clipboard()->setText(t);
    }
}

void TerminalView::paste()
{
    QString t = QApplication::clipboard()->text();
    if (!t.isEmpty()) {
        t.replace("\r\n", "\r").replace('\n', '\r');
        emit input(t.toUtf8());
    }
}

void TerminalView::contextMenuEvent(QContextMenuEvent *e)
{
    QMenu m(this);
    QAction *c = m.addAction(tr("Copy"), QKeySequence("Ctrl+Shift+C"), this, &TerminalView::copy);
    c->setEnabled(!selectedText().isEmpty());
    m.addAction(tr("Paste"), QKeySequence("Ctrl+Shift+V"), this, &TerminalView::paste);
    m.addSeparator();
    m.addAction(tr("Clear Scrollback"), this, [this]() {
        vt_clear_scrollback(vt_);
        back_ = 0;
        update();
    });
    m.exec(e->globalPos());
}
