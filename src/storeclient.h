// storeclient.h — publishing to an Almanac app store (os/docs/store.md, the store's
// server in ../Almanac-Store: POST /api/publish and GET /api/whoami with an API token
// made on the store's website, under Your account).
#pragma once

#include <QObject>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;
struct Project;

namespace StoreAddress
{
// A store's address as typed ("store.example", "http://127.0.0.1:8080") made whole:
// https:// unless a scheme is given, and a final '/'. Empty if it isn't an address.
QString normalize(const QString &typed);
} // namespace StoreAddress

// The notes for the store: "<id>.md" beside the project's folder, as almanac-store build
// reads them (the first paragraph is the summary, the rest the description). Kept out of
// the package folder, so they are not packed into the app.
QString storeNotesPath(const Project &p);
// What's new in a version: "<id>.<version>.changes.md" beside the project's folder (also
// what almanac-store build reads for that version).
QString storeChangesPath(const Project &p, const QString &version);

class StoreClient : public QObject
{
    Q_OBJECT
  public:
    explicit StoreClient(QObject *parent = nullptr);

    // Who a token publishes as: whoamiDone.
    void whoami(const QString &store, const QString &token);
    // Uploads a package file: published. `notes` empty keeps the last version's;
    // `changes` is what's new in this version (may be empty).
    void publish(const QString &store, const QString &token, const QString &file,
                 const QString &id, const QString &notes, const QString &changes = {});
    bool busy() const
    {
        return busy_;
    }

  signals:
    void whoamiDone(bool ok, const QString &author, const QString &storeName, const QString &error);
    void published(bool ok, const QString &version, const QString &page, const QString &error);

  private:
    // The server's JSON answer, or an error in words.
    static bool answer(QNetworkReply *r, class QJsonObject *out, QString *error);
    QNetworkAccessManager *nam_;
    bool busy_ = false;
};
