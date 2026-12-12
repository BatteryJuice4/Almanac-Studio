// aikeep.h — the conversations of the AI panel that the user wants kept (docs/ai.md): a
// choice for each project, off until it is made. They are in Studio's own data folder,
// readable by this user only, and never in the project: there they could end up in its
// package or its Git repository.
#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QVector>

class AiKeep
{
  public:
    struct Chat {
        QString id, title;
        QDateTime when; // last written
    };
    void setProject(const QString &dir); // empty: none
    bool isOn() const;                   // are this project's chats kept?
    void setOn(bool on);                 // off: the ones kept already stay
    QVector<Chat> chats() const;         // the newest first
    // Writes it; an empty id makes a new one. Returns the id, or empty: it didn't work.
    QString save(const QString &id, const QString &title, const QJsonObject &chat) const;
    QJsonObject load(const QString &id) const; // empty: not there, or damaged
    bool remove(const QString &id) const;
    QString folder() const; // this project's

  private:
    QString path(const QString &id) const;
    QString dir_;
};
