// formdesigner.cpp — the form designer.
#include "formdesigner.h"
#include "theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QMessageBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QGridLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QContextMenuEvent>
#include <QMenu>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSettings>
#include <QShortcut>
#include <QSpinBox>
#include <QSplitter>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "formcode.h"
#include "iconeditor.h"
#include "pbmicon.h"

extern "C" {
#include "pda.h"
}
#include "simdevice.h"

namespace
{
const QColor kOutline(0, 110, 210, 110);
const QColor kSelect(0, 110, 210);
const QColor kTabOrder(200, 90, 0); // the Tab order numbers (revision 28)
constexpr int kHandle = 7;
} // namespace

// ---- Canvas ------------------------------------------------------------------------------

FormCanvas::FormCanvas(FormDesigner *designer, SimDevice *device) : d_(designer), device_(device)
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setMinimumSize(260, 260);
    connect(device_, &SimDevice::frameReady, this, [this]() {
        if (live_) {
            update();
        }
    });
}

QSize FormCanvas::minimumSizeHint() const
{
    return userZoom_ ? d_->area() * userZoom_ + QSize(16, 16) : QSize(32, 32);
}

void FormCanvas::refreshSize()
{
    setMinimumSize(minimumSizeHint()); // the scroll area makes room for a zoomed form
}

QSize FormCanvas::sizeHint() const
{
    return d_->area() * 2 + QSize(24, 24);
}

void FormCanvas::setLive(bool live)
{
    live_ = live;
    update();
}

void FormCanvas::setUserZoom(int z)
{
    z = qBound(0, z, 4);
    if (z == userZoom_) {
        return;
    }
    userZoom_ = z;
    refreshSize();
    update();
    emit zoomChanged(z);
}

int FormCanvas::zoom() const
{
    if (userZoom_ > 0) {
        return userZoom_;
    }
    QSize a = d_->area();
    return qBound(1, qMin((width() - 16) / a.width(), (height() - 16) / a.height()), 3);
}

QPoint FormCanvas::origin() const
{
    QSize s = d_->area() * zoom();
    return {(width() - s.width()) / 2, (height() - s.height()) / 2};
}

QPoint FormCanvas::toApp(QPoint p) const
{
    QPoint o = origin();
    int z = zoom();
    return {(p.x() - o.x()) / z, (p.y() - o.y()) / z};
}

QRect FormCanvas::toWidget(const QRect &r) const
{
    int z = zoom();
    return QRect(origin() + r.topLeft() * z, r.size() * z);
}

int FormCanvas::handleAt(QPoint p) const
{
    int s = d_->selected();
    if (s < 0 || d_->selection().size() > 1) {
        return -1;
    }
    QRect r = toWidget(d_->rectOf(s));
    QPoint pts[8] = {
        r.topLeft(),     {r.center().x(), r.top()},    r.topRight(),   {r.right(), r.center().y()},
        r.bottomRight(), {r.center().x(), r.bottom()}, r.bottomLeft(), {r.left(), r.center().y()}};
    for (int i = 0; i < 8; i++) {
        if (QRect(pts[i] - QPoint(kHandle, kHandle), QSize(2 * kHandle, 2 * kHandle)).contains(p)) {
            return i;
        }
    }
    return -1;
}

void FormCanvas::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), palette().window());
    QSize a = d_->area();
    QRect app = toWidget(QRect(QPoint(0, 0), a));
    p.fillRect(app.adjusted(-2, -2, 2, 2), palette().mid());
    QImage frame = live_ ? device_->frame() : QImage();
    bool showFrame = !frame.isNull() && frame.width() >= a.width() && frame.height() >= a.height();
    if (showFrame) {
        p.drawImage(app, frame.copy(0, 0, a.width(), a.height()));
    } else {
        p.fillRect(app, Qt::white);
    }
    // Where the 240 x 240 design area ends, on a bigger app area.
    if (a != QSize(Form::kDesign, Form::kDesign)) {
        p.setPen(QPen(QColor(200, 120, 0, 160), 1, Qt::DashLine));
        p.drawRect(toWidget(QRect(0, 0, Form::kDesign, Form::kDesign)));
    }
    const QVector<FormControl> &cs = d_->form().controls;
    for (int i = 0; i < cs.size(); i++) {
        if (!d_->isShown(cs[i])) {
            continue;
        }
        QRect r = toWidget(d_->rectOf(i));
        if (!showFrame) {
            p.setPen(Qt::black);
            p.drawRect(r.adjusted(0, 0, -1, -1));
            p.setFont(QFont(font().family(), 8));
            QString t = cs[i].prop("text").toString();
            p.drawText(r, Qt::AlignCenter, t.isEmpty() ? cs[i].kind : t);
        }
        if (i == d_->selected()) {
            continue;
        }
        if (d_->selection().contains(i)) {
            p.setPen(QPen(kSelect, 2, Qt::DashLine));
        } else {
            p.setPen(QPen(kOutline, 1, Qt::DotLine));
        }
        p.drawRect(r.adjusted(-1, -1, 0, 0));
    }
    if (d_->showTabOrder()) { // revision 28: each reachable control's place in the Tab order
        QVector<int> order = d_->form().tabOrder();
        QFont bf(font().family(), 8, QFont::Bold);
        QFontMetrics fm(bf);
        p.setFont(bf);
        for (int n = 0; n < order.size(); n++) {
            int i = order[n];
            if (!d_->isShown(cs[i])) {
                continue;
            }
            QRect r = toWidget(d_->rectOf(i));
            QString t = QString::number(n + 1);
            int bw = qMax(fm.height(), fm.horizontalAdvance(t) + 6);
            QRect b(r.left() - 2, r.top() - 2, bw, fm.height());
            p.setPen(Qt::NoPen);
            p.setBrush(kTabOrder);
            p.drawRoundedRect(b, 4, 4);
            p.setBrush(Qt::NoBrush);
            p.setPen(Qt::white);
            p.drawText(b, Qt::AlignCenter, t);
        }
    }
    if (drag_ == Band && !band_.isEmpty()) {
        p.setPen(QPen(kSelect, 1, Qt::DashLine));
        p.setBrush(QColor(kSelect.red(), kSelect.green(), kSelect.blue(), 30));
        p.drawRect(toWidget(band_));
        p.setBrush(Qt::NoBrush);
    }
    int s = d_->selected();
    if (s >= 0 && s < cs.size()) {
        QRect r = toWidget(d_->rectOf(s)).adjusted(-1, -1, 0, 0);
        p.setPen(QPen(kSelect, 2));
        p.drawRect(r);
        p.setPen(kSelect);
        p.setBrush(Qt::white);
        int nsel = d_->selection().size();
        QPoint pts[8] = {r.topLeft(),     {r.center().x(), r.top()},
                         r.topRight(),    {r.right(), r.center().y()},
                         r.bottomRight(), {r.center().x(), r.bottom()},
                         r.bottomLeft(),  {r.left(), r.center().y()}};
        if (nsel == 1) {
            for (QPoint pt : pts) {
                p.drawRect(QRect(pt - QPoint(3, 3), QSize(6, 6)));
            }
        }
        // Name and place, above the control.
        QString label = nsel > 1 ? tr("%1 + %2 more").arg(cs[s].name).arg(nsel - 1)
                                 : QString("%1  %2,%3  %4×%5")
                                       .arg(cs[s].name)
                                       .arg(cs[s].r.x())
                                       .arg(cs[s].r.y())
                                       .arg(cs[s].r.width())
                                       .arg(cs[s].r.height());
        QFontMetrics fm(font());
        QRect lr(r.left(), r.top() - fm.height() - 4, fm.horizontalAdvance(label) + 8,
                 fm.height() + 2);
        if (lr.top() < 0) {
            lr.moveTop(r.bottom() + 3);
        }
        if (lr.right() > width() - 2) {
            lr.moveRight(width() - 2);
        }
        p.fillRect(lr, kSelect);
        p.setPen(Qt::white);
        p.drawText(lr, Qt::AlignCenter, label);
    }
    if (!d_->placing().isEmpty()) {
        p.setPen(palette().text().color());
        p.drawText(
            rect().adjusted(8, 4, -8, -4), Qt::AlignTop | Qt::AlignHCenter,
            tr("Click on the form to place the %1.").arg(findKind(d_->placing())->label.toLower()));
    }
}

