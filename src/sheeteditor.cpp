// sheeteditor.cpp — the sprite editor (sheeteditor.h).
#include "sheeteditor.h"

#include <QAction>
#include <QCheckBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImageReader>
#include <QImageWriter>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

using namespace tiled;

namespace {
class Snapshot : public QUndoCommand
{
  public:
    Snapshot(SheetEditor *ed, const Tileset &t0, const QImage &i0, const Tileset &t1, const QImage &i1,
             const QString &what)
        : QUndoCommand(what), ed_(ed), t0_(t0), t1_(t1), i0_(i0), i1_(i1)
    {
    }
    void undo() override
    {
        ed_->restore(t0_, i0_);
    }
    void redo() override
    {
        if (first_) {
            first_ = false;
            return;
        }
        ed_->restore(t1_, i1_);
    }

  private:
    SheetEditor *ed_;
    Tileset t0_, t1_;
    QImage i0_, i1_;
    bool first_ = true;
};

void checker(QPainter &p, const QRect &r, int step)
{
    p.fillRect(r, QColor(250, 250, 250));
    for (int y = r.top(); y < r.bottom(); y += step) {
        for (int x = r.left(); x < r.right(); x += step) {
            if (((x - r.left()) / step + (y - r.top()) / step) % 2) {
                p.fillRect(QRect(x, y, step, step).intersected(r), QColor(225, 225, 225));
            }
        }
    }
}
} // namespace

QList<QColor> SheetEditor::colors()
{
    // the panel's eight (palette index: red 4, green 2, blue 1)
    return {QColor(0, 0, 0),     QColor(0, 0, 255),   QColor(0, 255, 0),   QColor(0, 255, 255),
            QColor(255, 0, 0),   QColor(255, 0, 255), QColor(255, 255, 0), QColor(255, 255, 255)};
}

// ---- The big frame -------------------------------------------------------------------------

FrameCanvas::FrameCanvas(SheetEditor *ed) : QWidget(ed), ed_(ed)
{
    setMouseTracking(true);
    setMinimumSize(200, 200);
}

int FrameCanvas::cell() const
{
    const Tileset &ts = ed_->ts_;
    return qMax(1, qMin((width() - 16) / qMax(1, ts.tileW), (height() - 16) / qMax(1, ts.tileH)));
}

QPoint FrameCanvas::origin() const
{
    const Tileset &ts = ed_->ts_;
    int c = cell();
    return QPoint((width() - ts.tileW * c) / 2, (height() - ts.tileH * c) / 2);
}

QPoint FrameCanvas::pixelAt(QPoint w) const
{
    QPoint d = w - origin();
    int c = cell();
    return QPoint(d.x() < 0 ? -1 : d.x() / c, d.y() < 0 ? -1 : d.y() / c);
}

void FrameCanvas::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), palette().dark());
    const Tileset &ts = ed_->ts_;
    int c = cell();
    QRect area(origin(), QSize(ts.tileW, ts.tileH) * c);
    checker(p, area, qMax(4, c));
    QRect src = ed_->frameRect(ed_->frame_);
    if (src.isNull()) {
        return;
    }
    if (ed_->onion_ && ed_->frame_ > 0) { // the frame before, faint
        p.setOpacity(0.25);
        p.drawImage(area, ed_->img_, ed_->frameRect(ed_->frame_ - 1));
        p.setOpacity(1);
    }
    p.drawImage(area, ed_->img_, src);
    if (c >= 6) { // a pixel grid
        p.setPen(QColor(0, 0, 0, 30));
        for (int x = 0; x <= ts.tileW; x++) {
            p.drawLine(area.left() + x * c, area.top(), area.left() + x * c, area.bottom());
        }
        for (int y = 0; y <= ts.tileH; y++) {
            p.drawLine(area.left(), area.top() + y * c, area.right(), area.top() + y * c);
        }
    }
    QRect box = ed_->boxDraft_.isValid() ? ed_->boxDraft_ : ed_->ts_.tileOr(ed_->frame_).box;
    if (!box.isEmpty()) {
        p.setPen(QPen(QColor(230, 40, 40), 2, Qt::DashLine));
        p.setBrush(QColor(230, 40, 40, 30));
        p.drawRect(QRect(area.topLeft() + box.topLeft() * c, box.size() * c));
    }
    p.setPen(palette().mid().color());
    p.setBrush(Qt::NoBrush);
    p.drawRect(area.adjusted(-1, -1, 0, 0));
}

