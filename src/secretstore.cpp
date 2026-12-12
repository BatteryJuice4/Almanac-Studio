// secretstore.cpp — see secretstore.h.
#include "secretstore.h"

#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>

QMap<QString, QString> *SecretStore::pretend = nullptr;

namespace
{
// Runs secret-tool; done(exit code, output, error).
void tool(const QStringList &args, const QByteArray &input, QObject *context,
          std::function<void(int, const QByteArray &, const QString &)> done)
{
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    const QString program = QStandardPaths::findExecutable("secret-tool");
    const QString missing = QObject::tr("there is no secret-tool program (from libsecret)");
#else
    const QString program;
    const QString missing = QObject::tr("Studio can't use this system's password store yet");
#endif
    if (program.isEmpty()) {
        QTimer::singleShot(0, context, [done, missing]() { done(-1, {}, missing); });
        return;
    }
    auto *p = new QProcess; // not the context's: it may end first, and the program finishes
    const QPointer<QObject> alive(context);
    const auto over = [p, alive, done](int code, const QString &why) {
        p->disconnect();
        p->deleteLater();
        if (alive) {
            done(code, p->readAllStandardOutput(), why);
        }
    };
    QObject::connect(p, &QProcess::finished, p, [p, over](int code, QProcess::ExitStatus st) {
        over(st == QProcess::NormalExit ? code : -1,
             QString::fromUtf8(p->readAllStandardError()).trimmed());
    });
    QObject::connect(p, &QProcess::errorOccurred, p, [p, over](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            over(-1, p->errorString());
        }
    });
    p->start(program, args);
    p->write(input);
    p->closeWriteChannel();
}

QStringList attributes(const QString &owner, const QString &name = QString())
{
    QStringList a{"application", "almanac-studio", "plugin", owner};
    return name.isEmpty() ? a : a << "name" << name;
}
} // namespace

void SecretStore::get(const QString &owner, const QString &name, QObject *context,
                      std::function<void(const QString &, const QString &)> done)
{
    if (pretend) {
        const QString v = pretend->value(owner + "/" + name);
        QTimer::singleShot(0, context, [done, v]() { done(v, QString()); });
        return;
    }
    tool(QStringList{"lookup"} + attributes(owner, name), {}, context,
         [done](int code, const QByteArray &out, const QString &why) {
             // (nothing there: it fails without a word)
             done(code == 0 ? QString::fromUtf8(out) : QString(), code == 0 ? QString() : why);
         });
}

void SecretStore::set(const QString &owner, const QString &name, const QString &value,
                      QObject *context, std::function<void(const QString &)> done)
{
    if (pretend) {
        value.isEmpty() ? void(pretend->remove(owner + "/" + name))
                        : void(pretend->insert(owner + "/" + name, value));
        QTimer::singleShot(0, context, [done]() { done(QString()); });
        return;
    }
    const bool forget = value.isEmpty();
    const QStringList what =
        forget ? QStringList{"clear"}
               : QStringList{"store", "--label=Almanac Studio: " + owner + " (" + name + ")"};
    tool(what + attributes(owner, name), value.toUtf8(), context,
         [done, forget](int code, const QByteArray &, const QString &why) {
             const bool ok = code == 0 || (forget && why.isEmpty()); // there was none
             done(ok                ? QString()
                  : why.isEmpty() ? QObject::tr("the password store didn't take it")
                                  : why);
         });
}

void SecretStore::clear(const QString &owner)
{
    if (pretend) {
        for (const QString &k : pretend->keys()) {
            if (k.startsWith(owner + "/")) {
                pretend->remove(k);
            }
        }
        return;
    }
    static QObject context;
    tool(QStringList{"clear"} + attributes(owner), {}, &context, [](int, const QByteArray &, const QString &) {});
}
