// pluginai.cpp — plugins that bring an AI to the AI panel (studio.ai_provider), and their
// keys (studio.secret): docs/ai.md has the messages. Studio knows no AI itself.
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTimer>

#include "pluginlua.h"
#include "plugins.h"
#include "pluginworld.h"

using namespace pluginlua;

// ---- Keys and passwords -----------------------------------------------------------------------

// Whose they are. A plugin being made has its own for its folder: someone else's project with
// the same id must not read them.
QString PluginHost::secretOwner() const
{
    return info_.trial ? "trial:" + info_.dir : info_.id;
}

// The name, or an error.
static void checkName(lua_State *L)
{
    luaL_checkstring(L, 1);
    if (!PluginInfo::validId(str(L, 1))) {
        luaL_argerror(L, 1, "1 to 40 small letters, digits, - or _, starting with a letter");
    }
}

// studio.secret.get(name, function(value, why)): nil when there is none; why, if it failed.
int PluginHost::lSecretGet(lua_State *L)
{
    need(L, nullptr);
    checkName(L);
    const int ref = keep(L, 2);
    PluginHost *h = self(L);
    h->world_->secretGet(h, h->secretOwner(), str(L, 1),
                         [h, ref](const QString &value, const QString &error) {
                             h->answer(ref, [value, error](lua_State *l) {
                                 value.isEmpty() ? lua_pushnil(l) : push(l, value);
                                 error.isEmpty() ? lua_pushnil(l) : push(l, error);
                                 return 2;
                             });
                         });
    return 0;
}

// studio.secret.set(name, value, function(ok, why)): nil or "" forgets it.
int PluginHost::lSecretSet(lua_State *L)
{
    need(L, nullptr);
    checkName(L);
    luaL_optstring(L, 2, "");
    luaL_argcheck(L, lua_isnoneornil(L, 2) || lua_rawlen(L, 2) <= 4096, 2, "too long");
    const int ref = lua_isnoneornil(L, 3) ? -1 : keep(L, 3);
    PluginHost *h = self(L);
    if (!h->info_.trial) { // so that removing the plugin removes them (Plugins::remove)
        QDir().mkpath(h->dataDir_);
        QFile mark(h->dataDir_ + "/.has-secrets");
        if (!mark.open(QIODevice::WriteOnly)) {
            emit h->log(3, mark.errorString());
        }
    }
    h->world_->secretSet(h, h->secretOwner(), str(L, 1),
                         lua_isnoneornil(L, 2) ? QString() : str(L, 2), [h, ref](const QString &error) {
                             if (ref < 0) {
                                 if (!error.isEmpty()) {
                                     emit h->log(3, "studio.secret.set: " + error);
                                 }
                                 return;
                             }
                             h->answer(ref, [error](lua_State *l) {
                                 error.isEmpty() ? lua_pushboolean(l, 1) : lua_pushnil(l);
                                 error.isEmpty() ? lua_pushnil(l) : push(l, error);
                                 return 2;
                             });
                         });
    return 0;
}

// ---- Providers -------------------------------------------------------------------------------

// studio.ai_provider{id=, title=, sends_to=, send=function(request, reply), stop=function(id),
// settings=function()}: an AI for the AI panel. Returns it: p:models(list), p:status(text),
// p:sends_to(text).
int PluginHost::lAiProvider(lua_State *L)
{
    need(L, "ai");
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_settop(L, 1);
    const char *bad = nullptr;
    {
        PluginHost *h = self(L);
        AiProviderInfo p{field(L, 1, "id"), field(L, 1, "title").simplified().left(40),
                         field(L, 1, "sends_to").simplified().left(80), false};
        AiProvider f;
        const struct {
            const char *name;
            int *ref;
        } functions[] = {{"send", &f.send}, {"stop", &f.stop}, {"settings", &f.settings}};
        if (!PluginInfo::validId(p.id) || p.title.isEmpty() || p.sendsTo.isEmpty()) {
            bad = "studio.ai_provider: 'id', 'title' and 'sends_to' are needed";
        } else if (h->ai_.contains(p.id) || h->ai_.size() >= 8) {
            bad = "studio.ai_provider: each id once, and at most 8";
        } else {
            for (const auto &fn : functions) {
                lua_pushstring(L, fn.name);
                if (lua_rawget(L, 1) == LUA_TFUNCTION) {
                    *fn.ref = luaL_ref(L, LUA_REGISTRYINDEX);
                }
                lua_settop(L, 1);
            }
            if (f.send < 0) {
                bad = "studio.ai_provider: 'send' must be a function";
            } else {
                p.hasSettings = f.settings >= 0;
                f.title = p.title;
                h->ai_[p.id] = f;
                h->world_->aiProvider(h, p);
                lua_newtable(L);
                push(L, p.id);
                lua_rawseti(L, -2, 1);
            }
        }
    }
    if (bad) {
        return luaL_error(L, "%s", bad);
    }
    luaL_setmetatable(L, "studio.ai_provider");
    return 1;
}

