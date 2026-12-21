// mapeditor.cpp — the tilemap editor (mapeditor.h).
#include "mapeditor.h"

#include <cmath>

#include <QAction>
#include <QCoreApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <QRegularExpression>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QSplitter>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

using namespace tiled;

namespace {
class Snapshot : public QUndoCommand
{
  public:
    Snapshot(MapEditor *ed, const Map &before, const Map &after, const QString &what)
        : QUndoCommand(what), ed_(ed), before_(before), after_(after)
    {
    }
    void undo() override
    {
        ed_->restore(before_);
    }
    void redo() override
    {
        if (first_) { // already done
            first_ = false;
            return;
        }
        ed_->restore(after_);
    }

  private:
    MapEditor *ed_;
    Map before_, after_;
    bool first_ = true;
};

const int kZooms[] = {1, 2, 3, 4, 6, 8};

QColor objectColor()
{
    return QColor(230, 120, 30);
}
} // namespace

// ---- The canvas ----------------------------------------------------------------------------

MapCanvas::MapCanvas(MapEditor *ed) : QWidget(ed), ed_(ed)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::ClickFocus);
}

QSize MapCanvas::sizeHint() const
{
    const Map &m = ed_->map_;
    return QSize(m.width * m.tileW, m.height * m.tileH) * ed_->zoom_;
}

void MapCanvas::paintEvent(QPaintEvent *e)
{
    QPainter p(this);
    ed_->paintMap(p, e->rect());
}

void MapCanvas::mousePressEvent(QMouseEvent *e)
{
    ed_->mapPress(e);
}

void MapCanvas::mouseMoveEvent(QMouseEvent *e)
{
    ed_->mapMove(e);
}

void MapCanvas::mouseReleaseEvent(QMouseEvent *e)
{
    ed_->mapRelease(e);
}

void MapCanvas::wheelEvent(QWheelEvent *e)
{
    if (e->modifiers() & Qt::ControlModifier) {
        int i = 0;
        while (i < 5 && kZooms[i] < ed_->zoom_) {
            i++;
        }
        i = qBound(0, i + (e->angleDelta().y() > 0 ? 1 : -1), 5);
        ed_->setZoom(kZooms[i]);
        e->accept();
        return;
    }
    QWidget::wheelEvent(e);
}

void MapCanvas::leaveEvent(QEvent *)
{
    ed_->hover_ = QPoint(-1, -1);
    update();
}

// ---- The palette ---------------------------------------------------------------------------

TilePalette::TilePalette(MapEditor *ed) : QWidget(ed), ed_(ed)
{
}

int TilePalette::zoom() const
{
    const Map &m = ed_->map_;
    if (ed_->brushSet_ >= m.tilesets.size()) {
        return 2;
    }
    return m.tilesets[ed_->brushSet_].tileW <= 16 ? 2 : 1;
}

QSize TilePalette::sizeHint() const
{
    QPixmap s = ed_->sheet(ed_->brushSet_);
    return s.isNull() ? QSize(160, 120) : s.size() * zoom();
}

void TilePalette::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), palette().base());
    const Map &m = ed_->map_;
    if (ed_->brushSet_ >= m.tilesets.size()) {
        p.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap, tr("No tileset yet.\nAdd one below."));
        return;
    }
    const Tileset &ts = m.tilesets[ed_->brushSet_];
    int z = zoom();
    p.save();
    p.scale(z, z);
    for (int y = 0; y < height() / z + 8; y += 8) { // a light check under clear pixels
        for (int x = 0; x < width() / z + 8; x += 8) {
            if ((x / 8 + y / 8) % 2) {
                p.fillRect(x, y, 8, 8, QColor(0, 0, 0, 20));
            }
        }
    }
    p.drawPixmap(0, 0, ed_->sheet(ed_->brushSet_));
    p.restore();
    p.setPen(QColor(128, 128, 128, 90));
    for (int id = 0; id < ts.count; id++) {
        QRect r = ts.tileRect(id);
        p.drawRect(QRect(r.topLeft() * z, r.size() * z).adjusted(0, 0, -1, -1));
    }
    for (auto it = ts.tiles.constBegin(); it != ts.tiles.constEnd(); ++it) { // animated tiles: a corner mark
        if (!it->anim.isEmpty()) {
            QRect r = ts.tileRect(it.key());
            QPoint c = (r.topRight() + QPoint(1, 0)) * z;
            QPolygon tri({c, c + QPoint(-7, 0), c + QPoint(0, 7)});
            p.setBrush(palette().highlight());
            p.drawPolygon(tri);
            p.setBrush(Qt::NoBrush);
        }
    }
    QRect b = ed_->brushTiles_;
    QRect first = ts.tileRect(b.top() * ts.columns + b.left());
    QRect last = ts.tileRect(b.bottom() * ts.columns + b.right());
    if (first.isValid() && last.isValid()) {
        QRect sel(first.topLeft() * z, (last.bottomRight() + QPoint(1, 1)) * z);
        p.setPen(QPen(palette().highlight().color(), 2));
        p.drawRect(sel.adjusted(1, 1, -1, -1));
    }
}

QPoint TilePalette::cellAt(QPoint pt) const
{
    const Map &m = ed_->map_;
    const Tileset &ts = m.tilesets[ed_->brushSet_];
    int z = zoom();
    int c = qBound(0, (pt.x() / z - ts.margin) / qMax(1, ts.tileW + ts.spacing), qMax(0, ts.columns - 1));
    int rows = ts.columns > 0 ? (ts.count + ts.columns - 1) / ts.columns : 1;
    int r = qBound(0, (pt.y() / z - ts.margin) / qMax(1, ts.tileH + ts.spacing), qMax(0, rows - 1));
    return QPoint(c, r);
}

void TilePalette::mousePressEvent(QMouseEvent *e)
{
    if (ed_->brushSet_ >= ed_->map_.tilesets.size()) {
        return;
    }
    anchor_ = cellAt(e->pos());
    ed_->setBrush(ed_->brushSet_, QRect(anchor_, anchor_));
    if (ed_->tool_ == MapEditor::Erase || ed_->tool_ == MapEditor::Pick ||
        (ed_->tool_ == MapEditor::Objects && ed_->objectKind_ != MapEditor::TileObject)) {
        ed_->setTool(MapEditor::Stamp);
    }
}

void TilePalette::mouseMoveEvent(QMouseEvent *e)
{
    if ((e->buttons() & Qt::LeftButton) && ed_->brushSet_ < ed_->map_.tilesets.size()) {
        QPoint c = cellAt(e->pos());
        ed_->setBrush(ed_->brushSet_, QRect(anchor_, c).normalized());
    }
}

// ---- The editor ----------------------------------------------------------------------------

MapEditor::MapEditor(const QString &path, QWidget *parent) : GameDoc(parent), path_(path)
{
    build();
    connect(&undo_, &QUndoStack::cleanChanged, this, [this](bool clean) { emit modifiedChanged(!clean); });
}

bool MapEditor::create(const QString &path, int cols, int rows, int tileW, int tileH, QString *err)
{
    Map m = Map::blank(cols, rows, tileW, tileH);
    m.addLayer(Layer::Objects, QStringLiteral("things")); // names in the file: not translated
    return m.save(path, err);
}

bool MapEditor::isModified() const
{
    return !undo_.isClean();
}

