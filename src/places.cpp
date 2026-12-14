// places.cpp: see places.h.
#include "places.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QStandardPaths>

static QString share_; // empty: built from source, or not looked for yet

static QByteArray madeFrom(const QString &dir)
{
    QFile f(dir + "/made-from.txt");
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QString shareDirOf(const QString &exeDir)
{
    for (const char *p : {"/share/almanac-studio", "/../share/almanac-studio", "/../Resources/almanac-studio"}) {
        const QString d = QDir::cleanPath(exeDir + p);
        if (QFileInfo::exists(d + "/made-from.txt") && QFileInfo::exists(d + "/os/sdk/include/pda.h")) {
            return d;
        }
    }
    return QString();
}

bool refreshCopy(const QString &from, const QString &to)
{
    const QByteArray want = madeFrom(from);
    if (!want.isEmpty() && madeFrom(to) == want) {
        return true;
    }
    QDir().mkpath(QFileInfo(to).path());
    QLockFile lock(to + ".lock"); // two started at once (its tests are processes of their own)
    lock.setStaleLockTime(60000);
    if (!lock.tryLock(60000)) {
        return false;
    }
    if (!want.isEmpty() && madeFrom(to) == want) {
        return true; // the other one made it
    }
    const QString fresh = to + ".new";
    QDir(fresh).removeRecursively();
    QDirIterator it(from, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString f = it.next(), t = fresh + f.mid(from.size());
        QDir().mkpath(QFileInfo(t).path());
        if (!QFile::copy(f, t)) {
            QDir(fresh).removeRecursively();
            return false;
        }
        QFile::setPermissions(t, QFile::permissions(t) | QFile::WriteOwner); // so the next version can replace it
    }
    return QDir(to).removeRecursively() && QDir().rename(fresh, to);
}

void placesInit()
{
    share_ = shareDirOf(QCoreApplication::applicationDirPath());
    if (!share_.isEmpty() && qEnvironmentVariableIsSet("APPIMAGE")) {
        const QString own = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/files";
        if (refreshCopy(share_, own)) {
            share_ = own;
        }
    }
    // the simulated device's pretend camera has its pictures there
    qputenv("PDA_SIM_ROOT", osDir().toUtf8());
}

QString osDir()
{
    return share_.isEmpty() ? QStringLiteral(ALMANAC_OS_DIR) : share_ + "/os";
}

QString studioDir()
{
    return share_.isEmpty() ? QStringLiteral(ALMANAC_STUDIO_DIR) : share_;
}