static QString providerId(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    if (lua_rawgeti(L, 1, 1) != LUA_TSTRING) {
        luaL_error(L, "call it as provider:models(...), with a colon");
    }
    const QString id = str(L, -1);
    lua_pop(L, 1);
    return id;
}

// p:models{"small", {id = "large-2", title = "Large"}}: what the user can choose from.
int PluginHost::lAiModels(lua_State *L)
{
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    const QString id = providerId(L);
    QVector<AiModel> list;
    const lua_Unsigned n = qMin(lua_rawlen(L, 2), lua_Unsigned(500));
    for (lua_Unsigned i = 1; i <= n; i++) {
        lua_rawgeti(L, 2, lua_Integer(i));
        AiModel m;
        if (lua_type(L, 3) == LUA_TSTRING) {
            m.id = str(L, 3);
        } else if (lua_istable(L, 3)) {
            m.id = field(L, 3, "id");
            m.title = field(L, 3, "title").simplified();
        }
        if (!m.id.isEmpty()) {
            m.title = m.title.isEmpty() ? m.id : m.title;
            list << m;
        }
        lua_settop(L, 2);
    }
    self(L)->world_->aiModels(self(L), id, list);
    return 0;
}

// p:status("No key yet."): why it can't be used now; nil or "" when it can.
int PluginHost::lAiStatus(lua_State *L)
{
    luaL_optstring(L, 2, "");
    const QString id = providerId(L);
    self(L)->world_->aiStatus(self(L), id,
                              lua_isnoneornil(L, 2) ? QString() : str(L, 2).simplified().left(300));
    return 0;
}

// Puts the JSON at the pointer on the stack, as a call: a conversation may not fit in the
// plugin's memory, and an error outside of one would end Studio.
static int pushPointed(lua_State *L)
{
    pushJson(L, *static_cast<const QJsonObject *>(lua_touserdata(L, 1)));
    return 1;
}

// p:sends_to("ai.example"): when the user chose another service.
int PluginHost::lAiSendsTo(lua_State *L)
{
    luaL_checkstring(L, 2);
    luaL_argcheck(L, lua_rawlen(L, 2) > 0, 2, "it can't be empty");
    const QString id = providerId(L);
    PluginHost *h = self(L);
    const AiProvider p = h->ai_.value(id);
    h->world_->aiProvider(h, {id, p.title, str(L, 2).simplified().left(80), p.settings >= 0});
    return 0;
}

void PluginHost::aiSend(const QString &provider, int request, const QJsonObject &message)
{
    aiOpen_[request] = provider;
    if (depth_ > 0) {
        QTimer::singleShot(0, this, [=]() {
            if (aiOpen_.contains(request)) {
                aiSend(provider, request, message);
            }
        });
        return;
    }
    lua_rawgeti(L_, LUA_REGISTRYINDEX, ai_.value(provider).send);
    lua_pushcfunction(L_, pushPointed);
    lua_pushlightuserdata(L_, const_cast<QJsonObject *>(&message));
    if (lua_pcall(L_, 1, 1, 0) != LUA_OK) {
        lua_pop(L_, 2);
        aiEnd(request, {{"type", "failed"},
                        {"message", tr("The conversation is too long for the plugin's memory.")}});
        return;
    }
    lua_newtable(L_);
    lua_pushinteger(L_, request);
    lua_rawseti(L_, -2, 1);
    luaL_setmetatable(L_, "studio.ai_reply");
    ran(call(2)); // (a failure ends the request there)
}

void PluginHost::aiStop(int request)
{
    const int ref = ai_.value(aiOpen_.take(request)).stop;
    if (ref < 0) {
        return;
    }
    if (depth_ > 0) {
        QTimer::singleShot(0, this, [this, request, ref]() {
            lua_rawgeti(L_, LUA_REGISTRYINDEX, ref);
            lua_pushinteger(L_, request);
            ran(call(1));
        });
        return;
    }
    lua_rawgeti(L_, LUA_REGISTRYINDEX, ref);
    lua_pushinteger(L_, request);
    ran(call(1));
}

void PluginHost::aiSettings(const QString &provider)
{
    const int ref = ai_.value(provider).settings;
    if (ref >= 0 && depth_ == 0) {
        lua_rawgeti(L_, LUA_REGISTRYINDEX, ref);
        ran(call(0));
    }
}

void PluginHost::aiEnd(int request, const QJsonObject &event)
{
    if (aiOpen_.remove(request)) {
        world_->aiSaid(this, request, event);
    }
}

// ---- What a provider answers --------------------------------------------------------------------

static int requestId(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    if (lua_rawgeti(L, 1, 1) != LUA_TNUMBER) {
        luaL_error(L, "call it as reply:text(...), with a colon");
    }
    const int id = int(lua_tointeger(L, -1));
    lua_pop(L, 1);
    return id;
}

