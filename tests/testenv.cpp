// testenv.cpp — linked into every test: its settings go in a file of its own, never in the
// user's (and, on Windows, never in the registry, where a program without an organization
// has none at all).
#include <QCoreApplication>
#include <QDir>
#include <QSettings>

static const bool ready = []() {
    const QString dir = QDir::tempPath() + QString("/almanac-studio-test-%1").arg(QCoreApplication::applicationPid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir);
    QCoreApplication::setOrganizationName("AlmanacTest");
    QCoreApplication::setApplicationName("test");
    std::atexit([]() {
        QDir(QDir::tempPath() + QString("/almanac-studio-test-%1").arg(QCoreApplication::applicationPid()))
            .removeRecursively();
    });
    return true;
}();
