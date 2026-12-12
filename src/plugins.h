// plugins.h — Studio's plugins (docs/plugins.md): a folder each in Studio's plugins
// folder, with a plugin.json and Lua code that runs in a sandbox. A plugin runs only after
// the user turned it on and agreed to what it asks for; a new version that asks for more
// waits until the user agrees again.
#pragma once

#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVector>
#include <functional>

#include <memory>

struct lua_State;
class PluginWorld;

constexpr int kStudioApi = 1; // the plugin API's major version; additions never raise it

// A plugin's folder, read from its plugin.json.
struct PluginInfo {
    QString dir, id, name, version, author, description, licence;
    int api = 0;
    QStringList permissions;
    QJsonObject helpers; // its programs: name -> what to run (pluginhelper.h)
    QString error;       // why it can't run, or empty
    bool trial = false;  // the one being made (Plugins::tryOut), not an installed one

    static PluginInfo read(const QString &dir);
    static bool validId(const QString &id);
};
// What a permission allows, in plain words; empty: there is no such permission.
QString pluginPermissionText(const QString &permission);

// Every studio.* and (in its tests) test.* name, for the editor's completion.
QStringList pluginApiNames();

struct PluginCommand {
    QString id, title, menu, key;
};

// One running plugin: its own Lua state, with limits on memory and on each call's time.
class PluginHost : public QObject
{
    Q_OBJECT
  public:
    // Without a world (tests) the calls that reach into Studio fail.
    PluginHost(const PluginInfo &info, const QString &dataDir, QObject *parent = nullptr,
               PluginWorld *world = nullptr);
    ~PluginHost() override;

    bool start(); // runs main.lua; false: it failed (said in log())
    void runCommand(const QString &id);
    // Calls what the plugin gave studio.on(). False: it wants this stopped (*why).
    bool event(const QString &name, const QString &text = QString(), QString *why = nullptr);
    // A panel's widget was used: its function, with its new content.
    void panelUsed(int function, const struct PluginValue &v);
    // The AI panel's: a request for one of its providers (its answers come as
    // PluginWorld::aiSaid), the end of one, and the provider's settings page.
    void aiSend(const QString &provider, int request, const QJsonObject &message);
    void aiStop(int request);
    void aiSettings(const QString &provider);
    const PluginInfo &info() const
    {
        return info_;
    }
    lua_State *state() const
    {
        return L_;
    }
    const QVector<PluginCommand> &commands() const
    {
        return commands_;
    }
    static bool plainHttp;                    // http:// too: for the tests' own server only
    void setLimits(size_t memory, int callMs) // before start() (the tests make them small)
    {
        memLimit_ = memory;
        callMs_ = callMs;
    }

  signals:
    void log(int level, const QString &text); // 1 plain, 3 an error (console levels)
    void notify(const QString &text);
    void commandsChanged();
    void gaveUp(); // failed kMaxFails times in a row: to be turned off

  protected: // plugintest.h adds to it
    static constexpr int kMaxFails = 3;
    static PluginHost *self(lua_State *L);
    static void *alloc(void *ud, void *p, size_t osize, size_t nsize);
    static void hook(lua_State *L, struct lua_Debug *ar);
    static int lCommand(lua_State *L);
    static int lLog(lua_State *L);
    static int lNotify(lua_State *L);
    static int lLater(lua_State *L);
    static int lSetting(lua_State *L);
    static int lSetSetting(lua_State *L);
    static int lRequire(lua_State *L);
    static int lLoad(lua_State *L);
    static int lSetMeta(lua_State *L);
    static void need(lua_State *L, const char *permission); // raises an error without it
    static int lInfo(lua_State *L);
    static int lFiles(lua_State *L);
    static int lRead(lua_State *L);
    static int lWrite(lua_State *L);
    static int lOpen(lua_State *L);
    static int lEdFile(lua_State *L);
    static int lEdSelection(lua_State *L);
    static int lEdInsert(lua_State *L);
    static int lProblems(lua_State *L);
    static int lOn(lua_State *L);
    static int lRunning(lua_State *L);
    static int lDevCommand(lua_State *L);
    static int lTap(lua_State *L);
    static int lKey(lua_State *L);
    bool readPicture(lua_State *L, int at, class QImage *out, QString *why) const;
    static int lPanel(lua_State *L);
    static int lPanelShow(lua_State *L);
    static int lPanelGet(lua_State *L);
    static int lPanelSet(lua_State *L);
    static int lJsonDecode(lua_State *L);
    static int lJsonEncode(lua_State *L);
    static int lAsk(lua_State *L);
    static int lChooseFile(lua_State *L);
    static int lScreen(lua_State *L);
    static int lHttp(lua_State *L);
    static int lHttpStop(lua_State *L);
    static int lPanelOpen(lua_State *L);
    static int lSecretGet(lua_State *L);
    static int lSecretSet(lua_State *L);
    static int lAiProvider(lua_State *L);
    static int lAiModels(lua_State *L);
    static int lAiStatus(lua_State *L);
    static int lAiSendsTo(lua_State *L);
    static int lAiText(lua_State *L);
    static int lAiToolCall(lua_State *L);
    static int lAiKeep(lua_State *L);
    static int lAiUsage(lua_State *L);
    static int lAiDone(lua_State *L);
    static int lAiFail(lua_State *L);
    void aiTell(lua_State *L, const QJsonObject &event);
    void aiEnd(int request, const QJsonObject &event);
    QString secretOwner() const;
    void openAiLibs(); // pluginai.cpp: adds to the table `studio`, on the stack's top
    void webMore(int id);
    void webDone(int id);
    void webStreamed(int id, const QByteArray &part);
    static int lHelper(lua_State *L);
    static int lHelperCall(lua_State *L);
    static int lHelperOn(lua_State *L);
    static int lHelperStop(lua_State *L);
    static int helperId(lua_State *L);
    static int keep(lua_State *L, int i);
    void answer(int ref, const std::function<int(lua_State *)> &pushArgs);
    void answerSoon(int ref, const QString &error);
    void helperSaid(int id, const QJsonObject &message);
    void helperGone(int id, const QString &why);
    void openLibs();
    // The function and its arguments are on the stack; `results` are left there.
    bool call(int args, int results = 0);
    void ran(bool ok);
    QByteArray source(const QString &module, QString *err) const;
    QString settingsFile() const;

