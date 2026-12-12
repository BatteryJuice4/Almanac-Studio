// mcpserver.h — the Model Context Protocol (MCP) for AI programs: JSON-RPC 2.0 messages,
// one per line, with Studio's tools (docs/ai.md). This part knows nothing of Studio's
// window: mcptools.h adds the tools, mcplink.h carries the messages. MCP is an open
// standard: no AI program is favoured (user, 2026-12-11).
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>

#include <functional>
#include <memory>

class QImage;

// A tool's answer: MCP's CallToolResult ({"content": [...], "isError": bool}).
using McpReply = std::function<void(const QJsonObject &result)>;

struct McpTool {
    QString name, title, description;
    QJsonObject inputSchema;  // a JSON Schema object
    bool readOnly = true;     // changes nothing (MCP's readOnlyHint)
    bool destructive = false; // may lose the user's work (destructiveHint)
    std::function<void(const QJsonObject &args, McpReply reply)> run; // may answer later
};

class McpServer : public QObject
{
    Q_OBJECT
  public:
    explicit McpServer(QObject *parent = nullptr);

    void setInstructions(const QString &text)
    {
        instructions_ = text;
    }
    const QString &instructions() const
    {
        return instructions_;
    }
    void addTool(const McpTool &tool);
    const QList<McpTool> &tools() const
    {
        return tools_;
    }

    // Runs a tool; `reply` is called once, now or later. `patient`: the program waits as long
    // as it takes (Studio's own AI panel), so a tool needn't answer before the user decides.
    void run(const QString &client, const QString &name, const QJsonObject &args, bool patient,
             McpReply reply);

    // One connection: `handle` takes a message line and calls `send` with each reply line
    // (now or later). `client` names the program, from its initialize request.
    struct Session {
        QString client;
        bool initialized = false;
        std::function<void(const QByteArray &line)> send;
        std::shared_ptr<bool> alive = std::make_shared<bool>(true); // false: drop late replies
    };
    void handle(Session &s, const QByteArray &line);

    // Results for tools.
    static QJsonObject text(const QString &text, bool error = false);
    static QJsonObject error(const QString &text)
    {
        return McpServer::text(text, true);
    }
    static QJsonObject image(const QImage &img, const QString &caption = QString());

    static QStringList protocolVersions(); // newest first
    // The program whose tool call is running (inside a tool's run: name it in a dialog).
    QString callingClient() const
    {
        return calling_;
    }
    bool callingIsPatient() const // the same, for run()'s `patient`
    {
        return patient_;
    }

  signals:
    void toolCalled(const QString &client, const QString &tool); // for the Output

  private:
    QJsonObject callTool(Session &s, const QJsonValue &id, const QJsonObject &params, bool *later);
    const McpTool *find(const QString &name) const;
    bool patient_ = false;
    QString instructions_, calling_;
    QList<McpTool> tools_;
};
