// newversion.h — is there a newer Almanac Studio? (User, 2026-12-12.) Once a week, and only
// if the user said yes (asked on the start screen, changed in Preferences), Studio asks
// GitHub for its latest release. The request says only that it is Almanac Studio: no
// version, nothing about the user, the computer or the projects. Nothing is downloaded or
// installed: the user is told, with the page to open.
#pragma once

#include <QObject>
#include <QUrl>

class QNetworkAccessManager;

class NewVersion : public QObject
{
    Q_OBJECT
  public:
    explicit NewVersion(QObject *parent = nullptr, const QUrl &from = QUrl()); // from: for tests

    // The user's answer (setting updates/look): not asked yet, yes or no.
    static bool asked();
    static bool wanted();
    static void setWanted(bool on);
    // Asks GitHub if the user wants it and the last time is a week ago.
    void lookIfDue();
    void look(); // now
    // 0.10 is newer than 0.9.2; "v0.8" is 0.8. False if either isn't a version.
    static bool newer(const QString &a, const QString &than);

  signals:
    void found(const QString &version, const QUrl &page);
    void none();                      // this one is the newest
    void failed(const QString &why); // after look() only tells the one who asked

  private:
    QNetworkAccessManager *net_ = nullptr;
    QUrl from_;
};