    PluginInfo info_;
    QString dataDir_;
    lua_State *L_ = nullptr;
    size_t memLimit_ = 64u << 20, memUsed_ = 0;
    int callMs_ = 2000, depth_ = 0, fails_ = 0;
    QElapsedTimer clock_;
    QVector<PluginCommand> commands_;
    QHash<QString, int> runs_;               // a command's function in the Lua registry
    QHash<QString, QVector<int>> events_;    // studio.on's functions
    QHash<QString, QVector<int>> panelRefs_; // a panel's widgets' functions
    QJsonObject settings_;
    PluginWorld *world_;
    bool asking_ = false; // a question or file dialog is open
    struct WebRequest {
        class QNetworkReply *reply = nullptr;
        int ref = -1, stream = -1; // the functions for the end and for each part
    };
    QHash<int, WebRequest> web_;
    int lastWeb_ = 0;
    struct AiProvider {
        int send = -1, stop = -1, settings = -1;
        QString title;
    };
    QHash<QString, AiProvider> ai_;
    QHash<int, QString> aiOpen_; // a request being answered -> its provider
    QString lastError_;
    class QNetworkAccessManager *net_ = nullptr;
    struct Helper {
        class PluginHelper *program = nullptr; // nullptr: it stopped
        int last = 0;
        QHash<int, int> waiting; // request -> its function
        QHash<QString, int> on;  // method -> its function
    };
    QHash<int, Helper> helpers_;
    int lastHelper_ = 0;
};

// The installed plugins, which of them are on, and their running hosts.
class Plugins : public QObject
{
    Q_OBJECT
  public:
    // `root` has plugins/ and plugin-data/ (empty: Studio's own data folder).
    explicit Plugins(const QString &root = QString(), QObject *parent = nullptr);
    ~Plugins() override;

    void setWorld(PluginWorld *world) // before refresh()
    {
        world_ = world;
    }
    // Tells every running plugin. False: one of them wants this stopped (*why).
    bool event(const QString &name, const QString &text = QString(), QString *why = nullptr);

    // What the running plugins bring as files: "templates/projects" (folders),
    // "templates/files" and "controls" (files).
    struct Offer {
        QString plugin, name, path;
    };
    QVector<Offer> offers(const QString &kind) const;

    QString folder() const;
    const QString &root() const
    {
        return root_;
    }
    const QVector<PluginInfo> &list() const
    {
        return list_;
    }
    const PluginInfo *find(const QString &id) const;
    bool isOn(const QString &id) const; // the user turned it on (it may wait for approval)
    bool isRunning(const QString &id) const
    {
        return hosts_.contains(id);
    }
    // What it asks for that the user hasn't agreed to.
    QStringList toApprove(const PluginInfo &p) const;
    bool isNew(const QString &id) const; // never turned on or off
    void turnOn(const QString &id);      // with what it asks for agreed to
    void turnOff(const QString &id);
    void reload(const QString &id);
    // Copies a plugin's folder in, replacing the same plugin. An empty return: done. `from`:
    // the store's address it came from, empty for a folder.
    QString install(const QString &dir, QString *id = nullptr, const QString &from = QString());
    QString origin(const QString &id) const // that address: updates come only from there
    {
        return from_[id].toString();
    }
    QString remove(const QString &id); // its folder goes to the trash
    // Runs the plugin being made from its own folder, in place of an installed one with the
    // same id, and again whenever its files change, until endTrial(). `agreed`: what the user
    // lets it do, kept for that folder.
    void tryOut(const QString &dir, const QStringList &agreed);
    void endTrial();
    QStringList triedWith(const QString &dir) const; // what was agreed to for that folder
    const QString &trialDir() const // empty: none
    {
        return trialDir_;
    }
    PluginHost *host(const QString &id) const
    {
        return hosts_.value(id);
    }

  public slots:
    void refresh(); // reads the folder again

  signals:
    void changed(); // the list, or what is on or runs
    void log(const QString &plugin, int level, const QString &text);
    void notify(const QString &plugin, const QString &text);
    void trying();        // the plugin being made is about to start, the first time or again
    void tried(bool ran); // it did, or failed

  private:
    void run(const PluginInfo &p);
    void stop(const QString &id);
    void save() const;
    QString version(const PluginInfo &p) const; // changes when it must be started again

    QString root_;
    QVector<PluginInfo> list_;
    QStringList on_;
    QJsonObject agreed_; // id -> the permissions agreed to
    QJsonObject from_;   // id -> the store it came from
    QHash<QString, PluginHost *> hosts_;
    QHash<QString, QString> ran_; // id -> dir and version it was started from
    QFileSystemWatcher watcher_;
    QTimer soon_;
    PluginWorld *world_ = nullptr;
    QString trialDir_;
    QJsonObject tried_; // a plugin project's folder -> the permissions agreed to
};
