// plugins.cpp — see plugins.h.
//
// The binding functions below never raise a Lua error while a C++ object is alive in them:
// Lua's errors jump over destructors. They put the message on the stack inside a block and
// raise it after the block.
#include "plugins.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QVersionNumber>

#include <cstdlib>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

namespace
{
constexpr qint64 kMaxFolder = 200ll << 20; // a plugin's whole folder

QString str(lua_State *L, int i)
{
    size_t n = 0;
    const char *s = lua_tolstring(L, i, &n);
    return s ? QString::fromUtf8(s, qsizetype(n)) : QString();
}
void push(lua_State *L, const QString &s)
{
    const QByteArray b = s.toUtf8();
    lua_pushlstring(L, b.constData(), size_t(b.size()));
}
// A text field of the table at `t`.
QString field(lua_State *L, int t, const char *name)
{
    lua_pushstring(L, name);
    lua_rawget(L, t); // raw: no metamethod can raise an error here
    const QString s = lua_type(L, -1) == LUA_TSTRING ? str(L, -1) : QString();
    lua_pop(L, 1);
    return s;
}

// Copies a folder; links are not followed. An error, or empty.
QString copyFolder(const QString &from, const QString &to)
{
    const QDir src(from);
    qint64 total = 0;
    QDirIterator it(from, QDir::Files | QDir::Hidden | QDir::NoSymLinks,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString f = it.next();
        const QString rel = src.relativeFilePath(f);
        if (rel.startsWith(".git/")) {
            continue;
        }
        total += QFileInfo(f).size();
        if (total > kMaxFolder) {
            return Plugins::tr("The folder is bigger than %1 MB.").arg(kMaxFolder >> 20);
        }
        const QString dest = to + '/' + rel;
        if (!QDir().mkpath(QFileInfo(dest).path()) || !QFile::copy(f, dest)) {
            return Plugins::tr("%1 can't be copied.").arg(rel);
        }
    }
    return QString();
}
} // namespace

// ---- The package ---------------------------------------------------------------------------

QString pluginPermissionText(const QString &p)
{
    static const QHash<QString, const char *> texts{
        {"project.read", QT_TRANSLATE_NOOP("Plugins", "Read the open project's files")},
        {"project.write", QT_TRANSLATE_NOOP("Plugins", "Change and add files in the open project")},
        {"problems", QT_TRANSLATE_NOOP("Plugins", "Add entries to the Problems tab")},
        {"device", QT_TRANSLATE_NOOP("Plugins", "Control the simulated device and see its screen")},
        {"build", QT_TRANSLATE_NOOP("Plugins", "Take part in building and running")},
        {"net", QT_TRANSLATE_NOOP("Plugins", "Use the internet")},
        {"helpers",
         QT_TRANSLATE_NOOP("Plugins", "Start its own programs on this computer. They are not held "
                                      "back: they can do anything you can")},
    };
    const char *t = texts.value(p);
    return t ? Plugins::tr(t) : QString();
}

PluginInfo PluginInfo::read(const QString &dir)
{
    PluginInfo p;
    p.dir = QDir::cleanPath(dir);
    p.name = QFileInfo(p.dir).fileName();
    QFile f(p.dir + "/plugin.json");
    if (!f.open(QIODevice::ReadOnly)) {
        p.error = Plugins::tr("It has no plugin.json.");
        return p;
    }
    QJsonParseError je;
    const QJsonObject o = QJsonDocument::fromJson(f.read(64 * 1024), &je).object();
    if (je.error != QJsonParseError::NoError) {
        p.error = Plugins::tr("Its plugin.json can't be read: %1.").arg(je.errorString());
        return p;
    }
    static const QRegularExpression idRe("^[a-z][a-z0-9_-]{0,39}$");
    p.id = o["id"].toString();
    p.name = o["name"].toString(p.id);
    p.version = o["version"].toString("0");
    p.author = o["author"].toString();
    p.description = o["description"].toString();
    p.licence = o["licence"].toString();
    p.api = o["studio_api"].toInt();
    for (const QJsonValue &v : o["permissions"].toArray()) {
        if (!p.permissions.contains(v.toString())) {
            p.permissions << v.toString();
        }
    }
    p.permissions.sort();
    if (!idRe.match(p.id).hasMatch()) {
        p.id.clear();
        p.error = Plugins::tr(
            "Its \"id\" must be 1 to 40 small letters, digits, - or _, starting with a letter.");
    } else if (p.api < 1) {
        p.error = Plugins::tr("Its plugin.json has no \"studio_api\".");
    } else if (p.api > kStudioApi) {
        p.error =
            Plugins::tr("It needs a newer Almanac Studio (plugin version %1; this one has %2).")
                .arg(p.api)
                .arg(kStudioApi);
    } else if (!QFile::exists(p.dir + "/main.lua")) {
        p.error = Plugins::tr("It has no main.lua.");
    }
    for (const QString &perm : std::as_const(p.permissions)) {
        if (p.error.isEmpty() && pluginPermissionText(perm).isEmpty()) {
            p.error = Plugins::tr("It asks for \"%1\", which this Almanac Studio doesn't know.")
                          .arg(perm);
        }
    }
    return p;
}

