// simview.h — shows the simulated device's panel; the mouse is the stylus and, while it
// has the focus, the keyboard is the device's buttons (as in pda-sim).
#pragma once

#include <QWidget>

class SimDevice;

class SimView : public QWidget
{
    Q_OBJECT
  public:
    explicit SimView(SimDevice *device, QWidget *parent = nullptr);
    QSize sizeHint() const override;
    void setPanelSize(QSize size); // before the first frame arrives

  protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void keyReleaseEvent(QKeyEvent *) override;
    bool focusNextPrevChild(bool) override
    {
        return false;
    } // Tab is the Menu button

  private:
    QRect panelRect() const;
    bool toPanel(QPoint p, int *x, int *y) const;
    int keyFor(int qtKey) const;

    SimDevice *device_;
    QSize panel_{240, 320};
    bool down_ = false;
    QPoint last_{-1, -1};
};
