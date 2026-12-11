// lsp.h — a language server client (the Language Server Protocol, JSON-RPC over the
// server's stdin and stdout), for code help in C and Rust projects: clangd and
// rust-analyzer (user, 2026-12-11). Studio starts one per open project
// (MainWindow::startCodeHelp); editors ask it for completions, definitions and hover
// text, and its diagnostics go to Problems and the editors' wavy lines.
//
// Positions: lines from 1 here (as Studio's editors count them), columns from 0 in
// UTF-16 code units (QString indexes), which is what the protocol uses by default.
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QProcess>
#include <functional>

struct LspDiagnostic {
    int line = 1, col = 0, endLine = 1, endCol = 0;
    int severity = 1; // 1 error, 2 warning, 3 information, 4 hint
    QString message, source;
};

struct LspCompletion {
    QString label;  // shown: "pda_ctl_add(uint16_t id, ...)"
    QString insert; // typed: "pda_ctl_add"
    QString detail; // its type, "int"
};

struct LspEdit { // text to put in a range of a file
    QString path;
    int line = 1, col = 0, endLine = 1, endCol = 0;
    QString text;
};
// `text` with the edits whose path is `path` made.
QString applyLspEdits(const QString &text, const QString &path, const QList<LspEdit> &edits);

struct LspLocation {
    QString path;
    int line = 1, col = 0;
};

class LspClient : public QObject
{
    Q_OBJECT
  public:
    explicit LspClient(QObject *parent = nullptr);
    ~LspClient() override;

    // Starts `program` for the project folder `root`; requests sent before the server
    // has answered `initialize` wait for it.
    bool start(const QString &program, const QStringList &args, const QString &root,
               const QJsonObject &initOptions = {});
    void stop();
    bool isRunning() const;
    bool isReady() const
    {
        return ready_;
    }
    QString name() const // "clangd", "rust-analyzer"
    {
        return name_;
    }

    // The documents the editors have open (whole text each time: few and small files).
    void open(const QString &path, const QString &languageId, const QString &text);
    void change(const QString &path, const QString &text);
    void save(const QString &path);
    void close(const QString &path);
    bool isOpen(const QString &path) const
    {
        return versions_.contains(path);
    }

    void complete(const QString &path, int line, int col,
                  std::function<void(const QList<LspCompletion> &)> done);
    void definition(const QString &path, int line, int col,
                    std::function<void(const QList<LspLocation> &)> done);
    void hover(const QString &path, int line, int col, std::function<void(const QString &)> done);

    // Every change that gives the name there a new one; no edits and why, if it can't.
    void rename(const QString &path, int line, int col, const QString &name,
                std::function<void(const QList<LspEdit> &, const QString &error)> done, int tries = 15);

    static QString languageFor(const QString &path); // "c", "rust", or empty

  signals:
    void diagnostics(const QString &path, const QList<LspDiagnostic> &list);
    void ready();
    void stopped(const QString &why); // the server ended (or failed to start)
    void log(const QString &text);    // what it wrote to stderr, a line at a time

  private:
    using Reply = std::function<void(const QJsonValue &result)>;
    int errorCode_ = 0;
    QString error_; // the server's reason, while a reply to a failed request runs
    void request(const QString &method, const QJsonObject &params, Reply reply);
    void notify(const QString &method, const QJsonObject &params);
    void send(const QJsonObject &msg, bool evenBeforeReady = false);
    void readOutput();
    void handle(const QJsonObject &msg);
    static QJsonObject position(const QString &path, int line, int col);

    QProcess *proc_ = nullptr;
    QString name_, root_;
    QByteArray in_, err_;
    bool ready_ = false;
    int nextId_ = 1;
    QHash<int, Reply> replies_;
    QList<QJsonObject> waiting_; // sent once the server is ready
    QHash<QString, int> versions_;
};
