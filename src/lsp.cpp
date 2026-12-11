// lsp.cpp — see lsp.h.
#include "lsp.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTimer>
#include <QUrl>
#include <algorithm>

#include "nativebuild.h"

namespace
{
QString uriOf(const QString &path)
{
    return QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath()).toString();
}
QString pathOf(const QString &uri)
{
    return QUrl(uri).toLocalFile();
}

// Markdown from the server (hover) as plain text for a tooltip: code fences dropped.
QString plainHover(const QJsonValue &contents)
{
    QString text;
    if (contents.isString()) {
        text = contents.toString();
    } else if (contents.isObject()) {
        text = contents.toObject().value("value").toString();
    } else if (contents.isArray()) {
        QStringList parts;
        for (const QJsonValue &v : contents.toArray()) {
            parts << (v.isString() ? v.toString() : v.toObject().value("value").toString());
        }
        text = parts.join("\n\n");
    }
    QStringList out;
    for (const QString &l : text.split('\n')) {
        if (!l.startsWith("```")) {
            out << l;
        }
    }
    return out.join('\n').trimmed();
}
} // namespace

LspClient::LspClient(QObject *parent) : QObject(parent) {}

LspClient::~LspClient()
{
    stop();
}

QString LspClient::languageFor(const QString &path)
{
    QString s = QFileInfo(path).suffix().toLower();
    if (s == "c" || s == "h") {
        return "c";
    }
    return s == "rs" ? "rust" : QString();
}

bool LspClient::start(const QString &program, const QStringList &args, const QString &root,
                      const QJsonObject &initOptions)
{
    stop();
    name_ = QFileInfo(program).fileName();
    root_ = root;
    proc_ = new QProcess(this);
    proc_->setProcessEnvironment(nativeBuildEnv());
    proc_->setWorkingDirectory(root);
    connect(proc_, &QProcess::readyReadStandardOutput, this, &LspClient::readOutput);
    connect(proc_, &QProcess::readyReadStandardError, this, [this]() {
        err_ += proc_->readAllStandardError();
        int nl;
        while ((nl = err_.indexOf('\n')) >= 0) {
            QString l = QString::fromUtf8(err_.left(nl)).trimmed();
            err_.remove(0, nl + 1);
            if (!l.isEmpty()) {
                emit log(l);
            }
        }
    });
    connect(proc_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus st) {
        bool wasReady = ready_;
        ready_ = false;
        replies_.clear();
        waiting_.clear();
        versions_.clear();
        if (proc_) {
            proc_->deleteLater();
            proc_ = nullptr;
        }
        emit stopped(st == QProcess::CrashExit ? tr("%1 crashed.").arg(name_)
                     : wasReady ? tr("%1 ended (%2).").arg(name_).arg(code)
                                : tr("%1 could not start (%2).").arg(name_).arg(code));
    });
    proc_->start(program, args);
    if (!proc_->waitForStarted(5000)) {
        emit stopped(tr("%1 could not start.").arg(name_));
        delete proc_;
        proc_ = nullptr;
        return false;
    }
    QJsonObject caps{
        {"textDocument",
         QJsonObject{
             {"synchronization", QJsonObject{{"didSave", true}}},
             {"completion",
              QJsonObject{{"completionItem", QJsonObject{{"snippetSupport", false}}}}},
             {"hover", QJsonObject{{"contentFormat", QJsonArray{"plaintext", "markdown"}}}},
             {"definition", QJsonObject{{"linkSupport", false}}},
             {"rename", QJsonObject{{"prepareSupport", false}}},
             {"publishDiagnostics", QJsonObject{{"relatedInformation", false}}},
         }},
        {"general", QJsonObject{{"positionEncodings", QJsonArray{"utf-16"}}}},
    };
    QJsonObject params{
        {"processId", int(QCoreApplication::applicationPid())},
        {"rootUri", uriOf(root)},
        {"capabilities", caps},
        {"clientInfo", QJsonObject{{"name", "Almanac Studio"}}},
        {"workspaceFolders",
         QJsonArray{QJsonObject{{"uri", uriOf(root)}, {"name", QFileInfo(root).fileName()}}}}};
    if (!initOptions.isEmpty()) {
        params["initializationOptions"] = initOptions;
    }
    int id = nextId_++;
    replies_[id] = [this](const QJsonValue &) {
        ready_ = true;
        send(QJsonObject{{"jsonrpc", "2.0"}, {"method", "initialized"}, {"params", QJsonObject{}}},
             true);
        QList<QJsonObject> w = waiting_;
        waiting_.clear();
        for (const QJsonObject &m : w) {
            send(m, true);
        }
        emit ready();
    };
    send(QJsonObject{{"jsonrpc", "2.0"}, {"id", id}, {"method", "initialize"}, {"params", params}},
         true);
    return true;
}

