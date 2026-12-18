// testspanel.cpp — see testspanel.h.
#include "testspanel.h"

#include <algorithm>

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QMouseEvent>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "simdevice.h"
#include "theme.h"

namespace
{
// "1 test" / "2 tests" (no translations are loaded, so tr's %n plurals would show "(s)")
QString count(int n, const QString &one, const QString &many)
{
    return (n == 1 ? one : many).arg(n);
}

enum Role { NameRole = Qt::UserRole, LineRole, ActualRole, RefRole, SlowRole };

QToolButton *button(QWidget *parent, const QString &text, const QString &tip, Theme::Icon icon)
{
    auto *b = new QToolButton(parent);
    b->setText(text);
    b->setToolTip(tip);
    b->setIcon(Theme::icon(icon));
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setAutoRaise(true);
    return b;
}
} // namespace

TestsPanel::TestsPanel(SimDevice *device, QWidget *parent)
    : QWidget(parent), device_(device), runner_(new TestRunner(this)),
      recorder_(new TestRecorder(this))
{
    record_ = button(this, tr("Record"),
                     tr("Record a test: the app starts on a fresh device and what you do "
                        "on it is written down"),
                     Theme::Play);
    check_ = button(this, tr("Check Screen"),
                    tr("While recording: the test compares the screen here"), Theme::Check);
    run_ = button(this, tr("Run"), tr("Run the chosen tests"), Theme::Play);
    runAll_ = button(this, tr("Run All"), tr("Run every test"), Theme::Play);
    update_ = button(
        this, tr("Update Pictures"),
        tr("Run the chosen tests and save what they see as their pictures (look at them after)"),
        Theme::FileImage);
    stop_ = button(this, tr("Stop"), tr("Stop the tests"), Theme::Stop);
    status_ = new QLabel(this);
    status_->setTextInteractionFlags(Qt::TextSelectableByMouse);

    auto *bar = new QHBoxLayout;
    bar->setContentsMargins(4, 2, 4, 2);
    bar->setSpacing(2);
    for (QToolButton *b : {record_, check_, run_, runAll_, update_, stop_}) {
        bar->addWidget(b);
    }
    bar->addSpacing(8);
    bar->addWidget(status_, 1);

    list_ = new QTreeWidget(this);
    list_->setHeaderLabels({tr("Test"), tr("Result")});
    list_->header()->setStretchLastSection(true);
    list_->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    list_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    list_->setToolTip(
        tr("Double-click a test or a failure to open the script there; a failed check "
           "shows its pictures."));
    list_->setContextMenuPolicy(Qt::CustomContextMenu);

    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    lay->addLayout(bar);
    lay->addWidget(list_, 1);

    connect(record_, &QToolButton::clicked, this, [this]() {
        if (recorder_->isRecording()) {
            stopRecording();
        } else {
            askRecord();
        }
    });
    connect(check_, &QToolButton::clicked, this, [this]() {
        QString n = recorder_->check();
        if (!n.isEmpty()) {
            status_->setText(
                tr("Recording %1: the screen is checked here (%2).").arg(recording_, n));
        }
    });
    connect(run_, &QToolButton::clicked, this, [this]() {
        QStringList names = selectedTests();
        emit runRequested(names.isEmpty() ? listTests(project_) : names, false);
    });
    connect(runAll_, &QToolButton::clicked, this,
            [this]() { emit runRequested(listTests(project_), false); });
    connect(update_, &QToolButton::clicked, this, [this]() {
        QStringList names = selectedTests();
        if (names.isEmpty()) {
            names = listTests(project_);
        }
        if (QMessageBox::question(this, tr("Update Pictures"),
                                  count(int(names.size()),
                                        tr("Save what %1 test sees now as its pictures?"),
                                        tr("Save what %1 tests see now as their pictures?")) +
                                      " " +
                                      tr("The old pictures are replaced: look at the new ones "
                                         "before you keep them.")) == QMessageBox::Yes) {
            emit runRequested(names, true);
        }
    });
    connect(stop_, &QToolButton::clicked, this, [this]() {
        runner_->cancel();
        status_->setText(tr("Stopped."));
        updateButtons();
    });
    connect(list_, &QTreeWidget::itemSelectionChanged, this, &TestsPanel::updateButtons);
    connect(list_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it) {
        if (!it->data(0, ActualRole).toString().isEmpty()) {
            compare(it);
            return;
        }
        QString name = it->data(0, NameRole).toString();
        if (!name.isEmpty()) {
            emit openScript("tests/" + name + ".txt", it->data(0, LineRole).toInt());
        }
    });
    connect(list_, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QTreeWidgetItem *it = list_->itemAt(pos);
        if (!it) {
            return;
        }
        QString name = it->data(0, NameRole).toString();
        QMenu m;
        m.addAction(tr("Open Script"), this, [this, name, it]() {
            emit openScript("tests/" + name + ".txt", it->data(0, LineRole).toInt());
        });
        if (!it->data(0, ActualRole).toString().isEmpty()) {
            m.addAction(tr("Compare Pictures..."), this, [this, it]() { compare(it); });
        }
        if (it->data(0, SlowRole).toBool()) {
            m.addAction(tr("Keep the New Speed"), this, [this, name]() { keepSpeed(name); })
                ->setToolTip(tr("It is meant to take this long now: compare with this run from now on"));
        }
        if (it->parent() && !it->data(0, SlowRole).toBool() && aiThere_ && aiThere_()) { // a failed check
            m.addAction(tr("Ask AI..."), this, [this, name, it]() {
                const QImage ref(it->data(0, RefRole).toString()),
                    actual(it->data(0, ActualRole).toString());
                const int line = it->data(0, LineRole).toInt();
                QString text = tr("The test tests/%1.txt fails at line %2: %3").arg(name).arg(line).arg(it->text(0));
                QVector<QImage> pictures;
                if (!ref.isNull() && !actual.isNull()) {
                    pictures = {ref, actual};
                    text += "\n" + tr("The first picture is how the screen should look, the second is how "
                                      "it looked. Is the app wrong, or the saved picture?");
                } else {
                    text += "\n" + tr("Why, and how do I fix it?");
                }
                emit askAi(text, pictures);
            });
        }
        if (!it->parent()) {
            m.addAction(tr("Run"), this, [this, name]() { emit runRequested({name}, false); });
            m.addSeparator();
            m.addAction(tr("Delete Test..."), this, [this, name]() {
                if (QMessageBox::question(this, tr("Delete Test"),
                                          tr("Delete the test %1 and its pictures?").arg(name)) !=
                    QMessageBox::Yes) {
                    return;
                }
                QFile::remove(testScript(project_, name));
                for (const QFileInfo &f :
                     QDir(testRefDir(project_)).entryInfoList({name + "_*.png"})) {
                    QFile::remove(f.absoluteFilePath());
                }
                QFile::remove(testSpeedFile(project_, name));
                refresh();
            });
        }
        m.exec(list_->viewport()->mapToGlobal(pos));
    });

    connect(runner_, &TestRunner::testStarted, this, [this](const QString &name) {
        if (QTreeWidgetItem *it = itemFor(name)) {
            qDeleteAll(it->takeChildren());
            it->setText(1, tr("running..."));
            it->setIcon(0, Theme::icon(Theme::Continue));
        }
        status_->setText(tr("Running %1...").arg(name));
    });
    connect(runner_, &TestRunner::testFinished, this, &TestsPanel::showResult);
    connect(runner_, &TestRunner::done, this, [this]() {
        if (updating_) {
            status_->setText(tr("Pictures saved in tests/ref: look at them before you keep them."));
        } else {
            QString t = failed_ ? tr("%1 passed, %2 failed.").arg(passed_).arg(failed_)
                                : count(passed_, tr("%1 test passed."), tr("%1 tests passed."));
            if (slower_) {
                t += " " + count(slower_, tr("%1 step is slower than before."),
                                 tr("%1 steps are slower than before."));
            }
            status_->setText(t);
        }
        emit finished(passed_, failed_);
        updateButtons();
    });
    connect(recorder_, &TestRecorder::lineAdded, this, [this](const QString &line) {
        status_->setText(tr("Recording %1: %2").arg(recording_, line));
    });
    connect(device_, &SimDevice::penSent, recorder_,
            [this](int what, int x, int y) { recorder_->pen(what, x, y); });
    connect(device_, &SimDevice::keySent, recorder_,
            [this](int k, bool down) { recorder_->key(k, down); });
    connect(device_, &SimDevice::runningChanged, this, [this](bool on) {
        if (!on && recorder_->isRecording()) {
            stopRecording(); // the app was stopped: what was done so far is kept
        }
    });
    updateButtons();
}

