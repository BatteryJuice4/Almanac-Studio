// pluginhelper.cpp — see pluginhelper.h.
#include "pluginhelper.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimer>

constexpr int kMaxMessage = 16 << 20;

// "linux-x86_64", "windows-x86_64", "macos-arm64"
static QString systemName()
{
    const QString k = QSysInfo::kernelType();
    return (k == "winnt"    ? QStringLiteral("windows")
            : k == "darwin" ? QStringLiteral("macos")
                            : k) +
           "-" + QSysInfo::currentCpuArchitecture();
}

bool PluginHelper::find(const QString &pluginDir, const QJsonObject &helpers, const QString &name,
                        QString *program, QStringList *args, QString *error)
{
    const QJsonObject o = helpers.value(name).toObject();
    if (o.isEmpty()) {
        *error = tr("plugin.json has no helper \"%1\"").arg(name);
        return false;
    }
    const QString root = QFileInfo(pluginDir).canonicalFilePath();
    const auto inFolder = [&](const QString &rel, QString *path) {
        *path = QFileInfo(root + "/" + rel).canonicalFilePath(); // empty: there is none
        if (path->startsWith(root + "/") && QFileInfo(*path).isFile()) {
            return true;
        }
        *error = tr("the plugin's folder has no %1").arg(rel);
        return false;
    };
    const QString own = o.value(systemName()).toString();
    if (!own.isEmpty()) {
        return inFolder(own, program);
    }
    const QString script = o.value("script").toString(), with = o.value("interpreter").toString();
    if (script.isEmpty() || with.isEmpty()) {
        *error =
            tr("the helper \"%1\" has no program for this computer (%2)").arg(name, systemName());
        return false;
    }
    QString path;
    if (!inFolder(script, &path)) {
        return false;
    }
    *program = QStandardPaths::findExecutable(with);
    if (program->isEmpty()) {
        *error = tr("the helper \"%1\" needs %2, which isn't installed on this computer")
                     .arg(name, with);
        return false;
    }
    *args = {path};
    return true;
}

PluginHelper::PluginHelper(const QString &program, const QStringList &args, const QString &workDir,
                           QObject *parent)
    : QObject(parent)
{
    QDir().mkpath(workDir);
    proc_.setWorkingDirectory(workDir);
    connect(&proc_, &QProcess::readyReadStandardOutput, this, &PluginHelper::read);
    connect(&proc_, &QProcess::readyReadStandardError, this, [this]() {
        err_ += proc_.readAllStandardError();
        qsizetype nl;
        while ((nl = err_.indexOf('\n')) >= 0) {
            const QString line = QString::fromUtf8(err_.left(nl)).trimmed();
            err_.remove(0, nl + 1);
            if (!line.isEmpty()) {
                emit said(line);
            }
        }
        err_ = err_.right(64 << 10);
    });
    const auto over = [this](const QString &why) {
        if (!over_) {
            over_ = true;
            emit stopped(why);
        }
    };
    connect(&proc_, &QProcess::finished, this, [this, over](int code, QProcess::ExitStatus st) {
        read();
        over(st == QProcess::CrashExit ? tr("it crashed") : tr("it ended (%1)").arg(code));
    });
    connect(&proc_, &QProcess::errorOccurred, this, [this, over](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            // not now: the plugin doesn't have it yet
            QTimer::singleShot(0, this, [over]() { over(tr("it could not start")); });
        }
    });
    proc_.start(program, args);
}

PluginHelper::~PluginHelper()
{
    proc_.disconnect(this);
    if (proc_.state() == QProcess::NotRunning) {
        return;
    }
    proc_.closeWriteChannel(); // a good helper ends with its input
    if (!proc_.waitForFinished(300)) {
        proc_.kill();
        proc_.waitForFinished(1000);
    }
}

void PluginHelper::send(const QJsonObject &message)
{
    if (over_) {
        return;
    }
    const QByteArray b = QJsonDocument(message).toJson(QJsonDocument::Compact);
    proc_.write("Content-Length: " + QByteArray::number(b.size()) + "\r\n\r\n" + b);
}

void PluginHelper::read()
{
    in_ += proc_.readAllStandardOutput();
    while (true) {
        const qsizetype end = in_.indexOf("\r\n\r\n");
        if (end < 0 || end > 4096) {
            if (in_.size() > 4096) {
                in_.clear();
                emit said(tr("what it writes isn't messages with a Content-Length"));
            }
            return;
        }
        qint64 n = -1;
        for (const QByteArray &l : in_.left(end).split('\n')) {
            if (l.trimmed().toLower().startsWith("content-length:")) {
                n = l.trimmed().mid(15).trimmed().toLongLong();
            }
        }
        if (n < 0 || n > kMaxMessage) {
            in_.clear();
            emit said(tr("a message has no right length"));
            return;
        }
        if (in_.size() < end + 4 + n) {
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(in_.mid(end + 4, n));
        in_.remove(0, end + 4 + n);
        if (doc.isObject()) {
            emit message(doc.object());
        } else {
            emit said(tr("a message isn't JSON"));
        }
    }
}
