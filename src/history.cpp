// history.cpp — see history.h.
#include "history.h"

#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QHelpEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QSplitter>
#include <QToolTip>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "theme.h"

namespace
{
QString when(qint64 ms)
{
    return QString("%1:%2.%3")
        .arg(ms / 60000)
        .arg(ms / 1000 % 60, 2, 10, QChar('0'))
        .arg(ms / 100 % 10);
}

// What was called, without the drawing that follows it all the time.
QString callsText(const Moment &m)
{
    QString t = m.m.calls;
    if (t.contains(", app.draw()")) {
        t.remove(", app.draw()");
    }
    return m.times > 1 ? QString("%1  (%2 ×)").arg(t).arg(m.times) : t;
}

QStringList changes(const DeviceMoment &was, const DeviceMoment &now)
{
    QHash<QString, QStringList> old; // two variables can have one name: in order
    for (const auto &v : was.vars) {
        old[v.first] << v.second;
    }
    QStringList out;
    for (const auto &v : now.vars) {
        QStringList &o = old[v.first];
        if (o.isEmpty()) {
            out << QString("%1: %2").arg(v.first, v.second);
        } else if (const QString w = o.takeFirst(); w != v.second) {
            out << QString("%1: %2 → %3").arg(v.first, w, v.second);
        }
    }
    return out;
}

QString firstCall(const QString &calls)
{
    return calls.section('(', 0, 0);
}
} // namespace

// ---- MomentBar ----

MomentBar::MomentBar(const QList<Moment> *moments, QWidget *parent) : QWidget(parent), moments_(moments)
{
    setObjectName("moment-bar");
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFixedHeight(18);
    setCursor(Qt::PointingHandCursor);
    setVisible(false); // until there is something in it
}

void MomentBar::setCurrent(int i)
{
    current_ = i;
    setVisible(!moments_->isEmpty());
    update();
}

int MomentBar::xOf(int i) const
{
    // evenly, at most 12 pixels apart: by time, a burst of taps would be one smudge
    const int n = int(moments_->size()), w = width() - 8;
    const double step = n > 1 ? qMin(12.0, double(w) / (n - 1)) : 0;
    return 4 + qRound(i * step);
}

int MomentBar::at(int x) const
{
    const int n = int(moments_->size());
    if (n == 0) {
        return -1;
    }
    const double step = n > 1 ? qMin(12.0, double(width() - 8) / (n - 1)) : 1;
    return qBound(0, qRound((x - 4) / step), n - 1);
}

void MomentBar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const QColor text = palette().color(QPalette::WindowText);
    QColor dim = text, changed = palette().color(QPalette::Highlight);
    dim.setAlphaF(0.35f);
    p.setPen(dim);
    p.drawLine(2, height() - 2, width() - 3, height() - 2);
    for (int i = 0; i < moments_->size(); i++) {
        const Moment &m = moments_->at(i);
        const int x = xOf(i);
        p.setPen(m.error ? QColor(0xe0, 0x40, 0x40) : m.changed.isEmpty() ? dim : changed);
        p.drawLine(x, m.error || !m.changed.isEmpty() ? 5 : 10, x, height() - 3);
    }
    if (current_ >= 0 && current_ < moments_->size()) {
        const int x = xOf(current_);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(text);
        p.drawPolygon(QPolygon({QPoint(x - 4, 0), QPoint(x + 5, 0), QPoint(x, 6)}));
    }
}

void MomentBar::mousePressEvent(QMouseEvent *e)
{
    if (const int i = at(int(e->position().x())); i >= 0 && e->button() == Qt::LeftButton) {
        emit picked(i);
    }
}

void MomentBar::mouseMoveEvent(QMouseEvent *e)
{
    if (const int i = at(int(e->position().x())); i >= 0 && (e->buttons() & Qt::LeftButton) && i != current_) {
        emit picked(i);
    }
}

bool MomentBar::event(QEvent *e)
{
    if (e->type() == QEvent::ToolTip) {
        auto *h = static_cast<QHelpEvent *>(e);
        const int i = at(h->pos().x());
        if (i >= 0) {
            const Moment &m = moments_->at(i);
            QToolTip::showText(h->globalPos(),
                               when(m.ms) + "  " + callsText(m) + "\n" +
                                   (m.changed.isEmpty() ? QString() : m.changed.mid(0, 6).join("\n") + "\n") +
                                   tr("Click to look back at it"),
                               this);
        }
        return true;
    }
    return QWidget::event(e);
}

// ---- HistoryPanel ----