void TestsPanel::setProject(const Project &p)
{
    runner_->cancel();
    project_ = p;
    status_->clear();
    refresh();
}

void TestsPanel::refresh()
{
    QHash<QString, QPair<QIcon, QString>> last; // keep the results shown
    for (int i = 0; i < list_->topLevelItemCount(); i++) {
        QTreeWidgetItem *it = list_->topLevelItem(i);
        last[it->data(0, NameRole).toString()] = {it->icon(0), it->text(1)};
    }
    list_->clear();
    if (project_.isOpen()) {
        for (const QString &n : listTests(project_)) {
            auto *it = new QTreeWidgetItem(list_, {n, last.value(n).second});
            it->setData(0, NameRole, n);
            it->setIcon(0, last.contains(n) ? last[n].first : Theme::icon(Theme::FileText));
        }
    }
    if (project_.isOpen() && list_->topLevelItemCount() == 0 && !recorder_->isRecording()) {
        status_->setText(tr("No tests yet: Record one, then Run."));
    }
    updateButtons();
}

QStringList TestsPanel::selectedTests() const
{
    QStringList out;
    for (QTreeWidgetItem *it : list_->selectedItems()) {
        QString n = it->data(0, NameRole).toString();
        if (!n.isEmpty() && !out.contains(n)) {
            out << n;
        }
    }
    return out;
}

