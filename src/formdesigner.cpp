// formdesigner.cpp — the form designer.
#include "formdesigner.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QShortcut>
#include <QSpinBox>
#include <QSplitter>
#include <QTimer>
#include <QVBoxLayout>

#include "iconeditor.h"
#include "pbmicon.h"
#include "simdevice.h"

namespace
{
const QColor kOutline(0, 110, 210, 110);
const QColor kSelect(0, 110, 210);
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

QSize FormCanvas::sizeHint() const
{
    return d_->area() * 2 + QSize(24, 24);
}

void FormCanvas::setLive(bool live)
{
    live_ = live;
    update();
}

int FormCanvas::zoom() const
{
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
    if (s < 0) {
        return -1;
    }
    QRect r = toWidget(d_->form().controls[s].rectFor(d_->area()));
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
        QRect r = toWidget(cs[i].rectFor(a));
        if (!showFrame) {
            p.setPen(Qt::black);
            p.drawRect(r.adjusted(0, 0, -1, -1));
            p.setFont(QFont(font().family(), 8));
            QString t = cs[i].prop("text").toString();
            p.drawText(r, Qt::AlignCenter, t.isEmpty() ? cs[i].kind : t);
        }
        if (i != d_->selected()) {
            p.setPen(QPen(kOutline, 1, Qt::DotLine));
            p.drawRect(r.adjusted(-1, -1, 0, 0));
        }
    }
    int s = d_->selected();
    if (s >= 0 && s < cs.size()) {
        QRect r = toWidget(cs[s].rectFor(a)).adjusted(-1, -1, 0, 0);
        p.setPen(QPen(kSelect, 2));
        p.drawRect(r);
        p.setPen(kSelect);
        p.setBrush(Qt::white);
        QPoint pts[8] = {r.topLeft(),     {r.center().x(), r.top()},
                         r.topRight(),    {r.right(), r.center().y()},
                         r.bottomRight(), {r.center().x(), r.bottom()},
                         r.bottomLeft(),  {r.left(), r.center().y()}};
        for (QPoint pt : pts) {
            p.drawRect(QRect(pt - QPoint(3, 3), QSize(6, 6)));
        }
        // Name and place, above the control.
        QString label = QString("%1  %2,%3  %4×%5")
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
            if (d_->isShown(cs[i]) && cs[i].rectFor(d_->area()).contains(ap)) {
                hit = i;
            }
        }
        // A click on a tab row also shows that tab (tabs share the row's width).
        if (hit >= 0 && cs[hit].kind == "tabs") {
            QRect tr = cs[hit].rectFor(d_->area());
            int n = qMax(1, (int)cs[hit].prop("items").toStringList().size());
            d_->showTab(cs[hit].name,
                        1 + qBound(0, (ap.x() - tr.x()) * n / qMax(1, tr.width()), n - 1));
        }
        d_->select(hit);
        drag_ = hit >= 0 ? Move : None;
    }
    if (drag_ != None) {
        pressApp_ = ap;
        pressRect_ = d_->form().controls[d_->selected()].r;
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
    const int D = Form::kDesign;
    if (drag_ == Move) {
        r.moveTo(qBound(0, r.x() + dlt.x(), qMax(0, D - r.width())),
                 qBound(0, r.y() + dlt.y(), qMax(0, D - r.height())));
    } else {
        int l = r.left(), t = r.top(), ri = r.right(), b = r.bottom();
        bool left = handle_ == 0 || handle_ == 6 || handle_ == 7;
        bool right = handle_ == 2 || handle_ == 3 || handle_ == 4;
        bool top = handle_ == 0 || handle_ == 1 || handle_ == 2;
        bool bottom = handle_ == 4 || handle_ == 5 || handle_ == 6;
        if (left) {
            l = qBound(0, l + dlt.x(), ri - 3);
        }
        if (right) {
            ri = qBound(l + 3, ri + dlt.x(), D - 1);
        }
        if (top) {
            t = qBound(0, t + dlt.y(), b - 3);
        }
        if (bottom) {
            b = qBound(t + 3, b + dlt.y(), D - 1);
        }
        r = QRect(QPoint(l, t), QPoint(ri, b));
    }
    int i = d_->selected();
    QString key = QString("drag:%1:%2").arg(i).arg(pressApp_.x() * 1000 + pressApp_.y());
    d_->edit([i, r](Form &f) { f.controls[i].r = r; }, key);
}

