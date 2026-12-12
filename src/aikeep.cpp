// aikeep.cpp — see aikeep.h.
#include "aikeep.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

void AiKeep::setProject(const QString &dir)
{
    dir_ = dir.isEmpty() ? QString() : QDir(dir).absolutePath();
}

static QString mark(const QString &dir)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(dir.toUtf8(), QCryptographicHash::Sha256).left(8).toHex());
}

QString AiKeep::folder() const
{
    return dir_.isEmpty() ? QString()
                          : QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
                                "/chats/" + QFileInfo(dir_).completeBaseName() + "-" + mark(dir_);
}

QString AiKeep::path(const QString &id) const
{
    static const QRegularExpression good("^[0-9a-z-]{1,40}$");
    return dir_.isEmpty() || !good.match(id).hasMatch() ? QString() : folder() + "/" + id + ".json";
}

bool AiKeep::isOn() const
{
    return !dir_.isEmpty() && QSettings().value("ai/keep/" + mark(dir_)).toBool();
}

void AiKeep::setOn(bool on)
{
    if (!dir_.isEmpty()) {
        QSettings().setValue("ai/keep/" + mark(dir_), on);
    }
}

QVector<AiKeep::Chat> AiKeep::chats() const
{
    QVector<Chat> out;
    if (dir_.isEmpty()) {
        return out;
    }
    const auto files = QDir(folder()).entryInfoList({"*.json"}, QDir::Files, QDir::Time);
    for (const QFileInfo &f : files) {
        // the title is the first line, so a long chat needn't be read for the list
        QFile in(f.filePath());
        if (in.open(QIODevice::ReadOnly)) {
            const QJsonObject head = QJsonDocument::fromJson(in.readLine(4096)).object();
            out << Chat{f.completeBaseName(), head["title"].toString(), f.lastModified()};
        }
    }
    return out;
}

QString AiKeep::save(const QString &id, const QString &title, const QJsonObject &chat) const
{
    if (dir_.isEmpty() || !QDir().mkpath(folder())) {
        return QString();
    }
    QFile::setPermissions(folder(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QString name = id;
    if (name.isEmpty()) {
        name = QDateTime::currentDateTime().toString("yyyyMMdd-hhmmss");
        for (int i = 2; QFile::exists(path(name)); i++) {
            name = QDateTime::currentDateTime().toString("yyyyMMdd-hhmmss") + "-" + QString::number(i);
        }
    }
    QSaveFile f(path(name));
    if (!f.open(QIODevice::WriteOnly)) {
        return QString();
    }
    f.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
    f.write(QJsonDocument(QJsonObject{{"title", title.left(300)}, {"project", dir_.left(1000)}})
                .toJson(QJsonDocument::Compact) +
            "\n");
    f.write(QJsonDocument(chat).toJson(QJsonDocument::Compact));
    return f.commit() ? name : QString();
}

QJsonObject AiKeep::load(const QString &id) const
{
    QFile f(path(id));
    if (path(id).isEmpty() || !f.open(QIODevice::ReadOnly)) {
        return {};
    }
    f.readLine();
    return QJsonDocument::fromJson(f.readAll()).object();
}

bool AiKeep::remove(const QString &id) const
{
    return !path(id).isEmpty() && QFile::remove(path(id));
}