QTreeWidgetItem *TestsPanel::itemFor(const QString &name) const
{
    for (int i = 0; i < list_->topLevelItemCount(); i++) {
        if (list_->topLevelItem(i)->data(0, NameRole).toString() == name) {
            return list_->topLevelItem(i);
        }
    }
    return nullptr;
}

void TestsPanel::runTests(const QStringList &names, bool updateRefs, const QString &panel)
{
    if (names.isEmpty()) {
        return;
    }
    passed_ = failed_ = slower_ = 0;
    updating_ = updateRefs;
    runner_->run(project_, names, updateRefs, panel);
    updateButtons();
}

void TestsPanel::showResult(const TestResult &r)
{
    QTreeWidgetItem *it = itemFor(r.name);
    if (!it) {
        return;
    }
    if (r.failed == 0) {
        passed_++;
        it->setIcon(0, Theme::icon(Theme::Check));
        it->setText(1, r.updated ? tr("pictures saved") : tr("passed"));
    } else {
        failed_++;
        it->setIcon(0, Theme::icon(Theme::Problem));
        it->setText(1, r.failed < 0
                           ? tr("could not run")
                           : count(r.failed, tr("%1 check failed"), tr("%1 checks failed")));
        for (const TestFailure &f : r.failures) {
            auto *c = new QTreeWidgetItem(
                it, {f.line > 0 ? tr("line %1").arg(f.line) : QString(), f.message});
            c->setData(0, NameRole, r.name);
            c->setData(0, LineRole, f.line);
            c->setData(0, ActualRole, f.actual);
            c->setData(0, RefRole, f.ref);
            c->setIcon(0, Theme::icon(f.actual.isEmpty() ? Theme::Problem : Theme::FileImage));
            if (!f.actual.isEmpty()) {
                c->setToolTip(1, tr("Double-click to compare the pictures"));
            }
        }
        it->setExpanded(true);
        emit note(tr("Test %1: %2").arg(r.name, it->text(1)));
    }
    speed_[r.name] = r.speed;
    it->setData(0, SlowRole, !r.slower.isEmpty());
    if (r.slower.isEmpty()) {
        return;
    }
    slower_ += int(r.slower.size());
    it->setText(1, it->text(1) + ", " +
                       count(int(r.slower.size()), tr("%1 step slower"), tr("%1 steps slower")));
    if (r.failed == 0) {
        it->setIcon(0, Theme::icon(Theme::Warning));
    }
    for (const SlowStep &s : r.slower) {
        auto *c = new QTreeWidgetItem(
            it, {s.line > 0 ? tr("line %1").arg(s.line) : QString(), slowText(s)});
        c->setData(0, NameRole, r.name);
        c->setData(0, LineRole, s.line);
        c->setData(0, SlowRole, true);
        c->setIcon(0, Theme::icon(Theme::Warning));
        c->setToolTip(1, tr("Compared with tests/ref/%1.speed. If it is meant to be so: right-click, "
                            "Keep the New Speed.").arg(r.name));
        emit note(tr("Test %1: %2").arg(r.name, slowText(s)));
    }
    it->setExpanded(true);
}

