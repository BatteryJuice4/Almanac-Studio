// pluginstore.cpp — see pluginstore.h.
#include "pluginstore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryDir>

#include <algorithm>

#include "pluginpackage.h"
#include "plugins.h"

extern "C" {
#include "os/store.h"
#include "os/store_idx.h"
}

namespace
{
constexpr qint64 kListMax = 2 << 20, kPageMax = 64 << 10, kIconMax = 32 << 10;

QByteArray sum(const QByteArray &b)
{
    return QCryptographicHash::hash(b, QCryptographicHash::Sha256);
}

QByteArray sumOf(const QJsonValue &v) // 64 hex digits, or empty
{
    const QByteArray b = QByteArray::fromHex(v.toString().toLatin1());
    return b.size() == 32 && v.toString().size() == 64 ? b : QByteArray();
}

// A version is put in a URL: what the store's own rule allows.
bool versionOk(const QString &v)
{
    static const QRegularExpression re("^[0-9][0-9A-Za-z.+-]{0,15}$");
    return re.match(v).hasMatch();
}

bool newer(const QString &a, const QString &b)
{
    return store_version_cmp(a.toUtf8().constData(), b.toUtf8().constData()) > 0;
}

PluginVersion readVersion(const QJsonObject &o)
{
    PluginVersion v;
    v.version = o["version"].toString();
    v.date = o.contains("date") ? o["date"].toString() : o["updated"].toString();
    v.changes = o["changes"].toString();
    v.size = o["size"].toInteger();
    v.sha256 = sumOf(o["sha256"]);
    v.api = o["api"].toInt(1);
    return v;
}

bool usable(const PluginVersion &v)
{
    return versionOk(v.version) && !v.sha256.isEmpty() && v.size > 0 && v.size <= kPluginPackedMax;
}
} // namespace

PluginStore::PluginStore(const QString &root, Plugins *plugins, QObject *parent)
    : QObject(parent), root_(root), plugins_(plugins), net_(new QNetworkAccessManager(this))
{
    QFile f(root_ + "/plugin-stores.json");
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonArray all = QJsonDocument::fromJson(f.readAll()).object()["stores"].toArray();
        for (const QJsonValue &v : all) {
            const QJsonObject o = v.toObject();
            const PluginShop s{o["name"].toString(), o["url"].toString(),
                               QByteArray::fromHex(o["key"].toString().toLatin1())};
            if (s.key.size() == STORE_KEY_BYTES && !s.url.isEmpty()) {
                shops_ << s;
            }
        }
    }
    load();
}

PluginStore::~PluginStore() = default;

QString PluginStore::fingerprint(const QByteArray &key)
{
    char out[40] = "";
    if (key.size() == STORE_KEY_BYTES) {
        store_fingerprint(reinterpret_cast<const uint8_t *>(key.constData()), out);
    }
    return QString::fromLatin1(out);
}

void PluginStore::save() const
{
    QJsonArray all;
    for (const PluginShop &s : shops_) {
        all << QJsonObject{{"name", s.name}, {"url", s.url}, {"key", QString::fromLatin1(s.key.toHex())}};
    }
    QDir().mkpath(root_);
    QSaveFile f(root_ + "/plugin-stores.json");
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(QJsonObject{{"stores", all}}).toJson());
        f.commit();
    }
}

const PluginShop *PluginStore::shop(const QString &url) const
{
    for (const PluginShop &s : shops_) {
        if (s.url == url) {
            return &s;
        }
    }
    return nullptr;
}

void PluginStore::addShop(const PluginShop &s)
{
    const auto same = std::find_if(shops_.begin(), shops_.end(), [&s](const PluginShop &o) { return o.url == s.url; });
    if (same != shops_.end()) {
        *same = s;
    } else {
        shops_ << s;
    }
    save();
    load();
    emit changed();
}

void PluginStore::removeShop(const QString &url)
{
    shops_.removeIf([&url](const PluginShop &s) { return s.url == url; });
    QFile::remove(cachePath(url, "json"));
    QFile::remove(cachePath(url, "sig"));
    save();
    load();
    emit changed();
}

QString PluginStore::cachePath(const QString &url, const QString &ext) const
{
    return root_ + "/store-cache/" + QString::fromLatin1(sum(url.toUtf8()).left(8).toHex()) + '.' + ext;
}