void FormCanvas::mousePressEvent(QMouseEvent *e)
{
    setFocus();
    if (e->button() != Qt::LeftButton) {
        return;
    }
    QPoint pos = e->position().toPoint();
    QPoint ap = toApp(pos);
    if (!d_->placing().isEmpty()) {
        d_->place(ap);
        return;
    }
    int h = handleAt(pos);
    if (h >= 0) {
        drag_ = Resize;
        handle_ = h;
    } else {
        int hit = -1;
        const QVector<FormControl> &cs = d_->form().controls;
        for (int i = cs.size() - 1; i >= 0 && hit < 0; i--) {
            QString pn = cs[i].pane;
            bool inView = pn.isEmpty() || d_->paneAt(ap) == pn; // not scrolled out of sight
            if (d_->isShown(cs[i]) && inView && d_->rectOf(i).contains(ap)) {
                hit = i;
            }
        }
        // A click on a split's Back bar shows its list side (revision 27).
        if (hit >= 0 && cs[hit].kind == "split" && !d_->splitBoth(cs[hit]) &&
            d_->shownSide(cs[hit]) == 2 &&
            ap.y() < Form::sideRect(cs[hit], 2, d_->area()).y()) {
            d_->showSide(cs[hit].name, 1);
        }
        // A click on a tab row also shows that tab (tabs share the row's width).
        if (hit >= 0 && cs[hit].kind == "tabs") {
            QRect tr = cs[hit].rectFor(d_->area());
            int n = qMax(1, (int)cs[hit].prop("items").toStringList().size());
            d_->showTab(cs[hit].name,
                        1 + qBound(0, (ap.x() - tr.x()) * n / qMax(1, tr.width()), n - 1));
        }
        bool add = e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier);
        if (add && hit >= 0) {
            d_->toggleSelect(hit); // no drag: a click adds or takes away
            return;
        }
        if (hit < 0) {
            if (!add) {
                d_->select(-1);
            }
            drag_ = Band; // a rubber band from empty space
            pressApp_ = ap;
            band_ = QRect();
            return;
        }
        if (!d_->selection().contains(hit)) {
            d_->select(hit);
        } else if (hit != d_->selected()) {
            d_->toggleSelect(hit); // make it the main one: off...
            d_->toggleSelect(hit); // ...and back on, last
        }
        drag_ = Move;
    }
    if (drag_ != None) {
        pressApp_ = ap;
        pressRect_ = d_->form().controls[d_->selected()].r;
        pressRects_.clear();
        for (int i : d_->selection()) {
            pressRects_[i] = d_->form().controls[i].r;
        }
    }
}

void FormCanvas::mouseMoveEvent(QMouseEvent *e)
{
    QPoint pos = e->position().toPoint();
    if (drag_ == None) {
        int h = handleAt(pos);
        static const Qt::CursorShape shapes[8] = {
            Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor,
            Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor, Qt::SizeHorCursor};
        setCursor(!d_->placing().isEmpty() ? Qt::CrossCursor
                  : h >= 0                 ? shapes[h]
                                           : Qt::ArrowCursor);
        return;
    }
    QPoint dlt = toApp(pos) - pressApp_;
    QRect r = pressRect_;
    if (drag_ == Band) {
        band_ = QRect(pressApp_, toApp(pos)).normalized();
        update();
        return;
    }
    if (drag_ == Move) {
        // The whole selection moves together, kept inside the design area.
        int dx = dlt.x(), dy = dlt.y();
        d_->clampMove(pressRects_, &dx, &dy);
        QMap<int, QRect> moved;
        for (auto it = pressRects_.begin(); it != pressRects_.end(); ++it) {
            moved[it.key()] = it.value().translated(dx, dy);
        }
        QString key =
            QString("drag:%1:%2").arg(d_->selected()).arg(pressApp_.x() * 1000 + pressApp_.y());
        d_->edit(
            [moved](Form &f) {
                for (auto it = moved.begin(); it != moved.end(); ++it) {
                    f.controls[it.key()].r = it.value();
                }
            },
            key);
        return;
    } else {
        int l = r.left(), t = r.top(), ri = r.right(), b = r.bottom();
        QRect lim = d_->limitOf(d_->selected());
        bool left = handle_ == 0 || handle_ == 6 || handle_ == 7;
        bool right = handle_ == 2 || handle_ == 3 || handle_ == 4;
        bool top = handle_ == 0 || handle_ == 1 || handle_ == 2;
        bool bottom = handle_ == 4 || handle_ == 5 || handle_ == 6;
        if (left) {
            l = qBound(0, l + dlt.x(), ri - 3);
        }
        if (right) {
            ri = qBound(l + 3, ri + dlt.x(), lim.right());
        }
        if (top) {
            t = qBound(0, t + dlt.y(), b - 3);
        }
        if (bottom) {
            b = qBound(t + 3, b + dlt.y(), lim.bottom());
        }
        r = QRect(QPoint(l, t), QPoint(ri, b));
    }
    int i = d_->selected();
    QString key = QString("drag:%1:%2").arg(i).arg(pressApp_.x() * 1000 + pressApp_.y());
    d_->edit([i, r](Form &f) { f.controls[i].r = r; }, key);
}

void FormCanvas::wheelEvent(QWheelEvent *e)
{
    if (e->modifiers() & Qt::ControlModifier) { // zoom
        int notch = e->angleDelta().y() > 0 ? 1 : e->angleDelta().y() < 0 ? -1 : 0;
        if (notch) {
            setUserZoom(qBound(1, zoom() + notch, 4));
        }
        e->accept();
        return;
    }
    QString pane = d_->paneAt(toApp(e->position().toPoint()));
    if (pane.isEmpty()) {
        e->ignore();
        return;
    }
    d_->scrollPane(pane, -e->angleDelta().y() / 120 * 16); // a line (16 pixels) a notch
    e->accept();
}

void FormCanvas::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton || !d_->placing().isEmpty()) {
        return;
    }
    QPoint ap = toApp(e->position().toPoint());
    const QVector<FormControl> &cs = d_->form().controls;
    for (int i = cs.size() - 1; i >= 0; i--) {
        bool inView = cs[i].pane.isEmpty() || d_->paneAt(ap) == cs[i].pane;
        if (d_->isShown(cs[i]) && inView && d_->rectOf(i).contains(ap)) {
            drag_ = None;
            if (eventFor(cs[i].kind)) {
                emit d_->handlerRequested(i);
            }
            return;
        }
    }
}

void FormCanvas::mouseReleaseEvent(QMouseEvent *e)
{
    if (drag_ == Band) {
        drag_ = None;
        if (band_.width() > 1 || band_.height() > 1) {
            d_->selectArea(band_, e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier));
        }
        band_ = QRect();
        update();
        return;
    }
    drag_ = None;
}

void FormCanvas::contextMenuEvent(QContextMenuEvent *e)
{
    QMenu menu(this);
    int n = d_->selection().size();
    QMenu *al = menu.addMenu(tr("Align"));
    struct {
        const char *text;
        Align how;
        int need;
    } acts[] = {{QT_TR_NOOP("Left Edges"), Align::Left, 2},
                {QT_TR_NOOP("Centres (Across)"), Align::HCenter, 2},
                {QT_TR_NOOP("Right Edges"), Align::Right, 2},
                {nullptr, Align::Left, 0},
                {QT_TR_NOOP("Top Edges"), Align::Top, 2},
                {QT_TR_NOOP("Middles (Down)"), Align::VCenter, 2},
                {QT_TR_NOOP("Bottom Edges"), Align::Bottom, 2},
                {nullptr, Align::Left, 0},
                {QT_TR_NOOP("Same Width"), Align::SameWidth, 2},
                {QT_TR_NOOP("Same Height"), Align::SameHeight, 2},
                {nullptr, Align::Left, 0},
                {QT_TR_NOOP("Spread Across"), Align::SpreadH, 3},
                {QT_TR_NOOP("Spread Down"), Align::SpreadV, 3}};
    for (auto a : acts) {
        if (!a.text) {
            al->addSeparator();
            continue;
        }
        Align how = a.how;
        QAction *act = al->addAction(tr(a.text), [this, how]() { d_->align(how); });
        act->setEnabled(n >= a.need);
    }
    al->setEnabled(n >= 2);
    menu.addSeparator();
    QAction *order = menu.addAction(tr("Show Tab Order"), [this](bool on) { d_->setShowTabOrder(on); });
    order->setCheckable(true);
    order->setChecked(d_->showTabOrder());
    menu.addAction(tr("Earlier in Tab Order"), [this]() { d_->moveInTabOrder(-1); })
        ->setEnabled(d_->canMoveInTabOrder(-1));
    menu.addAction(tr("Later in Tab Order"), [this]() { d_->moveInTabOrder(1); })
        ->setEnabled(d_->canMoveInTabOrder(1));
    menu.addSeparator();
    menu.addAction(tr("Select All"), QKeySequence::SelectAll, [this]() { d_->selectAll(); });
    menu.addAction(tr("Copy"), QKeySequence(Qt::CTRL | Qt::Key_D),
                   [this]() { d_->duplicateSelected(); })
        ->setEnabled(n > 0);
    menu.addAction(tr("Delete"), QKeySequence::Delete, [this]() { d_->removeSelected(); })
        ->setEnabled(n > 0);
    if (d_->isAiThere()) {
        menu.addSeparator();
        menu.addAction(tr("Ask AI About This Form..."), [this]() { emit d_->askAi(); });
    }
    menu.exec(e->globalPos());
}

void FormCanvas::keyPressEvent(QKeyEvent *e)
{
    int step = e->modifiers() & Qt::ShiftModifier ? 4 : 1;
    switch (e->key()) {
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        d_->removeSelected();
        return;
    case Qt::Key_Left:
        d_->nudge(-step, 0);
        return;
    case Qt::Key_Right:
        d_->nudge(step, 0);
        return;
    case Qt::Key_Up:
        d_->nudge(0, -step);
        return;
    case Qt::Key_Down:
        d_->nudge(0, step);
        return;
    case Qt::Key_Escape:
        d_->select(-1);
        return;
    default:
        QWidget::keyPressEvent(e);
    }
}

// ---- Designer ----------------------------------------------------------------------------

