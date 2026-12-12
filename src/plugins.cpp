// plugins.cpp — see plugins.h.
//
// The binding functions below never raise a Lua error while a C++ object is alive in them:
// Lua's errors jump over destructors. They put the message on the stack inside a block and
// raise it after the block.
#include "plugins.h"
#include "pluginworld.h"
#include "secretstore.h"

#include <QBuffer>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QVersionNumber>

#include <algorithm>

#include <cstdlib>

#include "pluginhelper.h"
#include "pluginlua.h"

using namespace pluginlua;

namespace
{
constexpr qint64 kMaxFolder = 200ll << 20; // a plugin's whole folder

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
        {"net.local", QT_TRANSLATE_NOOP("Plugins", "Talk to other programs on this computer "
                                                   "(http://localhost)")},
        {"ai", QT_TRANSLATE_NOOP("Plugins", "Be an AI in the AI panel. It gets what you write there, and "
                                            "the project's files and screens the AI asks for")},
        {"helpers",
         QT_TRANSLATE_NOOP("Plugins", "Start its own programs on this computer. They are not held "
                                      "back: they can do anything you can")},
    };
    const char *t = texts.value(p);
    return t ? Plugins::tr(t) : QString();
}

QStringList pluginApiNames()
{
    return {"studio.ai_provider",
            "studio.api",
            "studio.ask",
            "studio.choose_file",
            "studio.command",
            "studio.device.command",
            "studio.device.key",
            "studio.device.running",
            "studio.device.screen",
            "studio.device.tap",
            "studio.editor.file",
            "studio.editor.insert",
            "studio.editor.selection",
            "studio.helper",
            "studio.http",
            "studio.json.decode",
            "studio.json.encode",
            "studio.later",
            "studio.log",
            "studio.notify",
            "studio.on",
            "studio.panel",
            "studio.plugin.id",
            "studio.plugin.name",
            "studio.plugin.version",
            "studio.problems.set",
            "studio.project.files",
            "studio.project.info",
            "studio.project.open",
            "studio.project.read",
            "studio.project.write",
            "studio.secret.get",
            "studio.secret.set",
            "studio.set_setting",
            "studio.setting",
            "test.ai",
            "test.ai_said",
            "test.answer",
            "test.choose_file",
            "test.command",
            "test.device",
            "test.editor",
            "test.equal",
            "test.event",
            "test.file",
            "test.ok",
            "test.output",
            "test.problems",
            "test.project",
            "test.question",
            "test.requests",
            "test.secret",
            "test.shown",
            "test.start",
            "test.use",
            "test.wait",
            "test.web"};
}

