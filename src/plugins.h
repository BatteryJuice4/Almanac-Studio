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

#include <memory>

struct lua_State;

constexpr int kStudioApi = 1; // the plugin API's major version; additions never raise it

// A plugin's folder, read from its plugin.json.
struct PluginInfo {
    QString dir, id, name, version, author, description, licence;
    int api = 0;
    QStringList permissions;
    QString error; // why it can't run, or empty

    static PluginInfo read(const QString &dir);
};
// What a permission allows, in plain words; empty: there is no such permission.
QString pluginPermissionText(const QString &permission);

struct PluginCommand {
    QString id, title, menu, key;
};

// One running plugin: its own Lua state, with limits on memory and on each call's time.
class PluginHost : public QObject
{
    Q_OBJECT
  public:
    PluginHost(const PluginInfo &info, const QString &dataDir, QObject *parent = nullptr);
    ~PluginHost() override;

    bool start(); // runs main.lua; false: it failed (said in log())
    void runCommand(const QString &id);
    const QVector<PluginCommand> &commands() const
    {
        return commands_;
    }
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

  private:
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
    void openLibs();
    bool call(int args); // the function and its arguments are on the stack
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
    QHash<QString, int> runs_; // a command's function in the Lua registry
    QJsonObject settings_;
};

// The installed plugins, which of them are on, and their running hosts.
class Plugins : public QObject
{
    Q_OBJECT
  public:
    // `root` has plugins/ and plugin-data/ (empty: Studio's own data folder).
    explicit Plugins(const QString &root = QString(), QObject *parent = nullptr);
    ~Plugins() override;

    QString folder() const;
    const QVector<PluginInfo> &list() const
    {
        return list_;
    }
    const PluginInfo *find(const QString &id) const;
    bool isOn(const QString &id) const // the user turned it on (it may wait for approval)
    {
        return on_.contains(id);
    }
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
    // Copies a plugin's folder in, replacing the same plugin. An empty return: done.
    QString install(const QString &dir, QString *id = nullptr);
    QString remove(const QString &id); // its folder goes to the trash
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

  private:
    void run(const PluginInfo &p);
    void stop(const QString &id);
    void save() const;

    QString root_;
    QVector<PluginInfo> list_;
    QStringList on_;
    QJsonObject agreed_; // id -> the permissions agreed to
    QHash<QString, PluginHost *> hosts_;
    QHash<QString, QString> ran_; // id -> dir and version it was started from
    QFileSystemWatcher watcher_;
    QTimer soon_;
};
