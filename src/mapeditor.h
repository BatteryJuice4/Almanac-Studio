// mapeditor.h — the tilemap editor (the user's request 2026-12-20; the OS's docs/games.md): Tiled
// maps (.tmj) painted from tilesets of any tile size, with a grid of any size and offset that
// objects and sprites snap to (Alt places them freely), layers, objects, the device's screens
// marked over the map, and undo. The device draws the same file (pda_map_* in pda.h revision 66).
#pragma once

#include <QElapsedTimer>
#include <QPixmap>
#include <QSet>
#include <QUndoStack>

#include "gamedoc.h"
#include "tiled.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QScrollArea;
class QSpinBox;
class MapEditor;

// The map, drawn at the editor's zoom.
class MapCanvas : public QWidget
{
    Q_OBJECT
  public:
    explicit MapCanvas(MapEditor *ed);
    QSize sizeHint() const override;

  protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void leaveEvent(QEvent *) override;

  private:
    MapEditor *ed_;
};

// A tileset's tiles; dragging picks a block of them as the brush.
class TilePalette : public QWidget
{
    Q_OBJECT
  public:
    explicit TilePalette(MapEditor *ed);
    QSize sizeHint() const override;
    int zoom() const;

  protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;

  private:
    QPoint cellAt(QPoint p) const;
    MapEditor *ed_;
    QPoint anchor_;
};

class MapEditor : public GameDoc
{
    Q_OBJECT
  public:
    enum Tool { Stamp, Fill, Rectangle, Erase, Pick, Objects };
    enum ObjectKind { PointObject, RectObject, TileObject };

    explicit MapEditor(const QString &path, QWidget *parent = nullptr);
    QString path() const override
    {
        return path_;
    }
    bool isModified() const override;
    bool save(QString *err) override;
    bool load(QString *err) override;

    // Making a new map file (with a tile layer and an object layer).
    static bool create(const QString &path, int cols, int rows, int tileW, int tileH, QString *err);

    tiled::Map &map()
    {
        return map_;
    }
    Tool tool() const
    {
        return tool_;
    }
    void setTool(Tool t);
    int currentLayer() const
    {
        return layer_;
    }
    void setCurrentLayer(int l);
    void setObjectKind(ObjectKind k)
    {
        objectKind_ = k;
    }
    // The brush: a block of tiles of tileset `set` (in tiles).
    void setBrush(int set, QRect tiles);
    int brushSet() const
    {
        return brushSet_;
    }
    QRect brushTiles() const
    {
        return brushTiles_;
    }
    uint32_t brushGid(int dx, int dy) const; // the tile at that place in the brush, repeating
    int zoom() const
    {
        return zoom_;
    }
    void setZoom(int z);
    // The grid: its size and offset in pixels, shown or not, snapping or not.
    void setGrid(QSize size, QPoint offset);
    QSize gridSize() const
    {
        return gridSize_;
    }
    QPoint gridOffset() const
    {
        return gridOffset_;
    }
    void setSnap(bool on);
    bool snaps() const
    {
        return snap_;
    }
    void setShowGrid(bool on);
    bool showsGrid() const
    {
        return showGrid_;
    }
    QPointF snapPoint(QPointF p, bool free) const;
    // The screens marked over the map: none, or a device's app area.
    QSize screenSize() const;
    void setScreen(int which); // 0 none, 1 PDA 240 x 240, 2 phone 240 x 284, 3 large 336 x 336
    // The selected object: its layer and index, or -1.
    QPair<int, int> selectedObject() const
    {
        return sel_;
    }
    void selectObject(int layer, int index);
    QUndoStack *undoStack()
    {
        return &undo_;
    }
    void restore(const tiled::Map &m); // undo and redo
    bool addTileset(const QString &file, QString *err); // a .tsj, or a PNG cut into the map's tiles
    void setMapSize(int cols, int rows, int tileW, int tileH);
    QPixmap sheet(int set) const
    {
        return sheets_.value(set);
    }

  protected:
    bool eventFilter(QObject *o, QEvent *e) override;