void TestsPanel::keepSpeed(const QString &name)
{
    if (!speed_.contains(name) ||
        !writeSpeed(testSpeedFile(project_, name), name, speed_[name])) {
        return;
    }
    if (QTreeWidgetItem *it = itemFor(name)) {
        it->setText(1, tr("new speed kept: run again"));
        it->setData(0, SlowRole, false);
        for (int i = it->childCount() - 1; i >= 0; i--) {
            if (it->child(i)->data(0, SlowRole).toBool()) {
                delete it->takeChild(i);
            }
        }
    }
}

void TestsPanel::updateButtons()
{
    bool open = project_.isOpen(), rec = recorder_->isRecording(), busy = runner_->isRunning();
    bool any = list_->topLevelItemCount() > 0;
    record_->setEnabled(open && !busy);
    record_->setText(rec ? tr("Stop Recording") : tr("Record"));
    record_->setIcon(Theme::icon(rec ? Theme::Stop : Theme::Play));
    check_->setEnabled(rec);
    run_->setEnabled(open && any && !busy && !rec);
    run_->setText(selectedTests().isEmpty() ? tr("Run") : tr("Run Chosen"));
    runAll_->setEnabled(open && any && !busy && !rec);
    update_->setEnabled(open && any && !busy && !rec);
    stop_->setEnabled(busy);
}

void TestsPanel::askRecord()
{
    if (!project_.isOpen()) {
        return;
    }
    QString name;
    for (int i = 1;; i++) {
        name = QString("test%1").arg(i);
        if (!QFileInfo::exists(testScript(project_, name))) {
            break;
        }
    }
    bool ok = false;
    name = QInputDialog::getText(
               this, tr("Record a Test"),
               tr("The test's name (a-z, 0-9, _ and -). The app starts on a fresh device: "
                  "use it, press Check Screen wherever the screen should be compared, then "
                  "Stop Recording."),
               QLineEdit::Normal, name, &ok)
               .trimmed();
    if (!ok) {
        return;
    }
    if (!validTestName(name)) {
        QMessageBox::warning(this, tr("Record a Test"), tr("\"%1\" is not a test name.").arg(name));
        return;
    }
    if (QFileInfo::exists(testScript(project_, name)) &&
        QMessageBox::question(this, tr("Record a Test"), tr("Replace the test %1?").arg(name)) !=
            QMessageBox::Yes) {
        return;
    }
    emit recordRequested(name);
}

void TestsPanel::beginRecording(const QString &name, const QString &panel, bool color)
{
    recording_ = name;
    recorder_->start(name, panel, color);
    status_->setText(tr("Recording %1: use the app, then Check Screen.").arg(name));
    updateButtons();
}

QString TestsPanel::stopRecording()
{
    if (!recorder_->isRecording()) {
        return QString();
    }
    QString name = recording_;
    if (recorder_->lines().isEmpty()) {
        recorder_->stop();
        status_->setText(tr("Nothing was recorded."));
        updateButtons();
        return QString();
    }
    if (!recorder_->lines().last().startsWith("check ")) {
        recorder_->check(); // the screen it ended on
    }
    QString text = recorder_->stop();
    QDir().mkpath(project_.path("tests"));
    QFile f(testScript(project_, name));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        f.write(text.toUtf8()) < 0) {
        QMessageBox::warning(this, tr("Record a Test"), tr("Cannot write %1.").arg(f.fileName()));
        updateButtons();
        return QString();
    }
    f.close();
    for (const QFileInfo &old : QDir(testRefDir(project_)).entryInfoList({name + "_*.png"})) {
        QFile::remove(old.absoluteFilePath()); // a replaced test's pictures
    }
    QFile::remove(testSpeedFile(project_, name));
    refresh();
    emit note(tr("Recorded tests/%1.txt; making its pictures.").arg(name));
    // its pictures, made by playing it back the way a run will
    emit runRequested({name}, true);
    return name;
}