void FormCanvas::mouseReleaseEvent(QMouseEvent *)
{
    drag_ = None;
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
    auto *left = new QWidget;
    auto *ll = new QVBoxLayout(left);
    ll->setContentsMargins(0, 0, 0, 0);
    ll->addWidget(new QLabel(tr("Controls")));
    ll->addWidget(palette_, 1);
    left->setMaximumWidth(150);

    canvas_ = new FormCanvas(this, device);

    props_ = new QWidget;
    auto *scroll = new QScrollArea;
    scroll->setWidget(props_);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    problems_ = new QLabel;
    problems_->setWordWrap(true);
    problems_->setStyleSheet("color: #b03a00");
    hint_ = new QLabel;
    hint_->setWordWrap(true);
    hint_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *right = new QWidget;
    auto *rl = new QVBoxLayout(right);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->addWidget(scroll, 1);
    rl->addWidget(problems_);
    rl->addWidget(hint_);
    right->setMinimumWidth(260);

    auto *split = new QSplitter;
    split->addWidget(left);
    split->addWidget(canvas_);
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
}

QString FormDesigner::formName() const
{
    return QFileInfo(path_).completeBaseName();
}

bool FormDesigner::load(QString *error)
{
    QFile f(path_);
    if (!f.open(QIODevice::ReadOnly)) {
        *error = tr("Cannot open %1.").arg(path_);
        return false;
    }
    QByteArray src = f.readAll();
    if (!Form::isGenerated(src)) {
        *error = tr("%1 wasn't made by the form designer.").arg(QFileInfo(path_).fileName());
        return false;
    }
    Form form;
    if (!Form::fromLua(src, &form, error)) {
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
    QFile f(path_);
    QByteArray data = form_.toLua(formName());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(data) != data.size()) {
        *error = tr("Cannot save %1.").arg(path_);
        return false;
    }
    setModified(false);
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
        canvas_->updateGeometry();
        canvas_->update();
    }
}

void FormDesigner::select(int index)
{
    placing_.clear();
    palette_->clearSelection();
    sel_ = index >= 0 && index < form_.controls.size() ? index : -1;
    lastMerge_.clear();
    buildProps();
    canvas_->update();
}

void FormDesigner::place(QPoint at)
{
    QString kind = placing_;
    placing_.clear();
    palette_->clearSelection();
    FormControl c = form_.make(kind, at);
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
    if (sel_ >= form_.controls.size()) {
        sel_ = -1;
    }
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
    if (sel_ >= form_.controls.size()) {
        sel_ = -1;
    }
    setModified(true);
    buildProps();
    updateProblems();
    canvas_->update();
    emit formChanged();
}

void FormDesigner::removeSelected()
{
    if (sel_ < 0) {
        return;
    }
    int i = sel_;
    QString name = form_.controls[i].name;
    select(-1); // before the edit: the index is gone after it
    edit([i, name](Form &f) {
        f.controls.remove(i);
        for (FormControl &c : f.controls) {
            if (c.tabs == name) {
                c.tabs.clear(); // its tab row is gone
            }
        }
    });
}

