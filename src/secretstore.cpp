// secretstore.cpp — see secretstore.h.
#include "secretstore.h"

#include <QCoreApplication>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>

#include <string>

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincred.h>
#elif defined(Q_OS_MACOS)
#include <Security/Security.h>
#endif

QMap<QString, QString> *SecretStore::pretend = nullptr;

#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
namespace
{
struct Answer {
    QByteArray value;
    QString why; // what failed
};

// One owner's keys. Encoded, so no owner's name can be the start of another's.
QString place(const QString &owner)
{
    return "Almanac Studio/" + QString::fromLatin1(QUrl::toPercentEncoding(owner));
}

#if defined(Q_OS_WIN)
// Credential Manager: generic credentials named <place>/<name>, for this user on this computer.
std::wstring target(const QString &owner, const QString &name)
{
    return (place(owner) + "/" + QString::fromLatin1(QUrl::toPercentEncoding(name))).toStdWString();
}

QString reason(DWORD code)
{
    return qt_error_string(int(code));
}

Answer read(const QString &owner, const QString &name)
{
    PCREDENTIALW c = nullptr;
    if (!CredReadW(target(owner, name).c_str(), CRED_TYPE_GENERIC, 0, &c)) {
        const DWORD e = GetLastError();
        return {{}, e == ERROR_NOT_FOUND ? QString() : reason(e)};
    }
    const QByteArray v(reinterpret_cast<const char *>(c->CredentialBlob), int(c->CredentialBlobSize));
    CredFree(c);
    return {v, {}};
}

Answer write(const QString &owner, const QString &name, const QByteArray &value)
{
    if (value.size() > 5 * 512) { // CRED_MAX_CREDENTIAL_BLOB_SIZE, which MinGW still has as 512
        return {{}, QObject::tr("it is too long for the password store")};
    }
    std::wstring where = target(owner, name), user = name.toStdWString();
    CREDENTIALW c = {};
    c.Type = CRED_TYPE_GENERIC;
    c.TargetName = where.data();
    c.UserName = user.data();
    c.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char *>(value.constData()));
    c.CredentialBlobSize = DWORD(value.size());
    c.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return {{}, CredWriteW(&c, 0) ? QString() : reason(GetLastError())};
}

Answer forget(const QString &owner, const QString &name)
{
    if (CredDeleteW(target(owner, name).c_str(), CRED_TYPE_GENERIC, 0)) {
        return {};
    }
    const DWORD e = GetLastError();
    return {{}, e == ERROR_NOT_FOUND ? QString() : reason(e)};
}

void forgetAll(const QString &owner)
{
    DWORD n = 0;
    PCREDENTIALW *c = nullptr;
    if (!CredEnumerateW((place(owner) + "/*").toStdWString().c_str(), 0, &n, &c)) {
        return;
    }
    for (DWORD i = 0; i < n; i++) {
        if (c[i]->Type == CRED_TYPE_GENERIC) {
            CredDeleteW(c[i]->TargetName, CRED_TYPE_GENERIC, 0);
        }
    }
    CredFree(c);
}

#else
// The login keychain: generic passwords, the service <place>, the account the key's name.
template <typename T> struct Ref { // released at the end of its scope
    T r = nullptr;
    ~Ref()
    {
        if (r) {
            CFRelease(r);
        }
    }
};

QString reason(OSStatus code)
{
    Ref<CFStringRef> s{SecCopyErrorMessageString(code, nullptr)};
    return s.r ? QString::fromCFString(s.r) : QObject::tr("error %1").arg(code);
}

CFMutableDictionaryRef query(const QString &owner, const QString &name)
{
    CFMutableDictionaryRef q = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                         &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(q, kSecClass, kSecClassGenericPassword);
    Ref<CFStringRef> service{place(owner).toCFString()};
    CFDictionarySetValue(q, kSecAttrService, service.r);
    if (!name.isEmpty()) {
        Ref<CFStringRef> account{name.toCFString()};
        CFDictionarySetValue(q, kSecAttrAccount, account.r);
    }
    return q;
}

