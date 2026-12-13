// testspanel.cpp — see testspanel.h.
#include "testspanel.h"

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
#include <QPushButton>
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
    QString actual = it->data(0, ActualRole).toString(), ref = it->data(0, RefRole).toString();
    CompareDialog d(ref, actual, this);
    if (d.exec() == QDialog::Accepted) { // "Use the New Picture"
        QFile::remove(ref);
        if (QFile::copy(actual, ref)) {
            it->setIcon(0, Theme::icon(Theme::Check));
            it->setText(1, tr("new picture kept: run again"));
            it->setData(0, ActualRole, QString());
        }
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

CompareDialog::CompareDialog(const QString &ref, const QString &actual, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Compare Pictures: %1").arg(QFileInfo(ref).completeBaseName()));
    QImage a(ref), b(actual);
    int pixels = 0;
    QImage diff = difference(b, a, &pixels);
    auto *row = new QHBoxLayout;
    auto add = [&](const QString &title, const QImage &img) {
        auto *col = new QVBoxLayout;
        auto *t = new QLabel(title);
        t->setAlignment(Qt::AlignCenter);
        auto *pic = new QLabel;
        if (img.isNull()) {
            pic->setText(tr("(none)"));
            pic->setMinimumSize(240, 320);
            pic->setAlignment(Qt::AlignCenter);
        } else {
            pic->setPixmap(QPixmap::fromImage(
                img.scaled(img.size() * 2, Qt::KeepAspectRatio, Qt::FastTransformation)));
        }
        pic->setFrameShape(QFrame::Box);
        col->addWidget(t);
        col->addWidget(pic);
        row->addLayout(col);
    };
    add(tr("The test's picture"), a);
    add(tr("What the run saw"), b);
    add(tr("Different pixels"), diff);
    auto *lay = new QVBoxLayout(this);
    lay->addLayout(row);
    auto *info =
        new QLabel(a.isNull()   ? tr("The test has no picture here yet.")
                   : pixels < 0 ? tr("The pictures are different sizes (another panel?).")
                                : count(pixels, tr("%1 pixel differs."), tr("%1 pixels differ.")));
    lay->addWidget(info);
    auto *box = new QDialogButtonBox(QDialogButtonBox::Close);
    QPushButton *use = box->addButton(tr("Use the New Picture"), QDialogButtonBox::AcceptRole);
    use->setToolTip(tr("The app is right and the picture is old: keep what the run saw"));
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(box);
}
