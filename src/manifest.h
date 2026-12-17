// manifest.h — an app's manifest.json (os/sdk/README.md, "Packages"): read, edit, write,
// keeping keys Studio doesn't know about.
#pragma once

#include <QJsonObject>
#include <QString>
#include <QPair>
#include <QStringList>

struct Manifest {
    // The device's limits (pkg_info_t in os/firmware/os/pkg.h): longer text is cut off.
    static constexpr int kNameMax = 31, kVersionMax = 15, kAuthorMax = 31;
    static constexpr int kFileMax = 4095;    // the device reads 4 KB of manifest (revision 19)
    static constexpr int kLangsMax = 24;     // languages and names it looks at (pkg.c)
    // A tag as the device writes it ("DE_ch" -> "de-CH"), or empty if it isn't one.
    static QString normTag(const QString &tag);
    static QStringList standardCategories(); // PDA_CAT_* in pda.h
    static int currentApi();                 // PDA_API_VERSION

    QString name, version = "1.0", author;
    int api = 1;
    QStringList categories; // best first, up to PDA_CATS_MAX
    bool anyScreen = false; // "screen": "any"
    bool net = false;       // "net": true, the network (revision 29)
    bool records = false;   // "records": true, the built-in apps' records (revision 31)
    bool mic = false;       // "mic": true, hearing the microphone (revision 39)
    bool bluetooth = false; // "bluetooth": true, Bluetooth LE devices (revision 50)
    bool background = false; // "background": true, running while the device is off (revision 44)
    QStringList find;       // "find": its files the Find button looks in (revision 41)
    QStringList opens;      // "opens": links ("postcard:") and files (".card") it opens (revision 45)
    bool receivesText = false; // "receives": ["text"], offered in Send To (revision 45)
    QStringList sync;       // "sync": its files Almanac Desktop syncs with the PC
    bool tracks = false;    // "tracks": true, reading the GPS app's tracks (revision 32)
    // "languages" (revision 33): the tags the app's text comes in, its default first
    // (empty: the key is left out, English only); "names": its name in other languages.
    QStringList languages;
    // "uses" (revision 37): the device's parts the app needs ("needed") or can use
    // ("optional"), by pda.feature's names.
    QJsonObject uses;
    static QList<QPair<QString, QString>> features(); // "location", "GPS": all it knows
    QJsonObject names;
    QJsonObject extra;      // other keys, written back unchanged

    static bool load(const QString &path, Manifest *out, QString *error);
    bool save(const QString &path, QString *error) const;
    QByteArray toJson() const;
    // What the device would object to or silently change (empty if none).
    QStringList problems() const;
};
