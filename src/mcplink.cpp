// mcplink.cpp — see mcplink.h.
#include "mcplink.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QRegularExpression>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QRandomGenerator>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>

#include <cstdio>
#include <iostream>
#include <mutex>
#include <string>

QString mcpSocketName()
{
    QString user = qEnvironmentVariable("USER", qEnvironmentVariable("USERNAME", "user"));
    user.remove(QRegularExpression("[^A-Za-z0-9_.-]"));
    // a test or a second setup can pick its own, through the settings folder's name
    QString tag = qEnvironmentVariable("ALMANAC_STUDIO_MCP_NAME");
    return QString("almanac-studio-%1%2").arg(user, tag.isEmpty() ? QString() : "-" + tag);
}

QString mcpTokenFile()
{
    // a test's own name (mcpSocketName): its token beside, where its bridge finds it
    QString tag = qEnvironmentVariable("ALMANAC_STUDIO_MCP_NAME");
    if (!tag.isEmpty()) {
        return QDir::tempPath() + "/" + mcpSocketName() + ".token";
    }
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + "/mcp-token";
}

// ---- In Studio ----------------------------------------------------------------------

struct McpListener::Conn {
    QLocalSocket *sock = nullptr;
    QByteArray buf;
    bool trusted = false; // the token came first
    McpServer::Session session;
};

McpListener::McpListener(McpServer *server, QObject *parent) : QObject(parent), server_(server) {}

McpListener::~McpListener()
{
    stop();
}

bool McpListener::isListening() const
{
    return local_ && local_->isListening();
}

bool McpListener::start(QString *error)
{
    if (isListening()) {
        return true;
    }
    // Another Studio already listening? Then this one doesn't take over.
    QLocalSocket probe;
    probe.connectToServer(mcpSocketName());
    if (probe.waitForConnected(300)) {
        probe.abort();
        *error = tr(
            "Another Almanac Studio window already lets AI programs in. Turn it off there first.");
        return false;
    }
    QLocalServer::removeServer(mcpSocketName()); // a stale socket from a crash
    local_ = new QLocalServer(this);
    local_->setSocketOptions(QLocalServer::UserAccessOption);
    if (!local_->listen(mcpSocketName())) {
        *error = local_->errorString();
        delete local_;
        local_ = nullptr;
        return false;
    }
    // a fresh token each time: a program must read it from this user's settings folder
    QByteArray t;
    for (int i = 0; i < 4; i++) {
        t += QByteArray::number(QRandomGenerator::system()->generate64(), 16);
    }
    token_ = QString::fromLatin1(t);
    QDir().mkpath(QFileInfo(mcpTokenFile()).absolutePath());
    QFile f(mcpTokenFile());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
        f.write(t);
    }
    connect(local_, &QLocalServer::newConnection, this, &McpListener::onConnection);
    return true;
}

void McpListener::stop()
{
    while (!conns_.isEmpty()) {
        drop(conns_.first());
    }
    if (local_) {
        local_->close();
        delete local_;
        local_ = nullptr;
        QFile::remove(mcpTokenFile());
    }
}

QStringList McpListener::clients() const
{
    QStringList names;
    for (Conn *c : conns_) {
        if (c->trusted && !c->session.client.isEmpty()) {
            names << c->session.client;
        }
    }
    return names;
}

void McpListener::notifyToolsChanged()
{
    QByteArray msg = R"({"jsonrpc":"2.0","method":"notifications/tools/list_changed"})"
                     "\n";
    for (Conn *c : conns_) {
        if (c->trusted) {
            c->sock->write(msg);
        }
    }
}

void McpListener::onConnection()
{
    while (QLocalSocket *s = local_->nextPendingConnection()) {
        auto *c = new Conn;
        c->sock = s;
        QPointer<QLocalSocket> guard(s);
        c->session.send = [guard](const QByteArray &line) {
            if (guard) {
                guard->write(line);
            }
        };
        conns_.append(c);
        connect(s, &QLocalSocket::readyRead, this, [this, c]() { onReadable(c); });
        connect(s, &QLocalSocket::disconnected, this, [this, c]() { drop(c); });
    }
}