FormDesigner::FormDesigner(const QString &path, SimDevice *device, QWidget *parent)
    : QWidget(parent), path_(path), device_(device)
{
    palette_ = new QListWidget;
    for (const KindDef &k : formKinds()) {
        auto *item = new QListWidgetItem(k.label, palette_);
        item->setData(Qt::UserRole, k.kind);
        item->setToolTip(tr("pda.%1").arg(k.kind));
    }
    palette_->setToolTip(tr("Choose a control, then click on the form to place it."));
    connect(palette_, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        placing_ = item->data(Qt::UserRole).toString();
        canvas_->setFocus();
        canvas_->update();
    });
    QWidget *left = new QWidget;
    left_ = left;
    auto *ll = new QVBoxLayout(left);
    ll->setContentsMargins(0, 0, 0, 0);
    auto *title = new QLabel(tr("Controls"));
    title->setObjectName("paletteTitle");
    ll->addWidget(title);
    auto *find = new QLineEdit;
    find->setPlaceholderText(tr("Find a control"));
    find->setClearButtonEnabled(true);
    connect(find, &QLineEdit::textChanged, this, [this](const QString &t) {
        for (int i = 0; i < palette_->count(); i++) {
            QListWidgetItem *it = palette_->item(i);
            it->setHidden(!t.isEmpty() && !it->text().contains(t, Qt::CaseInsensitive) &&
                          !it->data(Qt::UserRole).toString().contains(t, Qt::CaseInsensitive));
        }
    });
    ll->addWidget(find);
    ll->addWidget(palette_, 1);
    left->setMaximumWidth(150);

    // The Scene tree: the form's controls, inside their panes, tab rows and sides.
    sceneBox_ = new QWidget;
    auto *sl = new QVBoxLayout(sceneBox_);
    sl->setContentsMargins(0, 0, 0, 0);
    scene_ = new QTreeWidget;
    scene_->setHeaderHidden(true);
    scene_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    scene_->setToolTip(tr("The form's controls. Click to select; Ctrl+click for several."));
    sl->addWidget(scene_);
    connect(scene_, &QTreeWidget::itemSelectionChanged, this, [this]() {
        if (filling_) {
            return;
        }
        filling_ = true; // the tree is redrawn after, not while its own signal runs
        QList<int> picked;
        for (QTreeWidgetItem *it : scene_->selectedItems()) {
            bool ok = false;
            int i = it->data(0, Qt::UserRole).toInt(&ok);
            if (ok && i >= 0) {
                picked << i;
            }
        }
        QTreeWidgetItem *cur = scene_->currentItem();
        int main = cur ? cur->data(0, Qt::UserRole).toInt() : -1;
        if (picked.isEmpty()) {
            select(-1);
            filling_ = false;
            return;
        }
        if (!picked.contains(main)) {
            main = picked.last();
        }
        select(main);
        for (int i : picked) {
            if (i != main) {
                toggleSelect(i);
            }
        }
        if (multi_.size() > 1) { // the main one last, as on the canvas
            multi_.removeAll(main);
            multi_ << main;
            sel_ = main;
            buildProps();
        }
        canvas_->update();
        filling_ = false;
        QTimer::singleShot(0, this, &FormDesigner::fillScene);
    });
    connect(this, &FormDesigner::formChanged, this, &FormDesigner::fillScene);
    connect(this, &FormDesigner::selectionChanged, this, &FormDesigner::fillScene);

    canvas_ = new FormCanvas(this, device);

    props_ = new QWidget;
    auto *scroll = new QScrollArea;
    scroll->setWidget(props_);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    problems_ = new QLabel;
    problems_->setWordWrap(true);
    problems_->setStyleSheet(QString("color: %1").arg(Theme::warningColor().name()));
    hint_ = new QLabel;
    hint_->setWordWrap(true);
    hint_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QWidget *right = new QWidget;
    right_ = right;
    auto *rl = new QVBoxLayout(right);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->addWidget(scroll, 1);
    rl->addWidget(problems_);
    connect_ = new QPushButton(tr("Use This Form in main.lua"));
    connect_->setObjectName("form-connect");
    connect_->setToolTip(tr("Adds the lines below to main.lua: the form is made when the app starts, "
                            "and its controls call your handlers"));
    connect_->hide();
    connect(connect_, &QPushButton::clicked, this, &FormDesigner::connectRequested);
    rl->addWidget(connect_);
    hint_->setContentsMargins(6, 2, 6, 4);
    rl->addWidget(hint_);
    right->setMinimumWidth(260);

    // the canvas scrolls when zoomed past the view; the zoom box under it
    auto *canvasScroll = new QScrollArea;
    canvasScroll->setWidget(canvas_);
    canvasScroll->setWidgetResizable(true);
    canvasScroll->setFrameShape(QFrame::NoFrame);
    zoomBox_ = new QComboBox;
    zoomBox_->addItem(tr("Fit"), 0);
    for (int z = 1; z <= 4; z++) {
        zoomBox_->addItem(QString("%1%").arg(z * 100), z);
    }
    zoomBox_->setToolTip(tr("Zoom (Ctrl+wheel; Ctrl+= and Ctrl+- ; Ctrl+0 fits)"));
    auto *zoomRow = new QHBoxLayout;
    zoomRow->setContentsMargins(6, 2, 6, 2);
    zoomRow->addStretch(1);
    zoomRow->addWidget(new QLabel(tr("Zoom:")));
    zoomRow->addWidget(zoomBox_);
    auto *canvasBox = new QWidget;
    auto *cbl = new QVBoxLayout(canvasBox);
    cbl->setContentsMargins(0, 0, 0, 0);
    cbl->setSpacing(0);
    cbl->addWidget(canvasScroll, 1);
    cbl->addLayout(zoomRow);
    connect(zoomBox_, &QComboBox::currentIndexChanged, this,
            [this]() { canvas_->setUserZoom(zoomBox_->currentData().toInt()); });
    connect(canvas_, &FormCanvas::zoomChanged, this, [this](int z) {
        zoomBox_->setCurrentIndex(zoomBox_->findData(z));
        QSettings().setValue("designer/zoom", z);
    });
    canvas_->setUserZoom(QSettings().value("designer/zoom", 0).toInt());
    zoomBox_->setCurrentIndex(zoomBox_->findData(canvas_->userZoom()));

    auto *split = split_ = new QSplitter;
    split->addWidget(left);
    split->addWidget(canvasBox);
    split->addWidget(right);
    split->setStretchFactor(1, 1);
    split->setSizes({120, 500, 280});
    auto *main = new QVBoxLayout(this);
    main->setContentsMargins(0, 0, 0, 0);
    main->addWidget(split);

    auto sc = [this](const QKeySequence &k, std::function<void()> fn) {
        auto *s = new QShortcut(k, this);
        s->setContext(Qt::WidgetWithChildrenShortcut);
        connect(s, &QShortcut::activated, this, fn);
    };
    sc(QKeySequence::Undo, [this]() { undo(); });
    sc(QKeySequence::Redo, [this]() { redo(); });
    sc(QKeySequence(Qt::CTRL | Qt::Key_D), [this]() { duplicateSelected(); });
    sc(QKeySequence::SelectAll, [this]() { selectAll(); });
    sc(QKeySequence(Qt::CTRL | Qt::Key_Equal), [this]() { canvas_->setUserZoom(qMin(4, canvas_->zoom() + 1)); });
    sc(QKeySequence(Qt::CTRL | Qt::Key_Plus), [this]() { canvas_->setUserZoom(qMin(4, canvas_->zoom() + 1)); });
    sc(QKeySequence(Qt::CTRL | Qt::Key_Minus), [this]() { canvas_->setUserZoom(qMax(1, canvas_->zoom() - 1)); });
    sc(QKeySequence(Qt::CTRL | Qt::Key_0), [this]() { canvas_->setUserZoom(0); });
    fillScene();
}

FormDesigner::~FormDesigner()
{
    // docked: the window's docks hold them, but they are ours
    if (docked_) {
        delete left_;
        delete right_;
        delete sceneBox_;
    }
}

void FormDesigner::setDocked(bool docked)
{
    if (docked == docked_) {
        return;
    }
    docked_ = docked;
    if (docked) {
        left_->setParent(nullptr);
        right_->setParent(nullptr);
        left_->setMaximumWidth(QWIDGETSIZE_MAX);
        right_->setMinimumWidth(0);
        left_->findChild<QLabel *>("paletteTitle")->hide();
    } else {
        split_->insertWidget(0, left_);
        split_->addWidget(right_);
        left_->setMaximumWidth(150);
        right_->setMinimumWidth(260);
        left_->findChild<QLabel *>("paletteTitle")->show();
    }
}