// ---- A running plugin ------------------------------------------------------------------------

PluginHost::PluginHost(const PluginInfo &info, const QString &dataDir, QObject *parent)
    : QObject(parent), info_(info), dataDir_(dataDir)
{
    QFile f(settingsFile());
    if (f.open(QIODevice::ReadOnly)) {
        settings_ = QJsonDocument::fromJson(f.readAll()).object();
    }
}

PluginHost::~PluginHost()
{
    if (L_) {
        lua_close(L_);
    }
}

PluginHost *PluginHost::self(lua_State *L)
{
    void *ud = nullptr;
    lua_getallocf(L, &ud);
    return static_cast<PluginHost *>(ud);
}

void *PluginHost::alloc(void *ud, void *p, size_t osize, size_t nsize)
{
    auto *h = static_cast<PluginHost *>(ud);
    const size_t old = p ? osize : 0;
    if (nsize == 0) {
        h->memUsed_ -= old;
        free(p);
        return nullptr;
    }
    if (nsize > old && h->memUsed_ + (nsize - old) > h->memLimit_) {
        return nullptr; // Lua tidies up and tries again, then "not enough memory"
    }
    void *n = realloc(p, nsize);
    if (n) {
        h->memUsed_ += nsize - old;
    }
    return n;
}

// Every few thousand steps. Once time is up every step fails, so that catching the error
// with pcall() doesn't help.
void PluginHost::hook(lua_State *L, lua_Debug *)
{
    PluginHost *h = self(L);
    if (h->clock_.elapsed() > h->callMs_) {
        lua_sethook(L, hook, LUA_MASKCOUNT, 1);
        luaL_error(L, "stopped: it ran for more than %d ms (see studio.later)", h->callMs_);
    }
}

bool PluginHost::start()
{
    L_ = lua_newstate(alloc, this);
    if (!L_) {
        emit log(3, tr("not enough memory"));
        return false;
    }
    openLibs();
    QString err;
    const QByteArray src = source("main", &err);
    if (!err.isEmpty()) {
        emit log(3, err);
        return false;
    }
    if (luaL_loadbufferx(L_, src.constData(), size_t(src.size()), "@main.lua", "t") != LUA_OK) {
        emit log(3, str(L_, -1));
        lua_settop(L_, 0);
        return false;
    }
    return call(0);
}