void TestsPanel::compare(QTreeWidgetItem *it)
{
    // every failed picture in the list, so Previous and Next go through them all
    QList<QTreeWidgetItem *> items;
    QList<ComparePair> pairs;
    int at = 0;
    for (int i = 0; i < list_->topLevelItemCount(); i++) {
        QTreeWidgetItem *test = list_->topLevelItem(i);
        for (int k = 0; k < test->childCount(); k++) {
            QTreeWidgetItem *c = test->child(k);
            if (c->data(0, ActualRole).toString().isEmpty()) {
                continue;
            }
            if (c == it) {
                at = int(pairs.size());
            }
            items << c;
            pairs << ComparePair{c->data(0, RefRole).toString(), c->data(0, ActualRole).toString(),
                                 QString("%1, %2").arg(c->data(0, NameRole).toString(), c->text(0))};
        }
    }
    if (pairs.isEmpty()) {
        return;
    }
    CompareDialog d(pairs, at, this);
    d.exec();
    for (int i : d.kept()) { // "Use the New Picture", "Use All New Pictures"
        const QString &ref = pairs[i].ref, &actual = pairs[i].actual;
        QFile::remove(ref);
        if (QFile::copy(actual, ref)) {
            items[i]->setIcon(0, Theme::icon(Theme::Check));
            items[i]->setText(1, tr("new picture kept: run again"));
            items[i]->setData(0, ActualRole, QString());
        }
    }
    if (!d.kept().isEmpty()) {
        emit note(count(int(d.kept().size()), tr("%1 new picture kept in tests/ref/."),
                        tr("%1 new pictures kept in tests/ref/.")));
    }
}

// ---- CompareDialog --------------------------------------------------------------------

QImage CompareDialog::difference(const QImage &a, const QImage &b, int *pixels)
{
    int n = 0;
    QImage out = a.convertToFormat(QImage::Format_RGB32);
    if (a.size() != b.size()) {
        *pixels = -1;
        return out;
    }
    QImage bb = b.convertToFormat(QImage::Format_RGB32);
    for (int y = 0; y < out.height(); y++) {
        auto *o = reinterpret_cast<QRgb *>(out.scanLine(y));
        auto *q = reinterpret_cast<const QRgb *>(bb.constScanLine(y));
        for (int x = 0; x < out.width(); x++) {
            if ((o[x] & 0xFFFFFF) != (q[x] & 0xFFFFFF)) {
                o[x] = qRgb(230, 40, 40);
                n++;
            } else { // the rest faded
                int g = qGray(o[x]);
                o[x] = qRgb(160 + g / 3, 160 + g / 3, 160 + g / 3);
            }
        }
    }
    *pixels = n;
    return out;
}

QRect CompareDialog::changedArea(const QImage &a, const QImage &b)
{
    if (a.isNull() || b.isNull() || a.size() != b.size()) {
        return QRect();
    }
    const QImage aa = a.convertToFormat(QImage::Format_RGB32), bb = b.convertToFormat(QImage::Format_RGB32);
    int x0 = aa.width(), y0 = aa.height(), x1 = -1, y1 = -1;
    for (int y = 0; y < aa.height(); y++) {
        auto *p = reinterpret_cast<const QRgb *>(aa.constScanLine(y));
        auto *q = reinterpret_cast<const QRgb *>(bb.constScanLine(y));
        for (int x = 0; x < aa.width(); x++) {
            if ((p[x] & 0xFFFFFF) != (q[x] & 0xFFFFFF)) {
                x0 = qMin(x0, x);
                x1 = qMax(x1, x);
                y0 = qMin(y0, y);
                y1 = qMax(y1, y);
            }
        }
    }
    return x1 < 0 ? QRect() : QRect(QPoint(x0, y0), QPoint(x1, y1));
}

// ---- ComparePicture -------------------------------------------------------------------

ComparePicture::ComparePicture(QWidget *parent) : QWidget(parent), blink_(new QTimer(this))
{
    setObjectName("comparePicture");
    setMouseTracking(false);
    blink_->setInterval(600);
    connect(blink_, &QTimer::timeout, this, [this]() {
        blinkNew_ = !blinkNew_;
        update();
    });
}

int ComparePicture::scale() const
{
    const int h = qMax(1, ref_.isNull() ? actual_.height() : ref_.height());
    return qBound(1, 640 / h, 2);
}

QSize ComparePicture::sizeHint() const
{
    const QImage &i = ref_.isNull() ? actual_ : ref_;
    if (i.isNull()) {
        return QSize(480, 640);
    }
    if (mode_ == Zoom) {
        return QSize(qMax(480, i.width() * scale()), i.height() * scale() + 24);
    }
    return QSize(i.width() * scale(), i.height() * scale() + 24);
}