void FormDesigner::fillScene()
{
    if (filling_ || !scene_) {
        return;
    }
    filling_ = true;
    scene_->clear();
    auto *root = new QTreeWidgetItem(scene_, {tr("Form %1").arg(formName())});
    root->setData(0, Qt::UserRole, -1);
    root->setIcon(0, Theme::icon(Theme::FileForm));
    QMap<QString, QTreeWidgetItem *> byName;  // a control's row, for its children
    QMap<QString, QTreeWidgetItem *> groups; // "tabs:N" or "split:side" rows
    const QVector<FormControl> &cs = form_.controls;
    QString kindLabel;
    // parents first: a pane, tab row or split before what sits in it
    QList<int> order;
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < cs.size(); i++) {
            bool container = cs[i].kind == "pane" || cs[i].kind == "tabs" || cs[i].kind == "split";
            if ((pass == 0) == container) {
                order << i;
            }
        }
    }
    auto labelOf = [](const QString &kind) {
        for (const KindDef &k : formKinds()) {
            if (k.kind == kind) {
                return k.label;
            }
        }
        return kind;
    };
    QMap<int, QTreeWidgetItem *> items;
    for (int i : order) {
        const FormControl &c = cs[i];
        QTreeWidgetItem *parent = root;
        auto group = [&](const QString &key, const QString &owner, const QString &label) {
            if (!groups.contains(key) && byName.contains(owner)) {
                auto *g = new QTreeWidgetItem(byName[owner], {label});
                g->setData(0, Qt::UserRole, -1);
                g->setForeground(0, palette().placeholderText());
                groups[key] = g;
            }
            return groups.value(key, nullptr);
        };
        if (!c.pane.isEmpty() && byName.contains(c.pane)) {
            parent = byName[c.pane];
        } else if (!c.tabs.isEmpty()) {
            if (auto *g = group("tabs:" + c.tabs + ":" + QString::number(c.tab), c.tabs, tr("Tab %1").arg(c.tab))) {
                parent = g;
            }
        } else if (!c.split.isEmpty()) {
            if (auto *g = group("split:" + c.split + ":" + QString::number(c.side), c.split,
                                c.side == 1 ? tr("List side") : tr("Details side"))) {
                parent = g;
            }
        }
        QString text = c.name.isEmpty() ? labelOf(c.kind) : QString("%1  ·  %2").arg(c.name, labelOf(c.kind));
        auto *it = new QTreeWidgetItem(parent, {text});
        it->setData(0, Qt::UserRole, i);
        it->setToolTip(0, tr("pda.%1").arg(c.kind));
        if (!isShown(c)) {
            it->setForeground(0, palette().placeholderText());
        }
        if (!c.name.isEmpty()) {
            byName[c.name] = it;
        }
        items[i] = it;
    }
    scene_->expandAll();
    for (int i : multi_) {
        if (items.contains(i)) {
            items[i]->setSelected(true);
        }
    }
    if (items.contains(sel_)) {
        scene_->setCurrentItem(items[sel_], 0, QItemSelectionModel::NoUpdate);
        scene_->scrollToItem(items[sel_]);
    }
    filling_ = false;
}

QString FormDesigner::formName() const
{
    return QFileInfo(path_).completeBaseName();
}

bool FormDesigner::load(QString *error)
{
    // forms/<name>.form; a Lua form from before the design file has only its .lua
    QString from = path_;
    bool design = path_.endsWith(".form");
    if (design && !QFileInfo::exists(path_)) {
        from = path_.left(path_.size() - 5) + ".lua";
        design = false;
    }
    QFile f(from);
    if (!f.open(QIODevice::ReadOnly)) {
        *error = tr("Cannot open %1.").arg(from);
        return false;
    }
    QByteArray src = f.readAll();
    Form form;
    if (design) {
        if (!Form::fromJson(src, &form, error)) {
            return false;
        }
    } else if (!Form::isGenerated(src)) {
        *error = tr("%1 wasn't made by the form designer.").arg(QFileInfo(from).fileName());
        return false;
    } else if (!Form::fromLua(src, &form, error)) {
        return false;
    }
    form_ = form;
    undo_.clear();
    redo_.clear();
    sel_ = -1;
    setModified(false);
    buildProps();
    updateProblems();
    canvas_->update();
    return true;
}

bool FormDesigner::save(QString *error)
{
    notes_.clear();
    if (project_.isOpen() && path_.endsWith(".form")) {
        if (!saveForm(project_, formName(), form_, error, &notes_)) {
            return false;
        }
        setModified(false);
        emit saved();
        return true;
    }
    auto write = [error](const QString &path, const QByteArray &data) {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(data) != data.size()) {
            *error = tr("Cannot save %1.").arg(path);
            return false;
        }
        return true;
    };
    if (path_.endsWith(".form")) {
        if (!write(path_, form_.toJson()) ||
            !write(path_.left(path_.size() - 5) + ".lua", form_.toLua(formName()))) {
            return false;
        }
    } else if (!write(path_, form_.toLua(formName()))) {
        return false;
    }
    setModified(false);
    emit saved();
    return true;
}

void FormDesigner::setModified(bool m)
{
    if (m != modified_) {
        modified_ = m;
        emit modificationChanged(m);
    }
}

void FormDesigner::setArea(QSize area)
{
    if (area.isValid() && area != area_) {
        area_ = area;
        canvas_->refreshSize(); // a zoomed canvas's size follows
        canvas_->update();
    }
}

void FormDesigner::select(int index)
{
    placing_.clear();
    palette_->clearSelection();
    sel_ = index >= 0 && index < form_.controls.size() ? index : -1;
    multi_.clear();
    if (sel_ >= 0) {
        multi_ << sel_;
    }
    lastMerge_.clear();
    buildProps();
    canvas_->update();
}

void FormDesigner::toggleSelect(int index)
{
    if (index < 0 || index >= form_.controls.size()) {
        return;
    }
    placing_.clear();
    if (multi_.contains(index)) {
        multi_.removeAll(index);
    } else {
        multi_ << index;
    }
    sel_ = multi_.isEmpty() ? -1 : multi_.last();
    lastMerge_.clear();
    buildProps();
    canvas_->update();
}

void FormDesigner::selectArea(const QRect &app, bool add)
{
    if (!add) {
        multi_.clear();
    }
    for (int i = 0; i < form_.controls.size(); i++) {
        if (isShown(form_.controls[i]) && rectOf(i).intersects(app) && !multi_.contains(i)) {
            multi_ << i;
        }
    }
    sel_ = multi_.isEmpty() ? -1 : multi_.last();
    lastMerge_.clear();
    buildProps();
    canvas_->update();
}

void FormDesigner::selectAll()
{
    selectArea(QRect(-10000, -10000, 20000, 20000), false);
}

void FormDesigner::align(Align how)
{
    if (multi_.size() < 2) {
        return;
    }
    QList<int> which = multi_;
    int ref = sel_;
    edit([which, ref, how](Form &f) { f.align(which, ref, how); });
}

void FormDesigner::fixSelection()
{
    QList<int> keep;
    for (int i : multi_) {
        if (i >= 0 && i < form_.controls.size()) {
            keep << i;
        }
    }
    multi_ = keep;
    sel_ = multi_.contains(sel_) ? sel_ : (multi_.isEmpty() ? -1 : multi_.last());
}

void FormDesigner::setGroups(const QVector<Group> &groups)
{
    for (int i = palette_->count() - 1; i >= 0; i--) {
        if (palette_->item(i)->data(Qt::UserRole).toString().startsWith('/')) {
            delete palette_->takeItem(i);
        }
    }
    for (const Group &g : groups) {
        auto *item = new QListWidgetItem(g.name, palette_);
        item->setData(Qt::UserRole, "/" + g.path); // no kind starts with a slash
        item->setToolTip(tr("A group of controls from %1").arg(g.plugin));
        QFont f = item->font();
        f.setItalic(true);
        item->setFont(f);
    }
}

void FormDesigner::placeGroup(const QString &path, QPoint at)
{
    QFile f(path);
    Form g;
    QString err;
    if (!f.open(QIODevice::ReadOnly) || !Form::fromJson(f.read(1 << 20), &g, &err)) {
        QMessageBox::warning(this, tr("Controls"), err.isEmpty() ? tr("Cannot read %1.").arg(path) : err);
        return;
    }
    QRect box;
    bool plain = true; // nothing that only fits on the form itself
    for (const FormControl &c : std::as_const(g.controls)) {
        plain = plain && c.kind != "pane" && c.kind != "tabs" && c.kind != "split" && c.pane.isEmpty() &&
                c.split.isEmpty() && c.tabs.isEmpty();
        if (c.pane.isEmpty() && c.split.isEmpty()) {
            box |= c.r;
        }
    }
    // inside the form where it fits
    at.setX(qBound(0, at.x(), qMax(0, Form::kDesign - box.width())));
    at.setY(qBound(0, at.y(), qMax(0, Form::kDesign - box.height())));
    QString tabs;
    int tab = 1;
    for (const FormControl &t : std::as_const(form_.controls)) {
        if (plain && t.kind == "tabs" && isShown(t) && at.y() > t.rectFor(area_).bottom()) {
            tabs = t.name; // on the tab shown there, as a single control
            tab = shownTab(t);
            break;
        }
    }
    QList<int> made;
    edit([&](Form &form) {
        made = form.add(g, at);
        for (int i : std::as_const(made)) {
            if (!tabs.isEmpty()) {
                form.controls[i].tabs = tabs;
                form.controls[i].tab = tab;
            }
        }
    });
    if (made.isEmpty()) {
        undo();
        QMessageBox::warning(this, tr("Controls"),
                             tr("There is no room for them: a form has at most %1 controls.").arg(Form::kMaxControls));
        return;
    }
    select(made.first());
    for (int i = 1; i < made.size(); i++) {
        toggleSelect(made[i]);
    }
}

