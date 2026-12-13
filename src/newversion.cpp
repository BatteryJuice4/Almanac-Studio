// newversion.cpp — see newversion.h.
#include "newversion.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QVersionNumber>

namespace
{
const char *kLook = "updates/look", *kLast = "updates/last";
const char *kPages = "https://github.com/BatteryJuice4/Almanac-Studio/";
} // namespace

NewVersion::NewVersion(QObject *parent, const QUrl &from)
    : QObject(parent),
      from_(from.isEmpty() ? QUrl("https://api.github.com/repos/BatteryJuice4/Almanac-Studio/releases/latest") : from)
{
}

bool NewVersion::asked()
{
    return QSettings().contains(kLook);
}

bool NewVersion::wanted()
{
    return QSettings().value(kLook, false).toBool();
}

void NewVersion::setWanted(bool on)
{
    QSettings().setValue(kLook, on);
}

bool NewVersion::newer(const QString &a, const QString &than)
{
    const auto number = [](QString s) {
        if (s.startsWith('v')) {
            s.remove(0, 1);
        }
        qsizetype end = 0;
        const QVersionNumber v = QVersionNumber::fromString(s, &end);
        return end == s.size() ? v.normalized() : QVersionNumber(); // "0.8-test" isn't for everybody
    };
    const QVersionNumber x = number(a), y = number(than);
    return !x.isNull() && !than.isEmpty() && x > y;
}

void NewVersion::lookIfDue()
{
    const QDateTime last = QSettings().value(kLast).toDateTime(), now = QDateTime::currentDateTimeUtc();
    if (wanted() && (!last.isValid() || last > now || last.daysTo(now) >= 7)) {
        look();
    }
}

void NewVersion::look()
{
    if (!net_) {
        net_ = new QNetworkAccessManager(this);
    }
    QNetworkRequest req(from_);
    req.setHeader(QNetworkRequest::UserAgentHeader, "Almanac-Studio"); // GitHub wants a name
    req.setRawHeader("Accept", "application/vnd.github+json");
    req.setRawHeader("Accept-Language", "en"); // (else Qt sends the user's)
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    req.setTransferTimeout(20000);
    QNetworkReply *r = net_->get(req);
    connect(r, &QNetworkReply::finished, this, [this, r]() {
        r->deleteLater();
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QJsonObject o = QJsonDocument::fromJson(r->read(1 << 20)).object();
        const QString tag = o.value("tag_name").toString();
        if (status != 404 && (status != 200 || tag.isEmpty())) {
            emit failed(status ? tr("GitHub answered %1.").arg(status) : r->errorString());
            return; // asked again at the next start
        }
        QSettings().setValue(kLast, QDateTime::currentDateTimeUtc());
        if (status == 404 || !newer(tag, QCoreApplication::applicationVersion())) { // 404: no release yet
            emit none();
            return;
        }
        QUrl page(o.value("html_url").toString());
        if (!page.toString().startsWith(kPages)) {
            page = QUrl(QString(kPages) + "releases");
        }
        emit found(tag.startsWith('v') ? tag.mid(1) : tag, page);
    });
}
