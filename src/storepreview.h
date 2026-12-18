// storepreview.h — Project ▸ Preview Store Page: the app as the device's Store will list it and
// show its page, before publishing. A one-app source is made the way the store's server makes
// one (Almanac-Store's core/src/lib.rs: index.json, its signature, the page apps/<id>.json, the
// icon, the package), signed with a throwaway key by the simulator library (simlib_sign), served
// by the simulated device's pretend web server at https://www.test/studio-preview/, and added to
// its Store as the source "Studio Preview" with the list already fetched, so the Store opens
// with the app in it. The summary and description come from <id>.md beside the project, what's
// new from <id>.<version>.changes.md (storeclient.h), as Publish sends them.
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>

struct Project;

namespace StorePreview
{
QString sourceUrl(); // "https://www.test/studio-preview/"
QString sourceName(); // "Studio Preview"

// What the server writes for this package: false with *error if the manifest can't be read.
struct Source {
    QByteArray index, sig, page, icon, key; // key: the public key, as key.pub's hex line
    QJsonObject entry;                      // the app's entry in index.json
};
bool make(const Project &p, const QString &pdaFile, Source *out, QString *error);

// Writes it under dir (index.json, index.sig, key.pub, apps/, icons/, pkg/) for `web serve-dir`.
bool write(const Source &s, const Project &p, const QString &pdaFile, const QString &dir, QString *error);

// Adds or replaces the "Studio Preview" source in the device's /flash/store.json (dataDir: the
// simulated device's folder, with flash/ and sd/) and puts the list in the Store's cache, as a
// refresh would have. The user's other sources stay.
bool addToDevice(const Source &s, const QString &dataDir, QString *error);

// The summary (first paragraph) and description (the rest) of a notes file's text.
void splitNotes(const QString &text, QString *summary, QString *description);
} // namespace StorePreview