void FormDesigner::place(QPoint at)
{
    QString kind = placing_;
    placing_.clear();
    palette_->clearSelection();
    if (kind.startsWith('/')) {
        placeGroup(kind.mid(1), at);
        return;
    }
    FormControl c = form_.make(kind, at);
    // In a pane's view: in its content, where it shows now.
    QString pane = kind == "pane" ? QString() : paneAt(at);
    if (!pane.isEmpty()) {
        QRect v = Form::paneView(form_.controls[form_.indexOf(pane)], area_);
        c.pane = pane;
        c.r.moveTo(at - v.topLeft() + QPoint(0, paneScroll(pane)));
        c.r.setWidth(qMin(c.r.width(), qMax(1, v.width() - c.r.x())));
    }
    // On a split's side shown there (revision 27): placed from the side's corner.
    for (const FormControl &sp : form_.controls) {
        if (pane.isEmpty() && kind != "split" && sp.kind == "split" && isShown(sp) &&
            sp.rectFor(area_).contains(at)) {
            int side = shownSide(sp);
            if (splitBoth(sp)) {
                side = Form::sideRect(sp, 2, area_).contains(at) ? 2 : 1;
            }
            QRect sr = Form::sideRect(sp, side, area_);
            if (!sr.contains(at)) {
                break; /* on the Back bar */
            }
            c.split = sp.name;
            c.side = side;
            c.r.moveTo(at - sr.topLeft());
            c.r.setWidth(qMin(c.r.width(), qMax(8, sr.width() - c.r.x())));
            break;
        }
    }
    // Below a tab row: on the tab shown there.
    for (const FormControl &t : form_.controls) {
        if (t.kind == "tabs" && kind != "tabs" && at.y() > t.rectFor(area_).bottom()) {
            c.tabs = t.name;
            c.tab = shownTab(t);
            break;
        }
    }
    edit([c](Form &f) { f.controls << c; });
    select(form_.controls.size() - 1);
}

void FormDesigner::edit(const std::function<void(Form &)> &change, const QString &merge)
{
    if (merge.isEmpty() || merge != lastMerge_) {
        undo_.append(form_);
        if (undo_.size() > 200) {
            undo_.removeFirst();
        }
    }
    lastMerge_ = merge;
    redo_.clear();
    change(form_);
    setModified(true);
    refreshGeometry();
    updateProblems();
    canvas_->update();
    emit formChanged();
}

void FormDesigner::undo()
{
    if (undo_.isEmpty()) {
        return;
    }
    redo_.append(form_);
    form_ = undo_.takeLast();
    lastMerge_.clear();
    fixSelection();
    setModified(true);
    buildProps();
    updateProblems();
    canvas_->update();
    emit formChanged();
}

void FormDesigner::redo()
{
    if (redo_.isEmpty()) {
        return;
    }
    undo_.append(form_);
    form_ = redo_.takeLast();
    lastMerge_.clear();
    fixSelection();
    setModified(true);
    buildProps();
    updateProblems();
    canvas_->update();
    emit formChanged();
}

void FormDesigner::removeSelected()
{
    if (multi_.isEmpty()) {
        return;
    }
    QList<int> gone = multi_;
    for (int i : multi_) { // a pane's controls go with it, as on the device
        for (int k = 0; k < form_.controls.size(); k++) {
            if (form_.controls[i].kind == "pane" &&
                form_.controls[k].pane == form_.controls[i].name && !gone.contains(k)) {
                gone << k;
            }
        }
    }
    std::sort(gone.begin(), gone.end(), std::greater<int>());
    QStringList names;
    for (int i : gone) {
        names << form_.controls[i].name;
    }
    select(-1); // before the edit: the indexes are gone after it
    edit([gone, names](Form &f) {
        for (int i : gone) {
            f.controls.remove(i);
        }
        for (FormControl &c : f.controls) {
            if (names.contains(c.tabs)) {
                c.tabs.clear(); // its tab row is gone
            }
            if (names.contains(c.split)) {
                c.split.clear(); // its split is gone: it stays, as on the device
            }
        }
    });
}

void FormDesigner::duplicateSelected()
{
    if (multi_.isEmpty()) {
        return;
    }
    // Copies keep their places relative to each other, 6 pixels down and right.
    QList<int> from = multi_;
    std::sort(from.begin(), from.end());
    QRect all;
    for (int i : from) {
        all |= form_.controls[i].r;
    }
    int dx = qMin(6, Form::kDesign - (all.x() + all.width()));
    int dy = qMin(6, Form::kDesign - (all.y() + all.height()));
    Form scratch = form_;
    QVector<FormControl> copies;
    for (int i : from) {
        FormControl c = form_.controls[i];
        c.name = scratch.freeName(c.kind == "checkbox"       ? "check"
                                  : c.kind == "repeatbutton" ? "repeat"
                                                             : c.kind);
        c.id = scratch.freeId();
        c.r.translate(dx, dy);
        c.props.remove("cell");
        c.props.remove("draw");
        scratch.controls << c; // so the next copy gets another name and id
        copies << c;
    }
    int first = form_.controls.size();
    edit([copies](Form &f) { f.controls << copies; });
    select(-1);
    for (int k = 0; k < copies.size(); k++) {
        multi_ << first + k;
    }
    sel_ = multi_.last();
    buildProps();
    canvas_->update();
}

void FormDesigner::nudge(int dx, int dy)
{
    if (multi_.isEmpty()) {
        return;
    }
    QList<int> which = multi_;
    QMap<int, QRect> rects;
    for (int i : which) {
        rects[i] = form_.controls[i].r;
    }
    clampMove(rects, &dx, &dy);
    edit(
        [which, dx, dy](Form &f) {
            for (int i : which) {
                f.controls[i].r.translate(dx, dy);
            }
        },
        QString("nudge:%1").arg(sel_));
}

void FormDesigner::setShowTabOrder(bool on)
{
    showTabOrder_ = on;
    canvas_->update();
}

// The control to swap with: the next one the keyboard reaches in that direction, among
// the controls written in the same group (tab rows among tab rows, the rest among the
// rest), so that the swap changes the Tab order and nothing else.
static int tabSwapWith(const Form &f, int sel, int dir)
{
    if (sel < 0 || sel >= f.controls.size() || !Form::keyFocusable(f.controls[sel])) {
        return -1;
    }
    bool tabs = f.controls[sel].kind == "tabs";
    for (int i = sel + dir; i >= 0 && i < f.controls.size(); i += dir) {
        const FormControl &c = f.controls[i];
        if ((c.kind == "tabs") == tabs && c.kind != "pane" && c.kind != "split" &&
            Form::keyFocusable(c)) {
            return i;
        }
    }
    return -1;
}

bool FormDesigner::canMoveInTabOrder(int dir) const
{
    return multi_.size() == 1 && tabSwapWith(form_, sel_, dir) >= 0;
}

void FormDesigner::moveInTabOrder(int dir)
{
    if (!canMoveInTabOrder(dir)) {
        return;
    }
    int from = sel_, to = tabSwapWith(form_, sel_, dir);
    edit([from, to](Form &f) {
        FormControl c = f.controls[from];
        f.controls.remove(from);
        f.controls.insert(to, c);
    });
    select(to);
}

int FormDesigner::shownTab(const FormControl &tabs) const
{
    int n = tabs.prop("items").toStringList().size();
    int t = shown_.value(tabs.name, tabs.prop("sel").toInt());
    return qBound(1, t, qMax(1, n));
}

void FormDesigner::showTab(const QString &tabsName, int tab)
{
    int i = form_.indexOf(tabsName);
    if (i < 0 || shownTab(form_.controls[i]) == tab) {
        return;
    }
    shown_[tabsName] = tab;
    for (int i : multi_) {
        if (!isShown(form_.controls[i])) {
            select(-1);
            break;
        }
    }
    canvas_->update();
    emit formChanged();
}

int FormDesigner::shownSide(const FormControl &split) const
{
    return shown_.value(split.name, 1) == 2 ? 2 : 1;
}

void FormDesigner::showSide(const QString &splitName, int side)
{
    int i = form_.indexOf(splitName);
    if (i < 0 || shownSide(form_.controls[i]) == side) {
        return;
    }
    shown_[splitName] = side;
    for (int k : multi_) {
        if (!isShown(form_.controls[k])) {
            select(-1);
            break;
        }
    }
    canvas_->update();
    emit formChanged();
}

bool FormDesigner::splitBoth(const FormControl &split) const
{
    return Form::sideRect(split, 2, area_).y() == split.rectFor(area_).y();
}

const FormControl *FormDesigner::splitOf(const FormControl &c) const
{
    int sp = c.split.isEmpty() ? -1 : form_.indexOf(c.split);
    return sp >= 0 && form_.controls[sp].kind == "split" ? &form_.controls[sp] : nullptr;
}

bool FormDesigner::isShown(const FormControl &c) const
{
    if (const FormControl *sp = splitOf(c)) { // revision 27: its side shown
        if (!isShown(*sp) || (!splitBoth(*sp) && shownSide(*sp) != c.side)) {
            return false;
        }
    }
    if (!c.pane.isEmpty()) { // in sight in its pane, on the pane's tab
        int p = form_.indexOf(c.pane);
        if (p >= 0 && form_.controls[p].kind == "pane") {
            QRect v = Form::paneView(form_.controls[p], area_);
            QRect r = c.r.translated(v.topLeft() - QPoint(0, paneScroll(c.pane)));
            if (!isShown(form_.controls[p]) || !r.intersects(v)) {
                return false;
            }
        }
    }
    if (c.tabs.isEmpty()) {
        return true;
    }
    int t = form_.indexOf(c.tabs);
    return t < 0 || shownTab(form_.controls[t]) == c.tab;
}

