// runjournal.cpp — see runjournal.h.
#include "runjournal.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTimer>

#include "simdevice.h"

namespace
{
bool copyTree(const QString &from, const QString &to)
{
    if (!QFileInfo(from).isDir()) {
        return true; // nothing there: nothing to keep
    }
    if (!QDir().mkpath(to)) {
        return false;
    }
    QDirIterator it(from, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString f = it.next();
        const QString rel = QDir(from).relativeFilePath(f);
        QDir().mkpath(QFileInfo(to + "/" + rel).path());
        QFile::remove(to + "/" + rel);
        if (!QFile::copy(f, to + "/" + rel)) {
            return false;
        }
    }
    return true;
}
} // namespace

RunJournal::RunJournal(SimDevice *device, QObject *parent)
    : QObject(parent), device_(device), timer_(new QTimer(this))
{
    timer_->setSingleShot(true);
    connect(timer_, &QTimer::timeout, this, &RunJournal::next);
    connect(device_, &SimDevice::penSent, this, [this](int what, int x, int y) { record(false, what, x, y); });
    connect(device_, &SimDevice::keySent, this, [this](int key, bool down) { record(true, key, down, 0); });
    connect(device_, &SimDevice::runningChanged, this, [this](bool on) {
        if (!on) {
            recording_ = false;
            cancel();
        }
    });
}

RunJournal::~RunJournal() = default;

bool RunJournal::begin(const QString &dataDir, const QString &app, QString *error)
{
    cancel();
    inputs_.clear();
    recording_ = false;
    dataDir_ = dataDir;
    app_ = app;
    copy_.reset(new QTemporaryDir);
    const bool ok = copy_->isValid() && copyTree(dataDir + "/flash", copy_->path() + "/flash") &&
                    copyTree(dataDir + "/sd/PDA/appdata/" + app, copy_->path() + "/appdata");
    if (!ok) {
        copy_.reset();
        if (error) {
            *error = QCoreApplication::translate("RunJournal", "The app's data could not be copied for Reload.");
        }
    }
    return ok;
}

void RunJournal::started()
{
    inputs_.clear();
    clock_.start();
    recording_ = copy_ != nullptr;
}

bool RunJournal::canReload(const QString &app) const
{
    return copy_ && app == app_;
}

bool RunJournal::restore(QString *error)
{
    if (!copy_) {
        return false;
    }
    playing_ = inputs_;
    recording_ = false;
    const QString appdata = dataDir_ + "/sd/PDA/appdata/" + app_;
    QDir(dataDir_ + "/flash").removeRecursively();
    QDir(appdata).removeRecursively();
    const bool ok = copyTree(copy_->path() + "/flash", dataDir_ + "/flash") &&
                    copyTree(copy_->path() + "/appdata", appdata);
    if (!ok && error) {
        *error = QCoreApplication::translate("RunJournal", "The app's data could not be put back.");
    }
    return ok;
}

void RunJournal::record(bool key, int a, int b, int c)
{
    if (recording_) {
        inputs_ << Input{clock_.elapsed(), key, a, b, c};
    }
}

void RunJournal::replay()
{
    cancel();
    if (playing_.isEmpty()) {
        emit done(0);
        return;
    }
    replaying_ = true;
    at_ = 0;
    timer_->start(int(qMin(playing_.first().ms, kLongestPause)));
}

void RunJournal::next()
{
    if (!replaying_ || at_ >= playing_.size()) {
        return;
    }
    const Input &in = playing_[at_];
    if (in.key) {
        device_->key(in.a, in.b != 0);
    } else {
        device_->pen(SimDevice::Pen(in.a), in.b, in.c);
    }
    at_++;
    if (at_ >= playing_.size()) {
        replaying_ = false;
        const int n = int(playing_.size());
        playing_.clear();
        emit done(n);
        return;
    }
    // the same pace, but no long waits (a drag keeps its moves' timing)
    timer_->start(int(qMin(playing_[at_].ms - in.ms, kLongestPause)));
}

void RunJournal::cancel()
{
    timer_->stop();
    if (replaying_) {
        replaying_ = false;
        playing_.clear();
    }
}
