// iconeditor.h — draws a project's launcher icon (icon.pbm): 1-bit, up to 32 x 32, with
// previews as the launcher shows it.
#pragma once

#include <QDialog>
#include <QVector>

#include "pbmicon.h"

class QLabel;
class QSpinBox;
class QToolButton;

class IconCanvas : public QWidget
{
    Q_OBJECT
  public:
    enum Tool { Pencil, Fill };
    explicit IconCanvas(QWidget *parent = nullptr);
    void setIcon(const PbmIcon &icon);
    void setFrame(int side)
    {
        frame_ = side;
        update();
    } // the square shown around it
    const PbmIcon &icon() const
    {
        return icon_;
    }
    void setTool(Tool t)
    {
        tool_ = t;
    }
    void edit(const std::function<void(PbmIcon &)> &change); // one undo step
    void undo();
    void redo();
    QSize sizeHint() const override
    {
        return {32 * 14 + 2, 32 * 14 + 2};
    }

  signals:
    void changed();

  protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;

  private:
    int cell() const;
    QPoint origin() const;
    bool cellAt(QPoint p, int *x, int *y) const;
    void paintAt(QPoint p);

    PbmIcon icon_;
    QVector<PbmIcon> undo_, redo_;
    Tool tool_ = Pencil;
    int frame_ = PbmIcon::kMax;
    bool drawing_ = false, ink_ = true;
    QPoint last_{-1, -1};
};

class IconEditor : public QDialog
{
    Q_OBJECT
  public:
    // Edits <dir>/icon.pbm (made if missing). Saves on OK.
    explicit IconEditor(const QString &path, QWidget *parent = nullptr);
    // Edits a bitmap for the image control (no file): read canvas()->icon() after OK.
    IconEditor(const PbmIcon &bitmap, QWidget *parent);
    bool loadedOk() const
    {
        return loaded_;
    }
    void accept() override;
    IconCanvas *canvas() const
    {
        return canvas_;
    }

  private:
    void build(const PbmIcon &icon, int maxSide);
    void updatePreview();

    QString path_;
    bool loaded_ = true;
    bool image_ = false;
    IconCanvas *canvas_;
    QSpinBox *w_, *h_;
    QLabel *preview_, *size_;
};
