// iconeditor.cpp — the icon editor.
#include "iconeditor.h"

#include <QButtonGroup>
#include <QDialogButtonBox>
#include <QFile>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QShortcut>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

IconCanvas::IconCanvas(QWidget *parent) : QWidget(parent)
{
    setMinimumSize(32 * 8 + 2, 32 * 8 + 2);
    setCursor(Qt::CrossCursor);
}

void IconCanvas::setIcon(const PbmIcon &icon)
{
    icon_ = icon;
    undo_.clear();
    redo_.clear();
    update();
    emit changed();
}

void IconCanvas::edit(const std::function<void(PbmIcon &)> &change)
{
    PbmIcon before = icon_;
    change(icon_);
    if (icon_ != before) {
        undo_.append(before);
        redo_.clear();
        update();
        emit changed();
    }
}

void IconCanvas::undo()
{
    if (!undo_.isEmpty()) {
        redo_.append(icon_);
        icon_ = undo_.takeLast();
        update();
        emit changed();
    }
}

void IconCanvas::redo()
{
    if (!redo_.isEmpty()) {
        undo_.append(icon_);
        icon_ = redo_.takeLast();
        update();
        emit changed();
    }
}

// The canvas always shows the full 32 x 32 the launcher has, the icon centred in it, so
// a smaller icon is seen at its real place.
int IconCanvas::cell() const
{
    int side = qMax(frame_, qMax(icon_.width(), icon_.height()));
    return qMax(2, qMin(width() - 2, height() - 2) / side);
}

QPoint IconCanvas::origin() const
{
    int side = qMax(frame_, qMax(icon_.width(), icon_.height()));
    int s = cell() * side;
    return {(width() - s) / 2 + cell() * ((side - icon_.width()) / 2),
            (height() - s) / 2 + cell() * ((side - icon_.height()) / 2)};
}

bool IconCanvas::cellAt(QPoint p, int *x, int *y) const
{
    QPoint o = origin();
    int c = cell();
    int dx = p.x() - o.x(), dy = p.y() - o.y();
    if (dx < 0 || dy < 0) {
        return false;
    }
    *x = dx / c;
    *y = dy / c;
    return *x < icon_.width() && *y < icon_.height();
}

void IconCanvas::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    int c = cell(), s = c * qMax(frame_, qMax(icon_.width(), icon_.height()));
    QRect full((width() - s) / 2, (height() - s) / 2, s, s);
    p.fillRect(rect(), palette().window());
    p.fillRect(full, QColor(225, 225, 225)); // outside the icon but inside the launcher's 32 x 32
    QPoint o = origin();
    QRect area(o, QSize(icon_.width() * c, icon_.height() * c));
    p.fillRect(area, Qt::white);
    for (int y = 0; y < icon_.height(); y++) {
        for (int x = 0; x < icon_.width(); x++) {
            if (icon_.ink(x, y)) {
                p.fillRect(o.x() + x * c, o.y() + y * c, c, c, Qt::black);
            }
        }
    }
    if (c >= 6) {
        p.setPen(QColor(0, 0, 0, 30));
        for (int x = 0; x <= icon_.width(); x++) {
            p.drawLine(o.x() + x * c, o.y(), o.x() + x * c, area.bottom());
        }
        for (int y = 0; y <= icon_.height(); y++) {
            p.drawLine(o.x(), o.y() + y * c, area.right(), o.y() + y * c);
        }
    }
    p.setPen(palette().mid().color());
    p.drawRect(full.adjusted(-1, -1, 0, 0));
}

void IconCanvas::paintAt(QPoint pt)
{
    int x, y;
    if (!cellAt(pt, &x, &y)) {
        return;
    }
    QPoint cur(x, y);
    if (cur == last_) {
        return;
    }
    // Join to the last cell so fast strokes leave no gaps.
    QPoint from = last_.x() < 0 ? cur : last_;
    int n = qMax(qAbs(cur.x() - from.x()), qAbs(cur.y() - from.y()));
    for (int i = 0; i <= n; i++) {
        int ix = from.x() + (n ? (cur.x() - from.x()) * i / n : 0);
        int iy = from.y() + (n ? (cur.y() - from.y()) * i / n : 0);
        icon_.set(ix, iy, ink_);
    }
    last_ = cur;
    update();
    emit changed();
}

