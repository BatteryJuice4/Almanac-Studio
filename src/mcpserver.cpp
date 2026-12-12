// mcpserver.cpp — see mcpserver.h.
#include "mcpserver.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QImage>
#include <QJsonDocument>

#include <utility>

namespace
{
QByteArray line(const QJsonObject &o)
{
    return QJsonDocument(o).toJson(QJsonDocument::Compact) + "\n";
}

QJsonObject reply(const QJsonValue &id, const QJsonObject &result)
{
    return {{"jsonrpc", "2.0"}, {"id", id}, {"result", result}};
}

QJsonObject failure(const QJsonValue &id, int code, const QString &message)
{
    return {{"jsonrpc", "2.0"},
            {"id", id},
            {"error", QJsonObject{{"code", code}, {"message", message}}}};
}
} // namespace

McpServer::McpServer(QObject *parent) : QObject(parent) {}

QStringList McpServer::protocolVersions()
{
    return {"2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"};
}

void McpServer::addTool(const McpTool &tool)
{
    for (McpTool &t : tools_) {
        if (t.name == tool.name) {
            t = tool;
            return;
        }
    }
    tools_.append(tool);
}

QJsonObject McpServer::text(const QString &text, bool error)
{
    QJsonObject r{{"content", QJsonArray{QJsonObject{{"type", "text"}, {"text", text}}}}};
    if (error) {
        r["isError"] = true;
    }
    return r;
}

QJsonObject McpServer::image(const QImage &img, const QString &caption)
{
    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    QJsonArray content;
    if (!caption.isEmpty()) {
        content.append(QJsonObject{{"type", "text"}, {"text", caption}});
    }
    content.append(QJsonObject{{"type", "image"},
                               {"data", QString::fromLatin1(png.toBase64())},
                               {"mimeType", "image/png"}});
    return {{"content", content}};
}

void McpServer::handle(Session &s, const QByteArray &bytes)
{
    QByteArray trimmed = bytes.trimmed();
    if (trimmed.isEmpty()) {
        return;
    }
    QJsonParseError pe;
    QJsonDocument doc = QJsonDocument::fromJson(trimmed, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        s.send(line(failure(QJsonValue::Null, -32700, "Parse error")));
        return;
    }
    QJsonObject msg = doc.object();
    QString method = msg.value("method").toString();
    bool isRequest = msg.contains("id") && !method.isEmpty();
    QJsonValue id = msg.value("id");
    QJsonObject params = msg.value("params").toObject();
    if (method.isEmpty()) {
        return; // a reply to something we never ask: ignore
    }
    if (!isRequest) {
        if (method == "notifications/initialized") {
            s.initialized = true;
        }
        return; // other notifications (cancelled, progress...) need nothing
    }

    if (method == "initialize") {
        QString want = params.value("protocolVersion").toString();
        QString version = protocolVersions().contains(want) ? want : protocolVersions().first();
        s.client = params.value("clientInfo").toObject().value("name").toString();
        if (s.client.isEmpty()) {
            s.client = tr("an AI program");
        }
        QJsonObject result{
            {"protocolVersion", version},
            {"capabilities", QJsonObject{{"tools", QJsonObject{{"listChanged", true}}}}},
            {"serverInfo", QJsonObject{{"name", "almanac-studio"},
                                       {"title", "Almanac Studio"},
                                       {"version", QCoreApplication::applicationVersion()}}}};
        if (!instructions_.isEmpty()) {
            result["instructions"] = instructions_;
        }
        s.send(line(reply(id, result)));
        return;
    }
    if (method == "ping") {
        s.send(line(reply(id, {})));
        return;
    }
    if (method == "tools/list") {
        QJsonArray list;
        for (const McpTool &t : tools_) {
            QJsonObject o{
                {"name", t.name}, {"description", t.description}, {"inputSchema", t.inputSchema}};
            if (!t.title.isEmpty()) {
                o["title"] = t.title;
            }
            o["annotations"] = QJsonObject{{"title", t.title.isEmpty() ? t.name : t.title},
                                           {"readOnlyHint", t.readOnly},
                                           {"destructiveHint", t.destructive},
                                           {"openWorldHint", false}};
            list.append(o);
        }
        s.send(line(reply(id, {{"tools", list}})));
        return;
    }
    if (method == "tools/call") {
        bool later = false;
        QJsonObject r = callTool(s, id, params, &later);
        if (!later) {
            s.send(line(r));
        }
        return;
    }
    if (method == "resources/list" || method == "prompts/list") {
        s.send(line(
            reply(id, {{method == "resources/list" ? "resources" : "prompts", QJsonArray()}})));
        return;
    }
    s.send(line(failure(id, -32601, "Method not found: " + method)));
}

const McpTool *McpServer::find(const QString &name) const
{
    for (const McpTool &t : tools_) {
        if (t.name == name) {
            return &t;
        }
    }
    return nullptr;
}

void McpServer::run(const QString &client, const QString &name, const QJsonObject &args,
                    bool patient, McpReply reply)
{
    const McpTool *tool = find(name);
    if (!tool) {
        reply(error("Unknown tool: " + name));
        return;
    }
    // required arguments, so tools needn't each check
    for (const QJsonValue &r : tool->inputSchema.value("required").toArray()) {
        if (!args.contains(r.toString())) {
            reply(error(QString("Missing argument \"%1\".").arg(r.toString())));
            return;
        }
    }
    emit toolCalled(client, name);
    auto done = std::make_shared<bool>(false);
    const QString was = std::exchange(calling_, client);
    const bool wasPatient = std::exchange(patient_, patient);
    tool->run(args, [done, reply](const QJsonObject &result) {
        if (!std::exchange(*done, true)) {
            reply(result);
        }
    });
    calling_ = was;
    patient_ = wasPatient;
}

QJsonObject McpServer::callTool(Session &s, const QJsonValue &id, const QJsonObject &params,
                                bool *later)
{
    const QString name = params.value("name").toString();
    if (!find(name)) {
        return failure(id, -32602, "Unknown tool: " + name);
    }
    // The tool may answer now (inside run) or later.
    auto answered = std::make_shared<QJsonObject>();
    auto inside = std::make_shared<bool>(true), done = std::make_shared<bool>(false);
    auto send = s.send;
    auto alive = s.alive;
    run(s.client, name, params.value("arguments").toObject(), false,
        [=](const QJsonObject &result) {
            *done = true;
            if (*inside) {
                *answered = result;
            } else if (*alive) {
                send(line(reply(id, result)));
            }
        });
    *inside = false;
    if (*done) {
        return reply(id, *answered);
    }
    *later = true;
    return {};
}