void PluginHost::openLibs()
{
    static const luaL_Reg libs[] = {
        {LUA_GNAME, luaopen_base},       {LUA_COLIBNAME, luaopen_coroutine},
        {LUA_TABLIBNAME, luaopen_table}, {LUA_STRLIBNAME, luaopen_string},
        {LUA_MATHLIBNAME, luaopen_math}, {LUA_UTF8LIBNAME, luaopen_utf8}};
    for (const luaL_Reg &l : libs) {
        luaL_requiref(L_, l.name, l.func, 1);
        lua_pop(L_, 1);
    }
    // Nothing that reads files or loads compiled code; and no __gc, which runs without the
    // time limit.
    for (const char *gone : {"dofile", "loadfile", "collectgarbage"}) {
        lua_pushnil(L_);
        lua_setglobal(L_, gone);
    }
    lua_getglobal(L_, "string");
    lua_pushnil(L_);
    lua_setfield(L_, -2, "dump");
    lua_pop(L_, 1);
    for (const char *wrapped : {"load", "setmetatable"}) {
        lua_getglobal(L_, wrapped);
        lua_pushcclosure(L_, wrapped[0] == 'l' ? lLoad : lSetMeta, 1);
        lua_setglobal(L_, wrapped);
    }
    lua_newtable(L_); // what require() has loaded
    lua_pushcclosure(L_, lRequire, 1);
    lua_setglobal(L_, "require");
    lua_pushcfunction(L_, lLog);
    lua_setglobal(L_, "print");

    static const luaL_Reg api[] = {
        {"command", lCommand}, {"log", lLog},         {"notify", lNotify},
        {"later", lLater},     {"setting", lSetting}, {"set_setting", lSetSetting},
        {nullptr, nullptr},
    };
    lua_newtable(L_);
    luaL_setfuncs(L_, api, 0);
    lua_pushinteger(L_, kStudioApi);
    lua_setfield(L_, -2, "api");
    lua_newtable(L_);
    push(L_, info_.id);
    lua_setfield(L_, -2, "id");
    push(L_, info_.name);
    lua_setfield(L_, -2, "name");
    push(L_, info_.version);
    lua_setfield(L_, -2, "version");
    lua_setfield(L_, -2, "plugin");
    lua_setglobal(L_, "studio");
}

bool PluginHost::call(int args)
{
    const bool outer = depth_++ == 0;
    if (outer) {
        clock_.start();
        lua_sethook(L_, hook, LUA_MASKCOUNT, 5000);
    }
    const bool ok = lua_pcall(L_, args, 0, 0) == LUA_OK;
    if (!ok) {
        const QString what = str(L_, -1);
        lua_pop(L_, 1);
        emit log(3, what.isEmpty() ? tr("an error without a message") : what);
    }
    if (outer) {
        lua_sethook(L_, nullptr, 0, 0);
    }
    depth_--;
    return ok;
}

void PluginHost::ran(bool ok)
{
    fails_ = ok ? 0 : fails_ + 1;
    if (fails_ == kMaxFails) {
        emit gaveUp(); // (the owner deletes this later)
    }
}

void PluginHost::runCommand(const QString &id)
{
    const auto it = runs_.constFind(id);
    if (it != runs_.constEnd() && depth_ == 0) {
        lua_rawgeti(L_, LUA_REGISTRYINDEX, it.value());
        ran(call(0));
    }
}

// The text of a module in the plugin's folder: "main", "lib.words" -> lib/words.lua.
QByteArray PluginHost::source(const QString &module, QString *err) const
{
    static const QRegularExpression re("^[A-Za-z0-9_-]+(\\.[A-Za-z0-9_-]+)*$");
    const QString rel = QString(module).replace('.', '/') + ".lua";
    const QString root = QFileInfo(info_.dir).canonicalFilePath();
    const QString path = QFileInfo(root + '/' + rel).canonicalFilePath();
    QFile f(path);
    if (!re.match(module).hasMatch() || !path.startsWith(root + '/') ||
        !f.open(QIODevice::ReadOnly)) {
        *err = tr("there is no %1 in the plugin's folder").arg(rel);
        return QByteArray();
    }
    QByteArray b = f.read(4 << 20);
    if (b.startsWith("\xEF\xBB\xBF")) {
        b.remove(0, 3);
    }
    return b;
}

QString PluginHost::settingsFile() const
{
    return dataDir_ + "/settings.json";
}

// require(name): only the plugin's own files, each run once.
int PluginHost::lRequire(lua_State *L)
{
    luaL_checkstring(L, 1);
    lua_settop(L, 1);
    lua_pushvalue(L, 1);
    if (lua_rawget(L, lua_upvalueindex(1)) != LUA_TNIL) {
        return 1;
    }
    lua_pop(L, 1);
    bool bad = false;
    {
        const QString module = str(L, 1);
        QString err;
        const QByteArray src = self(L)->source(module, &err);
        const QByteArray name = "@" + QString(module).replace('.', '/').toUtf8() + ".lua";
        if (!err.isEmpty()) {
            push(L, err);
            bad = true;
        } else {
            bad = luaL_loadbufferx(L, src.constData(), size_t(src.size()), name.constData(), "t") !=
                  LUA_OK;
        }
    }
    if (bad) {
        return lua_error(L);
    }
    lua_pushvalue(L, 1);
    lua_call(L, 1, 1);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        lua_pushboolean(L, 1);
    }
    lua_pushvalue(L, 1);
    lua_pushvalue(L, -2);
    lua_rawset(L, lua_upvalueindex(1));
    return 1;
}

