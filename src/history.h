// history.h — going back to an earlier moment (user, 2026-12-13): after each thing a Lua app did,
// its screen and its variables are kept, the latest kMoments of them. A bar under the device has a
// mark for each; a click or drag there, or a row of the History dock, shows that moment: what was
// called, the screen, the variables, and which changed. Looking only: the app itself goes on.
#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QWidget>

#include "simdevice.h"

class QLabel;
class QTreeWidget;

struct Moment {
    DeviceMoment m;
    qint64 ms = 0;       // since the run began
    int times = 1;       // the same again and again, nothing changed (a game's timer)
    QStringList changed; // "count: 2 → 3", against the moment before
    bool error = false;  // the app stopped here; m.calls is why
};

// The marks under the device.
class MomentBar : public QWidget
{
    Q_OBJECT
  public:
    explicit MomentBar(const QList<Moment> *moments, QWidget *parent = nullptr);
    void setCurrent(int i);
    QSize sizeHint() const override
    {
        return {200, 18};
    }
    int at(int x) const; // the nearest moment, -1 if there is none
    int xOf(int i) const;

  signals:
    void picked(int i);

  protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    bool event(QEvent *e) override; // the tooltip

  private:
    const QList<Moment> *moments_;
    int current_ = -1;
};

class HistoryPanel : public QWidget
{
    Q_OBJECT
  public:
    static constexpr int kMoments = 500;

    explicit HistoryPanel(QWidget *parent = nullptr);
    void begin(const QString &app, bool native); // a run starts: what was kept goes
    void add(const DeviceMoment &m);
    void stopped(const QString &why); // an error ended the app
    const QList<Moment> &moments() const
    {
        return moments_;
    }
    MomentBar *bar() const // for under the device
    {
        return bar_;
    }
    int current() const
    {
        return current_;
    }

  public slots:
    void pick(int i);

  signals:
    void picked(); // by the user, on the bar

  protected:
    void showEvent(QShowEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;

  private:
    void fillRow(int i);
    void append(const Moment &m);
    void showMoment();

    QString app_;
    QElapsedTimer clock_;
    QList<Moment> moments_;
    int current_ = -1;
    MomentBar *bar_;
    QTreeWidget *list_, *vars_;
    QLabel *picture_, *empty_;
    QWidget *body_;
};