QRect FormDesigner::rectOf(int i) const
{
    const FormControl &c = form_.controls[i];
    if (const FormControl *sp = splitOf(c)) { // cut to its side, as the device does
        QRect sr = Form::sideRect(*sp, c.side, area_);
        QRect r = c.r.translated(sr.topLeft());
        r.setWidth(qMax(8, qMin(c.r.width(), sr.width() - c.r.x())));
        r.setHeight(qMax(8, qMin(c.r.height(), sr.height() - c.r.y())));
        return r;
    }
    int p = c.pane.isEmpty() ? -1 : form_.indexOf(c.pane);
    if (p < 0 || form_.controls[p].kind != "pane") {
        return c.rectFor(area_);
    }
    QRect v = Form::paneView(form_.controls[p], area_);
    return c.r.translated(v.topLeft() - QPoint(0, paneScroll(c.pane)));
}

QRect FormDesigner::limitOf(int i) const
{
    const FormControl &c = form_.controls[i];
    if (const FormControl *sp = splitOf(c)) {
        QRect sr = Form::sideRect(*sp, c.side, QSize(Form::kDesign, Form::kDesign));
        return QRect(0, 0, qMax(1, sr.width()), qMax(1, sr.height()));
    }
    int p = c.pane.isEmpty() ? -1 : form_.indexOf(c.pane);
    if (p < 0 || form_.controls[p].kind != "pane") {
        return QRect(0, 0, Form::kDesign, Form::kDesign);
    }
    QRect v = Form::paneView(form_.controls[p], QSize(Form::kDesign, Form::kDesign));
    return QRect(0, 0, qMax(1, v.width()), Form::kPaneMaxY);
}

void FormDesigner::clampMove(const QMap<int, QRect> &rects, int *dx, int *dy) const
{
    for (auto it = rects.begin(); it != rects.end(); ++it) {
        QRect lim = limitOf(it.key()), r = it.value();
        *dx = qBound(lim.left() - r.left(), *dx,
                     qMax(lim.left() - r.left(), lim.right() - r.right()));
        *dy =
            qBound(lim.top() - r.top(), *dy, qMax(lim.top() - r.top(), lim.bottom() - r.bottom()));
    }
}

QString FormDesigner::paneAt(QPoint app) const
{
    for (int i = form_.controls.size() - 1; i >= 0; i--) {
        const FormControl &c = form_.controls[i];
        if (c.kind == "pane" && isShown(c) && Form::paneView(c, area_).contains(app)) {
            return c.name;
        }
    }
    return QString();
}

int FormDesigner::paneScroll(const QString &pane) const
{
    return scroll_.value(pane, 0);
}

void FormDesigner::scrollPane(const QString &pane, int dy)
{
    int p = form_.indexOf(pane);
    if (p < 0) {
        return;
    }
    int most = qMax(0, form_.paneContent(pane) - Form::paneView(form_.controls[p], area_).height());
    int v = qBound(0, paneScroll(pane) + dy, most);
    if (v == paneScroll(pane)) {
        return;
    }
    scroll_[pane] = v;
    for (int i : multi_) {
        if (!isShown(form_.controls[i])) {
            select(-1);
            break;
        }
    }
    canvas_->update();
    emit formChanged();
}

Form FormDesigner::previewForm() const
{
    Form f = form_;
    f.previewScroll = scroll_;
    for (const FormControl &c : form_.controls) {
        if (c.kind == "split" && shownSide(c) == 2) {
            f.previewDetails << c.name;
        }
    }
    for (FormControl &c : f.controls) {
        if (c.kind == "tabs") {
            c.props["sel"] = shownTab(c);
        }
    }
    return f;
}

void FormDesigner::refreshGeometry()
{
    if (sel_ < 0 || sel_ >= form_.controls.size() || !gx_) {
        return;
    }
    const QRect &r = form_.controls[sel_].r;
    QSpinBox *boxes[4] = {gx_, gy_, gw_, gh_};
    int vals[4] = {r.x(), r.y(), r.width(), r.height()};
    for (int k = 0; k < 4; k++) {
        if (boxes[k]->value() != vals[k]) {
            QSignalBlocker b(boxes[k]);
            boxes[k]->setValue(vals[k]);
        }
    }
}

void FormDesigner::setConnected(bool yes)
{
    connect_->setVisible(!yes && project_.isOpen() && project_.lang == Project::Lang::Lua);
}

void FormDesigner::updateProblems()
{
    QStringList p = form_.problems();
    problems_->setText(p.isEmpty() ? QString() : "• " + p.join("\n• "));
    const QString f = formName();
    QString use;
    switch (project_.isOpen() ? project_.lang : Project::Lang::Lua) {
    case Project::Lang::C:
        use = tr("<b>In src/main.c:</b><br><tt>#include \"forms/%1.h\"</tt><br>"
                 "<tt>%1_form_create();</tt> in start()<br>"
                 "<tt>%1_form_control(e-&gt;id, e-&gt;value);</tt> for PDA_EVT_CONTROL<br>"
                 "<tt>%2_NAME</tt> is a control's id.")
                  .arg(f, f.toUpper());
        break;
    case Project::Lang::Rust:
        use = tr("<b>In src/lib.rs:</b><br><tt>forms::%1::create::&lt;App&gt;()?</tt> in start<br>"
                 "<tt>forms::%1::control(self, id, value)</tt> for Event::Control<br>"
                 "<tt>impl forms::%1::Events for App</tt> holds the handlers; "
                 "<tt>forms::%1::NAME</tt> is a control's id.")
                  .arg(f);
        break;
    default:
        use = tr("<b>In main.lua:</b><br><tt>local form = require(\"forms.%1\")</tt><br>"
                 "<tt>form.create(app)</tt> in app.start()<br>"
                 "<tt>if form.control(app, id, value, col) then return end</tt> in app.control<br>"
                 "<tt>form.NAME</tt> is a control's id; handlers are <tt>app.&lt;name&gt;</tt>.")
                  .arg(f);
    }
    hint_->setText(use + " " + tr("%1 of %2 controls.").arg(form_.controls.size()).arg(Form::kMaxControls));
}

void FormDesigner::buildAlignPanel(QFormLayout *form)
{
    form->addRow(new QLabel(tr("<b>%1 controls</b>").arg(multi_.size())));
    auto *note = new QLabel(tr("The others line up with <b>%1</b>, the one chosen last (click "
                               "another of them to choose it). Drag or use the arrows to move "
                               "them all.")
                                .arg(form_.controls[sel_].name));
    note->setWordWrap(true);
    form->addRow(note);
    struct {
        const char *text, *tip;
        Align how;
        int need;
    } acts[] = {
        {QT_TR_NOOP("Left"), QT_TR_NOOP("Line up the left edges"), Align::Left, 2},
        {QT_TR_NOOP("Centre"), QT_TR_NOOP("Line up the centres, across"), Align::HCenter, 2},
        {QT_TR_NOOP("Right"), QT_TR_NOOP("Line up the right edges"), Align::Right, 2},
        {QT_TR_NOOP("Top"), QT_TR_NOOP("Line up the top edges"), Align::Top, 2},
        {QT_TR_NOOP("Middle"), QT_TR_NOOP("Line up the middles, down"), Align::VCenter, 2},
        {QT_TR_NOOP("Bottom"), QT_TR_NOOP("Line up the bottom edges"), Align::Bottom, 2},
        {QT_TR_NOOP("Same width"), QT_TR_NOOP("Make them as wide as the main one"),
         Align::SameWidth, 2},
        {QT_TR_NOOP("Same height"), QT_TR_NOOP("Make them as tall as the main one"),
         Align::SameHeight, 2},
        {QT_TR_NOOP("Spread across"),
         QT_TR_NOOP("Equal gaps between them, left to right (3 or more)"), Align::SpreadH, 3},
        {QT_TR_NOOP("Spread down"),
         QT_TR_NOOP("Equal gaps between them, top to bottom (3 or more)"), Align::SpreadV, 3}};
    auto *grid = new QGridLayout;
    int k = 0;
    for (auto a : acts) {
        auto *b = new QPushButton(tr(a.text));
        b->setToolTip(tr(a.tip));
        b->setEnabled(multi_.size() >= a.need);
        Align how = a.how;
        connect(b, &QPushButton::clicked, this, [this, how]() { align(how); });
        // Rows: left/centre/right, top/middle/bottom, sizes, spreads.
        int row = k < 3 ? 0 : k < 6 ? 1 : k < 8 ? 2 : 3;
        int col = k < 6 ? k % 3 : (k - (k < 8 ? 6 : 8));
        grid->addWidget(b, row, col);
        k++;
    }
    auto *box = new QWidget;
    box->setLayout(grid);
    grid->setContentsMargins(0, 0, 0, 0);
    form->addRow(box);
    auto *more = new QLabel(tr("Delete removes them, Ctrl+D copies them. Right-click for the "
                               "same in a menu."));
    more->setWordWrap(true);
    form->addRow(more);
}