// load(), for text only.
int PluginHost::lLoad(lua_State *L)
{
    lua_settop(L, 4);
    const bool env = !lua_isnil(L, 4);
    lua_pushliteral(L, "t");
    lua_replace(L, 3);
    lua_settop(L, env ? 4 : 3);
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, lua_gettop(L) - 1, LUA_MULTRET);
    return lua_gettop(L);
}

int PluginHost::lSetMeta(lua_State *L)
{
    lua_settop(L, 2);
    if (lua_istable(L, 2)) {
        lua_pushliteral(L, "__gc");
        if (lua_rawget(L, 2) != LUA_TNIL) {
            return luaL_error(L, "__gc can't be used in a plugin");
        }
        lua_pop(L, 1);
    }
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, 2, 1);
    return 1;
}

int PluginHost::lLog(lua_State *L)
{
    const int n = lua_gettop(L);
    luaL_checkstack(L, n + 4, nullptr);
    for (int i = 1; i <= n; i++) {
        luaL_tolstring(L, i, nullptr); // as text, on top
    }
    QString line;
    for (int i = 1; i <= n; i++) {
        line += (i > 1 ? "\t" : "") + str(L, n + i);
    }
    emit self(L)->log(1, line);
    return 0;
}

int PluginHost::lNotify(lua_State *L)
{
    luaL_checkstring(L, 1);
    emit self(L)->notify(str(L, 1));
    return 0;
}

int PluginHost::lLater(lua_State *L)
{
    const lua_Integer ms = luaL_checkinteger(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_settop(L, 2);
    const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    PluginHost *h = self(L);
    QTimer::singleShot(int(qBound(qint64(10), qint64(ms), qint64(86400000))), h, [h, ref]() {
        lua_rawgeti(h->L_, LUA_REGISTRYINDEX, ref);
        luaL_unref(h->L_, LUA_REGISTRYINDEX, ref);
        h->ran(h->call(0));
    });
    return 0;
}

// studio.command{id = , title = , menu = , key = , run = function}
int PluginHost::lCommand(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 1);
    const char *bad = nullptr;
    lua_getfield(L, 1, "run");
    if (!lua_isfunction(L, -1)) {
        bad = "studio.command: 'run' must be a function";
    } else {
        const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
        PluginHost *h = self(L);
        PluginCommand c{field(L, 1, "id"), field(L, 1, "title"), field(L, 1, "menu"),
                        field(L, 1, "key")};
        if (c.id.isEmpty() || c.title.isEmpty()) {
            luaL_unref(L, LUA_REGISTRYINDEX, ref);
            bad = "studio.command: 'id' and 'title' are needed";
        } else {
            const auto old = h->runs_.constFind(c.id);
            if (old != h->runs_.constEnd()) { // the same id again replaces it
                luaL_unref(L, LUA_REGISTRYINDEX, old.value());
                h->commands_.removeIf([&c](const PluginCommand &x) { return x.id == c.id; });
            }
            h->runs_[c.id] = ref;
            h->commands_ << c;
            emit h->commandsChanged();
        }
    }
    return bad ? luaL_error(L, "%s", bad) : 0;
}

// setting(name, default): a text, a number or true/false, kept between runs.
int PluginHost::lSetting(lua_State *L)
{
    luaL_checkstring(L, 1);
    lua_settop(L, 2);
    const QJsonValue v = self(L)->settings_.value(str(L, 1));
    if (v.isString()) {
        push(L, v.toString());
    } else if (v.isDouble()) {
        const double d = v.toDouble();
        if (qAbs(d) < 1e15 && d == double(qint64(d))) {
            lua_pushinteger(L, lua_Integer(d));
        } else {
            lua_pushnumber(L, lua_Number(d));
        }
    } else if (v.isBool()) {
        lua_pushboolean(L, v.toBool());
    } // else the default, on top already
    return 1;
}

