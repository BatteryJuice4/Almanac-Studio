// mcpschema.h — small helpers for writing tools' schemas and answers (mcptools.cpp,
// mcpedit.cpp).
#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>

#include "mcpserver.h"

inline QJsonObject schema(const QJsonObject &props = {}, const QStringList &required = {})
{
    QJsonObject s{{"type", "object"}, {"properties", props}};
    if (!required.isEmpty()) {
        s["required"] = QJsonArray::fromStringList(required);
    }
    return s;
}
inline QJsonObject prop(const char *type, const QString &description)
{
    return {{"type", type}, {"description", description}};
}
inline QJsonObject json(const QJsonObject &o)
{
    return McpServer::text(QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Indented)));
}
