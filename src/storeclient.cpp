#include "storeclient.h"

#include <QFile>
#include <QFileInfo>
#include <QHttpMultiPart>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

#include "project.h"

QString StoreAddress::normalize(const QString &typed)
{
    QString t = typed.trimmed();
    if (t.isEmpty()) {
        return {};
    }
    if (!t.startsWith("https://") && !t.startsWith("http://")) {
        t = "https://" + t;
    }
    QUrl u(t, QUrl::StrictMode);
    if (!u.isValid() || u.host().isEmpty() || u.hasQuery() || u.hasFragment()) {
        return {};
    }
    if (!t.endsWith('/')) {
        t += '/';
    }
    return t;
}

QString storeNotesPath(const Project &p)
{
    return QFileInfo(p.dir).absolutePath() + "/" + p.id + ".md";
}

QString storeChangesPath(const Project &p, const QString &version)
{
    return QFileInfo(p.dir).absolutePath() + "/" + p.id + "." + version + ".changes.md";
}

StoreClient::StoreClient(QObject *parent) : QObject(parent), nam_(new QNetworkAccessManager(this))
{
}

static QNetworkRequest request(const QString &store, const QString &path, const QString &token)
{
    QNetworkRequest req(QUrl(store + path));
    req.setRawHeader("Authorization", "Bearer " + token.trimmed().toUtf8());
    req.setHeader(QNetworkRequest::UserAgentHeader, "AlmanacStudio/0.1");
    req.setTransferTimeout(120000);
    return req;
}

bool StoreClient::answer(QNetworkReply *r, QJsonObject *out, QString *error)
{
    QByteArray body = r->readAll();
    int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QJsonParseError pe;
    QJsonDocument doc = QJsonDocument::fromJson(body, &pe);
    if (doc.isObject() && doc.object().contains("error")) {
        *error = doc.object().value("error").toString();
        if (status == 401) {
            *error = tr("The store refused the token: make one on the store's website, under "
                        "your account.");
        }
        return false;
    }
    if (r->error() != QNetworkReply::NoError) {
        *error = status ? tr("The store answered %1 (%2).").arg(status).arg(r->errorString())
                        : tr("Could not reach the store: %1").arg(r->errorString());
        return false;
    }
    if (!doc.isObject()) {
        *error = tr("That address answered, but not as an Almanac store does.");
        return false;
    }
    *out = doc.object();
    return true;
}

void StoreClient::whoami(const QString &store, const QString &token)
{
    busy_ = true;
    QNetworkReply *r = nam_->get(request(store, "api/whoami", token));
    connect(r, &QNetworkReply::finished, this, [this, r]() {
        r->deleteLater();
        busy_ = false;
        QJsonObject o;
        QString err;
        if (!answer(r, &o, &err)) {
            emit whoamiDone(false, {}, {}, err);
            return;
        }
        emit whoamiDone(true, o.value("name").toString(), o.value("store").toString(), {});
    });
}

void StoreClient::publish(const QString &store, const QString &token, const QString &file,
                          const QString &id, const QString &notes, const QString &changes)
{
    auto *file_ = new QFile(file);
    if (!file_->open(QIODevice::ReadOnly)) {
        delete file_;
        emit published(false, {}, {}, tr("Could not read %1.").arg(file));
        return;
    }
    busy_ = true;
    auto *mp = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    auto text = [mp](const char *name, const QString &value) {
        QHttpPart p;
        p.setHeader(QNetworkRequest::ContentDispositionHeader,
                    QString("form-data; name=\"%1\"").arg(name));
        p.setBody(value.toUtf8());
        mp->append(p);
    };
    text("id", id);
    if (!notes.trimmed().isEmpty()) {
        text("notes", notes);
    }
    if (!changes.trimmed().isEmpty()) {
        text("changes", changes.trimmed());
    }
    QHttpPart pkg;
    pkg.setHeader(QNetworkRequest::ContentTypeHeader, "application/octet-stream");
    pkg.setHeader(QNetworkRequest::ContentDispositionHeader,
                  QString("form-data; name=\"package\"; filename=\"%1\"")
                      .arg(QFileInfo(file).fileName()));
    pkg.setBodyDevice(file_);
    file_->setParent(mp);
    mp->append(pkg);
    QNetworkReply *r = nam_->post(request(store, "api/publish", token), mp);
    mp->setParent(r);
    connect(r, &QNetworkReply::finished, this, [this, r]() {
        r->deleteLater();
        busy_ = false;
        QJsonObject o;
        QString err;
        if (!answer(r, &o, &err)) {
            emit published(false, {}, {}, err);
            return;
        }
        emit published(true, o.value("version").toString(), o.value("page").toString(), {});
    });
}