bool MapEditor::load(QString *err)
{
    Map m;
    if (!m.load(path_, err)) {
        return false;
    }
    map_ = m;
    undo_.clear();
    setsChanged_.clear();
    sel_ = {-1, -1};
    layer_ = 0;
    for (int i = 0; i < map_.layers.size(); i++) { // the first tile layer
        if (map_.layers[i].kind == Layer::Tiles) {
            layer_ = i;
            break;
        }
    }
    brushSet_ = 0;
    brushTiles_ = QRect(0, 0, 1, 1);
    setGrid(QSize(map_.tileW, map_.tileH), QPoint());
    loadSheets();
    edited();
    refreshLayers();
    return true;
}

bool MapEditor::save(QString *err)
{
    QString dir = QFileInfo(path_).absolutePath();
    for (int s : std::as_const(setsChanged_)) { // tile properties changed here
        if (s < map_.tilesets.size() && !map_.tilesets[s].source.isEmpty()) {
            Tileset ts = map_.tilesets[s];
            ts.tidy();
            if (!ts.save(QDir(dir).filePath(ts.source), err)) {
                return false;
            }
        }
    }
    if (!map_.save(path_, err)) {
        return false;
    }
    setsChanged_.clear();
    undo_.setClean();
    emit saved();
    return true;
}

void MapEditor::loadSheets()
{
    sheets_.clear();
    QString dir = QFileInfo(path_).absolutePath();
    for (int i = 0; i < map_.tilesets.size(); i++) {
        const Tileset &ts = map_.tilesets[i];
        QString base = ts.source.isEmpty() ? dir : QFileInfo(QDir(dir).filePath(ts.source)).absolutePath();
        QImageReader r(QDir(base).filePath(ts.image));
        QImage img = r.read();
        sheets_.insert(i, QPixmap::fromImage(img));
    }
    filling_ = true;
    sets_->clear();
    for (const Tileset &ts : map_.tilesets) {
        sets_->addItem(ts.name.isEmpty() ? QFileInfo(ts.source).baseName() : ts.name);
    }
    sets_->setCurrentIndex(brushSet_);
    filling_ = false;
    palette_->updateGeometry();
    palette_->resize(palette_->sizeHint());
    palette_->update();
    refreshTileFields();
}