bool PluginInfo::validId(const QString &id)
{
    static const QRegularExpression re("^[a-z][a-z0-9_-]{0,39}$");
    return re.match(id).hasMatch();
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
    p.id = o["id"].toString();
    p.name = o["name"].toString(p.id);
    p.version = o["version"].toString("0");
    p.author = o["author"].toString();
    p.description = o["description"].toString();
    p.licence = o["licence"].toString();
    p.api = o["studio_api"].toInt();
    p.helpers = o["helpers"].toObject();
    for (const QJsonValue &v : o["permissions"].toArray()) {
        if (!p.permissions.contains(v.toString())) {
            p.permissions << v.toString();
        }
    }
    p.permissions.sort();
    if (!validId(p.id)) {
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

// ---- The device commands -------------------------------------------------------------------

// Only commands that touch nothing but the simulated device. Others take a path on this
// computer (screenshot, copydir, camera, web, dav, speed) or write the device's files.
bool pluginMayCommand(const QString &text)
{
    static const QSet<QString> fine{
        "app",     "audio",   "backlight", "bt",     "cell",  "down",    "env",    "exp",
        "fprint",  "gps",     "ir",        "irda",   "kbd",   "key",     "light",  "mail",
        "maker",   "mesh",    "move",      "nfc",    "part",  "phone", "power",   "reboot", "serial",
        "setting", "settime", "sleep",     "stroke", "tap",   "thermal", "type",   "tz",
        "up",      "usb",     "weather",   "wheel",  "wifi"};
    for (const QChar c : text) {
        if (c < ' ') {
            return false; // one line, one command
        }
    }
    return fine.contains(text.section(' ', 0, 0));
}

const QStringList &pluginKeys()
{
    static const QStringList keys{"power", "app1",  "app2", "app3", "app4", "up",  "down",
                                  "left",  "right", "home", "menu", "calc", "find"};
    return keys;
}

// ---- A running plugin ------------------------------------------------------------------------

PluginHost::PluginHost(const PluginInfo &info, const QString &dataDir, QObject *parent,
                       PluginWorld *world)
    : QObject(parent), info_(info), dataDir_(dataDir), world_(world)
{
    if (info.permissions.contains("ai")) {
        memLimit_ *= 4; // whole conversations, with pictures
    }
    QFile f(settingsFile());
    if (f.open(QIODevice::ReadOnly)) {
        settings_ = QJsonDocument::fromJson(f.readAll()).object();
    }
}

PluginHost::~PluginHost()
{
    if (world_) {
        world_->gone(this);
    }
    for (const Helper &h : std::as_const(helpers_)) {
        delete h.program;
    }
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
    static const luaL_Reg project[] = {{"info", lInfo},   {"files", lFiles}, {"read", lRead},
                                       {"write", lWrite}, {"open", lOpen},   {nullptr, nullptr}};
    static const luaL_Reg editor[] = {
        {"file", lEdFile}, {"selection", lEdSelection}, {"insert", lEdInsert}, {nullptr, nullptr}};
    static const luaL_Reg problems[] = {{"set", lProblems}, {nullptr, nullptr}};
    static const luaL_Reg device[] = {{"running", lRunning}, {"command", lDevCommand},
                                      {"tap", lTap},         {"key", lKey},
                                      {"screen", lScreen},   {nullptr, nullptr}};
    static const luaL_Reg json[] = {
        {"decode", lJsonDecode}, {"encode", lJsonEncode}, {nullptr, nullptr}};
    const struct {
        const char *name;
        const luaL_Reg *calls;
    } groups[] = {{"project", project},
                  {"editor", editor},
                  {"problems", problems},
                  {"device", device},
                  {"json", json}};
    for (const auto &g : groups) {
        lua_newtable(L_);
        luaL_setfuncs(L_, g.calls, 0);
        lua_setfield(L_, -2, g.name);
    }
    lua_pushcfunction(L_, lOn);
    lua_setfield(L_, -2, "on");
    lua_pushcfunction(L_, lPanel);
    lua_setfield(L_, -2, "panel");
    static const luaL_Reg later[] = {{"ask", lAsk},
                                     {"choose_file", lChooseFile},
                                     {"http", lHttp},
                                     {"helper", lHelper},
                                     {nullptr, nullptr}};
    luaL_setfuncs(L_, later, 0);
    openAiLibs();
    lua_setglobal(L_, "studio");
    // What studio.panel() and studio.helper() return: their methods.
    static const luaL_Reg panel[] = {
        {"show", lPanelShow}, {"get", lPanelGet}, {"set", lPanelSet}, {"open", lPanelOpen},
        {nullptr, nullptr}};
    static const luaL_Reg request[] = {{"stop", lHttpStop}, {nullptr, nullptr}};
    static const luaL_Reg helper[] = {
        {"call", lHelperCall}, {"on", lHelperOn}, {"stop", lHelperStop}, {nullptr, nullptr}};
    const struct {
        const char *name;
        const luaL_Reg *calls;
    } objects[] = {{"studio.panel", panel}, {"studio.helper", helper}, {"studio.request", request}};
    for (const auto &o : objects) {
        luaL_newmetatable(L_, o.name);
        lua_newtable(L_);
        luaL_setfuncs(L_, o.calls, 0);
        lua_setfield(L_, -2, "__index");
        lua_pushstring(L_, o.name);
        lua_setfield(L_, -2, "__metatable"); // not to be changed
        lua_pop(L_, 1);
    }
}

bool PluginHost::call(int args, int results)
{
    const bool outer = depth_++ == 0;
    if (outer) {
        clock_.start();
        lua_sethook(L_, hook, LUA_MASKCOUNT, 5000);
    }
    const bool ok = lua_pcall(L_, args, results, 0) == LUA_OK;
    if (!ok) {
        const QString what = str(L_, -1);
        lua_pop(L_, 1);
        lastError_ = what.isEmpty() ? tr("an error without a message") : what;
        emit log(3, lastError_);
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
    if (!ok) { // its answers won't come: the AI panel mustn't wait for them
        for (int request : aiOpen_.keys()) {
            aiEnd(request, {{"type", "failed"}, {"message", lastError_}});
        }
    }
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

// ---- Studio, for plugins (pluginworld.h) ------------------------------------------------------

void PluginHost::need(lua_State *L, const char *permission)
{
    bool has = false, world = false;
    {
        const PluginHost *h = self(L);
        has = !permission || h->info_.permissions.contains(QLatin1String(permission));
        world = h->world_;
    }
    if (!has) {
        luaL_error(L, "this needs the permission \"%s\" in plugin.json", permission);
    }
    if (!world) {
        luaL_error(L, "there is no Studio here");
    }
}

// studio.project.info(): {id, name, language}, or nil without a project.
int PluginHost::lInfo(lua_State *L)
{
    need(L, nullptr);
    const PluginProject p = self(L)->world_->project();
    if (p.id.isEmpty()) {
        lua_pushnil(L);
        return 1;
    }
    lua_newtable(L);
    push(L, p.id);
    lua_setfield(L, -2, "id");
    push(L, p.name);
    lua_setfield(L, -2, "name");
    push(L, p.language);
    lua_setfield(L, -2, "language");
    return 1;
}

int PluginHost::lFiles(lua_State *L)
{
    need(L, "project.read");
    const QStringList files = self(L)->world_->files();
    lua_newtable(L);
    int i = 0;
    for (const QString &f : files) {
        push(L, f);
        lua_rawseti(L, -2, ++i);
    }
    return 1;
}

// read(path): the text, or nil and why not.
int PluginHost::lRead(lua_State *L)
{
    need(L, "project.read");
    luaL_checkstring(L, 1);
    QString text, err;
    if (self(L)->world_->read(str(L, 1), &text, &err)) {
        push(L, text);
        return 1;
    }
    lua_pushnil(L);
    push(L, err);
    return 2;
}

// write(path, text): true, or nil and why not.
int PluginHost::lWrite(lua_State *L)
{
    need(L, "project.write");
    luaL_checkstring(L, 1);
    luaL_checkstring(L, 2);
    PluginHost *h = self(L);
    const QString rel = str(L, 1);
    QString err;
    if (h->world_->write(rel, str(L, 2), &err)) {
        emit h->log(1, tr("changed %1").arg(rel));
        lua_pushboolean(L, 1);
        return 1;
    }
    lua_pushnil(L);
    push(L, err);
    return 2;
}

int PluginHost::lOpen(lua_State *L)
{
    need(L, "project.read");
    luaL_checkstring(L, 1);
    const lua_Integer line = luaL_optinteger(L, 2, 0);
    lua_pushboolean(
        L, self(L)->world_->open(str(L, 1), int(qBound(qint64(0), qint64(line), qint64(1000000)))));
    return 1;
}

int PluginHost::lEdFile(lua_State *L)
{
    need(L, "project.read");
    const QString f = self(L)->world_->editorFile();
    if (f.isEmpty()) {
        lua_pushnil(L);
    } else {
        push(L, f);
    }
    return 1;
}

int PluginHost::lEdSelection(lua_State *L)
{
    need(L, "project.read");
    push(L, self(L)->world_->selection());
    return 1;
}

int PluginHost::lEdInsert(lua_State *L)
{
    need(L, "project.write");
    luaL_checkstring(L, 1);
    lua_pushboolean(L, self(L)->world_->insert(str(L, 1)));
    return 1;
}

// problems.set(source, {{file=, line=, level="error"|"warning", message=}, ...}): all of
// this source's entries, in place of the ones before.
int PluginHost::lProblems(lua_State *L)
{
    need(L, "problems");
    luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    luaL_checkstack(L, 4, nullptr);
    const char *bad = nullptr;
    {
        QVector<PluginProblem> list;
        const lua_Unsigned n = qMin<lua_Unsigned>(lua_rawlen(L, 2), 1000);
        for (lua_Unsigned i = 1; i <= n && !bad; i++) {
            lua_rawgeti(L, 2, lua_Integer(i));
            const int t = lua_gettop(L);
            if (!lua_istable(L, t)) {
                bad = "studio.problems.set: each entry must be a table";
                break;
            }
            PluginProblem p{field(L, t, "file"), field(L, t, "message"), 0,
                            field(L, t, "level") == "error"};
            lua_pushliteral(L, "line");
            lua_rawget(L, t);
            p.line = int(qBound(0.0, double(lua_tonumber(L, -1)), 1e7));
            lua_settop(L, t - 1);
            if (p.message.isEmpty()) {
                bad = "studio.problems.set: each entry needs a message";
            }
            list << p;
        }
        if (!bad) {
            PluginHost *h = self(L);
            h->world_->problems(h, str(L, 1), list);
        }
    }
    return bad ? luaL_error(L, "%s", bad) : 0;
}

// on(event, function)
int PluginHost::lOn(lua_State *L)
{
    static const struct {
        const char *name, *permission;
    } events[] = {{"project", nullptr},    {"opened", "project.read"}, {"saved", "project.read"},
                  {"before_run", "build"}, {"after_build", "build"},   {"before_install", "build"},
                  {"started", nullptr},    {"stopped", nullptr}};
    const char *name = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    for (const auto &e : events) {
        if (!strcmp(e.name, name)) {
            need(L, e.permission);
            lua_settop(L, 2);
            const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
            self(L)->events_[QLatin1String(e.name)] << ref;
            return 0;
        }
    }
    return luaL_error(L, "studio.on: there is no event \"%s\"", name);
}

// A handler that returns false (and a reason) stops what is about to happen; one that
// fails doesn't.
bool PluginHost::event(const QString &name, const QString &text, QString *why)
{
    if (depth_ > 0 || !L_) {
        return true; // news of what it is doing itself
    }
    const QVector<int> refs = events_.value(name);
    for (int ref : refs) {
        lua_rawgeti(L_, LUA_REGISTRYINDEX, ref);
        push(L_, text);
        const bool ok = call(1, 2);
        bool stop = false;
        if (ok) {
            stop = lua_isboolean(L_, -2) && !lua_toboolean(L_, -2);
            if (stop && why) {
                *why = lua_type(L_, -1) == LUA_TSTRING ? str(L_, -1) : tr("no reason given");
            }
            lua_pop(L_, 2);
        }
        ran(ok);
        if (stop) {
            return false;
        }
        if (fails_ >= kMaxFails) {
            break;
        }
    }
    return true;
}

int PluginHost::lRunning(lua_State *L)
{
    need(L, "device");
    lua_pushboolean(L, self(L)->world_->deviceRuns());
    return 1;
}

int PluginHost::lDevCommand(lua_State *L)
{
    need(L, "device");
    luaL_checkstring(L, 1);
    if (!self(L)->world_->command(str(L, 1))) {
        return luaL_error(
            L, "studio.device.command: plugins can't give this command (docs/plugins.md)");
    }
    return 0;
}

int PluginHost::lTap(lua_State *L)
{
    need(L, "device");
    const lua_Integer x = luaL_checkinteger(L, 1), y = luaL_checkinteger(L, 2);
    self(L)->world_->tap(int(qBound(qint64(0), qint64(x), qint64(4096))),
                         int(qBound(qint64(0), qint64(y), qint64(4096))));
    return 0;
}

int PluginHost::lKey(lua_State *L)
{
    need(L, "device");
    luaL_checkstring(L, 1);
    if (!self(L)->world_->key(str(L, 1))) {
        return luaL_error(L, "studio.device.key: there is no button \"%s\"", lua_tostring(L, 1));
    }
    return 0;
}

// panel{id=, title=, dock="bottom"|"left"|"right"}: a panel, empty until panel:show().
int PluginHost::lPanel(lua_State *L)
{
    need(L, nullptr);
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 1);
    bool ok = false;
    {
        PluginHost *h = self(L);
        const QString id = field(L, 1, "id"), title = field(L, 1, "title");
        ok = !id.isEmpty() && !title.isEmpty() &&
             (h->panelRefs_.contains(id) || h->panelRefs_.size() < 8);
        if (ok) {
            h->panelRefs_[id];
            h->world_->panel(h, id, title, field(L, 1, "dock"));
            lua_newtable(L);
            push(L, id);
            lua_rawseti(L, -2, 1);
        }
    }
    if (!ok) {
        return luaL_error(L, "studio.panel: 'id' and 'title' are needed, and at most 8 panels");
    }
    luaL_setmetatable(L, "studio.panel");
    return 1;
}

// The id of the panel a method was called on ("p:show", not "p.show"), left on the stack.
static void panelId(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    if (lua_rawgeti(L, 1, 1) != LUA_TSTRING) {
        luaL_error(L, "call it as panel:show(...), with a colon");
    }
}

// A tree's items, at the top of the stack: texts, or {text =, open =, items = {...}}.
static bool readTree(lua_State *L, int level, PluginItem *it)
{
    if (level > 20 || !lua_checkstack(L, 6)) {
        return false;
    }
    const int list = lua_gettop(L);
    const lua_Unsigned n = lua_rawlen(L, list);
    bool ok = true;
    for (lua_Unsigned i = 1; i <= n && ok; i++) {
        if (it->items.size() >= 10000) {
            return false;
        }
        const bool node = lua_rawgeti(L, list, lua_Integer(i)) == LUA_TTABLE;
        it->levels << level;
        if (node) {
            it->items << field(L, lua_gettop(L), "text");
            lua_pushliteral(L, "open");
            lua_rawget(L, -2);
            it->opened << lua_toboolean(L, -1);
            lua_pop(L, 1);
            lua_pushliteral(L, "items");
            if (lua_rawget(L, -2) == LUA_TTABLE) {
                ok = readTree(L, level + 1, it);
            }
        } else {
            it->items << str(L, -1);
            it->opened << false;
        }
        lua_settop(L, list);
    }
    return ok;
}

// A picture from the table at `at`: its `file` (the plugin's own), `project_file` or `data`.
bool PluginHost::readPicture(lua_State *L, int at, QImage *out, QString *why) const
{
    const QString own = field(L, at, "file"), theirs = field(L, at, "project_file");
    QByteArray bytes;
    if (!own.isEmpty()) {
        const QString root = QFileInfo(info_.dir).canonicalFilePath();
        const QString path = QFileInfo(root + '/' + own).canonicalFilePath();
        QFile f(path);
        if (!path.startsWith(root + '/') || f.size() > (8 << 20) || !f.open(QIODevice::ReadOnly)) {
            *why = tr("there is no picture %1 in the plugin's folder").arg(own);
            return false;
        }
        bytes = f.readAll();
    } else if (!theirs.isEmpty()) {
        if (!info_.permissions.contains("project.read")) {
            *why = tr("'project_file' needs the permission \"project.read\" in plugin.json");
            return false;
        }
        if (!world_->readBytes(theirs, &bytes, why)) {
            return false;
        }
    } else {
        lua_pushliteral(L, "data");
        size_t n = 0;
        if (lua_rawget(L, at) == LUA_TSTRING) {
            const char *s = lua_tolstring(L, -1, &n);
            bytes = QByteArray(s, qsizetype(qMin<size_t>(n, 8 << 20)));
        }
        lua_pop(L, 1);
        if (bytes.isEmpty()) {
            *out = QImage(); // an empty place, for later
            return true;
        }
    }
    QBuffer b(&bytes);
    QImageReader r(&b);
    const QSize size = r.size();
    if (size.width() > 4096 || size.height() > 4096 || !r.read(out)) {
        *why = tr("this is not a picture Studio can show (PNG, JPEG, BMP..., 4096 pixels at most)");
        return false;
    }
    return true;
}

// p:show(rows): rows of widgets, in place of what it showed:
//   {{{kind = "label", text = "Words"}, {kind = "button", text = "Count", on = function() end}}}
int PluginHost::lPanelShow(lua_State *L)
{
    need(L, nullptr);
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    luaL_checkstack(L, 10, nullptr);
    panelId(L); // at 3
    const char *bad = nullptr; // "": the reason is on the stack
    {
        static const QStringList kinds{"label", "button", "field",  "password", "text",
                                       "check", "list",   "choice", "tree",     "picture"};
        QString why;
        PluginHost *h = self(L);
        PluginRows rows;
        QVector<int> refs;
        int count = 0;
        const lua_Unsigned n = lua_rawlen(L, 2);
        for (lua_Unsigned r = 1; r <= n && !bad; r++) {
            lua_rawgeti(L, 2, lua_Integer(r)); // 4: a row
            QVector<PluginItem> row;
            const lua_Unsigned m = lua_istable(L, 4) ? lua_rawlen(L, 4) : 0;
            if (m == 0) {
                bad = "panel:show: each row must be a list of widgets";
            }
            for (lua_Unsigned k = 1; k <= m && !bad; k++) {
                lua_rawgeti(L, 4, lua_Integer(k)); // 5: a widget
                if (!lua_istable(L, 5) || ++count > 200) {
                    bad = count > 200 ? "panel:show: at most 200 widgets"
                                      : "panel:show: each widget must be a table";
                    break;
                }
                PluginItem it;
                it.kind = field(L, 5, "kind");
                it.id = field(L, 5, "id");
                it.text = field(L, 5, "text");
                if (!kinds.contains(it.kind)) {
                    bad = "panel:show: 'kind' is label, button, field, password, text, check, "
                          "list, choice, tree or picture";
                    break;
                }
                if (it.kind == "picture") {
                    if (!h->readPicture(L, 5, &it.picture, &why)) {
                        bad = "";
                        break;
                    }
                    lua_pushliteral(L, "scale");
                    if (lua_rawget(L, 5) == LUA_TNUMBER) {
                        it.scale = int(qBound(1.0, double(lua_tonumber(L, -1)), 16.0));
                    }
                    lua_pop(L, 1);
                }
                lua_pushliteral(L, "checked");
                lua_rawget(L, 5);
                it.chosen = lua_toboolean(L, -1);
                lua_pop(L, 1);
                lua_pushliteral(L, "chosen");
                if (lua_rawget(L, 5) == LUA_TNUMBER) {
                    it.chosen = int(qBound(0.0, double(lua_tonumber(L, -1)), 1e6));
                }
                lua_pop(L, 1);
                lua_pushliteral(L, "items");
                if (lua_rawget(L, 5) == LUA_TTABLE && it.kind == "tree") {
                    if (!readTree(L, 0, &it)) {
                        bad = "panel:show: a tree has at most 10,000 items, 20 deep";
                        break;
                    }
                } else if (lua_istable(L, 6)) {
                    const lua_Unsigned c = qMin<lua_Unsigned>(lua_rawlen(L, 6), 10000);
                    for (lua_Unsigned i = 1; i <= c; i++) {
                        lua_rawgeti(L, 6, lua_Integer(i));
                        it.items << str(L, 7);
                        lua_pop(L, 1);
                    }
                }
                lua_pop(L, 1);
                lua_pushliteral(L, "on");
                if (lua_rawget(L, 5) == LUA_TFUNCTION) {
                    it.on = luaL_ref(L, LUA_REGISTRYINDEX);
                    refs << it.on;
                } else {
                    lua_pop(L, 1);
                }
                row << it;
                lua_settop(L, 4);
            }
            rows << row;
            lua_settop(L, 3);
        }
        const QString id = str(L, 3);
        if (bad) {
            for (int f : std::as_const(refs)) {
                luaL_unref(L, LUA_REGISTRYINDEX, f);
            }
        } else {
            h->world_->showRows(h, id, rows);
            const QVector<int> old = h->panelRefs_.value(id); // no widget has them any more
            for (int f : old) {
                luaL_unref(L, LUA_REGISTRYINDEX, f);
            }
            h->panelRefs_[id] = refs;
        }
        if (bad && !*bad) {
            push(L, "panel:show: " + why);
        }
    }
    return !bad ? 0 : *bad ? luaL_error(L, "%s", bad) : lua_error(L);
}

static int pushValue(lua_State *L, const PluginValue &v)
{
    if (v.isPoint) {
        lua_pushinteger(L, v.x);
        lua_pushinteger(L, v.y);
        return 2;
    }
    if (!v.known) {
        lua_pushnil(L);
        return 1;
    }
    if (v.isCheck) {
        lua_pushboolean(L, v.number);
        return 1;
    }
    if (v.isChoice) {
        lua_pushinteger(L, v.number);
        push(L, v.text);
        return 2;
    }
    push(L, v.text);
    return 1;
}

// p:get(id): a text; true or false; or the chosen row (from 1, 0 none) and its text.
int PluginHost::lPanelGet(lua_State *L)
{
    need(L, nullptr);
    luaL_checkstring(L, 2);
    lua_settop(L, 2);
    panelId(L);
    PluginHost *h = self(L);
    return pushValue(L, h->world_->value(h, str(L, 3), str(L, 2)));
}

// p:set(id, value): a text; true or false; a row to choose; or {file =}, {project_file =},
// {data =} for a picture.
int PluginHost::lPanelSet(lua_State *L)
{
    need(L, nullptr);
    luaL_checkstring(L, 2);
    luaL_checkany(L, 3);
    lua_settop(L, 3);
    panelId(L);
    bool ok = false, failed = false;
    {
        PluginHost *h = self(L);
        PluginValue v;
        QString why;
        if (lua_istable(L, 3) && !h->readPicture(L, 3, &v.picture, &why)) {
            push(L, "panel:set: " + why);
            failed = true;
        }
        v.number = lua_isboolean(L, 3) ? lua_toboolean(L, 3)
                                       : int(qBound(0.0, double(lua_tonumber(L, 3)), 1e6));
        lua_pushvalue(L, 3); // (lua_tolstring would turn the number itself into a text)
        v.text = str(L, -1);
        lua_pop(L, 1);
        ok = failed || h->world_->setValue(h, str(L, 4), str(L, 2), v);
    }
    if (failed) {
        return lua_error(L);
    }
    return ok ? 0 : luaL_error(L, "panel:set: there is no widget \"%s\"", lua_tostring(L, 2));
}

// p:open(): shows the panel, in front.
int PluginHost::lPanelOpen(lua_State *L)
{
    need(L, nullptr);
    lua_settop(L, 1);
    panelId(L);
    PluginHost *h = self(L);
    h->world_->openPanel(h, str(L, 2));
    return 0;
}

void PluginHost::panelUsed(int function, const PluginValue &v)
{
    if (depth_ > 0 || function < 0) {
        return; // the plugin changed it itself
    }
    lua_rawgeti(L_, LUA_REGISTRYINDEX, function);
    const int n = pushValue(L_, v);
    ran(call(n));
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
        tried_ = o["tried"].toObject();
        from_ = o["from"].toObject();
    }
    soon_.setSingleShot(true);
    soon_.setInterval(500); // a folder being copied in changes many times
    connect(&soon_, &QTimer::timeout, this, &Plugins::refresh);
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, [this]() { soon_.start(); });
    connect(&watcher_, &QFileSystemWatcher::fileChanged, this, [this]() { soon_.start(); });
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
            QJsonDocument(QJsonObject{{"on", QJsonArray::fromStringList(on_)}, {"agreed", agreed_}, {"tried", tried_}, {"from", from_}})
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
    const QJsonArray have = p.trial ? tried_[p.dir].toArray() : agreed_[p.id].toArray();
    for (const QString &perm : p.permissions) {
        if (!have.contains(perm)) {
            left << perm;
        }
    }
    return left;
}

bool Plugins::isOn(const QString &id) const
{
    const PluginInfo *p = find(id);
    return on_.contains(id) || (p && p->trial);
}

bool Plugins::isNew(const QString &id) const
{
    return !agreed_.contains(id);
}

bool Plugins::event(const QString &name, const QString &text, QString *why)
{
    const QStringList ids = hosts_.keys();
    for (const QString &id : ids) {
        QString w;
        PluginHost *h = hosts_.value(id); // one may have been turned off by the one before
        if (h && !h->event(name, text, &w)) {
            if (why) {
                *why = h->info().name + ": " + w;
            }
            return false;
        }
    }
    return true;
}

QVector<Plugins::Offer> Plugins::offers(const QString &kind) const
{
    QVector<Offer> out;
    for (const PluginInfo &p : list_) {
        if (!hosts_.contains(p.id) || !p.error.isEmpty()) {
            continue;
        }
        const QDir d(p.dir + "/" + kind);
        const bool folders = kind == "templates/projects";
        const QFileInfoList all = d.entryInfoList((folders ? QDir::Dirs : QDir::Files) |
                                                      QDir::NoDotAndDotDot | QDir::NoSymLinks,
                                                  QDir::Name);
        for (const QFileInfo &f : all) {
            if (folders ? QFile::exists(f.filePath() + "/manifest.json")
                        : kind != "controls" || f.suffix() == "form") {
                out << Offer{p.name,
                             kind == "templates/files" ? f.fileName() : f.completeBaseName(),
                             f.filePath()};
            }
        }
    }
    return out;
}

// The files whose change matters to a plugin being made: not its tests, nor what its helpers
// leave behind.
static QFileInfoList trialFiles(const QString &dir)
{
    static const QRegularExpression skip(R"((^|/)(\..*|__pycache__|node_modules|target|build)/|^tests/)");
    QFileInfoList out;
    QDirIterator it(dir, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext() && out.size() < 400) {
        const QString f = it.next();
        if (!skip.match(QDir(dir).relativeFilePath(f)).hasMatch()) {
            out << it.fileInfo();
        }
    }
    std::sort(out.begin(), out.end(), [](const QFileInfo &a, const QFileInfo &b) { return a.filePath() < b.filePath(); });
    return out;
}

QString Plugins::version(const PluginInfo &p) const
{
    QString v = p.dir + '\n' + p.version;
    if (p.trial) {
        for (const QFileInfo &f : trialFiles(p.dir)) {
            v += QString("\n%1 %2 %3").arg(f.filePath()).arg(f.size()).arg(f.lastModified().toMSecsSinceEpoch());
        }
    }
    return v;
}

void Plugins::refresh()
{
    list_.clear();
    QStringList dirs{folder()};
    PluginInfo trial;
    if (!trialDir_.isEmpty() && QFileInfo(trialDir_).isDir()) {
        trial = PluginInfo::read(trialDir_);
        trial.trial = true;
        for (const QFileInfo &f : trialFiles(trialDir_)) {
            for (const QString &w : {f.path(), f.filePath()}) {
                if (!dirs.contains(w)) {
                    dirs << w;
                }
            }
        }
        list_ << trial;
    } else {
        trialDir_.clear();
    }
    for (const QFileInfo &d :
         QDir(folder()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (d.fileName().startsWith('.')) {
            continue;
        }
        if (trial.trial && d.canonicalFilePath() == QFileInfo(trialDir_).canonicalFilePath()) {
            continue; // it is made in the plugins folder itself
        }
        dirs << d.filePath();
        PluginInfo p = PluginInfo::read(d.filePath());
        if (trial.trial && !p.id.isEmpty() && p.id == trial.id) {
            p.error = tr("The one you are making runs in its place, until you stop it.");
        }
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
    const QStringList gone = watcher_.directories() + watcher_.files();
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
        if (!p || !isOn(id) || !toApprove(*p).isEmpty() || ran_[id] != version(*p)) {
            stop(id);
        }
    }
    const auto all = list_;
    for (const PluginInfo &p : all) {
        if (p.error.isEmpty() && isOn(p.id) && !hosts_.contains(p.id) && toApprove(p).isEmpty() &&
            !(p.trial && ran_.value(p.id) == version(p))) { // failed, and not changed since
            run(p);
        }
    }
    emit changed();
}

void Plugins::run(const PluginInfo &p)
{
    // the plugin being made keeps its own settings
    auto *h = new PluginHost(p, root_ + (p.trial ? "/plugin-data/.trial/" : "/plugin-data/") + p.id, this, world_);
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
    ran_[id] = version(p);
    if (p.trial) {
        emit trying();
    }
    const bool started = h->start();
    if (started) {
        hosts_.insert(id, h);
    } else {
        h->deleteLater(); // it stays on, and is tried again when it changes or is reloaded
    }
    if (p.trial) {
        emit tried(started);
    }
}

void Plugins::stop(const QString &id)
{
    if (PluginHost *h = hosts_.take(id)) {
        h->disconnect(this);
        if (world_) {
            world_->gone(h); // at once
        }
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
    if (p->trial) {
        tryOut(p->dir, p->permissions);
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
    if (const PluginInfo *p = find(id); p && p->trial) {
        endTrial();
        return;
    }
    on_.removeAll(id);
    if (!agreed_.contains(id)) {
        agreed_[id] = QJsonArray(); // asked about, and refused
    }
    save();
    stop(id);
    emit changed();
}

void Plugins::tryOut(const QString &dir, const QStringList &agreed)
{
    endTrial();
    const PluginInfo p = PluginInfo::read(dir);
    trialDir_ = p.dir;
    tried_[p.dir] = QJsonArray::fromStringList(agreed);
    save();
    stop(p.id); // an installed one with the same id, or its last try
    refresh();
}

void Plugins::endTrial()
{
    if (trialDir_.isEmpty()) {
        return;
    }
    for (const PluginInfo &p : std::as_const(list_)) {
        if (p.trial) {
            stop(QString(p.id));
            break;
        }
    }
    trialDir_.clear();
    refresh();
}

QStringList Plugins::triedWith(const QString &dir) const
{
    QStringList out;
    for (const QJsonValue &v : tried_[QDir::cleanPath(dir)].toArray()) {
        out << v.toString();
    }
    return out;
}

void Plugins::reload(const QString &id)
{
    stop(id);
    refresh();
}

QString Plugins::install(const QString &dir, QString *id, const QString &from)
{
    const PluginInfo p = PluginInfo::read(dir);
    if (!p.error.isEmpty()) {
        return p.error;
    }
    if (id) {
        *id = p.id;
    }
    const QString to = folder() + '/' + p.id;
    const QString source = QFileInfo(dir).canonicalFilePath();
    if (source.startsWith(QFileInfo(folder()).canonicalFilePath() + '/')) {
        refresh();
        return QString(); // it is there already
    }
    // A whole copy first, then the old one out of the way.
    const QString part = folder() + "/.new-" + p.id, old = folder() + "/.old-" + p.id;
    QDir(part).removeRecursively();
    QDir(old).removeRecursively();
    QDir().mkpath(part);
    QString err = copyFolder(source, part);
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
        if (from.isEmpty()) {
            from_.remove(p.id);
        } else {
            from_[p.id] = from;
        }
        save();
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
    if (p->trial) {
        endTrial(); // its folder is the author's project
        return QString();
    }
    const QString dir = p->dir;
    stop(id);
    if (!QFile::moveToTrash(dir)) {
        refresh();
        return tr("%1 can't be moved to the trash.").arg(QDir::toNativeSeparators(dir));
    }
    on_.removeAll(id);
    agreed_.remove(id);
    from_.remove(id);
    // its keys go with it: another plugin could come with the same id
    const QString mark = root_ + "/plugin-data/" + id + "/.has-secrets";
    if (QFile::exists(mark)) {
        SecretStore::clear(id);
        QFile::remove(mark);
    }
    save();
    refresh();
    return QString();
}
