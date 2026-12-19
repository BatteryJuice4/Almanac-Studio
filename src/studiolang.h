// studiolang.h — Studio in other languages (plan item 9, 2026-12-18): the OS's languages, chosen in
// Preferences (the computer's own by default) and used from the next start. The words are in
// i18n/studio_<tag>.ts (Qt Linguist files from lupdate, filled from i18n/strings.tsv by
// tools/translate.py) and compiled into i18n/studio_<tag>.qm, both kept in the repository and the
// .qm files built into Studio (i18n/i18n.qrc). Words not translated yet show in English.
#pragma once

#include <QList>
#include <QPair>
#include <QString>

class QCoreApplication;

namespace StudioLang
{
// Tag and the language's own name, English first: "en", "es", "fr", "de", "ja", "it", "pt_BR",
// "pl", "uk", "el".
QList<QPair<QString, QString>> languages();
QString chosen();                    // Preferences' choice; "" for the computer's own
void setChosen(const QString &tag);  // used from the next start
// The tag Studio uses: the choice, else the first of the computer's languages Studio has, else "en".
QString effective();
// Puts the translations in (Studio's from `dir`, Qt's own from Qt's folder). `tag` "" means
// effective(). Returns the tag used.
QString install(QCoreApplication *app, const QString &tag = QString(), const QString &dir = ":/i18n");
} // namespace StudioLang