void IconCanvas::mousePressEvent(QMouseEvent *e)
{
    int x, y;
    if (!cellAt(e->position().toPoint(), &x, &y)) {
        return;
    }
    ink_ = e->button() != Qt::RightButton;
    if (tool_ == Fill) {
        bool to = ink_;
        edit([x, y, to](PbmIcon &i) { i.flood(x, y, to); });
        return;
    }
    undo_.append(icon_);
    redo_.clear();
    drawing_ = true;
    last_ = {-1, -1};
    paintAt(e->position().toPoint());
}

void IconCanvas::mouseMoveEvent(QMouseEvent *e)
{
    if (drawing_) {
        paintAt(e->position().toPoint());
    }
}

void IconCanvas::mouseReleaseEvent(QMouseEvent *)
{
    if (drawing_ && !undo_.isEmpty() && undo_.last() == icon_) {
        undo_.removeLast(); // a click that changed nothing
    }
    drawing_ = false;
    last_ = {-1, -1};
}

IconEditor::IconEditor(const QString &path, QWidget *parent) : QDialog(parent), path_(path)
{
    setWindowTitle(tr("App Icon"));
    canvas_ = new IconCanvas;
    PbmIcon icon(24, 24);
    QFile f(path);
    if (f.exists()) {
        QString err;
        if (!f.open(QIODevice::ReadOnly) || !PbmIcon::parse(f.readAll(), &icon, &err)) {
            QMessageBox::warning(parent, tr("App Icon"),
                                 tr("%1\nSaving will replace it with a new icon.").arg(err));
            icon = PbmIcon(24, 24);
            loaded_ = false;
        }
    }
    build(icon, PbmIcon::kMax);
}

IconEditor::IconEditor(const PbmIcon &bitmap, QWidget *parent) : QDialog(parent), image_(true)
{
    setWindowTitle(tr("Image"));
    canvas_ = new IconCanvas;
    canvas_->setFrame(1);
    build(bitmap, PbmIcon::kMaxImage);
}