void FormDesigner::buildProps()
{
    emit selectionChanged();
    delete props_->layout();
    qDeleteAll(props_->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly));
    gx_ = gy_ = gw_ = gh_ = nullptr;
    // The fields at the top; the space below them stays empty.
    auto *outer = new QVBoxLayout(props_);
    auto *form = new QFormLayout;
    outer->addLayout(form);
    outer->addStretch(1);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
    propsLayout_ = form;

    if (sel_ < 0) {
        QStringList code = formCodeFiles(project_.isOpen() ? project_.lang : Project::Lang::Lua, formName());
        auto *head = new QLabel(tr("<b>Form</b> forms/%1.form").arg(formName()));
        head->setToolTip(tr("Saving writes its code: %1").arg(code.join(", ")));
        form->addRow(head);
        auto *makes = new QLabel(tr("Code: %1").arg(code.join(", ")));
        makes->setWordWrap(true);
        makes->setEnabled(false);
        form->addRow(makes);
        auto *title = new QLineEdit(form_.title);
        title->setPlaceholderText(tr("(no title)"));
        title->setToolTip(tr("The title tab, set by create()."));
        connect(title, &QLineEdit::textChanged, this,
                [this](const QString &t) { edit([t](Form &f) { f.title = t; }, "title"); });
        form->addRow(tr("Title:"), title);
        auto *help =
            new QLabel(tr("Choose a control on the left and click on the form to place it. "
                          "Drag to move, drag the handles to size; arrows nudge (Shift: 4 "
                          "pixels); Delete removes, Ctrl+D copies, Ctrl+Z undoes. Shift+click "
                          "or drag a box around controls to choose several and line them up. "
                          "Double-click a control to write what it does."));
        help->setWordWrap(true);
        form->addRow(help);
        return;
    }
    if (multi_.size() > 1) {
        buildAlignPanel(form);
        return;
    }
    const int i = sel_;
    const FormControl &c = form_.controls[i];
    const KindDef *k = findKind(c.kind);
    form->addRow(new QLabel(tr("<b>%1</b> (pda.%2)").arg(k->label, c.kind)));

    auto *name = new QLineEdit(c.name);
    name->setToolTip(
        tr("The id's name in the form: form.%1 in your code. A-Z, 0-9 and _.").arg(c.name));
    connect(name, &QLineEdit::editingFinished, this, [this, i, name]() {
        QString old = form_.controls[i].name, n = name->text().trimmed().toUpper();
        if (n == old) {
            return;
        }
        if (!Form::validName(n) || form_.indexOf(n) >= 0) {
            name->setText(old);
            problems_->setText(tr("\"%1\" can't be used: names are A-Z, 0-9 and _, and each is "
                                  "used once.")
                                   .arg(n));
            return;
        }
        name->setText(n);
        edit([i, old, n](Form &f) {
            f.controls[i].name = n;
            for (FormControl &o : f.controls) {
                if (o.tabs == old) {
                    o.tabs = n;
                }
                if (o.pane == old) {
                    o.pane = n;
                }
                if (o.split == old) {
                    o.split = n;
                }
            }
        });
    });
    form->addRow(tr("Name:"), name);
    auto *id = new QSpinBox;
    id->setRange(1, 65535);
    id->setValue(c.id);
    connect(id, &QSpinBox::valueChanged, this, [this, i](int v) {
        edit([i, v](Form &f) { f.controls[i].id = v; }, QString("id:%1").arg(i));
    });
    form->addRow(tr("Id:"), id);

    auto geo = [&](int value, int min, int max, std::function<void(QRect &, int)> set,
                   const char *key) {
        auto *b = new QSpinBox;
        b->setRange(min, max);
        b->setValue(value);
        connect(b, &QSpinBox::valueChanged, this, [this, i, set, key](int v) {
            edit([i, set, v](Form &f) { set(f.controls[i].r, v); },
                 QString("%1:%2").arg(key).arg(i));
        });
        return b;
    };
    QRect lim = limitOf(i);
    gx_ = geo(c.r.x(), 0, lim.right(), [](QRect &r, int v) { r.moveLeft(v); }, "x");
    gy_ = geo(c.r.y(), 0, lim.bottom(), [](QRect &r, int v) { r.moveTop(v); }, "y");
    gw_ = geo(c.r.width(), 1, 240, [](QRect &r, int v) { r.setWidth(v); }, "w");
    gh_ = geo(c.r.height(), 1, 240, [](QRect &r, int v) { r.setHeight(v); }, "h");
    auto *pos = new QHBoxLayout;
    pos->addWidget(gx_);
    pos->addWidget(gy_);
    auto *size = new QHBoxLayout;
    size->addWidget(gw_);
    size->addWidget(gh_);
    form->addRow(tr("x, y:"), pos);
    form->addRow(tr("w, h:"), size);

    auto *hz = new QComboBox;
    hz->addItems({tr("Left edge"), tr("Right edge"), tr("Stretch")});
    hz->setCurrentIndex(c.h);
    auto *vt = new QComboBox;
    vt->addItems({tr("Top edge"), tr("Bottom edge"), tr("Stretch")});
    vt->setCurrentIndex(c.v);
    QString anchorTip =
        tr("On a bigger screen (apps with \"screen\": \"any\" in App Details), what "
           "the control keeps its distance to, or whether it grows.");
    hz->setToolTip(anchorTip);
    vt->setToolTip(anchorTip);
    connect(hz, &QComboBox::activated, this, [this, i](int v) {
        edit([i, v](Form &f) { f.controls[i].h = (FormControl::HAnchor)v; });
    });
    connect(vt, &QComboBox::activated, this, [this, i](int v) {
        edit([i, v](Form &f) { f.controls[i].v = (FormControl::VAnchor)v; });
    });
    form->addRow(tr("Follows:"), hz);
    form->addRow(QString(), vt);

    // On a tab row?
    QStringList rows;
    for (const FormControl &o : form_.controls) {
        if (o.kind == "tabs" && o.name != c.name) {
            rows << o.name;
        }
    }
    if (!rows.isEmpty() && c.kind != "tabs") {
        auto *row = new QComboBox;
        row->addItem(tr("(every tab)"), QString());
        for (const QString &r : rows) {
            row->addItem(r, r);
        }
        row->setCurrentIndex(qMax(0, row->findData(c.tabs)));
        auto *tab = new QSpinBox;
        tab->setRange(1, 16);
        tab->setValue(c.tab);
        tab->setEnabled(!c.tabs.isEmpty());
        connect(row, &QComboBox::activated, this, [this, i, row, tab]() {
            QString r = row->currentData().toString();
            tab->setEnabled(!r.isEmpty());
            edit([i, r](Form &f) { f.controls[i].tabs = r; });
        });
        connect(tab, &QSpinBox::valueChanged, this, [this, i](int v) {
            edit([i, v](Form &f) { f.controls[i].tab = v; }, QString("tab:%1").arg(i));
        });
        auto *tl = new QHBoxLayout;
        tl->addWidget(row, 1);
        tl->addWidget(tab);
        form->addRow(tr("On tab:"), tl);
    }

    // In a scroll pane? Moving it in or out keeps it where it shows now.
    QStringList panes;
    for (const FormControl &o : form_.controls) {
        if (o.kind == "pane") {
            panes << o.name;
        }
    }
    if (!panes.isEmpty() && c.kind != "pane") {
        auto *pane = new QComboBox;
        pane->addItem(tr("(none)"), QString());
        for (const QString &n : panes) {
            pane->addItem(n, n);
        }
        pane->setCurrentIndex(qMax(0, pane->findData(c.pane)));
        connect(pane, &QComboBox::activated, this, [this, i, pane]() {
            QString to = pane->currentData().toString();
            QRect shown = rectOf(i);
            QPoint origin;
            if (!to.isEmpty()) {
                QRect v = Form::paneView(form_.controls[form_.indexOf(to)], area_);
                origin = v.topLeft() - QPoint(0, paneScroll(to));
            }
            QRect r = shown.translated(-origin);
            r.moveLeft(qMax(0, r.x()));
            r.moveTop(qMax(0, r.y()));
            edit([i, to, r](Form &f) {
                f.controls[i].pane = to;
                f.controls[i].r = r;
            });
            buildProps(); // its x, y limits change
        });
        form->addRow(tr("In pane:"), pane);
    }

    // Revision 27: a split shows one side here; a control may sit on a side.
    if (c.kind == "split") {
        auto *sideShown = new QComboBox;
        sideShown->addItem(tr("List (side 1)"), 1);
        sideShown->addItem(tr("Details (side 2)"), 2);
        sideShown->setCurrentIndex(shownSide(c) - 1);
        sideShown->setEnabled(!splitBoth(c));
        connect(sideShown, &QComboBox::activated, this, [this, sideShown, name = c.name]() {
            showSide(name, sideShown->currentData().toInt());
        });
        form->addRow(tr("Shown here:"), sideShown);
    }
    QStringList splits;
    for (const FormControl &o : form_.controls) {
        if (o.kind == "split") {
            splits << o.name;
        }
    }
    if (!splits.isEmpty() && c.kind != "split" && c.pane.isEmpty()) {
        auto *sp = new QComboBox;
        sp->addItem(tr("(none)"), QString());
        for (const QString &n : splits) {
            sp->addItem(n, n);
        }
        sp->setCurrentIndex(qMax(0, sp->findData(c.split)));
        auto *side = new QSpinBox;
        side->setRange(1, 2);
        side->setValue(c.side);
        side->setEnabled(!c.split.isEmpty());
        // Moving it on or off a side, or to the other side, keeps its place in the side.
        auto move = [this, i](const QString &to, int sd) {
            QRect shown = rectOf(i);
            QRect r = shown;
            if (!to.isEmpty()) {
                QRect sr = Form::sideRect(form_.controls[form_.indexOf(to)], sd, area_);
                r = form_.controls[i].split.isEmpty() ? shown.translated(-sr.topLeft())
                                                      : form_.controls[i].r;
            }
            r.moveLeft(qMax(0, r.x()));
            r.moveTop(qMax(0, r.y()));
            edit([i, to, sd, r](Form &f) {
                f.controls[i].split = to;
                f.controls[i].side = sd;
                f.controls[i].r = r;
            });
            if (!to.isEmpty()) {
                showSide(to, sd);
            }
            buildProps(); // its x, y limits change
        };
        connect(sp, &QComboBox::activated, this, [sp, side, move]() {
            move(sp->currentData().toString(), side->value());
        });
        connect(side, &QSpinBox::valueChanged, this, [sp, move](int v) {
            move(sp->currentData().toString(), v);
        });
        auto *sl = new QHBoxLayout;
        sl->addWidget(sp, 1);
        sl->addWidget(side);
        form->addRow(tr("On side:"), sl);
    }

    // The kind's own fields.
    for (const PropDef &p : k->props) {
        QString key = p.key, merge = QString("%1:%2").arg(p.key).arg(i);
        QVariant v = c.prop(key);
        // Text-sized controls keep their default size in step with text and font.
        auto setProp = [this, i, key, merge](const QVariant &nv) {
            edit(
                [i, key, nv](Form &f) {
                    FormControl &fc = f.controls[i];
                    bool wasDefault = fc.r.size() == Form::defaultSize(fc);
                    fc.props[key] = nv;
                    if (wasDefault && (key == "text" || key == "font" || key == "style")) {
                        fc.r.setSize(Form::defaultSize(fc));
                    }
                    // A chomp bar draws characters: give it the font's height.
                    int ch = pda_font_height(PDA_FONT_STD) + 3;
                    if (key == "style" && fc.kind == "progress" && nv.toString() == "chomp" &&
                        fc.r.height() < ch) {
                        fc.r.setHeight(ch);
                    }
                },
                merge);
        };
        switch (p.type) {
        case PropType::Text: {
            auto *e = new QLineEdit(v.toString());
            connect(e, &QLineEdit::textChanged, this, [setProp](const QString &t) { setProp(t); });
            form->addRow(p.label + ":", e);
            break;
        }
        case PropType::LongText: {
            auto *e = new QPlainTextEdit(v.toString());
            e->setMinimumHeight(120);
            connect(e, &QPlainTextEdit::textChanged, this,
                    [setProp, e]() { setProp(e->toPlainText()); });
            form->addRow(p.label + ":", e);
            break;
        }
        case PropType::Int: {
            auto *s = new QSpinBox;
            s->setRange(p.max > p.min ? p.min : -100000, p.max > p.min ? p.max : 100000);
            s->setValue(v.toInt());
            connect(s, &QSpinBox::valueChanged, this, [setProp](int n) { setProp(n); });
            form->addRow(p.label + ":", s);
            break;
        }
        case PropType::Bool: {
            auto *b = new QCheckBox(p.label);
            b->setChecked(v.toBool());
            connect(b, &QCheckBox::toggled, this, [setProp](bool on) { setProp(on); });
            form->addRow(QString(), b);
            break;
        }
        case PropType::Choice: {
            auto *cb = new QComboBox;
            cb->addItems(p.choices);
            cb->setCurrentText(v.toString());
            connect(cb, &QComboBox::currentTextChanged, this,
                    [setProp](const QString &t) { setProp(t); });
            form->addRow(p.label + ":", cb);
            break;
        }
        case PropType::Items: {
            auto *e = new QPlainTextEdit(v.toStringList().join("\n"));
            e->setToolTip(tr("One per line."));
            e->setFixedHeight(80);
            connect(e, &QPlainTextEdit::textChanged, this, [setProp, e]() {
                QStringList l = e->toPlainText().split('\n');
                while (!l.isEmpty() && l.last().isEmpty()) {
                    l.removeLast();
                }
                setProp(l);
            });
            form->addRow(p.label + ":", e);
            break;
        }
        case PropType::IntList: {
            QStringList s;
            for (const QVariant &n : v.toList()) {
                s << QString::number(n.toInt());
            }
            auto *e = new QLineEdit(s.join(", "));
            e->setPlaceholderText(tr("e.g. 80, 0"));
            connect(e, &QLineEdit::textChanged, this, [setProp](const QString &t) {
                QVariantList l;
                for (const QString &part : t.split(',', Qt::SkipEmptyParts)) {
                    bool ok;
                    int n = part.trimmed().toInt(&ok);
                    if (ok) {
                        l << n;
                    }
                }
                setProp(l);
            });
            form->addRow(p.label + ":", e);
            break;
        }
        case PropType::Bitmap: {
            QByteArray bits = v.toByteArray();
            int bw = c.prop("width").toInt() > 0 ? c.prop("width").toInt()
                                                 : qMin(c.r.width(), PbmIcon::kMaxImage);
            int bh = c.prop("height").toInt() > 0 ? c.prop("height").toInt()
                                                  : qMin(c.r.height(), PbmIcon::kMaxImage);
            auto *b = new QPushButton(bits.isEmpty() ? tr("Draw...")
                                                     : tr("Edit (%1 × %2)...").arg(bw).arg(bh));
            b->setToolTip(tr("Draw the image (1 bit). It is shown in the middle of the control."));
            connect(b, &QPushButton::clicked, this, [this, i, bits, bw, bh]() {
                IconEditor dlg(PbmIcon::fromBits(bits, bw, bh), this);
                if (dlg.exec() != QDialog::Accepted) {
                    return;
                }
                PbmIcon img = dlg.canvas()->icon();
                edit([i, img](Form &f) {
                    FormControl &fc = f.controls[i];
                    fc.props["bits"] = img.toBits();
                    fc.props["width"] = img.width();
                    fc.props["height"] = img.height();
                    // Grow the control to hold the image.
                    fc.r.setWidth(qMax(fc.r.width(), img.width()));
                    fc.r.setHeight(qMax(fc.r.height(), img.height()));
                });
                // Not now: this button is in the panel being rebuilt.
                QTimer::singleShot(0, this, &FormDesigner::buildProps);
            });
            form->addRow(p.label + ":", b);
            break;
        }
        case PropType::Handler: {
            auto *e = new QLineEdit(v.toString());
            e->setPlaceholderText(key + "_" + c.name.toLower());
            e->setToolTip(tr("The function the device calls to draw: in Lua app.<name> (the table "
                             "passed to create()), in C a function of yours, in Rust a function "
                             "in the form's Events (it has no self)."));
            connect(e, &QLineEdit::textChanged, this, [setProp](const QString &t) {
                static const QRegularExpression re("^[A-Za-z_][A-Za-z0-9_]*$");
                if (t.isEmpty() || re.match(t).hasMatch()) {
                    setProp(t);
                }
            });
            form->addRow(p.label + ":", e);
            break;
        }
        }
    }
    // Events: the handler the dispatcher calls (formcode.h)
    auto *evHead = new QLabel(tr("<b>Events</b>"));
    form->addRow(evHead);
    if (const EventDef *ev = eventFor(c.kind)) {
        QString def = c.name.toLower() + "_" + ev->verb;
        auto *h = new QLineEdit(c.handler);
        h->setPlaceholderText(def);
        h->setToolTip(tr("What runs when the control is %1: a function you write (%2). Leave it "
                         "empty for %3.")
                          .arg(ev->verb,
                               project_.lang == Project::Lang::C      ? tr("C: on_<name>")
                               : project_.lang == Project::Lang::Rust ? tr("Rust: a method of the form's Events")
                                                                      : tr("Lua: app.<name>"),
                               def));
        connect(h, &QLineEdit::textChanged, this, [this, i](const QString &t) {
            static const QRegularExpression re("^[a-z_][a-z0-9_]{0,40}$");
            if (t.isEmpty() || re.match(t).hasMatch()) {
                edit([i, t](Form &f) { f.controls[i].handler = t; }, QString("handler:%1").arg(i));
            }
        });
        auto *go = new QPushButton(tr("Go to Code"));
        go->setToolTip(tr("Opens the handler in your code, adding it if it isn't there (or "
                          "double-click the control)."));
        connect(go, &QPushButton::clicked, this, [this, i]() { emit handlerRequested(i); });
        auto *hl = new QHBoxLayout;
        hl->addWidget(h, 1);
        hl->addWidget(go);
        form->addRow(tr("When %1:").arg(ev->verb), hl);
    } else {
        auto *none = new QLabel(tr("It sends no events."));
        none->setEnabled(false);
        form->addRow(none);
    }

    auto *del = new QPushButton(tr("Remove"));
    connect(del, &QPushButton::clicked, this, &FormDesigner::removeSelected);
    auto *dup = new QPushButton(tr("Copy"));
    connect(dup, &QPushButton::clicked, this, &FormDesigner::duplicateSelected);
    auto *bl = new QHBoxLayout;
    bl->addWidget(dup);
    bl->addWidget(del);
    form->addRow(bl);
}