void ComparePicture::setImages(const QImage &ref, const QImage &actual, const QRect &changed)
{
    ref_ = ref;
    actual_ = actual;
    changed_ = changed;
    blinkNew_ = false;
    updateGeometry();
    update();
}

void ComparePicture::setMode(Mode m)
{
    mode_ = m;
    blinkNew_ = false;
    if (m == Blink) {
        blink_->start();
    } else {
        blink_->stop();
    }
    setCursor(m == Slide ? Qt::SplitHCursor : Qt::ArrowCursor);
    updateGeometry();
    update();
}

void ComparePicture::setSplit(double f)
{
    split_ = qBound(0.0, f, 1.0);
    update();
}

void ComparePicture::mousePressEvent(QMouseEvent *e)
{
    mouseMoveEvent(e);
}

void ComparePicture::mouseMoveEvent(QMouseEvent *e)
{
    if (mode_ == Slide && width() > 0) {
        const QImage &i = ref_.isNull() ? actual_ : ref_;
        const int top = QFontMetrics(font()).height() + 6;
        const double s = i.isNull() ? 1.0 : std::min({2.0, double(width()) / i.width(), double(height() - top) / i.height()});
        const int w = int(i.width() * s), x0 = (width() - w) / 2;
        setSplit(w > 0 ? double(e->position().x() - x0) / w : 0.5);
        emit splitMoved(split_);
    }
}

void ComparePicture::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), palette().window());
    if (ref_.isNull() || actual_.isNull() || ref_.size() != actual_.size()) {
        p.drawText(rect(), Qt::AlignCenter, tr("These views need two pictures of the same size."));
        return;
    }
    const QFontMetrics fm(font());
    const int top = fm.height() + 6;
    // as big as the room allows, at most twice the panel's pixels
    const double s = std::min({2.0, double(width()) / ref_.width(), double(height() - top) / ref_.height()});
    const int w = int(ref_.width() * s), h = int(ref_.height() * s);
    auto box = [&](const QRect &r) { // the changed part, marked
        if (!changed_.isNull()) {
            p.setPen(QPen(QColor(230, 40, 40), 2));
            p.setBrush(Qt::NoBrush);
            p.drawRect(r.adjusted(-2, -2, 2, 2));
        }
    };
    if (mode_ == Zoom) {
        if (changed_.isNull()) {
            p.drawText(rect(), Qt::AlignCenter, tr("No pixel differs."));
            return;
        }
        const QRect crop = changed_.adjusted(-6, -6, 6, 6).intersected(ref_.rect());
        const int gap = 16, room = (width() - gap) / 2;
        const int z = qBound(1, qMin(room / qMax(1, crop.width()), (height() - top) / qMax(1, crop.height())), 12);
        const QSize sz = crop.size() * z;
        const int x0 = (width() - (sz.width() * 2 + gap)) / 2;
        const QRect left(QPoint(x0, top), sz), right(QPoint(x0 + sz.width() + gap, top), sz);
        p.drawText(QRect(left.left(), 0, sz.width(), top), Qt::AlignHCenter | Qt::AlignBottom,
                   tr("The test's picture"));
        p.drawText(QRect(right.left(), 0, sz.width(), top), Qt::AlignHCenter | Qt::AlignBottom,
                   tr("What the run saw"));
        p.drawImage(left, ref_.copy(crop));
        p.drawImage(right, actual_.copy(crop));
        p.setPen(palette().mid().color());
        p.drawRect(left.adjusted(-1, -1, 0, 0));
        p.drawRect(right.adjusted(-1, -1, 0, 0));
        return;
    }
    const int x0 = (width() - w) / 2;
    const QRect pic(x0, top, w, h);
    const QRect marked(x0 + int(changed_.x() * s), top + int(changed_.y() * s), int(changed_.width() * s),
                       int(changed_.height() * s));
    if (mode_ == Blink) {
        p.drawImage(pic, blinkNew_ ? actual_ : ref_);
        p.drawText(QRect(x0, 0, w, top), Qt::AlignHCenter | Qt::AlignBottom,
                   blinkNew_ ? tr("What the run saw") : tr("The test's picture"));
        box(marked);
        return;
    }
    const int cut = int(w * split_);
    p.drawImage(pic, actual_);
    p.drawImage(QRect(x0, top, cut, h), ref_, QRect(0, 0, int(cut / s), ref_.height()));
    p.drawText(QRect(x0, 0, w, top), Qt::AlignLeft | Qt::AlignBottom, tr("◀ The test's picture"));
    p.drawText(QRect(x0, 0, w, top), Qt::AlignRight | Qt::AlignBottom, tr("What the run saw ▶"));
    box(marked);
    p.setPen(QPen(palette().highlight().color(), 2));
    p.drawLine(x0 + cut, top - 2, x0 + cut, top + h + 2);
}