void FrameCanvas::mousePressEvent(QMouseEvent *e)
{
    QPoint px = pixelAt(e->pos());
    if (ed_->tool_ == SheetEditor::Box) {
        ed_->boxFrom_ = px;
        ed_->boxDraft_ = QRect(px, QSize(1, 1)).intersected(QRect(0, 0, ed_->ts_.tileW, ed_->ts_.tileH));
        update();
        return;
    }
    if (e->button() == Qt::RightButton) { // takes the colour there
        SheetEditor::Tool was = ed_->tool_;
        ed_->tool_ = SheetEditor::Picker;
        ed_->drawPixel(px);
        ed_->tool_ = was;
        return;
    }
    ed_->begin();
    ed_->drawPixel(px);
}

void FrameCanvas::mouseMoveEvent(QMouseEvent *e)
{
    if (!(e->buttons() & Qt::LeftButton)) {
        return;
    }
    QPoint px = pixelAt(e->pos());
    if (ed_->tool_ == SheetEditor::Box && ed_->boxFrom_.x() >= 0) {
        ed_->boxDraft_ =
            QRect(ed_->boxFrom_, px).normalized().intersected(QRect(0, 0, ed_->ts_.tileW, ed_->ts_.tileH));
        update();
    } else if (ed_->tool_ == SheetEditor::Pencil || ed_->tool_ == SheetEditor::Eraser) {
        ed_->drawPixel(px);
    }
}

void FrameCanvas::mouseReleaseEvent(QMouseEvent *)
{
    if (ed_->tool_ == SheetEditor::Box && ed_->boxFrom_.x() >= 0) {
        QRect b = ed_->boxDraft_;
        ed_->boxFrom_ = QPoint(-1, -1);
        ed_->boxDraft_ = QRect();
        ed_->setBox(b);
        return;
    }
    ed_->end(SheetEditor::tr("Draw"));
}

// ---- The strip of frames -------------------------------------------------------------------

FrameStrip::FrameStrip(SheetEditor *ed) : QWidget(ed), ed_(ed)
{
}

int FrameStrip::scale() const
{
    return ed_->ts_.tileW <= 24 ? 2 : 1;
}

QSize FrameStrip::sizeHint() const
{
    const Tileset &ts = ed_->ts_;
    int s = scale(), cols = qMax(1, ts.columns);
    int rows = (ts.count + cols - 1) / cols;
    return QSize(cols * (ts.tileW * s + 4) + 4, qMax(1, rows) * (ts.tileH * s + 16) + 4);
}

int FrameStrip::frameAt(QPoint p) const
{
    const Tileset &ts = ed_->ts_;
    int s = scale(), cols = qMax(1, ts.columns);
    int c = (p.x() - 4) / (ts.tileW * s + 4), r = (p.y() - 4) / (ts.tileH * s + 16);
    int f = r * cols + c;
    return c >= 0 && c < cols && r >= 0 && f < ts.count ? f : -1;
}

void FrameStrip::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), palette().base());
    const Tileset &ts = ed_->ts_;
    int s = scale(), cols = qMax(1, ts.columns);
    QFont f = p.font();
    f.setPixelSize(10);
    p.setFont(f);
    QSet<int> inAnim;
    for (const Tile &t : ts.tiles) {
        for (const Frame &fr : t.anim) {
            inAnim.insert(fr.tile);
        }
    }
    for (int i = 0; i < ts.count; i++) {
        QRect at(4 + (i % cols) * (ts.tileW * s + 4), 4 + (i / cols) * (ts.tileH * s + 16), ts.tileW * s, ts.tileH * s);
        checker(p, at, 4);
        p.drawImage(at, ed_->img_, ts.tileRect(i));
        if (i == ed_->frame_) {
            p.setPen(QPen(palette().highlight().color(), 2));
            p.drawRect(at.adjusted(-1, -1, 1, 1));
        }
        p.setPen(inAnim.contains(i) ? palette().highlight().color() : palette().text().color());
        p.drawText(QRect(at.left(), at.bottom() + 1, at.width(), 13), Qt::AlignCenter, QString::number(i));
    }
}