int PluginHost::lSetSetting(lua_State *L)
{
    luaL_checkstring(L, 1);
    lua_settop(L, 2);
    const char *bad = nullptr;
    {
        PluginHost *h = self(L);
        const QString name = str(L, 1);
        switch (lua_type(L, 2)) {
        case LUA_TNIL:
            h->settings_.remove(name);
            break;
        case LUA_TBOOLEAN:
            h->settings_[name] = bool(lua_toboolean(L, 2));
            break;
        case LUA_TNUMBER:
            h->settings_[name] = double(lua_tonumber(L, 2));
            break;
        case LUA_TSTRING:
            h->settings_[name] = str(L, 2);
            break;
        default:
            bad = "studio.set_setting: a text, a number, true, false or nil";
        }
        if (!bad) {
            QDir().mkpath(h->dataDir_);
            QSaveFile f(h->settingsFile());
            const QByteArray json = QJsonDocument(h->settings_).toJson();
            if (!f.open(QIODevice::WriteOnly) || f.write(json) != json.size() || !f.commit()) {
                bad = "studio.set_setting: it can't be saved";
            }
        }
    }
    return bad ? luaL_error(L, "%s", bad) : 0;
}

// ---- The plugins ---------------------------------------------------------------------------

Plugins::Plugins(const QString &root, QObject *parent)
    : QObject(parent),
      root_(root.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                           : root)
{
    QDir().mkpath(folder());
    QFile f(root_ + "/plugins.json");
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        for (const QJsonValue &v : o["on"].toArray()) {
            on_ << v.toString();
        }
        agreed_ = o["agreed"].toObject();
    }
    soon_.setSingleShot(true);
    soon_.setInterval(500); // a folder being copied in changes many times
    connect(&soon_, &QTimer::timeout, this, &Plugins::refresh);
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, [this]() { soon_.start(); });
}

Plugins::~Plugins()
{
    qDeleteAll(hosts_);
}

QString Plugins::folder() const
{
    return root_ + "/plugins";
}

void Plugins::save() const
{
    QSaveFile f(root_ + "/plugins.json");
    if (f.open(QIODevice::WriteOnly)) {
        f.write(
            QJsonDocument(QJsonObject{{"on", QJsonArray::fromStringList(on_)}, {"agreed", agreed_}})
                .toJson());
        f.commit();
    }
}

const PluginInfo *Plugins::find(const QString &id) const
{
    for (const PluginInfo &p : list_) {
        if (p.id == id && p.error.isEmpty()) {
            return &p;
        }
    }
    return nullptr;
}

QStringList Plugins::toApprove(const PluginInfo &p) const
{
    QStringList left;
    const QJsonArray have = agreed_[p.id].toArray();
    for (const QString &perm : p.permissions) {
        if (!have.contains(perm)) {
            left << perm;
        }
    }
    return left;
}

bool Plugins::isNew(const QString &id) const
{
    return !agreed_.contains(id);
}

