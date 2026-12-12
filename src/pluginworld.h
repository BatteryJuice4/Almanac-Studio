// pluginworld.h — what plugins can reach in Studio (plugins.h calls it, pluginwindow.h
// does it). A plugin only gets here with the permission for the call.
#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QPair>
#include <QImage>
#include <QString>
#include <QStringList>
#include <QVector>
#include <functional>

class PluginHost;

struct PluginProblem {
    QString file, message;
    int line = 0;
    bool error = false; // else a warning
};

// A widget of a panel, in a row.
struct PluginItem {
    QString kind; // label, button, field, password, text, check, list, choice, tree, picture
    QString id, text;
    QStringList items; // list, choice; tree: every item, each after the one it is in
    QVector<int> levels;  // tree: how deep each is, from 0
    QVector<bool> opened; // tree: whether what is in it shows
    QImage picture;
    int scale = 1;  // picture: screen pixels for each of its own
    int chosen = 0; // list, choice, tree: from 1, 0 none; check: 1 on
    int on = -1;       // its function (PluginHost::panelUsed)
};
using PluginRows = QVector<QVector<PluginItem>>;

// What a widget holds, or a new content for it.
struct PluginValue {
    bool known = false; // there is such a widget
    QString text;
    int number = 0; // check: 0 or 1; list, choice: the row from 1
    bool isCheck = false, isChoice = false;
    QImage picture;         // a new one for a picture
    bool isPoint = false;   // a picture was clicked, here:
    int x = 0, y = 0;       // its own pixels
};

struct PluginProject {
    QString id, name, language; // "lua", "c", "rust", "plugin"; an empty id: none open
};

// A web request, as a plugin's test sees it.
struct PluginRequest {
    QString url;
    QByteArray method, body;
    QVector<QPair<QByteArray, QByteArray>> headers;
};

// An AI a plugin brings (studio.ai_provider, docs/ai.md).
struct AiProviderInfo {
    QString id, title;
    QString sendsTo;          // who gets what the user and the AI's tools send
    bool hasSettings = false; // PluginHost::aiSettings works
};
struct AiModel {
    QString id, title;
};

// A simulator command plugins may give: one that touches nothing but the simulated device.
bool pluginMayCommand(const QString &text);
// The device's keys by name, in simlib_key_t's order.
const QStringList &pluginKeys();

class PluginWorld
{
  public:
    virtual ~PluginWorld() = default;
    virtual PluginProject project() const = 0;
    virtual QStringList files() const = 0;
    // As the editors hold it, saved or not. False: *error says why.
    virtual bool read(const QString &rel, QString *text, QString *error) const = 0;
    // A file as it is on the disk, for pictures: 8 MB at most.
    virtual bool readBytes(const QString &rel, QByteArray *data, QString *error) const = 0;
    virtual bool write(const QString &rel, const QString &text, QString *error) = 0;
    virtual bool open(const QString &rel, int line) = 0;
    // The file in front ("" if it isn't one of the project's text files).
    virtual QString editorFile() const = 0;
    virtual QString selection() const = 0;
    virtual bool insert(const QString &text) = 0; // in place of the selection
    virtual void problems(PluginHost *host, const QString &source,
                          const QVector<PluginProblem> &list) = 0;
    virtual bool deviceRuns() const = 0;
    // False: not one that plugins may give.
    virtual bool command(const QString &text) = 0;
    virtual void tap(int x, int y) = 0;
    virtual bool key(const QString &name) = 0;
    virtual void panel(PluginHost *host, const QString &id, const QString &title,
                       const QString &dock) = 0;
    virtual void showRows(PluginHost *host, const QString &id, const PluginRows &rows) = 0;
    virtual PluginValue value(PluginHost *host, const QString &id, const QString &item) const = 0;
    virtual bool setValue(PluginHost *host, const QString &id, const QString &item,
                          const PluginValue &v) = 0;
    // `done` is called once, later: the button from 1, 0 if it was closed.
    virtual void ask(PluginHost *host, const QString &text, const QStringList &buttons,
                     std::function<void(int)> done) = 0;
    // The chosen file's name and contents; an empty name: none.
    virtual void chooseFile(
        PluginHost *host, const QString &title, const QString &filter,
        std::function<void(const QString &, const QByteArray &, const QString &error)> done) = 0;
    virtual bool saveScreen(const QString &rel, QString *error) = 0;
    // A plugin's test answers web requests itself (plugintest.h). False: ask the web.
    virtual bool web(const PluginRequest &,
                     std::function<void(int status, const QByteArray &body)>)
    {
        return false;
    }
    virtual void openPanel(PluginHost *host, const QString &id) = 0; // brings it to the front
    // The plugin's own keys and passwords, in the system's password store (secretstore.h).
    virtual void secretGet(PluginHost *host, const QString &owner, const QString &name,
                           std::function<void(const QString &value, const QString &error)> done) = 0;
    virtual void secretSet(PluginHost *host, const QString &owner, const QString &name,
                           const QString &value, std::function<void(const QString &error)> done) = 0;
    // The AI panel (aichat.h): a provider is there, what it can do, and what it says to a
    // request it got through PluginHost::aiSend: {"type": "text" | "tool_call" | "kept" |
    // "usage" | "done" | "failed", ...}.
    virtual void aiProvider(PluginHost *host, const AiProviderInfo &p) = 0;
    virtual void aiModels(PluginHost *host, const QString &id, const QVector<AiModel> &models) = 0;
    virtual void aiStatus(PluginHost *host, const QString &id, const QString &text) = 0;
    virtual void aiSaid(PluginHost *host, int request, const QJsonObject &event) = 0;
    virtual void gone(PluginHost *host) = 0; // it stopped: its panels and problems go
};