void IconEditor::build(const PbmIcon &icon, int maxSide)
{
    canvas_->setIcon(icon);

    auto *pencil = new QToolButton;
    pencil->setText(tr("Pencil"));
    pencil->setCheckable(true);
    pencil->setChecked(true);
    auto *fill = new QToolButton;
    fill->setText(tr("Fill"));
    fill->setCheckable(true);
    auto *group = new QButtonGroup(this);
    group->addButton(pencil);
    group->addButton(fill);
    connect(pencil, &QToolButton::toggled, this,
            [this](bool on) { canvas_->setTool(on ? IconCanvas::Pencil : IconCanvas::Fill); });
    auto button = [](const QString &text, const QString &tip) {
        auto *b = new QPushButton(text);
        b->setToolTip(tip);
        b->setAutoDefault(false);
        return b;
    };
    QPushButton *undo = button(tr("Undo"), tr("Ctrl+Z")),
                *redo = button(tr("Redo"), tr("Ctrl+Shift+Z"));
    QPushButton *clear = button(tr("Clear"), QString()), *inv = button(tr("Invert"), QString());
    connect(undo, &QPushButton::clicked, canvas_, &IconCanvas::undo);
    connect(redo, &QPushButton::clicked, canvas_, &IconCanvas::redo);
    new QShortcut(QKeySequence::Undo, this, [this]() { canvas_->undo(); });
    new QShortcut(QKeySequence::Redo, this, [this]() { canvas_->redo(); });
    connect(clear, &QPushButton::clicked, this,
            [this]() { canvas_->edit([](PbmIcon &i) { i.clear(); }); });
    connect(inv, &QPushButton::clicked, this,
            [this]() { canvas_->edit([](PbmIcon &i) { i.invert(); }); });

    auto *moves = new QGridLayout;
    struct {
        const char *text;
        int dx, dy, row, col;
    } shifts[] = {{"↑", 0, -1, 0, 1}, {"←", -1, 0, 1, 0}, {"→", 1, 0, 1, 2}, {"↓", 0, 1, 2, 1}};
    for (auto s : shifts) {
        QPushButton *b = button(QString::fromUtf8(s.text), tr("Move the drawing one pixel"));
        b->setFixedWidth(32);
        int dx = s.dx, dy = s.dy;
        connect(b, &QPushButton::clicked, this,
                [this, dx, dy]() { canvas_->edit([dx, dy](PbmIcon &i) { i.shift(dx, dy); }); });
        moves->addWidget(b, s.row, s.col);
    }

    w_ = new QSpinBox;
    h_ = new QSpinBox;
    for (QSpinBox *s : {w_, h_}) {
        s->setRange(image_ ? 1 : 8, maxSide);
    }
    w_->setValue(icon.width());
    h_->setValue(icon.height());
    auto resizeIcon = [this]() {
        int w = w_->value(), h = h_->value();
        canvas_->edit([w, h](PbmIcon &i) {
            if (i.width() != w || i.height() != h) {
                i.resize(w, h);
            }
        });
    };
    connect(w_, &QSpinBox::valueChanged, this, resizeIcon);
    connect(h_, &QSpinBox::valueChanged, this, resizeIcon);
    auto *sizeRow = new QHBoxLayout;
    sizeRow->addWidget(w_);
    sizeRow->addWidget(new QLabel(QStringLiteral("×")));
    sizeRow->addWidget(h_);
    sizeRow->addStretch(1);

    preview_ = new QLabel;
    size_ = new QLabel;
    size_->setWordWrap(true);
    auto *help =
        new QLabel(image_ ? tr("Left button draws, right button erases. The image is "
                               "drawn in the middle of its control.")
                          : tr("Left button draws, right button erases. The grey border is "
                               "the rest of the launcher's 32 × 32 space; 24 × 24 to 32 × 32 "
                               "looks right."));
    help->setWordWrap(true);

    auto *tools = new QVBoxLayout;
    auto *toolRow = new QHBoxLayout;
    toolRow->addWidget(pencil);
    toolRow->addWidget(fill);
    tools->addLayout(toolRow);
    auto *editRow = new QGridLayout;
    editRow->addWidget(undo, 0, 0);
    editRow->addWidget(redo, 0, 1);
    editRow->addWidget(clear, 1, 0);
    editRow->addWidget(inv, 1, 1);
    tools->addLayout(editRow);
    tools->addWidget(new QLabel(tr("Move:")));
    tools->addLayout(moves);
    tools->addWidget(new QLabel(tr("Size:")));
    tools->addLayout(sizeRow);
    tools->addWidget(new QLabel(image_ ? tr("Actual size:") : tr("In the launcher:")));
    tools->addWidget(preview_);
    tools->addWidget(size_);
    tools->addStretch(1);

    auto *body = new QHBoxLayout;
    body->addWidget(canvas_, 1);
    auto *side = new QWidget;
    side->setLayout(tools);
    side->setFixedWidth(190);
    body->addWidget(side);

    auto *bb = new QDialogButtonBox((image_ ? QDialogButtonBox::Ok : QDialogButtonBox::Save) |
                                    QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &IconEditor::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *main = new QVBoxLayout(this);
    main->addLayout(body, 1);
    main->addWidget(help);
    main->addWidget(bb);

    connect(canvas_, &IconCanvas::changed, this, &IconEditor::updatePreview);
    updatePreview();
    resize(720, 560);
}

void IconEditor::updatePreview()
{
    const PbmIcon &i = canvas_->icon();
    if (w_->value() != i.width() || h_->value() != i.height()) { // after undo
        QSignalBlocker a(w_), b(h_);
        w_->setValue(i.width());
        h_->setValue(i.height());
    }
    if (image_) {
        QImage img = i.toImage(false).copy((qMax(32, qMax(i.width(), i.height())) - i.width()) / 2,
                                           (qMax(32, qMax(i.width(), i.height())) - i.height()) / 2,
                                           i.width(), i.height());
        preview_->setPixmap(QPixmap::fromImage(img));
        size_->setText(
            tr("%1 × %2, %3 bytes").arg(i.width()).arg(i.height()).arg(i.toBits().size()));
        return;
    }
    // As shown (1x and 2x, the device's pixels are ~0.28 mm), and selected.
    QImage n = i.toImage(false), s = i.toImage(true);
    QImage strip(32 * 2 + 8 + 64 + 8 + 64, 64, QImage::Format_RGB32);
    strip.fill(palette().window().color());
    QPainter p(&strip);
    p.drawImage(0, 16, n);
    p.drawImage(QRect(40, 0, 64, 64), n);
    p.drawImage(QRect(112, 0, 64, 64), s);
    p.end();
    preview_->setPixmap(QPixmap::fromImage(strip));
    preview_->setToolTip(tr("Actual pixels, twice the size, and selected."));
    size_->setText(tr("icon.pbm: %1 bytes").arg(i.toPbm().size()));
}

void IconEditor::accept()
{
    if (image_) {
        QDialog::accept();
        return;
    }
    QFile f(path_);
    QByteArray data = canvas_->icon().toPbm();
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(data) != data.size()) {
        QMessageBox::warning(this, tr("App Icon"), tr("Cannot write %1.").arg(path_));
        return;
    }
    QDialog::accept();
}