void MapEditor::build()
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
        {Stamp, QT_TR_NOOP("Stamp"), QT_TR_NOOP("Paint with the tiles chosen in the tileset (B)"), Qt::Key_B},
        {Fill, QT_TR_NOOP("Fill"), QT_TR_NOOP("Fill an area of the same tile (G)"), Qt::Key_G},
        {Rectangle, QT_TR_NOOP("Rectangle"), QT_TR_NOOP("Drag to fill a rectangle (R)"), Qt::Key_R},
        {Erase, QT_TR_NOOP("Eraser"), QT_TR_NOOP("Take tiles away (E)"), Qt::Key_E},
        {Pick, QT_TR_NOOP("Pick"), QT_TR_NOOP("Take a tile from the map as the brush (I; or the right button)"), Qt::Key_I},
        {Objects, QT_TR_NOOP("Objects"), QT_TR_NOOP("Place, move and choose objects on an object layer (O)"), Qt::Key_O},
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
    kinds_ = new QComboBox(bar);
    kinds_->addItems({tr("Point"), tr("Rectangle"), tr("Tile")});
    kinds_->setToolTip(tr("What a click places with the Objects tool"));
    connect(kinds_, &QComboBox::currentIndexChanged, this, [this](int i) { objectKind_ = ObjectKind(i); });
    bar->addWidget(kinds_);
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
    QAction *out = bar->addAction(tr("−"));
    out->setToolTip(tr("Zoom out (Ctrl+wheel)"));
    zoomLabel_ = new QLabel(bar);
    zoomLabel_->setMinimumWidth(44);
    zoomLabel_->setAlignment(Qt::AlignCenter);
    bar->addWidget(zoomLabel_);
    QAction *in = bar->addAction(tr("+"));
    in->setToolTip(tr("Zoom in (Ctrl+wheel)"));
    connect(out, &QAction::triggered, this, [this]() {
        int i = 5;
        while (i > 0 && kZooms[i] >= zoom_) {
            i--;
        }
        setZoom(kZooms[i]);
    });
    connect(in, &QAction::triggered, this, [this]() {
        int i = 0;
        while (i < 5 && kZooms[i] <= zoom_) {
            i++;
        }
        setZoom(kZooms[i]);
    });
    bar->addSeparator();
    QAction *mapAct = bar->addAction(tr("Map..."));
    mapAct->setToolTip(tr("The map's size, tile size and properties"));
    connect(mapAct, &QAction::triggered, this, &MapEditor::mapDialog);
    top->addWidget(bar);

    // the grid's own row
    auto *grid = new QWidget(this);
    auto *gl = new QHBoxLayout(grid);
    gl->setContentsMargins(6, 2, 6, 2);
    gridOn_ = new QCheckBox(tr("Grid"), grid);
    gridOn_->setChecked(true);
    snapOn_ = new QCheckBox(tr("Snap"), grid);
    snapOn_->setChecked(true);
    snapOn_->setToolTip(tr("Objects snap to the grid; hold Alt to place one freely"));
    auto spin = [grid](int lo, int hi, const QString &tip) {
        auto *s = new QSpinBox(grid);
        s->setRange(lo, hi);
        s->setToolTip(tip);
        return s;
    };
    gridW_ = spin(1, 512, tr("The grid's width in pixels"));
    gridH_ = spin(1, 512, tr("The grid's height in pixels"));
    gridX_ = spin(0, 511, tr("Where the grid starts across"));
    gridY_ = spin(0, 511, tr("Where the grid starts down"));
    auto *tileGrid = new QToolButton(grid);
    tileGrid->setText(tr("Tiles"));
    tileGrid->setToolTip(tr("The grid of the map's tiles"));
    screens_ = new QComboBox(grid);
    screens_->addItems({tr("No screens"), tr("PDA screens (240 × 240)"), tr("Phone screens (240 × 284)"),
                        tr("Large screens (336 × 336)")});
    screens_->setCurrentIndex(screen_);
    screens_->setToolTip(tr("Marks how much of the map one screen of the device shows"));
    gl->addWidget(gridOn_);
    gl->addWidget(snapOn_);
    gl->addSpacing(8);
    gl->addWidget(new QLabel(tr("Size:"), grid));
    gl->addWidget(gridW_);
    gl->addWidget(new QLabel(tr("×"), grid));
    gl->addWidget(gridH_);
    gl->addWidget(new QLabel(tr("Offset:"), grid));
    gl->addWidget(gridX_);
    gl->addWidget(gridY_);
    gl->addWidget(tileGrid);
    gl->addSpacing(8);
    gl->addWidget(screens_);
    gl->addStretch();
    top->addWidget(grid);
    connect(gridOn_, &QCheckBox::toggled, this, &MapEditor::setShowGrid);
    connect(snapOn_, &QCheckBox::toggled, this, &MapEditor::setSnap);
    auto gridChanged = [this]() {
        if (!filling_) {
            setGrid(QSize(gridW_->value(), gridH_->value()), QPoint(gridX_->value(), gridY_->value()));
        }
    };
    for (QSpinBox *s : {gridW_, gridH_, gridX_, gridY_}) {
        connect(s, &QSpinBox::valueChanged, this, gridChanged);
    }
    connect(tileGrid, &QToolButton::clicked, this, [this]() { setGrid(QSize(map_.tileW, map_.tileH), QPoint()); });
    connect(screens_, &QComboBox::currentIndexChanged, this, &MapEditor::setScreen);

    auto *split = new QSplitter(this);
    top->addWidget(split, 1);

    // left: the tilesets
    auto *left = new QWidget(split);
    auto *ll = new QVBoxLayout(left);
    ll->setContentsMargins(4, 4, 4, 4);
    sets_ = new QComboBox(left);
    connect(sets_, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (!filling_ && i >= 0) {
            setBrush(i, QRect(0, 0, 1, 1));
        }
    });
    palette_ = new TilePalette(this);
    auto *ps = new QScrollArea(left);
    ps->setWidget(palette_);
    ps->setWidgetResizable(false);
    auto *addSet = new QPushButton(tr("Add Tileset..."), left);
    addSet->setToolTip(tr("A tileset (.tsj) or a picture (.png) of tiles"));
    connect(addSet, &QPushButton::clicked, this, [this]() {
        QString dir = QFileInfo(path_).absolutePath();
        QString f = QFileDialog::getOpenFileName(this, tr("Add Tileset"), dir, tr("Tilesets and pictures (*.tsj *.json *.png)"));
        QString err;
        if (!f.isEmpty() && !addTileset(f, &err)) {
            QMessageBox::warning(this, tr("Add Tileset"), err);
        }
    });
    auto *tileBox = new QGroupBox(tr("Chosen tile"), left);
    auto *tf = new QFormLayout(tileBox);
    tileSolid_ = new QCheckBox(tr("Solid"), tileBox);
    tileSolid_->setObjectName("tileSolid");
    tileSolid_->setToolTip(tr("Things can't move through it (pda.move)"));
    tilePlatform_ = new QCheckBox(tr("Platform"), tileBox);
    tilePlatform_->setToolTip(tr("Stops only what falls onto it"));
    tileClass_ = new QLineEdit(tileBox);
    tileClass_->setPlaceholderText(tr("class, e.g. coin"));
    auto *checks = new QHBoxLayout;
    checks->addWidget(tileSolid_);
    checks->addWidget(tilePlatform_);
    tf->addRow(checks);
    tf->addRow(tr("Class:"), tileClass_);
    tileFrames_ = new QLineEdit(tileBox);
    tileFrames_->setObjectName("tileFrames");
    tileFrames_->setPlaceholderText(tr("none; e.g. 4:150 5:150"));
    tileFrames_->setToolTip(tr("An animated tile: the tiles it shows in turn, each with its time in ms "
                               "(the tileset's tile numbers, from 0). The device plays it on the map."));
    auto *addFrame = new QPushButton(tr("+ Next"), tileBox);
    addFrame->setToolTip(tr("Add the tile after the last frame, with the same time"));
    auto *fr = new QHBoxLayout;
    fr->addWidget(tileFrames_, 1);
    fr->addWidget(addFrame);
    tf->addRow(tr("Frames:"), fr);
    animate_ = new QCheckBox(tr("Play animations"), tileBox);
    animate_->setChecked(true);
    tf->addRow(animate_);
    connect(tileFrames_, &QLineEdit::editingFinished, this, &MapEditor::applyTileFrames);
    connect(addFrame, &QPushButton::clicked, this, [this]() {
        if (brushSet_ >= map_.tilesets.size()) {
            return;
        }
        const Tileset &ts = map_.tilesets[brushSet_];
        const int chosen = brushTiles_.top() * ts.columns + brushTiles_.left();
        const Tile t = ts.tileOr(chosen);
        int next = t.anim.isEmpty() ? chosen : t.anim.last().tile + 1;
        int ms = t.anim.isEmpty() ? 150 : t.anim.last().ms;
        if (next >= ts.count) {
            return;
        }
        QString s = tileFrames_->text().trimmed();
        tileFrames_->setText((s.isEmpty() ? QString() : s + ' ') + QStringLiteral("%1:%2").arg(next).arg(ms));
        applyTileFrames();
    });
    animTimer_ = new QTimer(this);
    animTimer_->setInterval(50);
    animClock_.start();
    connect(animTimer_, &QTimer::timeout, this, [this]() {
        if (animate_->isChecked() && anyAnimation()) {
            animMs_ = int(animClock_.elapsed());
            canvas_->update();
            palette_->update();
        }
    });
    animTimer_->start();
    connect(animate_, &QCheckBox::toggled, this, [this]() {
        canvas_->update();
        palette_->update();
    });
    auto tileEdited = [this]() {
        if (filling_ || brushSet_ >= map_.tilesets.size()) {
            return;
        }
        begin();
        Tileset &ts = map_.tilesets[brushSet_];
        Tile &t = ts.tile(brushTiles_.top() * ts.columns + brushTiles_.left());
        if (tileSolid_->isChecked()) {
            setProp(t.props, "solid", true);
        } else {
            removeProp(t.props, "solid");
        }
        if (tilePlatform_->isChecked()) {
            setProp(t.props, "platform", true);
        } else {
            removeProp(t.props, "platform");
        }
        t.cls = tileClass_->text().trimmed();
        setsChanged_.insert(brushSet_);
        end(tr("Change Tile"));
    };
    connect(tileSolid_, &QCheckBox::toggled, this, tileEdited);
    connect(tilePlatform_, &QCheckBox::toggled, this, tileEdited);
    connect(tileClass_, &QLineEdit::editingFinished, this, tileEdited);
    ll->addWidget(sets_);
    ll->addWidget(ps, 1);
    ll->addWidget(addSet);
    ll->addWidget(tileBox);

    // middle: the map
    canvas_ = new MapCanvas(this);
    scroll_ = new QScrollArea(split);
    scroll_->setWidget(canvas_);
    scroll_->setWidgetResizable(false);
    scroll_->setAlignment(Qt::AlignCenter);
    scroll_->setBackgroundRole(QPalette::Dark);

    // right: layers and the chosen object
    auto *right = new QWidget(split);
    auto *rl = new QVBoxLayout(right);
    rl->setContentsMargins(4, 4, 4, 4);
    auto *lbox = new QGroupBox(tr("Layers"), right);
    auto *lv = new QVBoxLayout(lbox);
    layers_ = new QListWidget(lbox);
    layers_->setToolTip(tr("Ticked layers show; the top of the list draws last. Double-click to rename."));
    lv->addWidget(layers_);
    auto *lb = new QHBoxLayout;
    auto btn = [lbox](const QString &t, const QString &tip) {
        auto *b = new QToolButton(lbox);
        b->setText(t);
        b->setToolTip(tip);
        return b;
    };
    QToolButton *addTiles = btn(tr("+ Tiles"), tr("A new tile layer"));
    QToolButton *addObjs = btn(tr("+ Objects"), tr("A new object layer"));
    QToolButton *del = btn(tr("Delete"), tr("Delete the chosen layer"));
    QToolButton *up = btn(tr("↑"), tr("Draw it later (over the others)"));
    QToolButton *down = btn(tr("↓"), tr("Draw it earlier"));
    for (QToolButton *b : {addTiles, addObjs, del, up, down}) {
        lb->addWidget(b);
    }
    lv->addLayout(lb);
    above_ = new QCheckBox(tr("Over the sprites"), lbox);
    above_->setToolTip(tr("Drawn after the game's sprites (pda.draw_map's \"above\"): treetops, roofs"));
    lv->addWidget(above_);
    rl->addWidget(lbox, 1);
    connect(addTiles, &QToolButton::clicked, this, [this]() {
        begin();
        map_.addLayer(Layer::Tiles, QStringLiteral("tiles")); // a name in the file: not translated
        layer_ = map_.layers.size() - 1;
        end(tr("Add Layer"));
    });
    connect(addObjs, &QToolButton::clicked, this, [this]() {
        begin();
        map_.addLayer(Layer::Objects, QStringLiteral("objects"));
        layer_ = map_.layers.size() - 1;
        end(tr("Add Layer"));
    });
    connect(del, &QToolButton::clicked, this, [this]() {
        if (layer_ < 0 || layer_ >= map_.layers.size() || map_.layers.size() < 2) {
            return;
        }
        begin();
        map_.layers.remove(layer_, map_.blockEnd(layer_) - layer_); // a group with its layers
        if (map_.layers.isEmpty()) {
            map_.addLayer(Layer::Tiles, QStringLiteral("tiles"));
        }
        layer_ = qMin(layer_, int(map_.layers.size()) - 1);
        sel_ = {-1, -1};
        end(tr("Delete Layer"));
    });
    auto move = [this](int by) {
        int to = layer_ + by;
        if (layer_ < 0 || to < 0 || to >= map_.layers.size()) {
            return;
        }
        // within its group, past layers only (a group's layers stay together)
        const Layer &a = map_.layers[layer_], &b = map_.layers[to];
        if (a.kind == Layer::Group || b.kind == Layer::Group || a.depth != b.depth) {
            return;
        }
        begin();
        map_.layers.swapItemsAt(layer_, to);
        layer_ = to;
        sel_ = {-1, -1};
        end(tr("Move Layer"));
    };
    connect(up, &QToolButton::clicked, this, [move]() { move(1); });
    connect(down, &QToolButton::clicked, this, [move]() { move(-1); });
    connect(layers_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (!filling_ && row >= 0) {
            setCurrentLayer(map_.layers.size() - 1 - row);
        }
    });
    connect(layers_, &QListWidget::itemChanged, this, [this](QListWidgetItem *it) {
        if (filling_) {
            return;
        }
        int l = map_.layers.size() - 1 - layers_->row(it);
        bool shown = it->checkState() == Qt::Checked;
        QString name = it->text().trimmed();
        if (l < 0 || (map_.layers[l].visible == shown && map_.layers[l].name == name)) {
            return;
        }
        begin();
        map_.layers[l].visible = shown;
        if (!name.isEmpty()) {
            map_.layers[l].name = name;
        }
        end(tr("Change Layer"));
    });
    connect(above_, &QCheckBox::toggled, this, [this](bool on) {
        if (filling_ || layer_ < 0 || layer_ >= map_.layers.size()) {
            return;
        }
        begin();
        if (on) {
            setProp(map_.layers[layer_].props, "above", true);
        } else {
            removeProp(map_.layers[layer_].props, "above");
        }
        end(tr("Change Layer"));
    });

    objBox_ = new QGroupBox(tr("Object"), right);
    auto *of = new QFormLayout(objBox_);
    objName_ = new QLineEdit(objBox_);
    objName_->setObjectName("objectName");
    objName_->setPlaceholderText(tr("e.g. player"));
    objClass_ = new QLineEdit(objBox_);
    objClass_->setPlaceholderText(tr("e.g. coin"));
    auto ospin = [this]() {
        auto *s = new QSpinBox(objBox_);
        s->setRange(-100000, 100000);
        return s;
    };
    objX_ = ospin();
    objY_ = ospin();
    objW_ = ospin();
    objH_ = ospin();
    objW_->setMinimum(0);
    objH_->setMinimum(0);
    objProps_ = new QPlainTextEdit(objBox_);
    objProps_->setPlaceholderText(tr("key = value, one a line"));
    objProps_->setMaximumHeight(80);
    auto *pos = new QHBoxLayout;
    pos->addWidget(objX_);
    pos->addWidget(objY_);
    auto *size = new QHBoxLayout;
    size->addWidget(objW_);
    size->addWidget(objH_);
    of->addRow(tr("Name:"), objName_);
    of->addRow(tr("Class:"), objClass_);
    of->addRow(tr("Place:"), pos);
    of->addRow(tr("Size:"), size);
    of->addRow(tr("Properties:"), objProps_);
    auto *delObj = new QPushButton(tr("Delete Object"), objBox_);
    of->addRow(delObj);
    rl->addWidget(objBox_);
    connect(objName_, &QLineEdit::editingFinished, this, &MapEditor::applyObjectFields);
    connect(objClass_, &QLineEdit::editingFinished, this, &MapEditor::applyObjectFields);
    for (QSpinBox *s : {objX_, objY_, objW_, objH_}) {
        connect(s, &QSpinBox::editingFinished, this, &MapEditor::applyObjectFields);
    }
    connect(objProps_, &QPlainTextEdit::textChanged, this, [this]() {
        if (!filling_ && !objProps_->hasFocus()) {
            applyObjectFields();
        }
    });
    objProps_->installEventFilter(this);
    connect(delObj, &QPushButton::clicked, this, [this]() {
        if (sel_.first < 0) {
            return;
        }
        begin();
        map_.layers[sel_.first].objects.removeAt(sel_.second);
        sel_ = {-1, -1};
        end(tr("Delete Object"));
    });
    auto *delKey = new QAction(this);
    delKey->setShortcut(QKeySequence::Delete);
    delKey->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    connect(delKey, &QAction::triggered, delObj, &QPushButton::click);
    canvas_->addAction(delKey);

    status_ = new QLabel(right);
    status_->setWordWrap(true);
    rl->addWidget(status_);

    split->addWidget(left);
    split->addWidget(scroll_);
    split->addWidget(right);
    split->setStretchFactor(1, 1);
    split->setSizes({200, 600, 220});
    setZoom(zoom_);
    refreshObject();
}

