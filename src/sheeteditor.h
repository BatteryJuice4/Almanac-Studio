// sheeteditor.h — the sprite editor (the user's request 2026-12-20; the OS's docs/games.md): a sprite
// sheet or tileset (.tsj with its PNG) cut into frames of any size; frames drawn pixel by pixel in the
// panel's colours with the frame before shown faintly (onion skin), each frame's collision box,
// class and properties, and named animations with each frame's time and a preview. The device
// reads the same files (pda_sheet_* in pda.h revision 66).
#pragma once

#include <QImage>
#include <QUndoStack>

#include "gamedoc.h"
#include "tiled.h"

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QSpinBox;
class QTimer;
class SheetEditor;

// The chosen frame, big, for drawing.
class FrameCanvas : public QWidget
{
    Q_OBJECT
  public:
    explicit FrameCanvas(SheetEditor *ed);
    QSize sizeHint() const override
    {
        return {360, 360};
    }
    int cell() const; // the size of one pixel on screen
    QPoint origin() const;
    QPoint pixelAt(QPoint widget) const; // in the frame

  protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;

  private:
    SheetEditor *ed_;
};

// Every frame, small; a click chooses one.
class FrameStrip : public QWidget
{
    Q_OBJECT
  public:
    explicit FrameStrip(SheetEditor *ed);
    QSize sizeHint() const override;
    int frameAt(QPoint p) const;

  protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;

  private:
    int scale() const;
    SheetEditor *ed_;
};

class SheetEditor : public GameDoc
{
    Q_OBJECT
  public:
    enum Tool { Pencil, Eraser, Fill, Picker, Box };

    explicit SheetEditor(const QString &path, QWidget *parent = nullptr);
    QString path() const override
    {
        return path_;
    }
    bool isModified() const override;
    bool save(QString *err) override;
    bool load(QString *err) override;

    // A new sheet: a clear picture of `cols` x `rows` frames and its .tsj beside it.
    static bool create(const QString &tsjPath, int frameW, int frameH, int cols, int rows, QString *err);

    const tiled::Tileset &sheet() const
    {
        return ts_;
    }
    const QImage &image() const
    {
        return img_;
    }
    int frame() const
    {
        return frame_;
    }
    void setFrame(int f);
    void setTool(Tool t);
    Tool tool() const
    {
        return tool_;
    }
    void setColor(QColor c)
    {
        color_ = c;
    }
    QColor color() const
    {
        return color_;
    }
    void setOnion(bool on);
    bool onion() const
    {
        return onion_;
    }
    QUndoStack *undoStack()
    {
        return &undo_;
    }
    // Editing (each one undo step; the tests use them too).
    void drawPixel(QPoint p); // with the tool, in the chosen frame
    void setBox(QRect box);   // the chosen frame's collision box; empty: none
    void setFrameSize(int w, int h);
    void addRow();
    bool addAnimation(const QString &name, QString *err); // starting with the chosen frame
    void setAnimation(const QString &name, const QVector<tiled::Frame> &frames);
    void removeAnimation(const QString &name);
    QString currentAnimation() const;
    // What a preview shows `ms` into an animation (as the device: pda_sheet_anim_frame).
    int animFrame(const QString &name, int ms) const;
    void restore(const tiled::Tileset &ts, const QImage &img); // undo and redo

    // The panel's colours (palette indexes 0-7) and clear.
    static QList<QColor> colors();

  private:
    friend class FrameCanvas;
    friend class FrameStrip;
    void build();
    void begin();
    void end(const QString &what);
    void edited();
    void refreshFrame();
    void refreshAnims();
    void refreshAnimFrames();
    void applyFrameFields();
    QString imagePath() const;
    QRect frameRect(int f) const
    {
        return ts_.tileRect(f);
    }
    void fillAt(QPoint p);

    QString path_;
    tiled::Tileset ts_;
    QImage img_;
    QUndoStack undo_;
    tiled::Tileset beforeTs_;
    QImage beforeImg_;
    bool editing_ = false;
    int frame_ = 0;
    Tool tool_ = Pencil;
    QColor color_ = Qt::black;
    bool onion_ = true;
    QPoint boxFrom_{-1, -1};
    QRect boxDraft_;
    int previewMs_ = 0;

    FrameCanvas *canvas_ = nullptr;
    FrameStrip *strip_ = nullptr;
    QList<QAction *> tools_;
    QSpinBox *frameW_ = nullptr, *frameH_ = nullptr;
    QCheckBox *onionBox_ = nullptr, *solid_ = nullptr, *platform_ = nullptr;
    QLineEdit *cls_ = nullptr;
    QPlainTextEdit *props_ = nullptr;
    QLabel *boxLabel_ = nullptr, *frameLabel_ = nullptr, *preview_ = nullptr;
    QListWidget *anims_ = nullptr, *animFrames_ = nullptr;
    QSpinBox *ms_ = nullptr;
    QTimer *play_ = nullptr;
    QWidget *swatches_ = nullptr;
    bool filling_ = false;
};