bool PluginStore::signedBy(const QByteArray &text, const QByteArray &sig, const QByteArray &key) const
{
    return sig.size() == STORE_SIG_BYTES && key.size() == STORE_KEY_BYTES &&
           store_idx_signed(text.constData(), size_t(text.size()), reinterpret_cast<const uint8_t *>(sig.constData()),
                            reinterpret_cast<const uint8_t *>(key.constData()));
}

void PluginStore::load()
{
    offers_.clear();
    for (PluginShop &s : shops_) {
        QFile list(cachePath(s.url, "json")), sig(cachePath(s.url, "sig"));
        if (!list.open(QIODevice::ReadOnly) || !sig.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QByteArray text = list.readAll();
        if (!signedBy(text, sig.readAll(), s.key)) {
            continue; // not its key's: never shown
        }
        const QJsonObject o = QJsonDocument::fromJson(text).object();
        if (const QString name = o["name"].toString().simplified().left(60); !name.isEmpty()) {
            s.name = name;
        }
        for (const QJsonValue &v : o["apps"].toArray()) {
            const QJsonObject a = v.toObject();
            PluginOffer p;
            p.shop = s.url;
            p.id = a["id"].toString();
            p.name = a["name"].toString(p.id).simplified().left(80);
            p.author = a["author"].toString().simplified().left(80);
            p.summary = a["summary"].toString();
            for (const QJsonValue &n : a["needs"].toArray()) {
                p.permissions << n.toString();
            }
            p.newest = readVersion(a);
            p.pageSum = sumOf(a["page_sha256"]);
            p.iconSum = sumOf(a["icon_sha256"]);
            if (a["kind"] == "plugin" && a["for"] == "studio" && PluginInfo::validId(p.id) && usable(p.newest) &&
                a["price"].toDouble() == 0) {
                offers_ << p;
            }
        }
    }
    std::stable_sort(offers_.begin(), offers_.end(), [](const PluginOffer &a, const PluginOffer &b) {
        return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
}

bool PluginStore::tooNew(const PluginVersion &v)
{
    return v.api > kStudioApi;
}

bool PluginStore::isUpdate(const PluginOffer &o) const
{
    const PluginInfo *p = plugins_->find(o.id);
    return p && !p->trial && plugins_->origin(o.id) == o.shop && !tooNew(o.newest) &&
           newer(o.newest.version, p->version);
}

const PluginOffer *PluginStore::updateFor(const QString &id) const
{
    for (const PluginOffer &o : offers_) {
        if (o.id == id && isUpdate(o)) {
            return &o;
        }
    }
    return nullptr;
}

void PluginStore::get(const QString &url, qint64 limit, const Done &done)
{
    QNetworkRequest req{QUrl(url)};
    req.setHeader(QNetworkRequest::UserAgentHeader, "AlmanacStudio");
    req.setMaximumRedirectsAllowed(3);
    req.setTransferTimeout(60000);
    QNetworkReply *r = net_->get(req);
    connect(r, &QNetworkReply::downloadProgress, this, [r, limit](qint64 got, qint64) {
        if (got > limit) {
            r->abort();
        }
    });
    connect(r, &QNetworkReply::finished, this, [this, r, limit, done]() {
        r->deleteLater();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = r->readAll();
        if (body.size() > limit || (r->error() == QNetworkReply::OperationCanceledError && status == 200)) {
            done({}, tr("it sent more than it should, or stopped halfway"));
        } else if (r->error() != QNetworkReply::NoError) {
            done({}, status ? tr("it answered %1").arg(status) : r->errorString());
        } else {
            done(body, {});
        }
    });
}

void PluginStore::fetchKey(const QString &url)
{
    get(url + "key.pub", 200, [this, url](const QByteArray &body, const QString &error) {
        const QByteArray hex = body.trimmed(), key = QByteArray::fromHex(hex);
        if (!error.isEmpty()) {
            emit keyFetched(url, {}, tr("Its key could not be fetched: %1.").arg(error));
        } else if (hex.size() != 64 || key.size() != STORE_KEY_BYTES) {
            emit keyFetched(url, {}, tr("There is no Almanac store at that address."));
        } else {
            emit keyFetched(url, key, {});
        }
    });
}

void PluginStore::refresh()
{
    if (!refreshing_) {
        refreshing_ = true;
        refreshFrom(0, {});
    }
}

void PluginStore::refreshFrom(int i, const QStringList &errors)
{
    if (i >= shops_.size()) {
        refreshing_ = false;
        load();
        emit changed();
        emit refreshed(errors);
        return;
    }
    const PluginShop s = shops_[i];
    const auto fail = [this, i, s, errors](const QString &why) {
        refreshFrom(i + 1, errors + QStringList{tr("%1: %2. Its last list is kept.").arg(s.name, why)});
    };
    get(s.url + "index.json", kListMax, [this, i, s, errors, fail](const QByteArray &text, const QString &e1) {
        if (!e1.isEmpty()) {
            fail(tr("its list could not be fetched (%1)").arg(e1));
            return;
        }
        get(s.url + "index.sig", STORE_SIG_BYTES, [this, i, s, errors, fail, text](const QByteArray &sig, const QString &e2) {
            if (!e2.isEmpty()) {
                fail(tr("its list's signature could not be fetched (%1)").arg(e2));
                return;
            }
            if (!signedBy(text, sig, s.key)) {
                fail(tr("its list is not signed with its key, so it was refused"));
                return;
            }
            if (shop(s.url)) { // not removed meanwhile
                QDir().mkpath(root_ + "/store-cache");
                QSaveFile a(cachePath(s.url, "json")), b(cachePath(s.url, "sig"));
                if (a.open(QIODevice::WriteOnly) && b.open(QIODevice::WriteOnly)) {
                    a.write(text);
                    b.write(sig);
                    a.commit();
                    b.commit();
                }
            }
            refreshFrom(i + 1, errors);
        });
    });
}

void PluginStore::fetchPage(const PluginOffer &o)
{
    get(o.shop + "apps/" + o.id + ".json", kPageMax, [this, o](const QByteArray &body, const QString &error) {
        PluginPage page;
        page.versions << o.newest;
        if (!error.isEmpty()) {
            emit pageReady(o.shop, o.id, page, tr("Its page could not be fetched: %1.").arg(error));
            return;
        }
        if (sum(body) != o.pageSum) {
            emit pageReady(o.shop, o.id, page, tr("Its page is not the one the store's list names, so it isn't shown."));
            return;
        }
        const QJsonObject p = QJsonDocument::fromJson(body).object();
        page.description = p["description"].toString();
        page.versions[0].changes = p["changes"].toString();
        for (const QJsonValue &v : p["versions"].toArray()) {
            const PluginVersion pv = readVersion(v.toObject());
            if (usable(pv) && pv.version != o.newest.version) {
                page.versions << pv;
            }
        }
        emit pageReady(o.shop, o.id, page, {});
    });
}

void PluginStore::fetchIcon(const PluginOffer &o)
{
    if (o.iconSum.isEmpty()) {
        return;
    }
    get(o.shop + "icons/" + o.id + ".png", kIconMax, [this, o](const QByteArray &body, const QString &error) {
        QImage img;
        if (error.isEmpty() && sum(body) == o.iconSum && img.loadFromData(body, "PNG")) {
            emit iconReady(o.shop, o.id, QPixmap::fromImage(img));
        }
    });
}

void PluginStore::download(const PluginOffer &o, const PluginVersion &v)
{
    get(o.shop + "pkg/" + o.id + "." + v.version + ".zip", v.size, [this, o, v](const QByteArray &body, const QString &error) {
        const auto fail = [this, &o](const QString &why) { emit downloaded(o, {}, why); };
        if (!error.isEmpty()) {
            fail(tr("It could not be fetched: %1.").arg(error));
            return;
        }
        if (body.size() != v.size || sum(body) != v.sha256) {
            fail(tr("What arrived is not the package the store's list names, so it was not installed."));
            return;
        }
        dir_ = std::make_unique<QTemporaryDir>();
        const QString to = dir_->path() + '/' + o.id;
        QString why;
        if (!dir_->isValid() || !QDir().mkpath(to) || !unpackPlugin(body, to, &why)) {
            fail(why.isEmpty() ? tr("There is no room to unpack it.") : why);
            return;
        }
        const PluginInfo p = PluginInfo::read(to);
        if (!p.error.isEmpty()) {
            fail(p.error);
        } else if (p.id != o.id || p.version != v.version) {
            fail(tr("The package holds %1 %2, not what the list says.").arg(p.id, p.version));
        } else {
            emit downloaded(o, to, {});
        }
    });
}