HistoryPanel::HistoryPanel(QWidget *parent) : QWidget(parent)
{
    bar_ = new MomentBar(&moments_);
    connect(bar_, &MomentBar::picked, this, [this](int i) {
        pick(i);
        emit picked();
    });
    list_ = new QTreeWidget;
    list_->setObjectName("history-list");
    list_->setRootIsDecorated(false);
    list_->setUniformRowHeights(true);
    list_->setHeaderLabels({tr("When"), tr("What was called"), tr("What changed")});
    list_->setColumnWidth(0, 54);
    list_->setColumnWidth(1, 160);
    connect(list_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *it) {
        if (it) {
            pick(list_->indexOfTopLevelItem(it));
        }
    });
    picture_ = new QLabel;
    picture_->setObjectName("history-picture");
    picture_->setAlignment(Qt::AlignCenter);
    picture_->setMinimumSize(120, 100);
    picture_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    vars_ = new QTreeWidget;
    vars_->setObjectName("history-vars");
    vars_->setRootIsDecorated(false);
    vars_->setHeaderLabels({tr("Variable"), tr("Value then")});
    vars_->setColumnWidth(0, 110);
    vars_->setToolTip(tr("The app's variables at that moment; bold: changed by what was called"));
    auto *split = new QSplitter;
    split->addWidget(list_);
    split->addWidget(picture_);
    split->addWidget(vars_);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 1);
    split->setStretchFactor(2, 2);
    split->setSizes({460, 150, 300});
    body_ = split;
    empty_ = new QLabel;
    empty_->setAlignment(Qt::AlignCenter);
    empty_->setWordWrap(true);
    empty_->setForegroundRole(QPalette::PlaceholderText);
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->addWidget(body_, 1);
    v->addWidget(empty_, 1);
    begin(QString(), false);
}

void HistoryPanel::begin(const QString &app, bool native)
{
    app_ = app;
    clock_.start();
    moments_.clear();
    current_ = -1;
    list_->clear();
    vars_->clear();
    picture_->setPixmap(QPixmap());
    bar_->setCurrent(-1);
    body_->hide();
    empty_->show();
    empty_->setText(native ? tr("Looking back works for apps in Lua. For C and Rust: the debugger.")
                           : tr("Run the app: everything it does is kept here, with its screen and its "
                                "variables at that moment."));
}

void HistoryPanel::add(const DeviceMoment &m)
{
    if (app_.isEmpty() || m.app != app_) {
        return; // another app, or a form's preview
    }
    Moment now;
    now.m = m;
    now.ms = clock_.elapsed();
    if (moments_.isEmpty()) {
        append(now);
        return;
    }
    Moment &last = moments_.last();
    now.changed = last.error ? QStringList() : changes(last.m, m);
    // a timer or the pen moving, with nothing to show for it: counted, not kept
    if (!last.error && now.changed.isEmpty() && m.png == last.m.png && firstCall(m.calls) == firstCall(last.m.calls)) {
        last.times++;
        fillRow(int(moments_.size()) - 1);
        return;
    }
    append(now);
}

void HistoryPanel::stopped(const QString &why)
{
    if (moments_.isEmpty()) {
        return;
    }
    Moment m;
    m.m = moments_.last().m; // as it was before: that is what to look at
    m.m.calls = tr("Stopped: %1").arg(why);
    m.ms = clock_.elapsed();
    m.error = true;
    append(m);
}

void HistoryPanel::append(const Moment &m)
{
    const bool atEnd = current_ < 0 || current_ == moments_.size() - 1;
    if (moments_.size() == kMoments) {
        moments_.removeFirst();
        const QSignalBlocker quiet(list_);
        delete list_->takeTopLevelItem(0);
        if (current_ > 0) {
            current_--;
        }
    }
    moments_ << m;
    list_->addTopLevelItem(new QTreeWidgetItem);
    fillRow(int(moments_.size()) - 1);
    body_->show();
    empty_->hide();
    if (atEnd) {
        pick(int(moments_.size()) - 1); // follow the app, unless the user is looking back
    } else {
        bar_->setCurrent(current_);
        showMoment();
    }
}

void HistoryPanel::fillRow(int i)
{
    const Moment &m = moments_[i];
    QTreeWidgetItem *it = list_->topLevelItem(i);
    it->setText(0, when(m.ms));
    it->setText(1, callsText(m));
    it->setText(2, m.changed.join(", "));
    it->setToolTip(1, m.m.calls);
    it->setToolTip(2, m.changed.join("\n"));
    if (m.error) {
        it->setIcon(1, Theme::icon(Theme::Problem));
    }
}

void HistoryPanel::pick(int i)
{
    if (i < 0 || i >= moments_.size()) {
        return;
    }
    current_ = i;
    bar_->setCurrent(i);
    {
        const QSignalBlocker quiet(list_);
        list_->setCurrentItem(list_->topLevelItem(i));
    }
    list_->scrollToItem(list_->topLevelItem(i));
    showMoment();
}

void HistoryPanel::showEvent(QShowEvent *e)
{
    QWidget::showEvent(e);
    showMoment();
}

void HistoryPanel::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    showMoment();
}

void HistoryPanel::showMoment()
{
    if (!isVisible() || current_ < 0) {
        return; // filled when it is shown (showEvent)
    }
    const Moment &m = moments_[current_];
    QPixmap pm;
    pm.loadFromData(m.m.png, "PNG");
    const qreal r = devicePixelRatioF();
    const QSize room = picture_->size() * r;
    if (!pm.isNull() && (pm.width() > room.width() || pm.height() > room.height())) {
        pm = pm.scaled(room, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    pm.setDevicePixelRatio(r);
    picture_->setPixmap(pm);
    QHash<QString, int> changed;
    for (const QString &c : m.changed) {
        changed[c.section(": ", 0, 0)]++;
    }
    vars_->clear();
    for (const auto &v : m.m.vars) {
        auto *it = new QTreeWidgetItem(vars_, {v.first, v.second});
        it->setToolTip(1, v.second);
        if (changed.contains(v.first)) {
            QFont f = it->font(0);
            f.setBold(true);
            it->setFont(0, f);
            it->setFont(1, f);
        }
    }
}