void Plugins::refresh()
{
    list_.clear();
    QStringList dirs{folder()};
    for (const QFileInfo &d :
         QDir(folder()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (d.fileName().startsWith('.')) {
            continue;
        }
        dirs << d.filePath();
        PluginInfo p = PluginInfo::read(d.filePath());
        for (PluginInfo &other : list_) {
            if (!p.id.isEmpty() && p.error.isEmpty() && other.id == p.id && other.error.isEmpty()) {
                // twice: the newer one counts
                const bool newer = QVersionNumber::fromString(p.version) >
                                   QVersionNumber::fromString(other.version);
                (newer ? other : p).error =
                    tr("Another folder has the same plugin, as new or newer.");
            }
        }
        list_ << p;
    }
    const QStringList gone = watcher_.directories();
    for (const QString &d : gone) {
        if (!dirs.contains(d)) {
            watcher_.removePath(d);
        }
    }
    for (const QString &d : std::as_const(dirs)) {
        if (!gone.contains(d)) {
            watcher_.addPath(d);
        }
    }
    const QStringList running = hosts_.keys();
    for (const QString &id : running) {
        const PluginInfo *p = find(id);
        if (!p || !on_.contains(id) || !toApprove(*p).isEmpty() ||
            ran_[id] != p->dir + '\n' + p->version) {
            stop(id);
        }
    }
    const auto all = list_;
    for (const PluginInfo &p : all) {
        if (p.error.isEmpty() && on_.contains(p.id) && !hosts_.contains(p.id) &&
            toApprove(p).isEmpty()) {
            run(p);
        }
    }
    emit changed();
}

void Plugins::run(const PluginInfo &p)
{
    auto *h = new PluginHost(p, root_ + "/plugin-data/" + p.id, this);
    const QString id = p.id, name = p.name;
    connect(h, &PluginHost::log, this,
            [this, name](int level, const QString &t) { emit log(name, level, t); });
    connect(h, &PluginHost::notify, this, [this, name](const QString &t) { emit notify(name, t); });
    connect(h, &PluginHost::commandsChanged, this, [this, h, id]() {
        if (hosts_.value(id) == h) { // not while it starts: then changed() comes anyway
            emit changed();
        }
    });
    connect(h, &PluginHost::gaveUp, this, [this, id, name]() {
        emit log(
            name, 3,
            tr("It failed three times in a row and was turned off (Plugins > Manage Plugins)."));
        turnOff(id);
    });
    if (h->start()) {
        hosts_.insert(id, h);
        ran_[id] = p.dir + '\n' + p.version;
    } else {
        h->deleteLater(); // it stays on, and is tried again when it changes or is reloaded
    }
}

void Plugins::stop(const QString &id)
{
    if (PluginHost *h = hosts_.take(id)) {
        h->disconnect(this);
        h->deleteLater(); // it may be the one asking
    }
    ran_.remove(id);
}

void Plugins::turnOn(const QString &id)
{
    const PluginInfo *p = find(id);
    if (!p) {
        return;
    }
    if (!on_.contains(id)) {
        on_ << id;
    }
    agreed_[id] = QJsonArray::fromStringList(p->permissions);
    save();
    refresh();
}

void Plugins::turnOff(const QString &id)
{
    on_.removeAll(id);
    if (!agreed_.contains(id)) {
        agreed_[id] = QJsonArray(); // asked about, and refused
    }
    save();
    stop(id);
    emit changed();
}

void Plugins::reload(const QString &id)
{
    stop(id);
    refresh();
}

QString Plugins::install(const QString &dir, QString *id)
{
    const PluginInfo p = PluginInfo::read(dir);
    if (!p.error.isEmpty()) {
        return p.error;
    }
    if (id) {
        *id = p.id;
    }
    const QString to = folder() + '/' + p.id;
    const QString from = QFileInfo(dir).canonicalFilePath();
    if (from.startsWith(QFileInfo(folder()).canonicalFilePath() + '/')) {
        refresh();
        return QString(); // it is there already
    }
    // A whole copy first, then the old one out of the way.
    const QString part = folder() + "/.new-" + p.id, old = folder() + "/.old-" + p.id;
    QDir(part).removeRecursively();
    QDir(old).removeRecursively();
    QDir().mkpath(part);
    QString err = copyFolder(from, part);
    const bool had = QFileInfo::exists(to);
    if (err.isEmpty() && had && !QDir().rename(to, old)) {
        err = tr("The old version can't be replaced.");
    }
    if (err.isEmpty() && !QDir().rename(part, to)) {
        err = tr("The folder can't be put in place.");
        if (had) {
            QDir().rename(old, to);
        }
    }
    QDir(part).removeRecursively();
    if (err.isEmpty()) {
        QDir(old).removeRecursively();
    }
    stop(p.id); // the new code starts, even with the same version
    refresh();
    return err;
}

QString Plugins::remove(const QString &id)
{
    const PluginInfo *p = find(id);
    if (!p) {
        return tr("There is no such plugin.");
    }
    const QString dir = p->dir;
    stop(id);
    if (!QFile::moveToTrash(dir)) {
        refresh();
        return tr("%1 can't be moved to the trash.").arg(QDir::toNativeSeparators(dir));
    }
    on_.removeAll(id);
    agreed_.remove(id);
    save();
    refresh();
    return QString();
}