void FrameStrip::mousePressEvent(QMouseEvent *e)
{
    int f = frameAt(e->pos());
    if (f >= 0) {
        ed_->setFrame(f);
    }
}

// ---- The editor ----------------------------------------------------------------------------

SheetEditor::SheetEditor(const QString &path, QWidget *parent) : GameDoc(parent), path_(path)
{
    build();
    connect(&undo_, &QUndoStack::cleanChanged, this, [this](bool clean) { emit modifiedChanged(!clean); });
}

bool SheetEditor::create(const QString &tsj, int fw, int fh, int cols, int rows, QString *err)
{
    QString png = tsj.left(tsj.size() - QFileInfo(tsj).suffix().size() - 1) + ".png";
    QImage img(fw * cols, fh * rows, QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    if (QFileInfo::exists(png) || !img.save(png, "PNG")) {
        *err = tr("%1 can't be written.").arg(QFileInfo(png).fileName());
        return false;
    }
    Tileset ts;
    ts.name = QFileInfo(tsj).baseName();
    ts.image = QFileInfo(png).fileName();
    ts.imageW = img.width();
    ts.imageH = img.height();
    ts.tileW = fw;
    ts.tileH = fh;
    ts.recount();
    return ts.save(tsj, err);
}

bool SheetEditor::isModified() const
{
    return !undo_.isClean();
}

QString SheetEditor::imagePath() const
{
    return QDir(QFileInfo(path_).absolutePath()).filePath(ts_.image);
}

bool SheetEditor::load(QString *err)
{
    Tileset ts;
    if (!ts.load(path_, err)) {
        return false;
    }
    if (ts.image.isEmpty()) {
        *err = tr("The tileset has no picture.");
        return false;
    }
    ts_ = ts;
    QImageReader r(imagePath());
    QImage img = r.read();
    if (img.isNull()) {
        *err = tr("%1 can't be read.").arg(ts_.image);
        return false;
    }
    img_ = img.convertToFormat(QImage::Format_ARGB32);
    ts_.imageW = img_.width();
    ts_.imageH = img_.height();
    if (ts_.columns <= 0) {
        ts_.recount();
    }
    frame_ = 0;
    undo_.clear();
    edited();
    refreshAnims();
    return true;
}

bool SheetEditor::save(QString *err)
{
    QSaveFile f(imagePath());
    if (!f.open(QIODevice::WriteOnly) || !img_.save(&f, "PNG") || !f.commit()) {
        *err = tr("%1 can't be written.").arg(ts_.image);
        return false;
    }
    Tileset ts = ts_;
    ts.tidy();
    if (!ts.save(path_, err)) {
        return false;
    }
    undo_.setClean();
    emit saved();
    return true;
}

void SheetEditor::build()
{
    auto *top = new QVBoxLayout(this);
    top->setContentsMargins(0, 0, 0, 0);
    top->setSpacing(0);
    auto *bar = new QToolBar(this);
    bar->setToolButtonStyle(Qt::ToolButtonTextOnly);
    struct T {
        Tool tool;
        const char *name, *tip;
        Qt::Key key;
    };
    const T tools[] = {
        {Pencil, QT_TR_NOOP("Pencil"), QT_TR_NOOP("Draw in the chosen colour (B; the right button takes a colour)"), Qt::Key_B},
        {Eraser, QT_TR_NOOP("Eraser"), QT_TR_NOOP("Make pixels clear (E)"), Qt::Key_E},
        {Fill, QT_TR_NOOP("Fill"), QT_TR_NOOP("Fill an area of one colour (G)"), Qt::Key_G},
        {Picker, QT_TR_NOOP("Pick"), QT_TR_NOOP("Take a colour from the frame (I)"), Qt::Key_I},
        {Box, QT_TR_NOOP("Box"), QT_TR_NOOP("Drag the frame's collision box (pda.frame_box, pda.move) (X)"), Qt::Key_X},
    };
    for (const T &t : tools) {
        QAction *a = bar->addAction(tr(t.name));
        a->setCheckable(true);
        a->setToolTip(tr(t.tip));
        a->setShortcut(QKeySequence(t.key));
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        Tool which = t.tool;
        connect(a, &QAction::triggered, this, [this, which]() { setTool(which); });
        tools_ << a;
    }
    tools_.first()->setChecked(true);
    bar->addSeparator();
    QAction *undo = undo_.createUndoAction(this, tr("Undo"));
    undo->setShortcut(QKeySequence::Undo);
    undo->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    QAction *redo = undo_.createRedoAction(this, tr("Redo"));
    redo->setShortcut(QKeySequence::Redo);
    redo->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    addAction(undo);
    addAction(redo);
    bar->addAction(undo);
    bar->addAction(redo);
    bar->addSeparator();
    onionBox_ = new QCheckBox(tr("Onion skin"), bar);
    onionBox_->setChecked(true);
    onionBox_->setToolTip(tr("Shows the frame before faintly under this one"));
    connect(onionBox_, &QCheckBox::toggled, this, &SheetEditor::setOnion);
    bar->addWidget(onionBox_);
    bar->addSeparator();
    bar->addWidget(new QLabel(tr("Frame size:"), bar));
    frameW_ = new QSpinBox(bar);
    frameH_ = new QSpinBox(bar);
    for (QSpinBox *s : {frameW_, frameH_}) {
        s->setRange(1, 512);
        s->setToolTip(tr("Each frame's size in pixels: the picture is cut into frames of it"));
    }
    bar->addWidget(frameW_);
    bar->addWidget(new QLabel(tr("×"), bar));
    bar->addWidget(frameH_);
    auto sizeChanged = [this]() {
        if (!filling_) {
            setFrameSize(frameW_->value(), frameH_->value());
        }
    };
    connect(frameW_, &QSpinBox::editingFinished, this, sizeChanged);
    connect(frameH_, &QSpinBox::editingFinished, this, sizeChanged);
    QAction *row = bar->addAction(tr("Add Row"));
    row->setToolTip(tr("Makes the picture a row of frames taller"));
    connect(row, &QAction::triggered, this, &SheetEditor::addRow);
    top->addWidget(bar);

    // colours
    swatches_ = new QWidget(this);
    auto *sl = new QHBoxLayout(swatches_);
    sl->setContentsMargins(6, 2, 6, 2);
    sl->addWidget(new QLabel(tr("Colour:"), swatches_));
    auto *group = new QList<QToolButton *>;
    for (const QColor &c : colors()) {
        auto *b = new QToolButton(swatches_);
        b->setCheckable(true);
        b->setFixedSize(22, 22);
        b->setStyleSheet(QString("QToolButton{background:%1;border:1px solid #777;}"
                                 "QToolButton:checked{border:3px solid palette(highlight);}")
                             .arg(c.name()));
        b->setChecked(c == color_);
        connect(b, &QToolButton::clicked, this, [this, c, b, group]() {
            color_ = c;
            for (QToolButton *o : *group) {
                o->setChecked(o == b);
            }
            if (tool_ == Eraser || tool_ == Picker || tool_ == Box) {
                setTool(Pencil);
            }
        });
        *group << b;
        sl->addWidget(b);
    }
    connect(swatches_, &QObject::destroyed, [group]() { delete group; });
    auto *note = new QLabel(tr("The panel's eight colours; a black-and-white screen shows them as black or white."), swatches_);
    note->setForegroundRole(QPalette::PlaceholderText);
    sl->addWidget(note);
    sl->addStretch();
    top->addWidget(swatches_);

    auto *split = new QSplitter(this);
    top->addWidget(split, 1);
    strip_ = new FrameStrip(this);
    auto *ss = new QScrollArea(split);
    ss->setWidget(strip_);
    ss->setWidgetResizable(false);
    canvas_ = new FrameCanvas(this);

    auto *right = new QWidget(split);
    auto *rl = new QVBoxLayout(right);
    rl->setContentsMargins(4, 4, 4, 4);
    auto *fbox = new QGroupBox(tr("Frame"), right);
    auto *ff = new QFormLayout(fbox);
    frameLabel_ = new QLabel(fbox);
    boxLabel_ = new QLabel(fbox);
    auto *clearBox = new QPushButton(tr("No Box"), fbox);
    clearBox->setToolTip(tr("The whole frame collides"));
    connect(clearBox, &QPushButton::clicked, this, [this]() { setBox(QRect()); });
    auto *boxRow = new QHBoxLayout;
    boxRow->addWidget(boxLabel_, 1);
    boxRow->addWidget(clearBox);
    cls_ = new QLineEdit(fbox);
    cls_->setPlaceholderText(tr("class, e.g. coin"));
    solid_ = new QCheckBox(tr("Solid"), fbox);
    platform_ = new QCheckBox(tr("Platform"), fbox);
    auto *checks = new QHBoxLayout;
    checks->addWidget(solid_);
    checks->addWidget(platform_);
    props_ = new QPlainTextEdit(fbox);
    props_->setPlaceholderText(tr("key = value, one a line"));
    props_->setMaximumHeight(70);
    ff->addRow(frameLabel_);
    ff->addRow(tr("Box:"), boxRow);
    ff->addRow(tr("Class:"), cls_);
    ff->addRow(checks);
    ff->addRow(tr("Properties:"), props_);
    auto *applyProps = new QPushButton(tr("Apply"), fbox);
    ff->addRow(applyProps);
    connect(cls_, &QLineEdit::editingFinished, this, &SheetEditor::applyFrameFields);
    connect(solid_, &QCheckBox::toggled, this, &SheetEditor::applyFrameFields);
    connect(platform_, &QCheckBox::toggled, this, &SheetEditor::applyFrameFields);
    connect(applyProps, &QPushButton::clicked, this, &SheetEditor::applyFrameFields);
    rl->addWidget(fbox);

    auto *abox = new QGroupBox(tr("Animations"), right);
    auto *al = new QVBoxLayout(abox);
    anims_ = new QListWidget(abox);
    anims_->setMaximumHeight(90);
    al->addWidget(anims_);
    auto *ab = new QHBoxLayout;
    auto *newAnim = new QPushButton(tr("New..."), abox);
    newAnim->setToolTip(tr("A new animation starting with the chosen frame"));
    auto *delAnim = new QPushButton(tr("Delete"), abox);
    ab->addWidget(newAnim);
    ab->addWidget(delAnim);
    al->addLayout(ab);
    animFrames_ = new QListWidget(abox);
    animFrames_->setMaximumHeight(110);
    al->addWidget(animFrames_);
    auto *fb = new QHBoxLayout;
    auto *addFrame = new QPushButton(tr("Add Frame"), abox);
    addFrame->setToolTip(tr("Adds the chosen frame at the end"));
    auto *dropFrame = new QPushButton(tr("Remove"), abox);
    ms_ = new QSpinBox(abox);
    ms_->setRange(10, 10000);
    ms_->setSingleStep(10);
    ms_->setSuffix(tr(" ms"));
    ms_->setToolTip(tr("How long the frame shows"));
    fb->addWidget(addFrame);
    fb->addWidget(dropFrame);
    fb->addWidget(ms_);
    al->addLayout(fb);
    preview_ = new QLabel(abox);
    preview_->setAlignment(Qt::AlignCenter);
    preview_->setMinimumHeight(72);
    al->addWidget(preview_);
    rl->addWidget(abox, 1);
    play_ = new QTimer(this);
    play_->setInterval(20);
    connect(play_, &QTimer::timeout, this, [this]() {
        previewMs_ += play_->interval();
        QString a = currentAnimation();
        int f = a.isEmpty() ? -1 : animFrame(a, previewMs_);
        if (f < 0) {
            preview_->clear();
            return;
        }
        QImage one = img_.copy(frameRect(f));
        int z = qMax(1, 64 / qMax(1, qMax(ts_.tileW, ts_.tileH)));
        preview_->setPixmap(QPixmap::fromImage(one.scaled(one.size() * z)));
    });
    play_->start();

    connect(anims_, &QListWidget::currentRowChanged, this, [this]() {
        previewMs_ = 0;
        refreshAnimFrames();
    });
    connect(newAnim, &QPushButton::clicked, this, [this]() {
        bool ok;
        QString n = QInputDialog::getText(this, tr("New Animation"), tr("Name (pda.anim):"), QLineEdit::Normal,
                                          QString(), &ok).trimmed();
        QString err;
        if (ok && !n.isEmpty() && !addAnimation(n, &err)) {
            QMessageBox::warning(this, tr("New Animation"), err);
        }
    });
    connect(delAnim, &QPushButton::clicked, this, [this]() {
        if (!currentAnimation().isEmpty()) {
            removeAnimation(currentAnimation());
        }
    });
    connect(addFrame, &QPushButton::clicked, this, [this]() {
        QString a = currentAnimation();
        if (a.isEmpty()) {
            return;
        }
        QVector<Frame> fs = ts_.tileOr(ts_.animTile(a)).anim;
        fs << Frame{frame_, fs.isEmpty() ? 100 : fs.last().ms};
        setAnimation(a, fs);
    });
    connect(dropFrame, &QPushButton::clicked, this, [this]() {
        QString a = currentAnimation();
        int i = animFrames_->currentRow();
        QVector<Frame> fs = ts_.tileOr(ts_.animTile(a)).anim;
        if (a.isEmpty() || i < 0 || i >= fs.size() || fs.size() < 2) {
            return;
        }
        fs.removeAt(i);
        setAnimation(a, fs);
    });
    connect(animFrames_, &QListWidget::currentRowChanged, this, [this](int i) {
        QVector<Frame> fs = ts_.tileOr(ts_.animTile(currentAnimation())).anim;
        if (i >= 0 && i < fs.size()) {
            filling_ = true;
            ms_->setValue(fs[i].ms);
            filling_ = false;
        }
    });
    connect(animFrames_, &QListWidget::itemDoubleClicked, this, [this]() {
        QVector<Frame> fs = ts_.tileOr(ts_.animTile(currentAnimation())).anim;
        int i = animFrames_->currentRow();
        if (i >= 0 && i < fs.size()) {
            setFrame(fs[i].tile);
        }
    });
    connect(ms_, &QSpinBox::valueChanged, this, [this](int v) {
        QString a = currentAnimation();
        int i = animFrames_->currentRow();
        QVector<Frame> fs = ts_.tileOr(ts_.animTile(a)).anim;
        if (filling_ || a.isEmpty() || i < 0 || i >= fs.size() || fs[i].ms == v) {
            return;
        }
        fs[i].ms = v;
        setAnimation(a, fs);
    });

    split->addWidget(ss);
    split->addWidget(canvas_);
    split->addWidget(right);
    split->setStretchFactor(1, 1);
    split->setSizes({220, 520, 260});
}

void SheetEditor::setFrame(int f)
{
    frame_ = qBound(0, f, qMax(0, ts_.count - 1));
    refreshFrame();
    canvas_->update();
    strip_->update();
}

void SheetEditor::setTool(Tool t)
{
    tool_ = t;
    for (int i = 0; i < tools_.size(); i++) {
        tools_[i]->setChecked(i == int(t));
    }
}

void SheetEditor::setOnion(bool on)
{
    onion_ = on;
    onionBox_->setChecked(on);
    canvas_->update();
}

void SheetEditor::begin()
{
    if (!editing_) {
        beforeTs_ = ts_;
        beforeImg_ = img_;
        editing_ = true;
    }
}

void SheetEditor::end(const QString &what)
{
    if (!editing_) {
        return;
    }
    editing_ = false;
    if (img_ == beforeImg_ && ts_.toJson() == beforeTs_.toJson()) {
        return;
    }
    undo_.push(new Snapshot(this, beforeTs_, beforeImg_, ts_, img_, what));
    edited();
}

void SheetEditor::restore(const Tileset &ts, const QImage &img)
{
    ts_ = ts;
    img_ = img;
    frame_ = qBound(0, frame_, qMax(0, ts_.count - 1));
    edited();
    refreshAnims();
}

void SheetEditor::edited()
{
    filling_ = true;
    frameW_->setValue(ts_.tileW);
    frameH_->setValue(ts_.tileH);
    filling_ = false;
    strip_->resize(strip_->sizeHint());
    strip_->update();
    canvas_->update();
    refreshFrame();
}

void SheetEditor::refreshFrame()
{
    filling_ = true;
    Tile t = ts_.tileOr(frame_);
    frameLabel_->setText(tr("Frame %1 of %2 (%3 × %4 pixels)").arg(frame_).arg(ts_.count).arg(ts_.tileW).arg(ts_.tileH));
    boxLabel_->setText(t.box.isEmpty() ? tr("the whole frame")
                                       : tr("%1, %2, %3 × %4").arg(t.box.x()).arg(t.box.y()).arg(t.box.width()).arg(t.box.height()));
    cls_->setText(t.cls);
    solid_->setChecked(prop(t.props, "solid").toBool());
    platform_->setChecked(prop(t.props, "platform").toBool());
    QJsonArray rest = t.props;
    removeProp(rest, "solid");
    removeProp(rest, "platform");
    props_->setPlainText(propsText(rest));
    filling_ = false;
}

void SheetEditor::refreshAnims()
{
    QString was = currentAnimation();
    filling_ = true;
    anims_->clear();
    anims_->addItems(ts_.animNames());
    QList<QListWidgetItem *> same = anims_->findItems(was, Qt::MatchExactly);
    anims_->setCurrentRow(same.isEmpty() ? (anims_->count() ? 0 : -1) : anims_->row(same.first()));
    filling_ = false;
    refreshAnimFrames();
}

void SheetEditor::refreshAnimFrames()
{
    int row = animFrames_->currentRow();
    filling_ = true;
    animFrames_->clear();
    QVector<Frame> fs = ts_.tileOr(ts_.animTile(currentAnimation())).anim;
    for (const Frame &f : fs) {
        animFrames_->addItem(tr("Frame %1 · %2 ms").arg(f.tile).arg(f.ms));
    }
    animFrames_->setCurrentRow(qBound(-1, row < 0 ? 0 : row, int(fs.size()) - 1));
    if (animFrames_->currentRow() >= 0) {
        ms_->setValue(fs[animFrames_->currentRow()].ms);
    }
    filling_ = false;
}

QString SheetEditor::currentAnimation() const
{
    return anims_->currentItem() ? anims_->currentItem()->text() : QString();
}

void SheetEditor::applyFrameFields()
{
    if (filling_) {
        return;
    }
    begin();
    Tile &t = ts_.tile(frame_);
    QJsonValue name = prop(t.props, "name"); // an animation's name stays with it
    t.props = propsFromText(props_->toPlainText());
    if (!name.isUndefined() && prop(t.props, "name").isUndefined() && !t.anim.isEmpty()) {
        setProp(t.props, "name", name);
    }
    if (solid_->isChecked()) {
        setProp(t.props, "solid", true);
    }
    if (platform_->isChecked()) {
        setProp(t.props, "platform", true);
    }
    t.cls = cls_->text().trimmed();
    end(tr("Change Frame"));
}

void SheetEditor::fillAt(QPoint p)
{
    QRect fr = frameRect(frame_);
    QPoint start = fr.topLeft() + p;
    QRgb was = img_.pixel(start), now = tool_ == Eraser ? qRgba(0, 0, 0, 0) : color_.rgba();
    if (was == now) {
        return;
    }
    QList<QPoint> todo{start};
    while (!todo.isEmpty()) {
        QPoint q = todo.takeLast();
        if (!fr.contains(q) || img_.pixel(q) != was) {
            continue;
        }
        img_.setPixel(q, now);
        todo << q + QPoint(1, 0) << q - QPoint(1, 0) << q + QPoint(0, 1) << q - QPoint(0, 1);
    }
}

void SheetEditor::drawPixel(QPoint p)
{
    QRect fr = frameRect(frame_);
    if (fr.isNull() || p.x() < 0 || p.y() < 0 || p.x() >= ts_.tileW || p.y() >= ts_.tileH ||
        !img_.rect().contains(fr.topLeft() + p)) {
        return;
    }
    QPoint at = fr.topLeft() + p;
    bool alone = !editing_; // called on its own (a test, the right button): one step
    switch (tool_) {
    case Pencil:
        begin();
        img_.setPixel(at, color_.rgba());
        break;
    case Eraser:
        begin();
        img_.setPixel(at, qRgba(0, 0, 0, 0));
        break;
    case Fill:
        begin();
        fillAt(p);
        end(tr("Fill"));
        alone = false;
        break;
    case Picker: {
        QColor c = QColor::fromRgba(img_.pixel(at));
        if (c.alpha() >= 128) {
            for (const QColor &k : colors()) { // the nearest of the panel's
                if (qAbs(k.red() - c.red()) < 128 && qAbs(k.green() - c.green()) < 128 && qAbs(k.blue() - c.blue()) < 128) {
                    color_ = k;
                }
            }
        }
        alone = false;
        break;
    }
    case Box:
        alone = false;
        break;
    }
    canvas_->update();
    strip_->update();
    if (alone) {
        end(tr("Draw"));
    }
}

void SheetEditor::setBox(QRect box)
{
    begin();
    ts_.tile(frame_).box = box.intersected(QRect(0, 0, ts_.tileW, ts_.tileH));
    end(tr("Change Box"));
    refreshFrame();
}

void SheetEditor::setFrameSize(int w, int h)
{
    if (w == ts_.tileW && h == ts_.tileH) {
        return;
    }
    begin();
    ts_.tileW = qMax(1, w);
    ts_.tileH = qMax(1, h);
    ts_.recount();
    frame_ = qBound(0, frame_, qMax(0, ts_.count - 1));
    end(tr("Frame Size"));
}

void SheetEditor::addRow()
{
    begin();
    QImage bigger(img_.width(), img_.height() + ts_.tileH + ts_.spacing, QImage::Format_ARGB32);
    bigger.fill(Qt::transparent);
    QPainter(&bigger).drawImage(0, 0, img_);
    img_ = bigger;
    ts_.imageW = img_.width();
    ts_.imageH = img_.height();
    ts_.recount();
    end(tr("Add Row"));
}

bool SheetEditor::addAnimation(const QString &name, QString *err)
{
    if (ts_.animTile(name) >= 0) {
        *err = tr("There is an animation named %1 already.").arg(name);
        return false;
    }
    // the device finds it by the name on the tile that keeps it: the chosen frame, or a free one
    int host = -1;
    QList<int> order{frame_};
    for (int i = 0; i < ts_.count; i++) {
        order << i;
    }
    for (int i : order) {
        if (ts_.tileOr(i).anim.isEmpty()) {
            host = i;
            break;
        }
    }
    if (host < 0) {
        *err = tr("Every frame keeps an animation already: add a row of frames.");
        return false;
    }
    begin();
    Tile &t = ts_.tile(host);
    setProp(t.props, "name", name);
    t.anim = {Frame{frame_, 100}};
    end(tr("New Animation"));
    refreshAnims();
    QList<QListWidgetItem *> it = anims_->findItems(name, Qt::MatchExactly);
    if (!it.isEmpty()) {
        anims_->setCurrentItem(it.first());
    }
    return true;
}

void SheetEditor::setAnimation(const QString &name, const QVector<Frame> &frames)
{
    int host = ts_.animTile(name);
    if (host < 0) {
        return;
    }
    begin();
    ts_.tile(host).anim = frames;
    end(tr("Change Animation"));
    refreshAnimFrames();
}

void SheetEditor::removeAnimation(const QString &name)
{
    int host = ts_.animTile(name);
    if (host < 0) {
        return;
    }
    begin();
    Tile &t = ts_.tile(host);
    t.anim.clear();
    removeProp(t.props, "name");
    end(tr("Delete Animation"));
    refreshAnims();
}

int SheetEditor::animFrame(const QString &name, int ms) const
{
    QVector<Frame> fs = ts_.tileOr(ts_.animTile(name)).anim;
    int total = 0;
    for (const Frame &f : fs) {
        total += qMax(1, f.ms);
    }
    if (fs.isEmpty() || total <= 0) {
        return -1;
    }
    int t = ms % total;
    for (const Frame &f : fs) {
        t -= qMax(1, f.ms);
        if (t < 0) {
            return f.tile;
        }
    }
    return fs.last().tile;
}