  private:
    friend class MapCanvas;
    friend class TilePalette;
    void build();
    void loadSheets();
    void refreshLayers();
    void refreshObject();
    void refreshTileFields();
    void applyTileFrames();
    bool anyAnimation() const;

  public:
    // The tile shown for `id` of tileset `set` at `ms` (its animation's frame, as the device's
    // game_sheet_now: looping), or `id` when it has none or animations are off.
    int shownTile(int set, int id, int ms) const;
    void setAnimMs(int ms); // for tests: the animations' clock
    QLineEdit *tileFrames() const
    {
        return tileFrames_;
    }

  private:
    void begin(); // an edit starts: its undo step is made when it ends
    void end(const QString &what);
    void edited(); // the picture and the fields again
    void paintCell(int c, int r, uint32_t gid);
    void stampAt(int c, int r);
    void fillAt(int c, int r);
    void fillRect(QRect cells);
    void pickAt(int c, int r);
    QPair<int, int> objectAt(QPointF p) const;
    QPointF toMap(QPoint widget) const;
    void drawTile(QPainter &p, uint32_t gid, const QRectF &cell, qreal opacity = 1) const;
    void paintMap(QPainter &p, const QRect &dirty);
    void mapPress(QMouseEvent *e);
    void mapMove(QMouseEvent *e);
    void mapRelease(QMouseEvent *e);
    void applyObjectFields();
    void mapDialog();
    bool tileLayer() const;
    bool objectLayer() const;

    QString path_;
    tiled::Map map_;
    QHash<int, QPixmap> sheets_;
    mutable QHash<QString, QPixmap> pictures_; // image layers' pictures, by file
    QSet<int> setsChanged_; // tilesets whose .tsj files need saving
    QUndoStack undo_;
    tiled::Map before_;
    bool editing_ = false;
    Tool tool_ = Stamp;
    ObjectKind objectKind_ = PointObject;
    int layer_ = 0;
    int brushSet_ = 0;
    QRect brushTiles_{0, 0, 1, 1};
    int zoom_ = 2;
    QSize gridSize_{16, 16};
    QPoint gridOffset_;
    bool snap_ = true, showGrid_ = true;
    int screen_ = 1;
    QPair<int, int> sel_{-1, -1};
    QPoint hover_{-1, -1}; // the cell under the pointer
    QPoint dragFrom_{-1, -1};
    QPointF grab_; // where an object was taken, from its top left
    QRectF newRect_; // a rectangle object being drawn
    bool dragging_ = false;
    bool drawingRect_ = false; // a rectangle object being drawn from newRect_'s corner

    MapCanvas *canvas_ = nullptr;
    QScrollArea *scroll_ = nullptr;
    TilePalette *palette_ = nullptr;
    QComboBox *sets_ = nullptr;
    QListWidget *layers_ = nullptr;
    QCheckBox *above_ = nullptr;
    QLabel *zoomLabel_ = nullptr, *status_ = nullptr;
    QSpinBox *gridW_ = nullptr, *gridH_ = nullptr, *gridX_ = nullptr, *gridY_ = nullptr;
    QCheckBox *gridOn_ = nullptr, *snapOn_ = nullptr;
    QComboBox *screens_ = nullptr, *kinds_ = nullptr;
    QLineEdit *objName_ = nullptr, *objClass_ = nullptr;
    QSpinBox *objX_ = nullptr, *objY_ = nullptr, *objW_ = nullptr, *objH_ = nullptr;
    QPlainTextEdit *objProps_ = nullptr;
    QWidget *objBox_ = nullptr;
    QCheckBox *tileSolid_ = nullptr, *tilePlatform_ = nullptr;
    QLineEdit *tileClass_ = nullptr;
    // animated tiles (Tiled's "animation"): played on the map and the palette as the device plays them
    QLineEdit *tileFrames_ = nullptr; // "tile:ms tile:ms", the tileset's own tile numbers
    QCheckBox *animate_ = nullptr;
    QTimer *animTimer_ = nullptr;
    QElapsedTimer animClock_;
    int animMs_ = 0;
    QList<QAction *> tools_;
    bool filling_ = false; // fields being filled in: their signals change nothing
};
