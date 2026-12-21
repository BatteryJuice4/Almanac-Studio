// perfpanel.cpp — see perfpanel.h.
#include "perfpanel.h"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QToolTip>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#include "psram_sizes.h"
#include "theme.h"

namespace
{
constexpr int kMaxPoints = 4000;
constexpr int kMaxRows = 300;
constexpr double kLongMs = 250;      // a wait people notice
constexpr double kWatchdogMs = 5000; // LUA_RT_TIME_MS: the device stops a Lua app

enum Column { ColOrder, ColWhat, ColTakes, ColCpu, ColLcd, ColStorage, ColMemory, Columns };
enum { ValueRole = Qt::UserRole, PartsRole };

QString kb(double bytes)
{
    const double k = bytes / 1024;
    return QObject::tr("%1 KB").arg(
        QLocale().toString(k, 'f', std::abs(k) < 10 && bytes != 0 ? 1 : 0));
}

// A round number at or above v for an axis (1, 2 or 5 times a power of ten).
double roundUp(double v)
{
    const double p = std::pow(10, std::floor(std::log10(std::max(v, 1.0))));
    for (double m : {1.0, 2.0, 5.0, 10.0}) {
        if (v <= m * p) {
            return m * p;
        }
    }
    return 10 * p;
}

QColor mixed(const QColor &a, const QColor &b, double t)
{
    return QColor::fromRgbF(float(a.redF() * (1 - t) + b.redF() * t),
                            float(a.greenF() * (1 - t) + b.greenF() * t),
                            float(a.blueF() * (1 - t) + b.blueF() * t));
}

// Sorts by the number behind the text.
class Row : public QTreeWidgetItem
{
  public:
    using QTreeWidgetItem::QTreeWidgetItem;
    bool operator<(const QTreeWidgetItem &o) const override
    {
        const int c = treeWidget() ? treeWidget()->sortColumn() : 0;
        if (c == ColWhat) {
            return text(c) < o.text(c);
        }
        return data(c, ValueRole).toDouble() < o.data(c, ValueRole).toDouble();
    }
};

// The time as a bar of its three parts, to the scale of the longest row, then the number.
class TimeBar : public QStyledItemDelegate
{
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    double longest = 1;

    void paint(QPainter *p, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        QStyleOptionViewItem o = option;
        initStyleOption(&o, index);
        const QString text = o.text;
        o.text.clear();
        const QWidget *w = option.widget;
        w->style()->drawControl(QStyle::CE_ItemViewItem, &o, p, w);

        const int textW = o.fontMetrics.horizontalAdvance(QStringLiteral("00,000 ms"));
        const QRect r = option.rect.adjusted(6, 0, -6, 0);
        const double room = r.width() - textW - 6;
        const QVariantList parts = index.data(PartsRole).toList();
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        double x = r.left();
        const double h = std::min(10, r.height() - 6), y = r.center().y() - h / 2 + 0.5;
        int lastPart = -1;
        for (int k = 0; k < parts.size(); k++) {
            if (parts[k].toDouble() / longest * room >= 1) {
                lastPart = k;
            }
        }
        for (int k = 0; k < parts.size() && room > 8; k++) {
            const double len = parts[k].toDouble() / longest * room;
            if (len < 1) {
                continue;
            }
            const QRectF bar(x, y, len, h);
            QPainterPath path;
            if (k == lastPart && len > 4) { // rounded where the bar ends
                path.setFillRule(Qt::WindingFill);
                path.addRoundedRect(bar, 3, 3);
                path.addRect(bar.adjusted(0, 0, -len / 2, 0));
            } else {
                path.addRect(bar);
            }
            p->fillPath(path.simplified(), PerfPanel::partColor(k));
            x += len + 2;
        }
        p->setPen(o.palette.color(o.state & QStyle::State_Selected ? QPalette::HighlightedText
                                                                   : QPalette::Text));
        p->drawText(
            QRectF(std::min(x + 4, double(r.right() - textW)), r.top(), textW + 4, r.height()),
            Qt::AlignVCenter | Qt::AlignLeft, text);
        p->restore();
    }
};

QString whatText(const DeviceWork &w, int times)
{
    switch (w.why) {
    case DeviceWork::Start:
        return QObject::tr("Start");
    case DeviceWork::PenDown:
        return QObject::tr("Touch");
    case DeviceWork::PenMove:
        return times > 1 ? QObject::tr("Drag (%1 moves)").arg(times) : QObject::tr("Drag");
    case DeviceWork::PenUp:
        return QObject::tr("Tap");
    case DeviceWork::Key:
        return QObject::tr("Button");
    case DeviceWork::Command:
        return QObject::tr("Simulator command");
    default:
        return times > 1 ? QObject::tr("Timer or message (%1 times)").arg(times)
                         : QObject::tr("Timer or message");
    }
}

double total(const DeviceWork &w)
{
    return w.cpuMs + w.lcdMs + w.storageMs;
}
} // namespace

