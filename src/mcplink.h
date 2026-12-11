// mcplink.h — how AI programs reach Studio's tools (docs/ai.md).
//
// An AI program starts `almanac-studio --mcp` and talks MCP to it on stdin/stdout. That
// bridge passes each line to the running Studio through a local socket (a Unix socket
// only this user can open, or a named pipe on Windows), after a token from Studio's
// settings folder. So AI access is only from this computer, and only while Studio runs
// with Preferences > AI turned on. If Studio isn't running yet, the bridge answers that
// itself and connects when Studio starts, telling the program the tools changed.
#pragma once

#include <QList>
#include <QObject>
#include <QString>

#include "mcpserver.h"

class QLocalServer;
class QLocalSocket;

QString mcpSocketName(); // per user
QString mcpTokenFile();  // in Studio's settings folder; made when the listener starts

class McpListener : public QObject
{
    Q_OBJECT
  public:
    McpListener(McpServer *server, QObject *parent = nullptr);
    ~McpListener() override;
    bool start(QString *error); // listens; false if another Studio already does
    void stop();
    bool isListening() const;
    QStringList clients() const; // the connected programs' names
    void notifyToolsChanged();

  signals:
    void clientsChanged();

  private:
    struct Conn;
    void onConnection();
    void onReadable(Conn *c);
    void drop(Conn *c);
    McpServer *server_;
    QLocalServer *local_ = nullptr;
    QString token_;
    QList<Conn *> conns_;
};

// `almanac-studio --mcp`: the bridge. Returns the exit code.
int runMcpBridge(int argc, char **argv);