void MapEditor::setTool(Tool t)
{
    tool_ = t;
    for (int i = 0; i < tools_.size(); i++) {
        tools_[i]->setChecked(i == int(t));
    }
    if (t == Objects && !objectLayer()) { // the first object layer
        for (int i = map_.layers.size() - 1; i >= 0; i--) {
            if (map_.layers[i].kind == Layer::Objects) {
                setCurrentLayer(i);
                break;
            }
        }
    } else if (t != Objects && t != Pick && !tileLayer()) {
        for (int i = map_.layers.size() - 1; i >= 0; i--) {
            if (map_.layers[i].kind == Layer::Tiles) {
                setCurrentLayer(i);
                break;
            }
        }
    }
    canvas_->update();
}

void MapEditor::setCurrentLayer(int l)
{
    if (l < 0 || l >= map_.layers.size()) {
        return;
    }
    layer_ = l;
    refreshLayers();
    canvas_->update();
}

bool MapEditor::tileLayer() const
{
    return layer_ >= 0 && layer_ < map_.layers.size() && map_.layers[layer_].kind == Layer::Tiles;
}

bool MapEditor::objectLayer() const
{
    return layer_ >= 0 && layer_ < map_.layers.size() && map_.layers[layer_].kind == Layer::Objects;
}

void MapEditor::setBrush(int set, QRect tiles)
{
    if (set < 0 || set >= map_.tilesets.size()) {
        return;
    }
    brushSet_ = set;
    brushTiles_ = tiles;
    filling_ = true;
    sets_->setCurrentIndex(set);
    filling_ = false;
    palette_->resize(palette_->sizeHint());
    palette_->update();
    refreshTileFields();
}

uint32_t MapEditor::brushGid(int dx, int dy) const
{
    if (brushSet_ >= map_.tilesets.size()) {
        return 0;
    }
    const Tileset &ts = map_.tilesets[brushSet_];
    int w = qMax(1, brushTiles_.width()), h = qMax(1, brushTiles_.height());
    int c = brushTiles_.left() + ((dx % w) + w) % w, r = brushTiles_.top() + ((dy % h) + h) % h;
    int id = r * ts.columns + c;
    return id < ts.count ? uint32_t(ts.firstGid + id) : 0;
}