void McpListener::onReadable(Conn *c)
{
    c->buf += c->sock->readAll();
    int nl;
    while ((nl = c->buf.indexOf('\n')) >= 0) {
        QByteArray line = c->buf.left(nl);
        c->buf.remove(0, nl + 1);
        if (!c->trusted) {
            QJsonObject hello = QJsonDocument::fromJson(line).object();
            if (hello.value("almanac_token").toString() != token_ || token_.isEmpty()) {
                c->sock->write(R"({"almanac_error":"token"})"
                               "\n");
                c->sock->flush();
                drop(c);
                return;
            }
            c->trusted = true;
            c->sock->write(R"({"almanac_ok":true})"
                           "\n");
            continue;
        }
        QString before = c->session.client;
        server_->handle(c->session, line);
        if (c->session.client != before) {
            emit clientsChanged();
        }
    }
    if (c->buf.size() > 16 * 1024 * 1024) { // no line that long: not MCP
        drop(c);
    }
}

void McpListener::drop(Conn *c)
{
    if (!conns_.removeOne(c)) {
        return;
    }
    *c->session.alive = false;
    c->sock->disconnect(this);
    c->sock->abort();
    c->sock->deleteLater();
    delete c;
    emit clientsChanged();
}

// ---- The bridge (almanac-studio --mcp) ----------------------------------------------

namespace
{
// stdin is read on its own thread (a QSocketNotifier can't watch stdin on Windows).
class StdinReader : public QThread
{
    Q_OBJECT
  signals:
    void gotLine(const QByteArray &line);
    void ended();

  protected:
    void run() override
    {
        std::string s;
        while (std::getline(std::cin, s)) {
            emit gotLine(QByteArray::fromStdString(s));
        }
        emit ended();
    }
};

class Bridge : public QObject
{
    Q_OBJECT
  public:
    Bridge()
    {
        retry_.setInterval(2000);
        connect(&retry_, &QTimer::timeout, this, &Bridge::tryConnect);
        connect(&sock_, &QLocalSocket::readyRead, this, &Bridge::fromStudio);
        connect(&sock_, &QLocalSocket::disconnected, this, [this]() {
            ready_ = false;
            retry_.start();
        });
    }
    ~Bridge() override
    {
        sock_.disconnect(this); // closing it mustn't reach the members already gone
        sock_.abort();
    }
    void tryConnect()
    {
        if (sock_.state() != QLocalSocket::UnconnectedState) {
            return;
        }
        retry_.start(); // stopped once connected
        QFile f(mcpTokenFile());
        if (!f.open(QIODevice::ReadOnly)) {
            return;
        }
        QByteArray token = f.readAll().trimmed();
        sock_.connectToServer(mcpSocketName());
        if (!sock_.waitForConnected(1000)) {
            sock_.abort();
            return;
        }
        retry_.stop();
        sock_.write(QJsonDocument(QJsonObject{{"almanac_token", QString::fromLatin1(token)}})
                        .toJson(QJsonDocument::Compact) +
                    "\n");
        handshake_ = true;
        // Wait for the answer here, so a request arriving meanwhile goes to Studio.
        if (sock_.waitForReadyRead(2000)) {
            fromStudio();
        }
    }
    void fromClient(const QByteArray &line)
    {
        QJsonObject msg = QJsonDocument::fromJson(line).object();
        QString method = msg.value("method").toString();
        if (method == "initialize") {
            init_ = line; // replayed to Studio whenever it (re)connects
        }
        if (method == "notifications/initialized") {
            initialized_ = true;
        }
        if (ready_) {
            sock_.write(line + "\n");
            return;
        }
        if (!msg.contains("id") || method.isEmpty()) {
            return; // a notification: nothing to say
        }
        QJsonValue id = msg.value("id");
        QJsonObject result;
        if (method == "initialize") {
            QString want = msg.value("params").toObject().value("protocolVersion").toString();
            result = {{"protocolVersion", McpServer::protocolVersions().contains(want)
                                              ? want
                                              : McpServer::protocolVersions().first()},
                      {"capabilities", QJsonObject{{"tools", QJsonObject{{"listChanged", true}}}}},
                      {"serverInfo",
                       QJsonObject{{"name", "almanac-studio"}, {"title", "Almanac Studio"}}},
                      {"instructions", notRunning()}};
            initAnswered_ = true;
        } else if (method == "tools/list") {
            result = {{"tools", QJsonArray()}};
        } else if (method == "ping") {
        } else if (method == "tools/call") {
            result = McpServer::error(notRunning());
        } else {
            out({{"jsonrpc", "2.0"},
                 {"id", id},
                 {"error", QJsonObject{{"code", -32000}, {"message", notRunning()}}}});
            return;
        }
        out({{"jsonrpc", "2.0"}, {"id", id}, {"result", result}});
    }

