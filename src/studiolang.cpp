// studiolang.cpp — see studiolang.h.
#include "studiolang.h"

#include <QCoreApplication>
#include <QLibraryInfo>
#include <QLocale>
#include <QSettings>
#include <QTranslator>

QList<QPair<QString, QString>> StudioLang::languages()
{
    return {{"en", "English"},        {"es", "Español"},          {"fr", "Français"},
            {"de", "Deutsch"},        {"ja", "日本語"},            {"it", "Italiano"},
            {"pt_BR", "Português (Brasil)"}, {"pl", "Polski"},     {"uk", "Українська"},
            {"el", "Ελληνικά"}};
}

QString StudioLang::chosen()
{
    return QSettings().value("ui/language").toString();
}

void StudioLang::setChosen(const QString &tag)
{
    if (tag.isEmpty()) {
        QSettings().remove("ui/language");
    } else {
        QSettings().setValue("ui/language", tag);
    }
}

QString StudioLang::effective()
{
    const QString c = chosen();
    QStringList have;
    for (const auto &l : languages()) {
        have << l.first;
    }
    if (have.contains(c)) {
        return c;
    }
    for (QString ui : QLocale::system().uiLanguages()) { // "pt-BR", "de-DE", "en"
        ui.replace('-', '_');
        if (have.contains(ui)) {
            return ui;
        }
        if (ui.startsWith("pt")) {
            return "pt_BR"; // the Portuguese Studio has
        }
        if (have.contains(ui.section('_', 0, 0))) {
            return ui.section('_', 0, 0);
        }
    }
    return "en";
}

QString StudioLang::install(QCoreApplication *app, const QString &tag, const QString &dir)
{
    const QString t = tag.isEmpty() ? effective() : tag;
    if (t == "en") {
        return t;
    }
    auto *qt = new QTranslator(app); // Qt's own dialogs' buttons (OK, Cancel...), if Qt has them
    if (qt->load("qtbase_" + t, QLibraryInfo::path(QLibraryInfo::TranslationsPath))) {
        app->installTranslator(qt);
    } else {
        delete qt;
    }
    auto *mine = new QTranslator(app);
    if (mine->load("studio_" + t, dir)) {
        app->installTranslator(mine);
    } else {
        delete mine;
    }
    QLocale::setDefault(QLocale(t));
    return t;
}