void MapEditor::setZoom(int z)
{
    zoom_ = qBound(1, z, 8);
    zoomLabel_->setText(QString("%1%").arg(zoom_ * 100));
    canvas_->resize(canvas_->sizeHint());
    canvas_->update();
}

void MapEditor::setGrid(QSize size, QPoint offset)
{
    gridSize_ = size.expandedTo(QSize(1, 1));
    gridOffset_ = QPoint(offset.x() % gridSize_.width(), offset.y() % gridSize_.height());
    filling_ = true;
    gridW_->setValue(gridSize_.width());
    gridH_->setValue(gridSize_.height());
    gridX_->setValue(gridOffset_.x());
    gridY_->setValue(gridOffset_.y());
    filling_ = false;
    canvas_->update();
}

void MapEditor::setSnap(bool on)
{
    snap_ = on;
    snapOn_->setChecked(on);
}

void MapEditor::setShowGrid(bool on)
{
    showGrid_ = on;
    gridOn_->setChecked(on);
    canvas_->update();
}

QPointF MapEditor::snapPoint(QPointF p, bool free) const
{
    if (!snap_ || free) {
        return QPointF(qRound(p.x()), qRound(p.y()));
    }
    auto one = [](qreal v, int size, int off) { return off + qRound((v - off) / size) * size; };
    return QPointF(one(p.x(), gridSize_.width(), gridOffset_.x()), one(p.y(), gridSize_.height(), gridOffset_.y()));
}

QSize MapEditor::screenSize() const
{
    switch (screen_) {
    case 1:
        return QSize(240, 240);
    case 2:
        return QSize(240, 284);
    case 3:
        return QSize(336, 336);
    default:
        return QSize();
    }
}

void MapEditor::setScreen(int which)
{
    screen_ = which;
    if (screens_->currentIndex() != which) {
        screens_->setCurrentIndex(which);
    }
    canvas_->update();
}

void MapEditor::selectObject(int layer, int index)
{
    sel_ = {layer, index};
    if (layer >= 0 && layer != layer_) {
        layer_ = layer;
        refreshLayers();
    }
    refreshObject();
    canvas_->update();
}

void MapEditor::restore(const Map &m)
{
    int sets = map_.tilesets.size();
    map_ = m;
    layer_ = qBound(0, layer_, int(map_.layers.size()) - 1);
    if (sel_.first >= map_.layers.size() || (sel_.first >= 0 && sel_.second >= map_.layers[sel_.first].objects.size())) {
        sel_ = {-1, -1};
    }
    if (sets != map_.tilesets.size()) {
        brushSet_ = qBound(0, brushSet_, qMax(0, int(map_.tilesets.size()) - 1));
        loadSheets();
    }
    edited();
    refreshLayers();
}

void MapEditor::begin()
{
    if (!editing_) {
        before_ = map_;
        editing_ = true;
    }
}

void MapEditor::end(const QString &what)
{
    if (!editing_) {
        return;
    }
    editing_ = false;
    if (map_.toJson() == before_.toJson()) {
        return; // nothing changed
    }
    undo_.push(new Snapshot(this, before_, map_, what));
    edited();
    refreshLayers();
}

void MapEditor::edited()
{
    canvas_->resize(canvas_->sizeHint());
    canvas_->update();
    refreshObject();
    refreshTileFields();
    status_->setText(tr("%1 × %2 tiles of %3 × %4 pixels").arg(map_.width).arg(map_.height).arg(map_.tileW).arg(map_.tileH));
}

void MapEditor::refreshLayers()
{
    filling_ = true;
    layers_->clear();
    for (int i = map_.layers.size() - 1; i >= 0; i--) { // the top draws last
        const Layer &l = map_.layers[i];
        QString kind = l.kind == Layer::Tiles     ? tr("tiles")
                       : l.kind == Layer::Objects ? tr("objects")
                       : l.kind == Layer::Image   ? tr("picture")
                                                  : tr("group");
        auto *it = new QListWidgetItem(QString(l.depth * 4, ' ') + l.name, layers_); // a group's layers under it
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsEditable);
        it->setCheckState(l.visible ? Qt::Checked : Qt::Unchecked);
        it->setToolTip(kind + (l.above() ? tr(", over the sprites") : QString()));
        if (l.kind != Layer::Tiles && l.kind != Layer::Objects) {
            it->setForeground(palette().placeholderText());
        }
    }
    layers_->setCurrentRow(map_.layers.size() - 1 - layer_);
    above_->setEnabled(layer_ >= 0 && layer_ < map_.layers.size());
    above_->setChecked(layer_ >= 0 && layer_ < map_.layers.size() && map_.layers[layer_].above());
    filling_ = false;
}

void MapEditor::refreshObject()
{
    filling_ = true;
    bool on = sel_.first >= 0;
    objBox_->setEnabled(on);
    Object o = on ? map_.layers[sel_.first].objects[sel_.second] : Object();
    objName_->setText(o.name);
    objClass_->setText(o.cls);
    QRectF r = o.rect();
    objX_->setValue(qRound(r.x()));
    objY_->setValue(qRound(r.y()));
    objW_->setValue(qRound(r.width()));
    objH_->setValue(qRound(r.height()));
    objW_->setEnabled(on && !o.point && !o.gid);
    objH_->setEnabled(on && !o.point && !o.gid);
    if (!objProps_->hasFocus()) {
        objProps_->setPlainText(propsText(o.props));
    }
    filling_ = false;
}

void MapEditor::refreshTileFields()
{
    filling_ = true;
    bool on = brushSet_ < map_.tilesets.size();
    for (QWidget *w : {static_cast<QWidget *>(tileSolid_), static_cast<QWidget *>(tilePlatform_),
                       static_cast<QWidget *>(tileClass_), static_cast<QWidget *>(tileFrames_)}) {
        w->setEnabled(on);
    }
    if (on) {
        const Tileset &ts = map_.tilesets[brushSet_];
        Tile t = ts.tileOr(brushTiles_.top() * ts.columns + brushTiles_.left());
        tileSolid_->setChecked(prop(t.props, "solid").toBool());
        tilePlatform_->setChecked(prop(t.props, "platform").toBool());
        tileClass_->setText(t.cls);
        QStringList fr;
        for (const Frame &f : t.anim) {
            fr << QStringLiteral("%1:%2").arg(f.tile).arg(f.ms);
        }
        tileFrames_->setText(fr.join(' '));
    }
    filling_ = false;
}

void MapEditor::applyTileFrames()
{
    if (filling_ || brushSet_ >= map_.tilesets.size()) {
        return;
    }
    const Tileset &cur = map_.tilesets[brushSet_];
    QVector<Frame> anim;
    for (const QString &part : tileFrames_->text().split(QRegularExpression(QStringLiteral("[\\s,]+")), Qt::SkipEmptyParts)) {
        QStringList tm = part.split(':');
        bool ok1 = false, ok2 = true;
        Frame f;
        f.tile = tm[0].toInt(&ok1);
        if (tm.size() > 1) {
            f.ms = tm[1].toInt(&ok2);
        }
        if (!ok1 || !ok2 || f.tile < 0 || f.tile >= cur.count || f.ms <= 0 || f.ms > 60000) {
            status_->setText(tr("Frames are tile:ms pairs, such as 4:150 5:150 (tiles 0 to %1).").arg(cur.count - 1));
            return;
        }
        anim << f;
    }
    const Tile old = cur.tileOr(brushTiles_.top() * cur.columns + brushTiles_.left());
    if (old.anim.size() == anim.size() &&
        std::equal(old.anim.begin(), old.anim.end(), anim.begin(),
                   [](const Frame &a, const Frame &b) { return a.tile == b.tile && a.ms == b.ms; })) {
        return; // nothing changed
    }
    begin();
    Tileset &ts = map_.tilesets[brushSet_];
    Tile &t = ts.tile(brushTiles_.top() * ts.columns + brushTiles_.left());
    t.anim = anim;
    setsChanged_.insert(brushSet_);
    end(tr("Change Animation"));
    canvas_->update();
    palette_->update();
}