  private:
    static QString notRunning()
    {
        return QStringLiteral(
            "Almanac Studio isn't running, or it doesn't let AI programs in yet. Start it and "
            "turn on File > Preferences > AI > Let AI programs use Studio; the tools then appear.");
    }
    static void out(const QJsonObject &o)
    {
        QByteArray b = QJsonDocument(o).toJson(QJsonDocument::Compact) + "\n";
        std::fwrite(b.constData(), 1, b.size(), stdout);
        std::fflush(stdout);
    }
    void fromStudio()
    {
        buf_ += sock_.readAll();
        int nl;
        while ((nl = buf_.indexOf('\n')) >= 0) {
            QByteArray line = buf_.left(nl + 1);
            buf_.remove(0, nl + 1);
            if (handshake_) {
                handshake_ = false;
                if (!line.contains("almanac_ok")) {
                    sock_.abort();
                    retry_.start();
                    return;
                }
                ready_ = true;
                if (!init_.isEmpty()) { // Studio learns who we are; its answer is swallowed
                    QJsonObject m = QJsonDocument::fromJson(init_).object();
                    m["id"] = "almanac-bridge-init";
                    sock_.write(QJsonDocument(m).toJson(QJsonDocument::Compact) + "\n");
                    swallow_ = true;
                    if (initialized_) {
                        sock_.write(R"({"jsonrpc":"2.0","method":"notifications/initialized"})"
                                    "\n");
                    }
                }
                if (initAnswered_) { // the program got an empty list from us: tell it
                    out({{"jsonrpc", "2.0"}, {"method", "notifications/tools/list_changed"}});
                }
                continue;
            }
            if (swallow_ && line.contains("\"almanac-bridge-init\"")) {
                swallow_ = false;
                continue;
            }
            std::fwrite(line.constData(), 1, line.size(), stdout);
            std::fflush(stdout);
        }
    }
    QLocalSocket sock_;
    QTimer retry_;
    QByteArray buf_, init_;
    bool ready_ = false, handshake_ = false, swallow_ = false, initialized_ = false,
         initAnswered_ = false;
};
} // namespace

int runMcpBridge(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("Almanac");
    QCoreApplication::setApplicationName("Almanac Studio");
    Bridge bridge;
    StdinReader in;
    QObject::connect(&in, &StdinReader::gotLine, &bridge, &Bridge::fromClient,
                     Qt::QueuedConnection);
    QObject::connect(&in, &StdinReader::ended, &app, &QCoreApplication::quit, Qt::QueuedConnection);
    bridge.tryConnect();
    in.start();
    int rc = app.exec();
    in.terminate(); // blocked in getline only if stdin is still open; we're quitting
    in.wait(500);
    return rc;
}

#include "mcplink.moc"
