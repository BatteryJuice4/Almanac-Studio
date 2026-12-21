// perfpanel.h — the Performance dock: the running app's memory as it goes, and how
// long each thing it did would take on the device (simlib_host_t.work, os/docs/speed.md).
// The times are the device's even while the app runs at this computer's speed.
#pragma once

#include <QElapsedTimer>
#include <QVector>
#include <QWidget>

#include "battery.h"
#include "project.h"
#include "simdevice.h"

class QLabel;
class QSplitter;
class QTreeWidget;
class QTreeWidgetItem;

// One kind of memory over time: a step line from 0 up, with the value under the mouse.
class MemoryGraph : public QWidget
{
    Q_OBJECT
  public:
    explicit MemoryGraph(const QString &name, QWidget *parent = nullptr);
    void clear();
    // small: what the 8 MB boards have of this memory.
    void add(qint64 ms, const DeviceMemory &m, quint32 small);
    const DeviceMemory &last() const
    {
        return last_;
    }
    int points() const
    {
        return int(pts_.size());
    }
    QString summary() const; // "Lua memory: 312 KB, at most 480 KB, of 3,072 KB"
    QSize minimumSizeHint() const override
    {
        return {180, 84};
    }

  protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *) override;

  private:
    struct Point {
        qint64 ms;
        quint32 used;
    };
    QRect plot() const;
    QString name_;
    QVector<Point> pts_;
    DeviceMemory last_;
    quint32 small_ = 0;
    int hover_ = -1; // x of the mouse
};

class PerfPanel : public QWidget
{
    Q_OBJECT
  public:
    explicit PerfPanel(SimDevice *device, QWidget *parent = nullptr);

    void begin(const Project &p); // the project's app was just started: from nothing
    void clear();

    QTreeWidget *list()
    {
        return list_;
    }
    MemoryGraph *memory() // the main one: Lua memory, or the app heap of a native app
    {
        return lua_;
    }
    MemoryGraph *heap()
    {
        return heap_;
    }
    QString said() const;
    const BatteryEstimate &battery() const
    {
        return battery_;
    }
    QLabel *batteryLabel()
    {
        return batteryText_;
    }

    static QString timeText(double ms);
    // Processor, Display, Storage: their colors on the theme.
    static QColor partColor(int part);

  protected:
    void resizeEvent(QResizeEvent *e) override;
    void changeEvent(QEvent *e) override;
    bool eventFilter(QObject *o, QEvent *e) override;

  private:
    void add(const DeviceWork &w);
    void fill(QTreeWidgetItem *it, const DeviceWork &w, int times, qint64 change);
    void showSlowest();
    void setHeader();
    void fitColumns();
    void showBattery();

    SimDevice *device_;
    QString app_;
    bool native_ = false;
    int run_ = -1, seq_ = 0;
    QElapsedTimer clock_;
    MemoryGraph *lua_, *heap_;
    QSplitter *split_;
    QTreeWidget *list_;
    QLabel *slowest_, *about_, *code_, *batteryText_;
    QLabel *frames_; // a game's frames a second (pda.frames), shown while it asks for them
    BatteryEstimate battery_;
    // the newest row, while the same kind of thing goes on (a drag, a timer)
    QTreeWidgetItem *top_ = nullptr;
    DeviceWork topWork_;
    int topTimes_ = 0;
    qint64 topChange_ = 0;
    quint32 before_ = 0; // the memory before the last work
};
