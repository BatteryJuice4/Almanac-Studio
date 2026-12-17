// applogpanel.cpp — see applogpanel.h.
#include "applogpanel.h"

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QPushButton>
#include <QTime>
#include <QVBoxLayout>

static constexpr int kEarlierLines = 200; // of the saved log, shown at the start

AppLogPanel::AppLogPanel(QWidget *parent) : QWidget(parent), view_(new QPlainTextEdit(this))
{
    setObjectName("applog");
    view_->setReadOnly(true);
    view_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    view_->setMaximumBlockCount(5000);
    view_->setPlaceholderText(tr("What the app writes with pda.log shows here while it runs, with its "
                                 "earlier runs' log and any crash report."));
    auto *clear = new QPushButton(tr("Clear"), this);
    clear->setToolTip(tr("Empties this view; the log on the device's card stays"));
    connect(clear, &QPushButton::clicked, view_, &QPlainTextEdit::clear);
    auto *copy = new QPushButton(tr("Copy"), this);
    connect(copy, &QPushButton::clicked, this,
            [this]() { QApplication::clipboard()->setText(view_->toPlainText()); });
    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->addWidget(copy);
    buttons->addWidget(clear);
    auto *box = new QVBoxLayout(this);
    box->setContentsMargins(0, 0, 0, 0);
    box->addWidget(view_);
    box->addLayout(buttons);
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, [this]() { checkCrash(); });
    connect(&watcher_, &QFileSystemWatcher::fileChanged, this, [this]() { checkCrash(); });
}

QString AppLogPanel::logsDir() const
{
    return cardRoot_ + "/PDA/logs";
}

void AppLogPanel::watch()
{
    if (!watcher_.directories().isEmpty()) {
        watcher_.removePaths(watcher_.directories());
    }
    if (!watcher_.files().isEmpty()) {
        watcher_.removePaths(watcher_.files());
    }
    if (cardRoot_.isEmpty()) {
        return;
    }
    QDir().mkpath(logsDir()); // so it can be watched before the app's first line
    watcher_.addPath(logsDir());
    const QString crash = logsDir() + "/" + id_ + ".crash.txt";
    if (QFile::exists(crash)) {
        watcher_.addPath(crash);
    }
}

void AppLogPanel::setApp(const QString &cardRoot, const QString &id)
{
    if (cardRoot == cardRoot_ && id == id_) {
        return;
    }
    cardRoot_ = cardRoot;
    id_ = id;
    view_->clear();
    crashSeen_ = {};
    if (id.isEmpty()) {
        watch();
        return;
    }
    QFile log(logsDir() + "/" + id + ".log");
    if (log.open(QIODevice::ReadOnly)) {
        QStringList lines = QString::fromUtf8(log.readAll()).split('\n', Qt::SkipEmptyParts);
        if (lines.size() > kEarlierLines) {
            lines = lines.mid(lines.size() - kEarlierLines);
        }
        if (!lines.isEmpty()) {
            addMarker(tr("Earlier runs (the card's PDA/logs/%1.log)").arg(id));
            for (const QString &l : lines) {
                view_->appendPlainText(l);
            }
        }
    }
    const QFileInfo crash(logsDir() + "/" + id + ".crash.txt");
    if (crash.exists()) {
        QFile f(crash.filePath());
        if (f.open(QIODevice::ReadOnly)) {
            addMarker(tr("The last crash report, not yet read by the app"));
            view_->appendPlainText(QString::fromUtf8(f.readAll()).trimmed());
        }
        crashSeen_ = crash.lastModified();
    }
    watch();
}

void AppLogPanel::addLine(const QString &text)
{
    view_->appendPlainText(QTime::currentTime().toString("HH:mm:ss  ") + text);
}

void AppLogPanel::addMarker(const QString &text)
{
    view_->appendPlainText(QString::fromUtf8("── %1 ──").arg(text));
}

void AppLogPanel::checkCrash()
{
    if (id_.isEmpty()) {
        return;
    }
    watch(); // a new file, or one written again by renaming, needs watching again
    const QFileInfo crash(logsDir() + "/" + id_ + ".crash.txt");
    if (!crash.exists() || (crashSeen_.isValid() && crash.lastModified() <= crashSeen_)) {
        return;
    }
    QFile f(crash.filePath());
    if (!f.open(QIODevice::ReadOnly)) {
        return;
    }
    const QString report = QString::fromUtf8(f.readAll()).trimmed();
    if (report.isEmpty()) {
        return; // being written: the next change has it
    }
    crashSeen_ = crash.lastModified();
    addMarker(tr("Crash report (the card's PDA/logs/%1.crash.txt)").arg(id_));
    view_->appendPlainText(report);
    emit crashReport(report);
}