// ---- CompareDialog --------------------------------------------------------------------

CompareDialog::CompareDialog(const QString &ref, const QString &actual, QWidget *parent)
    : CompareDialog(QList<ComparePair>{{ref, actual, QFileInfo(ref).completeBaseName()}}, 0, parent)
{
}

CompareDialog::CompareDialog(const QList<ComparePair> &pairs, int at, QWidget *parent)
    : QDialog(parent), pairs_(pairs)
{
    setObjectName("compareDialog");
    build();
    showPair(qBound(0, at, int(pairs_.size()) - 1));
}

void CompareDialog::build()
{
    auto *lay = new QVBoxLayout(this);
    auto *top = new QHBoxLayout;
    prev_ = new QPushButton(tr("◀ Previous"));
    next_ = new QPushButton(tr("Next ▶"));
    title_ = new QLabel;
    title_->setAlignment(Qt::AlignCenter);
    view_ = new QComboBox;
    view_->setObjectName("compareView");
    view_->addItems({tr("Side by Side"), tr("Slide Between"), tr("Blink"), tr("The Change, Enlarged")});
    view_->setToolTip(tr("Slide Between: drag across the picture. Blink: each picture in turn, so what moved "
                         "shows. The Change, Enlarged: the part that differs, old beside new."));
    top->addWidget(prev_);
    top->addWidget(title_, 1);
    top->addWidget(new QLabel(tr("View:")));
    top->addWidget(view_);
    top->addWidget(next_);
    lay->addLayout(top);

    stack_ = new QStackedWidget;
    auto *sideW = new QWidget;
    auto *row = new QHBoxLayout(sideW);
    row->setContentsMargins(0, 0, 0, 0);
    const QString titles[3] = {tr("The test's picture"), tr("What the run saw"), tr("Different pixels")};
    for (int i = 0; i < 3; i++) {
        auto *col = new QVBoxLayout;
        auto *t = new QLabel(titles[i]);
        t->setAlignment(Qt::AlignCenter);
        side_[i] = new QLabel;
        side_[i]->setAlignment(Qt::AlignCenter);
        side_[i]->setFrameShape(QFrame::Box);
        col->addWidget(t);
        col->addWidget(side_[i]);
        row->addLayout(col);
    }
    stack_->addWidget(sideW);
    auto *oneW = new QWidget;
    auto *oneL = new QVBoxLayout(oneW);
    oneL->setContentsMargins(0, 0, 0, 0);
    one_ = new ComparePicture;
    oneL->addWidget(one_, 1);
    slider_ = new QSlider(Qt::Horizontal);
    slider_->setRange(0, 1000);
    slider_->setValue(500);
    oneL->addWidget(slider_);
    stack_->addWidget(oneW);
    lay->addWidget(stack_, 1);

    info_ = new QLabel;
    info_->setObjectName("compareInfo");
    info_->setWordWrap(true);
    lay->addWidget(info_);
    auto *box = new QDialogButtonBox(QDialogButtonBox::Close);
    use_ = box->addButton(tr("Use the New Picture"), QDialogButtonBox::ActionRole);
    use_->setToolTip(tr("The app is right and the picture is old: keep what the run saw"));
    useAll_ = box->addButton(tr("Use All New Pictures"), QDialogButtonBox::ActionRole);
    useAll_->setToolTip(tr("Keep what the run saw for every failed picture here"));
    lay->addWidget(box);

    connect(prev_, &QPushButton::clicked, this, [this]() { showPair(at_ - 1); });
    connect(next_, &QPushButton::clicked, this, [this]() { showPair(at_ + 1); });
    connect(view_, &QComboBox::currentIndexChanged, this, [this](int v) { setView(View(v)); });
    connect(slider_, &QSlider::valueChanged, this, [this](int v) { one_->setSplit(v / 1000.0); });
    connect(one_, &ComparePicture::splitMoved, this, [this](double f) {
        const QSignalBlocker b(slider_);
        slider_->setValue(int(f * 1000));
    });
    connect(use_, &QPushButton::clicked, this, &CompareDialog::keepThis);
    connect(useAll_, &QPushButton::clicked, this, &CompareDialog::keepAll);
    connect(box, &QDialogButtonBox::rejected, this, [this]() { done(kept_.isEmpty() ? Rejected : Accepted); });
    const int saved = QSettings().value("tests/compareView", 0).toInt();
    view_->setCurrentIndex(qBound(0, saved, 3));
    setView(View(view_->currentIndex()));
}