void LspClient::stop()
{
    if (!proc_) {
        return;
    }
    QProcess *p = proc_;
    proc_ = nullptr;
    p->disconnect(this);
    if (ready_) {
        // shutdown, then exit; a server that doesn't go is ended
        QJsonObject sd{{"jsonrpc", "2.0"}, {"id", nextId_++}, {"method", "shutdown"}};
        QJsonObject ex{{"jsonrpc", "2.0"}, {"method", "exit"}};
        for (const QJsonObject &m : {sd, ex}) {
            QByteArray body = QJsonDocument(m).toJson(QJsonDocument::Compact);
            p->write("Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
        }
        p->closeWriteChannel();
        if (!p->waitForFinished(1500)) {
            p->kill();
            p->waitForFinished(1000);
        }
    } else {
        p->kill();
        p->waitForFinished(1000);
    }
    delete p;
    ready_ = false;
    replies_.clear();
    waiting_.clear();
    versions_.clear();
}

bool LspClient::isRunning() const
{
    return proc_ != nullptr;
}

void LspClient::send(const QJsonObject &msg, bool evenBeforeReady)
{
    if (!proc_) {
        return;
    }
    if (!ready_ && !evenBeforeReady) {
        waiting_ << msg;
        return;
    }
    QByteArray body = QJsonDocument(msg).toJson(QJsonDocument::Compact);
    proc_->write("Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
}

void LspClient::request(const QString &method, const QJsonObject &params, Reply reply)
{
    if (!proc_) {
        return;
    }
    int id = nextId_++;
    replies_[id] = std::move(reply);
    send(QJsonObject{{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}});
}

void LspClient::notify(const QString &method, const QJsonObject &params)
{
    send(QJsonObject{{"jsonrpc", "2.0"}, {"method", method}, {"params", params}});
}

void LspClient::readOutput()
{
    in_ += proc_->readAllStandardOutput();
    for (;;) {
        int end = in_.indexOf("\r\n\r\n");
        if (end < 0) {
            return;
        }
        int length = -1;
        for (const QByteArray &h : in_.left(end).split('\n')) {
            QByteArray t = h.trimmed();
            if (t.toLower().startsWith("content-length:")) {
                length = t.mid(15).trimmed().toInt();
            }
        }
        if (length < 0) { // not a header we know: drop it
            in_.remove(0, end + 4);
            continue;
        }
        if (in_.size() < end + 4 + length) {
            return;
        }
        QByteArray body = in_.mid(end + 4, length);
        in_.remove(0, end + 4 + length);
        QJsonDocument doc = QJsonDocument::fromJson(body);
        if (doc.isObject()) {
            handle(doc.object());
        }
    }
}

void LspClient::handle(const QJsonObject &msg)
{
    if (msg.contains("method")) {
        QString m = msg.value("method").toString();
        if (msg.contains("id")) { // a request from the server: answer it so it goes on
            QJsonValue result = QJsonValue::Null;
            if (m == "workspace/configuration") {
                QJsonArray items;
                for (int i = 0; i < msg.value("params").toObject().value("items").toArray().size();
                     i++) {
                    items.append(QJsonValue::Null);
                }
                result = items;
            }
            send(QJsonObject{{"jsonrpc", "2.0"}, {"id", msg.value("id")}, {"result", result}},
                 true);
            return;
        }
        if (m == "textDocument/publishDiagnostics") {
            QJsonObject p = msg.value("params").toObject();
            QList<LspDiagnostic> list;
            for (const QJsonValue &v : p.value("diagnostics").toArray()) {
                QJsonObject d = v.toObject();
                QJsonObject r = d.value("range").toObject();
                LspDiagnostic x;
                x.line = r.value("start").toObject().value("line").toInt() + 1;
                x.col = r.value("start").toObject().value("character").toInt();
                x.endLine = r.value("end").toObject().value("line").toInt() + 1;
                x.endCol = r.value("end").toObject().value("character").toInt();
                x.severity = d.value("severity").toInt(1);
                x.message = d.value("message").toString();
                x.source = d.value("source").toString(name_);
                list << x;
            }
            emit diagnostics(pathOf(p.value("uri").toString()), list);
        }
        return;
    }
    int id = msg.value("id").toInt(-1);
    auto it = replies_.find(id);
    if (it == replies_.end()) {
        return;
    }
    Reply r = it.value();
    replies_.erase(it);
    error_ = msg.value("error").toObject().value("message").toString();
    errorCode_ = msg.value("error").toObject().value("code").toInt();
    r(msg.contains("error") ? QJsonValue() : msg.value("result"));
}

QJsonObject LspClient::position(const QString &path, int line, int col)
{
    return QJsonObject{{"textDocument", QJsonObject{{"uri", uriOf(path)}}},
                       {"position", QJsonObject{{"line", line - 1}, {"character", col}}}};
}

void LspClient::open(const QString &path, const QString &languageId, const QString &text)
{
    if (!proc_) {
        return;
    }
    if (versions_.contains(path)) {
        change(path, text);
        return;
    }
    versions_[path] = 1;
    notify("textDocument/didOpen",
           QJsonObject{{"textDocument", QJsonObject{{"uri", uriOf(path)},
                                                    {"languageId", languageId},
                                                    {"version", 1},
                                                    {"text", text}}}});
}

void LspClient::change(const QString &path, const QString &text)
{
    if (!versions_.contains(path)) {
        return;
    }
    int v = ++versions_[path];
    notify("textDocument/didChange",
           QJsonObject{{"textDocument", QJsonObject{{"uri", uriOf(path)}, {"version", v}}},
                       {"contentChanges", QJsonArray{QJsonObject{{"text", text}}}}});
}

void LspClient::save(const QString &path)
{
    if (versions_.contains(path)) {
        notify("textDocument/didSave",
               QJsonObject{{"textDocument", QJsonObject{{"uri", uriOf(path)}}}});
    }
}

void LspClient::close(const QString &path)
{
    if (versions_.remove(path)) {
        notify("textDocument/didClose",
               QJsonObject{{"textDocument", QJsonObject{{"uri", uriOf(path)}}}});
    }
}

void LspClient::complete(const QString &path, int line, int col,
                         std::function<void(const QList<LspCompletion> &)> done)
{
    request("textDocument/completion", position(path, line, col), [done](const QJsonValue &r) {
        QJsonArray items = r.isArray() ? r.toArray() : r.toObject().value("items").toArray();
        QList<LspCompletion> out;
        for (const QJsonValue &v : items) {
            QJsonObject i = v.toObject();
            LspCompletion c;
            c.label = i.value("label").toString().trimmed();
            c.detail = i.value("detail").toString();
            QJsonObject te = i.value("textEdit").toObject();
            c.insert = !te.isEmpty()              ? te.value("newText").toString()
                       : i.contains("insertText") ? i.value("insertText").toString()
                                                  : c.label;
            if (!c.insert.isEmpty()) {
                out << c;
            }
        }
        done(out);
    });
}

void LspClient::definition(const QString &path, int line, int col,
                           std::function<void(const QList<LspLocation> &)> done)
{
    request("textDocument/definition", position(path, line, col), [done](const QJsonValue &r) {
        QJsonArray list = r.isArray() ? r.toArray() : QJsonArray();
        if (r.isObject()) {
            list.append(r);
        }
        QList<LspLocation> out;
        for (const QJsonValue &v : list) {
            QJsonObject o = v.toObject();
            QString uri = o.contains("targetUri") ? o.value("targetUri").toString()
                                                  : o.value("uri").toString();
            QJsonObject range =
                (o.contains("targetSelectionRange") ? o.value("targetSelectionRange")
                                                    : o.value("range"))
                    .toObject();
            LspLocation l;
            l.path = pathOf(uri);
            l.line = range.value("start").toObject().value("line").toInt() + 1;
            l.col = range.value("start").toObject().value("character").toInt();
            out << l;
        }
        done(out);
    });
}

QString applyLspEdits(const QString &text, const QString &path, const QList<LspEdit> &edits)
{
    QList<int> starts{0};
    for (int i = text.indexOf('\n'); i >= 0; i = text.indexOf('\n', i + 1)) {
        starts << i + 1;
    }
    auto at = [&](int line, int col) {
        return line > starts.size() ? int(text.size()) : qMin(int(text.size()), starts[qMax(1, line) - 1] + col);
    };
    QList<LspEdit> mine;
    for (const LspEdit &e : edits) {
        if (e.path == path) {
            mine << e;
        }
    }
    std::stable_sort(mine.begin(), mine.end(), [](const LspEdit &a, const LspEdit &b) {
        return a.line != b.line ? a.line > b.line : a.col > b.col; // the last first
    });
    QString out = text;
    for (const LspEdit &e : mine) {
        int from = at(e.line, e.col);
        out.replace(from, at(e.endLine, e.endCol) - from, e.text);
    }
    return out;
}

void LspClient::rename(const QString &path, int line, int col, const QString &name,
                       std::function<void(const QList<LspEdit> &, const QString &)> done, int tries)
{
    QJsonObject params = position(path, line, col);
    params["newName"] = name;
    request("textDocument/rename", params, [=, this](const QJsonValue &r) {
        if (errorCode_ == -32801 && tries > 0) { // ContentModified: it is still reading; ask again
            QTimer::singleShot(400, this, [=, this]() { rename(path, line, col, name, done, tries - 1); });
            return;
        }
        QList<LspEdit> out;
        auto add = [&out](const QString &uri, const QJsonArray &edits) {
            for (const QJsonValue &v : edits) {
                QJsonObject range = v.toObject().value("range").toObject(), a = range.value("start").toObject(),
                            b = range.value("end").toObject();
                out << LspEdit{pathOf(uri),
                               a.value("line").toInt() + 1,
                               a.value("character").toInt(),
                               b.value("line").toInt() + 1,
                               b.value("character").toInt(),
                               v.toObject().value("newText").toString()};
            }
        };
        const QJsonObject changes = r.toObject().value("changes").toObject();
        for (auto it = changes.begin(); it != changes.end(); ++it) {
            add(it.key(), it.value().toArray());
        }
        for (const QJsonValue &v : r.toObject().value("documentChanges").toArray()) {
            add(v.toObject().value("textDocument").toObject().value("uri").toString(),
                v.toObject().value("edits").toArray());
        }
        done(out, error_);
    });
}

void LspClient::hover(const QString &path, int line, int col,
                      std::function<void(const QString &)> done)
{
    request("textDocument/hover", position(path, line, col), [done](const QJsonValue &r) {
        done(r.isObject() ? plainHover(r.toObject().value("contents")) : QString());
    });
}