bool MapEditor::anyAnimation() const
{
    for (const Tileset &ts : map_.tilesets) {
        for (const Tile &t : ts.tiles) {
            if (!t.anim.isEmpty()) {
                return true;
            }
        }
    }
    return false;
}

int MapEditor::shownTile(int set, int id, int ms) const
{
    if (!animate_ || !animate_->isChecked() || set < 0 || set >= map_.tilesets.size()) {
        return id;
    }
    auto it = map_.tilesets[set].tiles.constFind(id);
    if (it == map_.tilesets[set].tiles.constEnd() || it->anim.isEmpty()) {
        return id;
    }
    int total = 0;
    for (const Frame &f : it->anim) {
        total += f.ms;
    }
    if (total <= 0) {
        return it->anim.first().tile;
    }
    ms %= total;
    for (const Frame &f : it->anim) {
        if (ms < f.ms) {
            return f.tile;
        }
        ms -= f.ms;
    }
    return it->anim.last().tile;
}

void MapEditor::setAnimMs(int ms)
{
    animMs_ = ms;
    canvas_->update();
    palette_->update();
}

void MapEditor::applyObjectFields()
{
    if (filling_ || sel_.first < 0) {
        return;
    }
    begin();
    Object &o = map_.layers[sel_.first].objects[sel_.second];
    o.name = objName_->text().trimmed();
    o.cls = objClass_->text().trimmed();
    o.x = objX_->value();
    if (!o.point && !o.gid) {
        o.w = objW_->value();
        o.h = objH_->value();
    }
    o.y = o.gid ? objY_->value() + o.h : objY_->value();
    o.props = propsFromText(objProps_->toPlainText());
    end(tr("Change Object"));
}

bool MapEditor::addTileset(const QString &file, QString *err)
{
    QString dir = QFileInfo(path_).absolutePath();
    QString tsj = file;
    if (file.endsWith(".png", Qt::CaseInsensitive)) { // its tileset beside it, cut into the map's tiles
        tsj = file.left(file.size() - 4) + ".tsj";
        if (!QFileInfo::exists(tsj)) {
            QImageReader r(file);
            QSize s = r.size();
            if (!s.isValid()) {
                *err = tr("%1 can't be read.").arg(QFileInfo(file).fileName());
                return false;
            }
            Tileset ts;
            ts.name = QFileInfo(file).baseName();
            ts.image = QFileInfo(file).fileName();
            ts.imageW = s.width();
            ts.imageH = s.height();
            ts.tileW = map_.tileW;
            ts.tileH = map_.tileH;
            ts.recount();
            if (!ts.save(tsj, err)) {
                return false;
            }
        }
    }
    Tileset ts;
    if (!ts.load(tsj, err)) {
        return false;
    }
    ts.source = QDir(dir).relativeFilePath(tsj);
    if (ts.source.startsWith("..")) {
        *err = tr("The tileset must be in the project's folder.");
        return false;
    }
    int next = 1;
    for (const Tileset &t : map_.tilesets) {
        if (t.source == ts.source) {
            *err = tr("The map has that tileset already.");
            return false;
        }
        next = qMax(next, t.firstGid + qMax(1, t.count));
    }
    ts.firstGid = next;
    begin();
    map_.tilesets << ts;
    brushSet_ = map_.tilesets.size() - 1;
    brushTiles_ = QRect(0, 0, 1, 1);
    loadSheets();
    end(tr("Add Tileset"));
    return true;
}

void MapEditor::setMapSize(int cols, int rows, int tileW, int tileH)
{
    begin();
    map_.resize(cols, rows);
    map_.tileW = qMax(1, tileW);
    map_.tileH = qMax(1, tileH);
    end(tr("Change Map"));
}

void MapEditor::mapDialog()
{
    QDialog d(this);
    d.setWindowTitle(tr("Map"));
    auto *f = new QFormLayout(&d);
    auto mk = [&d](int v) {
        auto *s = new QSpinBox(&d);
        s->setRange(1, 4096);
        s->setValue(v);
        return s;
    };
    QSpinBox *cols = mk(map_.width), *rows = mk(map_.height), *tw = mk(map_.tileW), *th = mk(map_.tileH);
    auto *props = new QPlainTextEdit(propsText(map_.props), &d);
    props->setPlaceholderText(tr("key = value, one a line (pda.map_prop)"));
    auto *sz = new QHBoxLayout;
    sz->addWidget(cols);
    sz->addWidget(new QLabel(tr("×")));
    sz->addWidget(rows);
    auto *ts = new QHBoxLayout;
    ts->addWidget(tw);
    ts->addWidget(new QLabel(tr("×")));
    ts->addWidget(th);
    f->addRow(tr("Tiles across and down:"), sz);
    f->addRow(tr("Tile size in pixels:"), ts);
    f->addRow(tr("Properties:"), props);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &d);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    f->addRow(bb);
    if (d.exec() != QDialog::Accepted) {
        return;
    }
    begin();
    map_.resize(cols->value(), rows->value());
    map_.tileW = tw->value();
    map_.tileH = th->value();
    map_.props = propsFromText(props->toPlainText());
    end(tr("Change Map"));
}

bool MapEditor::eventFilter(QObject *o, QEvent *e)
{
    if (o == objProps_ && e->type() == QEvent::FocusOut) {
        applyObjectFields(); // the properties, once typed
    }
    return GameDoc::eventFilter(o, e);
}

// ---- Painting tiles ------------------------------------------------------------------------

void MapEditor::paintCell(int c, int r, uint32_t gid)
{
    if (!tileLayer() || c < 0 || r < 0 || c >= map_.width || r >= map_.height) {
        return;
    }
    map_.layers[layer_].data[r * map_.width + c] = gid;
}

void MapEditor::stampAt(int c, int r)
{
    for (int dy = 0; dy < brushTiles_.height(); dy++) {
        for (int dx = 0; dx < brushTiles_.width(); dx++) {
            paintCell(c + dx, r + dy, brushGid(dx, dy));
        }
    }
}

void MapEditor::fillAt(int c0, int r0)
{
    if (!tileLayer() || c0 < 0 || r0 < 0 || c0 >= map_.width || r0 >= map_.height) {
        return;
    }
    QVector<uint32_t> &d = map_.layers[layer_].data;
    uint32_t was = d[r0 * map_.width + c0];
    if (brushTiles_.size() == QSize(1, 1) && was == brushGid(0, 0)) {
        return;
    }
    QVector<char> seen(d.size(), 0);
    QList<QPoint> todo{{c0, r0}};
    while (!todo.isEmpty()) {
        QPoint p = todo.takeLast();
        if (p.x() < 0 || p.y() < 0 || p.x() >= map_.width || p.y() >= map_.height) {
            continue;
        }
        int i = p.y() * map_.width + p.x();
        if (seen[i] || d[i] != was) {
            continue;
        }
        seen[i] = 1;
        d[i] = brushGid(p.x() - c0, p.y() - r0);
        todo << QPoint(p.x() + 1, p.y()) << QPoint(p.x() - 1, p.y()) << QPoint(p.x(), p.y() + 1) << QPoint(p.x(), p.y() - 1);
    }
}