// ---- MemoryGraph ---------------------------------------------------------------------------

MemoryGraph::MemoryGraph(const QString &name, QWidget *parent) : QWidget(parent), name_(name)
{
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void MemoryGraph::clear()
{
    pts_.clear();
    last_ = {};
    update();
}

void MemoryGraph::add(qint64 ms, const DeviceMemory &m, quint32 small)
{
    last_ = m;
    small_ = small;
    if (!pts_.isEmpty() && pts_.last().ms == ms) {
        pts_.last().used = std::max(pts_.last().used, m.used);
    } else {
        pts_.append({ms, m.used});
    }
    if (pts_.size() > kMaxPoints) { // two into one, keeping the higher
        QVector<Point> half;
        for (int i = 0; i + 1 < pts_.size(); i += 2) {
            half.append({pts_[i].ms, std::max(pts_[i].used, pts_[i + 1].used)});
        }
        half.append(pts_.last());
        pts_ = half;
    }
    setToolTip(QString());
    update();
}

QString MemoryGraph::summary() const
{
    return last_.size ? tr("%1: %2, at most %3, of %4")
                            .arg(name_, kb(last_.used), kb(last_.peak), kb(last_.size))
                      : name_;
}

QRect MemoryGraph::plot() const
{
    const QFontMetrics fm = fontMetrics();
    return rect().adjusted(fm.horizontalAdvance("0,000 KB") + 10, fm.height() + fm.height() / 2 + 8,
                           -10, -fm.height() - 6);
}

void MemoryGraph::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const QColor ink = palette().color(QPalette::Text),
                 dim = palette().color(QPalette::PlaceholderText),
                 base = palette().color(QPalette::Base), line = PerfPanel::partColor(0);
    p.fillRect(rect(), base);
    p.setPen(ink);
    const QFontMetrics fm = fontMetrics();
    p.drawText(QRect(6, 3, width() - 12, fm.height()), Qt::AlignLeft | Qt::AlignVCenter,
               fm.elidedText(summary(), Qt::ElideRight, width() - 12));
    const QRect r = plot();
    if (pts_.isEmpty() || r.width() < 20 || r.height() < 16) {
        return;
    }
    const double top =
        std::min(roundUp(std::max(last_.peak, 1024u) / 1024.0) * 1024, double(last_.size));
    const qint64 t1 = std::max<qint64>(pts_.last().ms, 1000);
    auto X = [&](double ms) { return r.left() + ms / double(t1) * r.width(); };
    auto Y = [&](double b) { return r.bottom() - b / top * r.height(); };

    p.setPen(mixed(base, ink, 0.15));
    for (double f : {0.0, 0.5, 1.0}) {
        const int y = qRound(Y(top * f));
        p.drawLine(r.left(), y, r.right(), y);
    }
    p.setPen(dim);
    for (double f : {0.0, 1.0}) {
        const QRect lab(0, qRound(Y(top * f)) - fm.height() / 2, r.left() - 5, fm.height());
        p.drawText(lab, Qt::AlignRight | Qt::AlignVCenter, kb(top * f));
    }
    const QRect below(r.left(), r.bottom() + 3, r.width(), fm.height());
    p.drawText(below, Qt::AlignLeft, tr("started"));
    p.drawText(below, Qt::AlignRight,
               t1 < 120000 ? tr("%1 s").arg(t1 / 1000) : tr("%1 min").arg(t1 / 60000));

    // the memory stays as it was until the next work: steps
    QPolygonF steps;
    for (int i = 0; i < pts_.size(); i++) {
        if (i) {
            steps << QPointF(X(double(pts_[i].ms)), Y(pts_[i - 1].used));
        }
        steps << QPointF(X(double(pts_[i].ms)), Y(pts_[i].used));
    }
    steps << QPointF(X(double(t1)), Y(pts_.last().used));
    p.setRenderHint(QPainter::Antialiasing);
    QPolygonF area = steps;
    area << QPointF(steps.last().x(), r.bottom()) << QPointF(steps.first().x(), r.bottom());
    QColor wash = line;
    wash.setAlphaF(0.12f);
    p.setPen(Qt::NoPen);
    p.setBrush(wash);
    p.drawPolygon(area);
    p.setBrush(Qt::NoBrush);
    if (small_ && small_ < last_.size && small_ <= top) { // what a smaller board has

        QPen dash(dim, 1.5);
        dash.setDashPattern({4, 2.7});
        p.setPen(dash);
        p.drawLine(QPointF(r.left(), Y(small_)), QPointF(r.right(), Y(small_)));
        p.setPen(dim);
        p.drawText(QRectF(r.left() + 4, Y(small_) - fm.height() - 1, r.width() - 8, fm.height()),
                   Qt::AlignLeft, tr("8 MB boards have %1").arg(kb(small_)));
    }
    p.setPen(QPen(line, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPolyline(steps);

    if (hover_ >= r.left() && hover_ <= r.right()) {
        const double ms = double(hover_ - r.left()) / r.width() * double(t1);
        int at = 0;
        while (at + 1 < pts_.size() && double(pts_[at + 1].ms) <= ms) {
            at++;
        }
        p.setPen(QPen(dim, 1));
        p.drawLine(hover_, r.top(), hover_, r.bottom());
        p.setPen(QPen(base, 2));
        p.setBrush(line);
        p.drawEllipse(QPointF(hover_, Y(pts_[at].used)), 5, 5);
        const QString t =
            tr("%1 after %2 s").arg(kb(pts_[at].used)).arg(QLocale().toString(ms / 1000, 'f', 1));
        const int tw = fm.horizontalAdvance(t) + 12;
        QRect box(hover_ + 10, r.top(), tw, fm.height() + 6);
        if (box.right() > width() - 2) {
            box.moveRight(hover_ - 10);
        }
        p.setPen(mixed(base, ink, 0.3));
        p.setBrush(palette().color(QPalette::ToolTipBase));
        p.drawRoundedRect(box, 3, 3);
        p.setPen(palette().color(QPalette::ToolTipText));
        p.drawText(box, Qt::AlignCenter, t);
    }
}

void MemoryGraph::mouseMoveEvent(QMouseEvent *e)
{
    hover_ = int(e->position().x());
    update();
}

void MemoryGraph::leaveEvent(QEvent *)
{
    hover_ = -1;
    update();
}

// ---- PerfPanel -----------------------------------------------------------------------------

QColor PerfPanel::partColor(int part)
{
    // blue, orange, aqua: checked for color-blind readers on both themes' backgrounds
    static const char *const dark[] = {"#338ced", "#e76624", "#00a888"};
    static const char *const light[] = {"#257de0", "#f47230", "#00b894"};
    return QColor((Theme::isDark() ? dark : light)[part % 3]);
}

QString PerfPanel::timeText(double ms)
{
    if (ms < 1) {
        return tr("< 1 ms");
    }
    return ms < 10000 ? tr("%1 ms").arg(QLocale().toString(qRound(ms)))
                      : tr("%1 s").arg(QLocale().toString(ms / 1000, 'f', 1));
}

PerfPanel::PerfPanel(SimDevice *device, QWidget *parent) : QWidget(parent), device_(device)
{
    slowest_ = new QLabel;
    slowest_->setObjectName("perfSlowest");
    slowest_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    about_ = new QLabel;
    about_->setForegroundRole(QPalette::PlaceholderText);
    about_->setToolTip(
        tr("What the app does here is timed and scaled to the device's processor, display and "
           "card.\nThe processor's part is an estimate, and changes somewhat from run to run.\n"
           "Breakpoints make Lua code slower while they are set."));
    auto *clearButton = new QPushButton(tr("Clear"));
    connect(clearButton, &QPushButton::clicked, this, &PerfPanel::clear);
    auto *top = new QHBoxLayout;
    top->setContentsMargins(4, 2, 4, 2);
    top->addWidget(slowest_, 1);
    top->addWidget(about_);
    top->addWidget(clearButton);

    lua_ = new MemoryGraph(tr("Lua memory"));
    heap_ = new MemoryGraph(tr("App heap"));
    heap_->setToolTip(tr("Memory the app asks for outside Lua: pictures, ink, pda_malloc."));
    heap_->hide();
    code_ = new QLabel;
    code_->setWordWrap(true);
    code_->setForegroundRole(QPalette::PlaceholderText);
    code_->setContentsMargins(6, 0, 6, 2);
    code_->hide();
    auto *graphs = new QWidget;
    auto *gl = new QVBoxLayout(graphs);
    gl->setContentsMargins(0, 0, 0, 0);
    gl->setSpacing(2);
    gl->addWidget(lua_, 1);
    gl->addWidget(heap_, 1);
    gl->addWidget(code_);

    list_ = new QTreeWidget;
    list_->setObjectName("perfList");
    list_->setColumnCount(Columns);
    list_->setRootIsDecorated(false);
    list_->setUniformRowHeights(true);
    list_->setItemDelegateForColumn(ColTakes, new TimeBar(list_));
    list_->setSortingEnabled(true);
    list_->sortByColumn(ColOrder, Qt::DescendingOrder); // the newest first
    list_->viewport()->installEventFilter(this);
    setHeader();
    connect(Theme::instance(), &Theme::changed, this, &PerfPanel::setHeader);

    split_ = new QSplitter(Qt::Horizontal);
    split_->addWidget(graphs);
    split_->addWidget(list_);
    split_->setStretchFactor(0, 1);
    split_->setStretchFactor(1, 3);
    split_->setSizes({240, 720});
    split_->setChildrenCollapsible(false);

    batteryText_ = new QLabel;
    batteryText_->setObjectName("perfBattery");
    batteryText_->setWordWrap(true);
    batteryText_->setContentsMargins(6, 0, 6, 3);
    batteryText_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto *batteryClock = new QTimer(this); // the time on screen goes on between pieces of work
    connect(batteryClock, &QTimer::timeout, this, [this] {
        if (device_->isRunning() && run_ == device_->runs() && !app_.isEmpty()) {
            battery_.at(clock_.elapsed());
            showBattery();
        }
    });
    batteryClock->start(1000);

    frames_ = new QLabel;
    frames_->setObjectName("perfFrames");
    frames_->setContentsMargins(6, 0, 6, 3);
    frames_->hide();

    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);
    l->addLayout(top);
    l->addWidget(frames_);
    l->addWidget(batteryText_);
    l->addWidget(split_, 1);
    connect(device_, &SimDevice::worked, this, &PerfPanel::add);
    clear();
}

void PerfPanel::setHeader()
{
    list_->setHeaderLabels({tr("#"), tr("What"), tr("On the device"), tr("Processor"),
                            tr("Display"), tr("Storage"), tr("Memory")});
    for (int k = 0; k < 3; k++) { // the bars' legend
        QPixmap sw(10, 10);
        sw.fill(partColor(k));
        list_->headerItem()->setIcon(ColCpu + k, QIcon(sw));
    }
    list_->headerItem()->setToolTip(ColMemory,
                                    tr("How much more (or less) memory the app had afterwards"));
    const QFontMetrics fm = fontMetrics();
    list_->header()->setStretchLastSection(false);

    list_->setColumnWidth(ColOrder, fm.horizontalAdvance("0000") + 10);
    list_->setColumnWidth(ColWhat, fm.horizontalAdvance(tr("Drag (000 moves)")) + 12);
    for (int c : {ColCpu, ColLcd, ColStorage, ColMemory}) {
        list_->setColumnWidth(c, fm.horizontalAdvance("Processor") + 28);
        list_->headerItem()->setTextAlignment(c, Qt::AlignRight | Qt::AlignVCenter);
    }
    fitColumns();
    list_->viewport()->update();
}

// The bars get what the numbers leave, but never too little to compare.
void PerfPanel::fitColumns()
{
    int others = 0;
    for (int c = 0; c < Columns; c++) {
        others += c == ColTakes ? 0 : list_->columnWidth(c);
    }
    list_->setColumnWidth(ColTakes, std::max(170, list_->viewport()->width() - others));
}

bool PerfPanel::eventFilter(QObject *o, QEvent *e)
{
    if (o == list_->viewport() && e->type() == QEvent::Resize) {
        fitColumns();
    }
    return QWidget::eventFilter(o, e);
}

void PerfPanel::begin(const Project &p)
{
    app_ = p.id;
    native_ = p.isNative();
    run_ = device_->runs();
    const QFileInfo bin(p.path("app.bin"));
    code_->setVisible(native_);
    code_->setText(bin.exists()
                       ? tr("On the device the app's own code (app.bin, %1) is in this memory too.")
                             .arg(kb(double(bin.size())))
                       : tr("On the device the app's own code is in this memory too."));
    lua_->setVisible(!native_);
    heap_->setVisible(native_);
    clear();
}

void PerfPanel::clear()
{
    lua_->clear();
    frames_->hide();
    heap_->clear();
    top_ = nullptr;
    list_->clear();
    static_cast<TimeBar *>(list_->itemDelegateForColumn(ColTakes))->longest = 1;
    seq_ = 0;
    before_ = 0;
    clock_.start();
    battery_.clear();
    showBattery();
    const QString dev = device_->speed().isEmpty() ? QStringLiteral("rev1")
                                                   : QFileInfo(device_->speed()).fileName();
    about_->setText(tr("Estimated for %1").arg(dev));
    showSlowest();
}

QString PerfPanel::said() const
{
    return slowest_->text();
}

void PerfPanel::fill(QTreeWidgetItem *it, const DeviceWork &w, int times, qint64 change)
{
    const double ms = total(w);
    it->setText(ColWhat, whatText(w, times));
    it->setText(ColTakes, timeText(ms));
    it->setData(ColTakes, ValueRole, ms);
    it->setData(ColTakes, PartsRole, QVariantList{w.cpuMs, w.lcdMs, w.storageMs});
    const double parts[] = {w.cpuMs, w.lcdMs, w.storageMs};
    for (int k = 0; k < 3; k++) {
        it->setText(ColCpu + k, parts[k] > 0 ? timeText(parts[k]) : QString());
        it->setData(ColCpu + k, ValueRole, parts[k]);
        it->setTextAlignment(ColCpu + k, Qt::AlignRight | Qt::AlignVCenter);
    }
    it->setText(ColMemory,
                std::abs(change) < 52 ? QString() : (change > 0 ? "+" : "") + kb(double(change)));
    it->setData(ColMemory, ValueRole, double(change));
    it->setTextAlignment(ColMemory, Qt::AlignRight | Qt::AlignVCenter);
    QString tip = times > 1 ? tr("The slowest of %1.").arg(times) : QString();
    if (!native_ && ms >= kWatchdogMs) {
        it->setIcon(ColWhat, Theme::icon(Theme::Problem));
        tip = tr("Too long: the device stops a Lua app that is busy for 5 seconds.") +
              (tip.isEmpty() ? "" : "\n" + tip);
    } else if (ms >= kLongMs) {
        it->setIcon(ColWhat, Theme::icon(Theme::Warning));
        tip = tr("Long enough to notice.") + (tip.isEmpty() ? "" : "\n" + tip);
    }
    for (int c = 0; c < Columns; c++) {
        it->setToolTip(c, tip);
    }
}

void PerfPanel::add(const DeviceWork &w)
{
    if (w.run != run_ || w.app != app_) {
        return; // another app, a form's preview, or the run before
    }
    battery_.add(w, clock_.elapsed());
    showBattery();
    // A game's frames: as many a second as it asked for, or fewer when its frames take too long
    // (Device > Speed shows the device's own rate; Device > Game > Speed slows it on purpose).
    frames_->setVisible(w.fpsAsked > 0);
    if (w.fpsAsked > 0) {
        frames_->setText(tr("Frames: %1 a second, of the %2 asked for").arg(w.fps).arg(w.fpsAsked));
        frames_->setForegroundRole(w.fps && w.fps < w.fpsAsked * 9 / 10 ? QPalette::Text
                                                                         : QPalette::PlaceholderText);
        frames_->setToolTip(w.fps && w.fps < w.fpsAsked * 9 / 10
                                ? tr("Each frame takes longer than its share of a second: draw less each frame, "
                                     "or ask for fewer frames")
                                : QString());
    }
    const DeviceMemory &mem = native_ ? w.heap : w.lua;
    if (w.why == DeviceWork::Start) {
        before_ = 0;
    }
    if (!native_ && w.lua.size) {
        lua_->add(clock_.elapsed(), w.lua, PSRAM8_LUA_HEAP);
    }
    if (native_ || w.heap.used || heap_->points()) {
        heap_->add(clock_.elapsed(), w.heap, PSRAM8_APP_HEAP);
        heap_->show();
    }
    const qint64 change = mem.size ? qint64(mem.used) - qint64(before_) : 0;
    if (mem.size) {
        before_ = mem.used;
    }
    if (total(w) < 1 && !w.draws && std::abs(change) < 1024) {
        return; // nothing to see: the OS's chores, a pen that did nothing
    }
    const bool goesOn = top_ && w.why == topWork_.why &&
                        (w.why == DeviceWork::PenMove || w.why == DeviceWork::Other);
    if (goesOn) {
        topTimes_++;
        topChange_ += change;
        if (total(w) > total(topWork_)) {
            topWork_ = w;
        }
    } else {
        topWork_ = w;
        topTimes_ = 1;
        topChange_ = change;
        top_ = new Row;
        top_->setData(ColOrder, Qt::DisplayRole, ++seq_);
        top_->setData(ColOrder, ValueRole, seq_);
    }
    auto *bar = static_cast<TimeBar *>(list_->itemDelegateForColumn(ColTakes));
    if (total(topWork_) > bar->longest) {
        bar->longest = total(topWork_);
        list_->viewport()->update();
    }
    fill(top_, topWork_, topTimes_, topChange_);
    if (!goesOn) {
        list_->addTopLevelItem(top_);
        if (list_->topLevelItemCount() > kMaxRows) { // the oldest goes, unless it is the slowest
            QTreeWidgetItem *old = nullptr;
            for (int i = 0; i < list_->topLevelItemCount(); i++) {
                QTreeWidgetItem *it = list_->topLevelItem(i);
                if (it->data(ColTakes, ValueRole).toDouble() < bar->longest &&
                    (!old || it->data(ColOrder, ValueRole).toInt() <
                                 old->data(ColOrder, ValueRole).toInt())) {
                    old = it;
                }
            }
            if (old != top_) {
                delete old;
            }
        }
    }
    showSlowest();
}

void PerfPanel::showBattery()
{
    batteryText_->setText(battery_.summary());
    QStringList tip = battery_.advice();
    tip << tr("Estimated from the app's work on the device (above), how often it wakes the device, and what "
              "is on (Wi-Fi, Bluetooth, the front light, staying awake, web requests), with typical currents "
              "for the parts: the device's own Battery Use works the same way. Until the parts are measured, "
              "compare apps and versions rather than trusting the numbers.");
    batteryText_->setToolTip(tip.join("\n\n"));
    const bool warn = battery_.advice().size() > (battery_.backgroundRuns() > 0 ? 1 : 0);
    batteryText_->setForegroundRole(warn ? QPalette::Text : QPalette::PlaceholderText);
    if (warn && !battery_.advice().isEmpty()) {
        batteryText_->setText(battery_.summary() + " " + battery_.advice().first());
    }
}

void PerfPanel::showSlowest()
{
    const QTreeWidgetItem *worst = nullptr;
    for (int i = 0; i < list_->topLevelItemCount(); i++) {
        const QTreeWidgetItem *it = list_->topLevelItem(i);
        if (!worst || it->data(ColTakes, ValueRole).toDouble() >
                          worst->data(ColTakes, ValueRole).toDouble()) {
            worst = it;
        }
    }
    slowest_->setText(
        worst ? tr("Slowest: %1, %2 (#%3)")
                    .arg(worst->text(ColWhat), worst->text(ColTakes), worst->text(ColOrder))
              : tr("Run the app (F5) and use it: what it does shows here."));
}

void PerfPanel::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    const Qt::Orientation o = width() < 620 ? Qt::Vertical : Qt::Horizontal;
    if (split_->orientation() != o) {
        split_->setOrientation(o);
        split_->setSizes(o == Qt::Vertical ? QList<int>{200, 300}
                                           : QList<int>{width() / 4, width() * 3 / 4});
    }
}

void PerfPanel::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    if (e->type() == QEvent::FontChange) {
        setHeader();
    }
}