// Passed on at once, unless the request is over or was stopped.
void PluginHost::aiTell(lua_State *L, const QJsonObject &event)
{
    const int id = requestId(L);
    if (aiOpen_.contains(id)) {
        world_->aiSaid(this, id, event);
    }
}

// reply:text("some more")
int PluginHost::lAiText(lua_State *L)
{
    luaL_checkstring(L, 2);
    requestId(L);
    self(L)->aiTell(L, {{"type", "text"}, {"text", str(L, 2)}});
    return 0;
}

// reply:tool_call{id=, name=, arguments=}: arguments a table, or JSON text as the AI wrote it.
int PluginHost::lAiToolCall(lua_State *L)
{
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    requestId(L);
    const char *why = nullptr;
    {
        QJsonObject e{{"type", "tool_call"}, {"id", field(L, 2, "id")}, {"name", field(L, 2, "name")}};
        lua_pushliteral(L, "arguments");
        lua_rawget(L, 2);
        QJsonValue args;
        if (lua_type(L, 3) == LUA_TSTRING) {
            const QByteArray t = bytes(L, 3).trimmed();
            QJsonParseError je;
            const QJsonDocument d = QJsonDocument::fromJson(t.isEmpty() ? "{}" : t, &je);
            if (d.isObject()) {
                args = d.object();
            } else {
                args = QJsonObject();
                e["bad"] = true; // the AI is told
            }
        } else if (!lua_isnil(L, 3) && !toJson(L, 3, &args, &why)) {
            // (*why)
        }
        if (!why && (e["id"].toString().isEmpty() || e["name"].toString().isEmpty())) {
            why = "'id' and 'name' are needed";
        }
        if (!why) {
            e["arguments"] = args.toObject();
            lua_settop(L, 2);
            self(L)->aiTell(L, e);
        }
    }
    return why ? luaL_error(L, "reply:tool_call: %s", why) : 0;
}

// reply:keep(data): given back in the conversation, unseen by Studio, for services that want
// something returned as it was.
int PluginHost::lAiKeep(lua_State *L)
{
    luaL_checkany(L, 2);
    requestId(L);
    const char *why = nullptr;
    {
        QJsonValue v;
        if (toJson(L, 2, &v, &why)) {
            self(L)->aiTell(L, {{"type", "kept"}, {"data", v}});
        }
    }
    return why ? luaL_error(L, "reply:keep: %s", why) : 0;
}

// reply:usage{input=, output=, cost=, currency="USD"}: tokens, and money if it is known.
// Several add up.
int PluginHost::lAiUsage(lua_State *L)
{
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_settop(L, 2);
    requestId(L);
    QJsonObject e{{"type", "usage"}, {"currency", field(L, 2, "currency").simplified().left(8)}};
    for (const char *k : {"input", "output", "cost"}) {
        lua_pushstring(L, k);
        if (lua_rawget(L, 2) == LUA_TNUMBER) {
            const double v = double(lua_tonumber(L, 3));
            e[k] = v >= 0 && v < 1e12 ? v : 0; // (not for nan either)
        }
        lua_settop(L, 2);
    }
    self(L)->aiTell(L, e);
    return 0;
}

// reply:done("stop" | "length")
int PluginHost::lAiDone(lua_State *L)
{
    const char *reason = luaL_optstring(L, 2, "stop");
    const int id = requestId(L);
    self(L)->aiEnd(id, {{"type", "done"}, {"reason", QString::fromUtf8(reason)}});
    return 0;
}

// reply:fail("why")
int PluginHost::lAiFail(lua_State *L)
{
    luaL_checkstring(L, 2);
    const int id = requestId(L);
    self(L)->aiEnd(id, {{"type", "failed"}, {"message", str(L, 2).trimmed().left(2000)}});
    return 0;
}

void PluginHost::openAiLibs()
{
    static const luaL_Reg secret[] = {{"get", lSecretGet}, {"set", lSecretSet}, {nullptr, nullptr}};
    lua_newtable(L_);
    luaL_setfuncs(L_, secret, 0);
    lua_setfield(L_, -2, "secret");
    lua_pushcfunction(L_, lAiProvider);
    lua_setfield(L_, -2, "ai_provider");
    static const luaL_Reg provider[] = {
        {"models", lAiModels}, {"status", lAiStatus}, {"sends_to", lAiSendsTo}, {nullptr, nullptr}};
    static const luaL_Reg reply[] = {{"text", lAiText},   {"tool_call", lAiToolCall},
                                     {"keep", lAiKeep},   {"usage", lAiUsage},
                                     {"done", lAiDone},   {"fail", lAiFail},
                                     {nullptr, nullptr}};
    const struct {
        const char *name;
        const luaL_Reg *calls;
    } objects[] = {{"studio.ai_provider", provider}, {"studio.ai_reply", reply}};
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