void MapEditor::fillRect(QRect cells)
{
    for (int r = cells.top(); r <= cells.bottom(); r++) {
        for (int c = cells.left(); c <= cells.right(); c++) {
            paintCell(c, r, brushGid(c - cells.left(), r - cells.top()));
        }
    }
}

void MapEditor::pickAt(int c, int r)
{
    // the current layer's tile, else the top visible one there
    QList<int> order{layer_};
    for (int i = map_.layers.size() - 1; i >= 0; i--) {
        order << i;
    }
    for (int i : order) {
        if (i < 0 || i >= map_.layers.size()) {
            continue;
        }
        const Layer &l = map_.layers[i];
        if (l.kind != Layer::Tiles || (!map_.shown(i) && i != layer_) || c < 0 || r < 0 || c >= map_.width ||
            r >= map_.height) {
            continue;
        }
        uint32_t gid = gidOf(l.data[r * map_.width + c]);
        int s = map_.tilesetOf(gid);
        if (s < 0) {
            continue;
        }
        const Tileset &ts = map_.tilesets[s];
        int id = int(gid) - ts.firstGid;
        if (ts.columns > 0 && id < ts.count) {
            setBrush(s, QRect(id % ts.columns, id / ts.columns, 1, 1));
            return;
        }
    }
}

// ---- Objects -------------------------------------------------------------------------------

QPair<int, int> MapEditor::objectAt(QPointF p) const
{
    // the current layer first, then the others from the top
    QList<int> order{layer_};
    for (int i = map_.layers.size() - 1; i >= 0; i--) {
        if (i != layer_) {
            order << i;
        }
    }
    for (int l : order) {
        if (l < 0 || l >= map_.layers.size() || map_.layers[l].kind != Layer::Objects || !map_.shown(l)) {
            continue;
        }
        const QList<Object> &objs = map_.layers[l].objects;
        for (int i = objs.size() - 1; i >= 0; i--) {
            QRectF r = objs[i].rect();
            if (objs[i].point || r.width() < 4 || r.height() < 4) {
                r = QRectF(r.x() - 4, r.y() - 4, qMax(8.0, r.width() + 8), qMax(8.0, r.height() + 8));
            }
            if (r.contains(p)) {
                return {l, i};
            }
        }
    }
    return {-1, -1};
}

QPointF MapEditor::toMap(QPoint w) const
{
    return QPointF(w) / zoom_;
}

void MapEditor::mapPress(QMouseEvent *e)
{
    QPointF p = toMap(e->pos());
    int c = int(std::floor(p.x() / map_.tileW)), r = int(std::floor(p.y() / map_.tileH));
    bool free = e->modifiers() & Qt::AltModifier;
    dragging_ = true;
    dragFrom_ = QPoint(c, r);
    if (e->button() == Qt::RightButton && tool_ != Objects) {
        pickAt(c, r);
        dragging_ = false;
        return;
    }
    if (e->button() != Qt::LeftButton) {
        dragging_ = false;
        return;
    }
    switch (tool_) {
    case Stamp:
        begin();
        stampAt(c, r);
        break;
    case Erase:
        begin();
        paintCell(c, r, 0);
        break;
    case Fill:
        begin();
        fillAt(c, r);
        end(tr("Fill"));
        dragging_ = false;
        break;
    case Rectangle:
        break;
    case Pick:
        pickAt(c, r);
        dragging_ = false;
        break;
    case Objects: {
        QPair<int, int> hit = objectAt(p);
        if (hit.first >= 0) {
            selectObject(hit.first, hit.second);
            begin();
            grab_ = p - map_.layers[hit.first].objects[hit.second].rect().topLeft();
            break;
        }
        if (!objectLayer()) {
            status_->setText(tr("Choose an object layer to place objects on."));
            dragging_ = false;
            break;
        }
        begin();
        QPointF at = snapPoint(p, free);
        Object o;
        if (objectKind_ == PointObject) {
            o.point = true;
            o.x = at.x();
            o.y = at.y();
        } else if (objectKind_ == TileObject) {
            uint32_t gid = brushGid(0, 0);
            if (!gid) {
                status_->setText(tr("Choose a tile in the tileset first."));
                editing_ = false;
                dragging_ = false;
                break;
            }
            const Tileset &ts = map_.tilesets[brushSet_];
            o.gid = gid;
            o.w = ts.tileW;
            o.h = ts.tileH;
            QPointF tl = snapPoint(p - QPointF(ts.tileW / 2.0, ts.tileH / 2.0), free); // the middle at the pointer
            o.x = tl.x();
            o.y = tl.y() + o.h;
            o.cls = ts.tileOr(int(gid) - ts.firstGid).cls;
        } else {
            o.x = at.x();
            o.y = at.y();
            newRect_ = QRectF(at, QSizeF(0, 0));
            drawingRect_ = true;
        }
        int i = map_.addObject(layer_, o);
        selectObject(layer_, i);
        grab_ = p - map_.layers[layer_].objects[i].rect().topLeft();
        break;
    }
    }
    canvas_->update();
}

void MapEditor::mapMove(QMouseEvent *e)
{
    QPointF p = toMap(e->pos());
    int c = int(std::floor(p.x() / map_.tileW)), r = int(std::floor(p.y() / map_.tileH));
    bool free = e->modifiers() & Qt::AltModifier;
    QPoint was = hover_;
    hover_ = QPoint(c, r);
    if (dragging_ && (e->buttons() & Qt::LeftButton)) {
        if (tool_ == Stamp && QPoint(c, r) != was) {
            stampAt(c, r);
        } else if (tool_ == Erase) {
            paintCell(c, r, 0);
        } else if (tool_ == Objects && sel_.first >= 0) {
            Object &o = map_.layers[sel_.first].objects[sel_.second];
            if (drawingRect_) {
                QPointF at = snapPoint(p, free);
                QRectF rr = QRectF(newRect_.topLeft(), at).normalized();
                o.x = rr.x();
                o.y = rr.y();
                o.w = rr.width();
                o.h = rr.height();
            } else {
                QPointF tl = snapPoint(p - grab_, free);
                o.x = tl.x();
                o.y = o.gid ? tl.y() + o.h : tl.y();
            }
            refreshObject();
        }
    }
    QString where = tr("Column %1, row %2 · x %3, y %4").arg(c).arg(r).arg(int(p.x())).arg(int(p.y()));
    status_->setText(where);
    canvas_->update();
}

void MapEditor::mapRelease(QMouseEvent *e)
{
    if (!dragging_) {
        return;
    }
    dragging_ = false;
    QPointF p = toMap(e->pos());
    int c = int(std::floor(p.x() / map_.tileW)), r = int(std::floor(p.y() / map_.tileH));
    switch (tool_) {
    case Stamp:
        end(tr("Paint"));
        break;
    case Erase:
        end(tr("Erase"));
        break;
    case Rectangle:
        begin();
        fillRect(QRect(dragFrom_, QPoint(c, r)).normalized());
        end(tr("Fill Rectangle"));
        break;
    case Objects:
        if (sel_.first >= 0 && drawingRect_) {
            Object &o = map_.layers[sel_.first].objects[sel_.second];
            if (o.w < 1 || o.h < 1) { // a click: a box of one grid cell
                o.w = gridSize_.width();
                o.h = gridSize_.height();
            }
        }
        drawingRect_ = false;
        end(tr("Move Object"));
        break;
    default:
        break;
    }
    dragFrom_ = QPoint(-1, -1);
    canvas_->update();
}

// ---- Drawing -------------------------------------------------------------------------------