void FormDesigner::duplicateSelected()
{
    if (sel_ < 0) {
        return;
    }
    FormControl c = form_.controls[sel_];
    c.name = form_.freeName(c.kind == "checkbox"       ? "check"
                            : c.kind == "repeatbutton" ? "repeat"
                                                       : c.kind);
    c.id = form_.freeId();
    c.r.translate(6, 6);
    c.r.moveLeft(qMin(c.r.x(), qMax(0, Form::kDesign - c.r.width())));
    c.r.moveTop(qMin(c.r.y(), qMax(0, Form::kDesign - c.r.height())));
    if (c.props.contains("cell") || c.props.contains("draw")) {
        c.props.remove("cell");
        c.props.remove("draw");
    }
    edit([c](Form &f) { f.controls << c; });
    select(form_.controls.size() - 1);
}

void FormDesigner::nudge(int dx, int dy)
{
    if (sel_ < 0) {
        return;
    }
    int i = sel_;
    edit(
        [i, dx, dy](Form &f) {
            QRect &r = f.controls[i].r;
            r.moveTo(qBound(0, r.x() + dx, qMax(0, Form::kDesign - r.width())),
                     qBound(0, r.y() + dy, qMax(0, Form::kDesign - r.height())));
        },
        QString("nudge:%1").arg(i));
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
    if (sel_ >= 0 && !isShown(form_.controls[sel_])) {
        select(-1);
    }
    canvas_->update();
    emit formChanged();
}

bool FormDesigner::isShown(const FormControl &c) const
{
    if (c.tabs.isEmpty()) {
        return true;
    }
    int t = form_.indexOf(c.tabs);
    return t < 0 || shownTab(form_.controls[t]) == c.tab;
}

Form FormDesigner::previewForm() const
{
    Form f = form_;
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

void FormDesigner::updateProblems()
{
    QStringList p = form_.problems();
    problems_->setText(p.isEmpty() ? QString() : "• " + p.join("\n• "));
    hint_->setText(tr("<b>In main.lua:</b><br><tt>local form = require(\"forms.%1\")</tt><br>"
                      "<tt>function app.start() form.create(on) end</tt><br>"
                      "<tt>form.NAME</tt> is a control's id; <tt>on</tt> holds the functions "
                      "tables and gadgets name. %2 of %3 controls.")
                       .arg(formName())
                       .arg(form_.controls.size())
                       .arg(Form::kMaxControls));
}

void FormDesigner::buildProps()
{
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
        auto *head = new QLabel(tr("<b>Form</b> forms/%1.lua").arg(formName()));
        form->addRow(head);
        auto *title = new QLineEdit(form_.title);
        title->setPlaceholderText(tr("(no title)"));
        title->setToolTip(tr("The title tab, set by create()."));
        connect(title, &QLineEdit::textChanged, this,
                [this](const QString &t) { edit([t](Form &f) { f.title = t; }, "title"); });
        form->addRow(tr("Title:"), title);
        auto *help =
            new QLabel(tr("Choose a control on the left and click on the form to place it. "
                          "Drag to move, drag the handles to size; arrows nudge (Shift: 4 "
                          "pixels); Delete removes, Ctrl+D copies, Ctrl+Z undoes."));
        help->setWordWrap(true);
        form->addRow(help);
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
    gx_ = geo(c.r.x(), 0, 239, [](QRect &r, int v) { r.moveLeft(v); }, "x");
    gy_ = geo(c.r.y(), 0, 239, [](QRect &r, int v) { r.moveTop(v); }, "y");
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
                    if (wasDefault && (key == "text" || key == "font")) {
                        fc.r.setSize(Form::defaultSize(fc));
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
            e->setToolTip(tr("The function in `on` (passed to create()) that the device calls."));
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
    auto *del = new QPushButton(tr("Remove"));
    connect(del, &QPushButton::clicked, this, &FormDesigner::removeSelected);
    auto *dup = new QPushButton(tr("Copy"));
    connect(dup, &QPushButton::clicked, this, &FormDesigner::duplicateSelected);
    auto *bl = new QHBoxLayout;
    bl->addWidget(dup);
    bl->addWidget(del);
    form->addRow(bl);
}