void CompareDialog::setView(View v)
{
    if (view_->currentIndex() != int(v)) {
        view_->setCurrentIndex(int(v)); // comes back here
        return;
    }
    QSettings().setValue("tests/compareView", int(v));
    stack_->setCurrentIndex(v == SideBySide ? 0 : 1);
    slider_->setVisible(v == Slide);
    if (v != SideBySide) {
        one_->setMode(v == Slide ? ComparePicture::Slide : v == Blink ? ComparePicture::Blink : ComparePicture::Zoom);
    } else {
        one_->setMode(ComparePicture::Slide); // stops blinking
    }
    adjustSize();
}

void CompareDialog::showPair(int i)
{
    if (i < 0 || i >= pairs_.size()) {
        return;
    }
    at_ = i;
    const ComparePair &c = pairs_[i];
    setWindowTitle(tr("Compare Pictures: %1").arg(QFileInfo(c.ref).completeBaseName()));
    QString t = c.title;
    if (pairs_.size() > 1) {
        t = tr("%1 (%2 of %3)").arg(c.title).arg(i + 1).arg(pairs_.size());
    }
    if (kept_.contains(i)) {
        t += " — " + tr("the new picture is kept");
    }
    title_->setText(t);
    prev_->setEnabled(i > 0);
    next_->setEnabled(i + 1 < pairs_.size());
    prev_->setVisible(pairs_.size() > 1);
    next_->setVisible(pairs_.size() > 1);
    useAll_->setVisible(pairs_.size() > 1);
    use_->setEnabled(!kept_.contains(i) && !c.actual.isEmpty());

    const QImage a(c.ref), b(c.actual);
    int pixels = 0;
    const QImage diff = difference(b, a, &pixels);
    const QRect area = changedArea(a, b);
    const QImage imgs[3] = {a, b, diff};
    for (int k = 0; k < 3; k++) {
        if (imgs[k].isNull()) {
            side_[k]->setPixmap(QPixmap());
            side_[k]->setText(tr("(none)"));
            side_[k]->setMinimumSize(240, 320);
            continue;
        }
        const int s = qBound(1, 640 / qMax(1, imgs[k].height()), 2);
        QImage big = imgs[k].scaled(imgs[k].size() * s, Qt::KeepAspectRatio, Qt::FastTransformation)
                         .convertToFormat(QImage::Format_RGB32);
        if (!area.isNull()) {
            QPainter p(&big);
            p.setPen(QPen(QColor(230, 40, 40), 2));
            p.drawRect(QRect(area.topLeft() * s, area.size() * s).adjusted(-2, -2, 2, 2));
        }
        side_[k]->setPixmap(QPixmap::fromImage(big));
    }
    one_->setImages(a, b, area);
    info_->setText(a.isNull()   ? tr("The test has no picture here yet.")
                   : pixels < 0 ? tr("The pictures are different sizes (another panel?).")
                   : area.isNull()
                       ? tr("No pixel differs.")
                       : count(pixels, tr("%1 pixel differs"), tr("%1 pixels differ")) + ", " +
                             tr("in a %1 × %2 area at %3, %4 (boxed in red).")
                                 .arg(area.width())
                                 .arg(area.height())
                                 .arg(area.x())
                                 .arg(area.y()));
}

void CompareDialog::keepThis()
{
    if (!kept_.contains(at_)) {
        kept_ << at_;
    }
    for (int k = 1; k <= pairs_.size(); k++) { // on to the next one still failing
        const int j = (at_ + k) % int(pairs_.size());
        if (!kept_.contains(j) && !pairs_[j].actual.isEmpty()) {
            showPair(j);
            return;
        }
    }
    accept(); // none left
}

void CompareDialog::keepAll()
{
    for (int i = 0; i < pairs_.size(); i++) {
        if (!kept_.contains(i) && !pairs_[i].actual.isEmpty()) {
            kept_ << i;
        }
    }
    accept();
}
