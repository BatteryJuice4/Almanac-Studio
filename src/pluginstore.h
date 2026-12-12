// pluginstore.h — plugins from Almanac stores (docs/plugins.md, "Sharing"; the formats are
// the OS's docs/store.md). As on the device and in Almanac Desktop: a store is added after
// its key's fingerprint is shown and trusted, and the key is pinned from then on. Its list
// must carry that key's signature, checked when it arrives and again when read back, and
// what the list names (a plugin's page, picture and package) must match its SHA-256.
//
// Kept beside plugins.json: plugin-stores.json (the stores) and store-cache/ (each one's
// last good list and signature). Which store a plugin came from is Plugins::origin.
#pragma once

#include <QByteArray>
#include <QObject>
#include <QPixmap>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>
#include <memory>

class Plugins;
class QNetworkAccessManager;
class QTemporaryDir;

struct PluginShop {
    QString name, url; // url: ends in '/'
    QByteArray key;    // 32 bytes
};

struct PluginVersion {
    QString version, date, changes; // changes: Markdown
    qint64 size = 0;
    QByteArray sha256;
    int api = 1;
};

// A plugin a store offers.
struct PluginOffer {
    QString shop; // the store's url
    QString id, name, author, summary;
    QStringList permissions;
    PluginVersion newest;
    QByteArray pageSum, iconSum;
};

struct PluginPage {
    QString description; // Markdown
    QVector<PluginVersion> versions; // the newest first
};

class PluginStore : public QObject
{
    Q_OBJECT
  public:
    PluginStore(const QString &root, Plugins *plugins, QObject *parent = nullptr);
    ~PluginStore() override;

    static QString fingerprint(const QByteArray &key);

    const QVector<PluginShop> &shops() const
    {
        return shops_;
    }
    const PluginShop *shop(const QString &url) const;
    void addShop(const PluginShop &s); // replaces the one with the same address
    void removeShop(const QString &url);

    // Every store's plugins, by name, from the last good lists.
    const QVector<PluginOffer> &offers() const
    {
        return offers_;
    }
    // A newer version of an installed plugin, from the store it came from, that this Studio
    // can run.
    bool isUpdate(const PluginOffer &o) const;
    // The update for an installed plugin, or nullptr.
    const PluginOffer *updateFor(const QString &id) const;
    static bool tooNew(const PluginVersion &v);

    void fetchKey(const QString &url); // keyFetched
    void refresh();                    // refreshed
    bool refreshing() const
    {
        return refreshing_;
    }
    void fetchPage(const PluginOffer &o); // pageReady
    void fetchIcon(const PluginOffer &o); // iconReady
    // Downloads a version, checks it and unpacks it: downloaded. The folder is there until
    // the next download.
    void download(const PluginOffer &o, const PluginVersion &v);

  signals:
    void changed(); // shops() or offers()
    void keyFetched(const QString &url, const QByteArray &key, const QString &error);
    void refreshed(const QStringList &errors);
    void pageReady(const QString &shop, const QString &id, const PluginPage &page, const QString &error);
    void iconReady(const QString &shop, const QString &id, const QPixmap &icon);
    void downloaded(const PluginOffer &o, const QString &dir, const QString &error);

  private:
    using Done = std::function<void(const QByteArray &body, const QString &error)>;
    void get(const QString &url, qint64 limit, const Done &done);
    void refreshFrom(int i, const QStringList &errors);
    void load();
    void save() const;
    QString cachePath(const QString &url, const QString &ext) const;
    bool signedBy(const QByteArray &text, const QByteArray &sig, const QByteArray &key) const;

    QString root_;
    Plugins *plugins_;
    QNetworkAccessManager *net_;
    QVector<PluginShop> shops_;
    QVector<PluginOffer> offers_;
    std::unique_ptr<QTemporaryDir> dir_;
    bool refreshing_ = false;
};