Answer read(const QString &owner, const QString &name)
{
    Ref<CFMutableDictionaryRef> q{query(owner, name)};
    CFDictionarySetValue(q.r, kSecReturnData, kCFBooleanTrue);
    CFDictionarySetValue(q.r, kSecMatchLimit, kSecMatchLimitOne);
    Ref<CFTypeRef> found;
    const OSStatus e = SecItemCopyMatching(q.r, &found.r);
    if (e != errSecSuccess) {
        return {{}, e == errSecItemNotFound ? QString() : reason(e)};
    }
    return {QByteArray::fromCFData(static_cast<CFDataRef>(found.r)), {}};
}

Answer write(const QString &owner, const QString &name, const QByteArray &value)
{
    Ref<CFDataRef> data{value.toCFData()};
    Ref<CFMutableDictionaryRef> q{query(owner, name)}, with{CFDictionaryCreateMutable(
                                                           nullptr, 0, &kCFTypeDictionaryKeyCallBacks,
                                                           &kCFTypeDictionaryValueCallBacks)};
    CFDictionarySetValue(with.r, kSecValueData, data.r);
    OSStatus e = SecItemUpdate(q.r, with.r);
    if (e == errSecItemNotFound) {
        CFDictionarySetValue(q.r, kSecValueData, data.r);
        e = SecItemAdd(q.r, nullptr);
    }
    return {{}, e == errSecSuccess ? QString() : reason(e)};
}

Answer forget(const QString &owner, const QString &name)
{
    Ref<CFMutableDictionaryRef> q{query(owner, name)};
    const OSStatus e = SecItemDelete(q.r);
    return {{}, e == errSecSuccess || e == errSecItemNotFound ? QString() : reason(e)};
}

void forgetAll(const QString &owner)
{
    Ref<CFMutableDictionaryRef> q{query(owner, QString())};
    for (int i = 0; i < 1000 && SecItemDelete(q.r) == errSecSuccess; i++) {
        // one or all at a time, as the keychain's kind has it
    }
}
#endif

// One after another, beside the window's thread: the system may ask the user something first.
QThreadPool &line()
{
    static QThreadPool pool;
    pool.setMaxThreadCount(1);
    return pool;
}

void aside(QObject *context, std::function<Answer()> work, std::function<void(const Answer &)> done)
{
    const QPointer<QObject> alive(context);
    line().start([work, alive, done]() {
        const Answer a = work();
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [alive, done, a]() {
                if (alive) {
                    done(a);
                }
            },
            Qt::QueuedConnection);
    });
}
} // namespace

#else
namespace
{
// Runs secret-tool; done(exit code, output, error).
void tool(const QStringList &args, const QByteArray &input, QObject *context,
          std::function<void(int, const QByteArray &, const QString &)> done)
{
    const QString program = QStandardPaths::findExecutable("secret-tool");
    const QString missing = QObject::tr("there is no secret-tool program (from libsecret)");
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
#endif

void SecretStore::get(const QString &owner, const QString &name, QObject *context,
                      std::function<void(const QString &, const QString &)> done)
{
    if (pretend) {
        const QString v = pretend->value(owner + "/" + name);
        QTimer::singleShot(0, context, [done, v]() { done(v, QString()); });
        return;
    }
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    aside(context, [owner, name]() { return read(owner, name); },
          [done](const Answer &a) { done(QString::fromUtf8(a.value), a.why); });
#else
    tool(QStringList{"lookup"} + attributes(owner, name), {}, context,
         [done](int code, const QByteArray &out, const QString &why) {
             // (nothing there: it fails without a word)
             done(code == 0 ? QString::fromUtf8(out) : QString(), code == 0 ? QString() : why);
         });
#endif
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
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    const QByteArray bytes = value.toUtf8();
    aside(context,
          [owner, name, bytes]() {
              return bytes.isEmpty() ? forget(owner, name) : write(owner, name, bytes);
          },
          [done](const Answer &a) { done(a.why); });
#else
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
#endif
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
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    line().start([owner]() { forgetAll(owner); });
#else
    static QObject context;
    tool(QStringList{"clear"} + attributes(owner), {}, &context, [](int, const QByteArray &, const QString &) {});
#endif
}