void MapEditor::drawTile(QPainter &p, uint32_t tile, const QRectF &cell, qreal opacity) const
{
    int s = map_.tilesetOf(tile);
    if (s < 0) {
        return;
    }
    const Tileset &ts = map_.tilesets[s];
    QRect src = ts.tileRect(shownTile(s, int(gidOf(tile)) - ts.firstGid, animMs_));
    QPixmap sheet = sheets_.value(s);
    if (src.isNull() || sheet.isNull()) {
        return;
    }
    // a taller tile stands on its cell's bottom, as the device draws it
    QRectF to(cell.left(), cell.bottom() - ts.tileH + 1, ts.tileW, ts.tileH);
    if (cell.height() >= ts.tileH) {
        to.moveTop(cell.top() + cell.height() - ts.tileH);
    }
    p.save();
    p.setOpacity(opacity);
    if (tile & (kFlipX | kFlipY | kTurn)) {
        QTransform t;
        if (tile & kTurn) {
            t = QTransform(0, 1, 1, 0, 0, 0);
        }
        t = t * QTransform::fromScale(tile & kFlipX ? -1 : 1, tile & kFlipY ? -1 : 1) *
            QTransform::fromTranslate(to.center().x(), to.center().y());
        p.setTransform(t, true);
        p.drawPixmap(QRectF(-ts.tileW / 2.0, -ts.tileH / 2.0, ts.tileW, ts.tileH), sheet, src);
    } else {
        p.drawPixmap(to, sheet, src);
    }
    p.restore();
}

void MapEditor::paintMap(QPainter &p, const QRect &dirty)
{
    const int z = zoom_;
    const QRect px(0, 0, map_.width * map_.tileW, map_.height * map_.tileH);
    p.fillRect(QRect(QPoint(), px.size() * z), Qt::white);
    p.save();
    p.scale(z, z);
    QRect view(dirty.topLeft() / z, dirty.bottomRight() / z + QPoint(1, 1));
    int c0 = qMax(0, view.left() / map_.tileW - 1), c1 = qMin(map_.width - 1, view.right() / map_.tileW + 1);
    int r0 = qMax(0, view.top() / map_.tileH - 1), r1 = qMin(map_.height - 1, view.bottom() / map_.tileH + 8);
    QFont small = p.font();
    small.setPixelSize(qMax(4, 10 / z * 1));
    for (int li = 0; li < map_.layers.size(); li++) {
        const Layer &l = map_.layers[li];
        if (!map_.shown(li)) {
            continue;
        }
        qreal faded = tool_ != Objects && li != layer_ && tileLayer() ? 0.55 : 1.0; // the layer being painted stands out
        if (l.kind == Layer::Image) { // a picture, at its offset, repeated as Tiled says (parallax: on the device)
            const QString file = l.raw.value("image").toString();
            if (!file.isEmpty() && !pictures_.contains(file)) {
                pictures_.insert(file, QPixmap(QFileInfo(path_).dir().filePath(file)));
            }
            const QPixmap pic = pictures_.value(file);
            if (!pic.isNull()) {
                const int ox = int(l.raw.value("offsetx").toDouble()), oy = int(l.raw.value("offsety").toDouble());
                const bool rx = l.raw.value("repeatx").toBool(), ry = l.raw.value("repeaty").toBool();
                p.save();
                p.setOpacity(faded * l.raw.value("opacity").toDouble(1));
                for (int y = ry ? oy % pic.height() - pic.height() : oy; y < px.height(); y += pic.height()) {
                    for (int x = rx ? ox % pic.width() - pic.width() : ox; x < px.width(); x += pic.width()) {
                        p.drawPixmap(x, y, pic);
                        if (!rx) {
                            break;
                        }
                    }
                    if (!ry) {
                        break;
                    }
                }
                p.restore();
            }
            continue;
        }
        if (l.kind == Layer::Tiles) {
            for (int r = r0; r <= r1; r++) {
                for (int c = c0; c <= c1; c++) {
                    uint32_t t = l.data.value(r * map_.width + c);
                    if (t) {
                        drawTile(p, t, QRectF(c * map_.tileW, r * map_.tileH, map_.tileW, map_.tileH), faded);
                    }
                }
            }
        } else if (l.kind == Layer::Objects) {
            for (int i = 0; i < l.objects.size(); i++) {
                const Object &o = l.objects[i];
                QRectF r = o.rect();
                bool chosen = sel_ == qMakePair(li, i);
                if (o.gid) {
                    drawTile(p, o.gid, r, o.visible ? 1.0 : 0.35);
                }
                QPen pen(objectColor(), 1.0 / z * (chosen ? 2 : 1));
                p.setPen(pen);
                p.setBrush(Qt::NoBrush);
                if (o.point) {
                    qreal s = 4;
                    p.drawLine(QPointF(o.x - s, o.y), QPointF(o.x + s, o.y));
                    p.drawLine(QPointF(o.x, o.y - s), QPointF(o.x, o.y + s));
                    p.drawEllipse(QPointF(o.x, o.y), 2.5, 2.5);
                } else if (!o.gid || chosen) {
                    p.drawRect(r);
                }
                if (chosen) {
                    p.setPen(QPen(palette().highlight().color(), 2.0 / z, Qt::DashLine));
                    p.drawRect(r.adjusted(-1, -1, 1, 1));
                }
                QString label = !o.name.isEmpty() ? o.name : o.cls;
                if (!label.isEmpty() && z >= 2) {
                    p.setFont(small);
                    p.setPen(objectColor());
                    p.drawText(QPointF(r.left(), r.top() - 1), label);
                }
            }
        }
    }
    // the grid
    if (showGrid_) {
        p.setPen(QPen(QColor(0, 0, 0, 40), 0));
        for (int x = gridOffset_.x(); x <= px.width(); x += gridSize_.width()) {
            p.drawLine(x, 0, x, px.height());
        }
        for (int y = gridOffset_.y(); y <= px.height(); y += gridSize_.height()) {
            p.drawLine(0, y, px.width(), y);
        }
    }
    // the device's screens
    QSize scr = screenSize();
    if (scr.isValid()) {
        p.setPen(QPen(QColor(40, 110, 220, 170), 2.0 / z, Qt::DashLine));
        for (int x = scr.width(); x < px.width(); x += scr.width()) {
            p.drawLine(x, 0, x, px.height());
        }
        for (int y = scr.height(); y < px.height(); y += scr.height()) {
            p.drawLine(0, y, px.width(), y);
        }
        p.setPen(QPen(QColor(40, 110, 220, 200), 2.0 / z));
        p.drawRect(QRectF(0, 0, qMin(scr.width(), px.width()), qMin(scr.height(), px.height())));
    }
    // what the tool would do there
    if (hover_.x() >= 0 && tool_ != Objects && tool_ != Pick) {
        QRect cells(hover_, QSize(1, 1));
        if (tool_ == Rectangle && dragFrom_.x() >= 0) {
            cells = QRect(dragFrom_, hover_).normalized();
        } else if (tool_ == Stamp) {
            cells.setSize(brushTiles_.size());
        }
        if (tool_ != Erase) {
            for (int r = cells.top(); r <= cells.bottom(); r++) {
                for (int c = cells.left(); c <= cells.right(); c++) {
                    drawTile(p, brushGid(c - cells.left(), r - cells.top()),
                             QRectF(c * map_.tileW, r * map_.tileH, map_.tileW, map_.tileH), 0.6);
                }
            }
        }
        p.setPen(QPen(palette().highlight().color(), 1.0 / z));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(cells.left() * map_.tileW, cells.top() * map_.tileH, cells.width() * map_.tileW,
                          cells.height() * map_.tileH));
    }
    p.restore();
}
