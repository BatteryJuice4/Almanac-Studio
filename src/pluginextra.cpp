// pluginextra.cpp — plugins' calls that answer later, through a function: questions, files,
// the web and helper programs; and JSON (plugins.h).
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>

#include "pluginhelper.h"
#include "pluginlua.h"
#include "plugins.h"
#include "pluginworld.h"

using namespace pluginlua;

// ---- JSON ----------------------------------------------------------------------------------

static bool jsonAt(lua_State *L, int i, QJsonValue *out, const char **why, int depth, int *left)
{
    if (depth > 50 || --*left < 0 || !lua_checkstack(L, 4)) {
        *why = "it is nested too deep or too big (a table inside itself?)";
        return false;
    }
    switch (lua_type(L, i)) {
    case LUA_TNIL:
        *out = QJsonValue::Null;
        return true;
    case LUA_TBOOLEAN:
        *out = bool(lua_toboolean(L, i));
        return true;
    case LUA_TNUMBER:
        *out = lua_isinteger(L, i) ? QJsonValue(qint64(lua_tointeger(L, i)))
                                   : QJsonValue(double(lua_tonumber(L, i)));
        return true;
    case LUA_TSTRING:
        *out = str(L, i);
        return true;
    case LUA_TTABLE:
        break;
    default:
        *why = "it holds something JSON can't, like a function";
        return false;
    }
    const lua_Unsigned n = lua_rawlen(L, i);
    QJsonValue v;
    if (n > 0) {
        QJsonArray a;
        for (lua_Unsigned k = 1; k <= n; k++) {
            lua_rawgeti(L, i, lua_Integer(k));
            const bool ok = jsonAt(L, lua_gettop(L), &v, why, depth + 1, left);
            lua_pop(L, 1);
            if (!ok) {
                return false;
            }
            a << v;
        }
        *out = a;
        return true;
    }
    QJsonObject o;
    lua_pushnil(L);
    while (lua_next(L, i)) {
        if (lua_type(L, -2) != LUA_TSTRING) {
            lua_pop(L, 2);
            *why = "a table's keys must be texts, or 1, 2, 3...";
            return false;
        }
        const bool ok = jsonAt(L, lua_gettop(L), &v, why, depth + 1, left);
        if (!ok) {
            lua_pop(L, 2);
            return false;
        }
        o[str(L, -2)] = v;
        lua_pop(L, 1);
    }
    *out = o;
    return true;
}

bool pluginlua::toJson(lua_State *L, int i, QJsonValue *out, const char **why)
{
    int left = 1000000;
    return jsonAt(L, lua_absindex(L, i), out, why, 0, &left);
}

void pluginlua::pushJson(lua_State *L, const QJsonValue &v)
{
    if (!lua_checkstack(L, 4)) {
        lua_pushnil(L); // (Qt reads at most 1024 levels)
        return;
    }
    if (v.isBool()) {
        lua_pushboolean(L, v.toBool());
    } else if (v.isDouble()) {
        const double d = v.toDouble();
        const qint64 n = v.toInteger();
        if (double(n) == d) {
            lua_pushinteger(L, n);
        } else {
            lua_pushnumber(L, d);
        }
    } else if (v.isString()) {
        push(L, v.toString());
    } else if (v.isArray()) {
        const QJsonArray a = v.toArray();
        lua_newtable(L);
        lua_Integer k = 0;
        for (const QJsonValue &x : a) {
            pushJson(L, x);
            lua_rawseti(L, -2, ++k);
        }
    } else if (v.isObject()) {
        const QJsonObject o = v.toObject();
        lua_newtable(L);
        for (auto it = o.begin(); it != o.end(); ++it) {
            push(L, it.key());
            pushJson(L, it.value());
            lua_rawset(L, -3);
        }
    } else {
        lua_pushnil(L);
    }
}

// studio.json.decode(text): the value, or nil and why not.
int PluginHost::lJsonDecode(lua_State *L)
{
    luaL_checkstring(L, 1);
    QJsonParseError e;
    // in an array, so that a bare value is read too
    const QJsonDocument d = QJsonDocument::fromJson("[" + bytes(L, 1) + "]", &e);
    if (e.error != QJsonParseError::NoError || d.array().size() != 1) {
        lua_pushnil(L);
        push(L,
             e.error == QJsonParseError::NoError ? tr("it isn't one JSON value") : e.errorString());
        return 2;
    }
    pushJson(L, d.array().at(0));
    return 1;
}

// studio.json.encode(value, pretty)
int PluginHost::lJsonEncode(lua_State *L)
{
    luaL_checkany(L, 1);
    const bool pretty = lua_toboolean(L, 2);
    lua_settop(L, 1);
    const char *why = nullptr;
    {
        QJsonValue v;
        if (toJson(L, 1, &v, &why)) {
            QByteArray b;
            if (v.isArray()) {
                b = QJsonDocument(v.toArray())
                        .toJson(pretty ? QJsonDocument::Indented : QJsonDocument::Compact);
            } else if (v.isObject()) {
                b = QJsonDocument(v.toObject())
                        .toJson(pretty ? QJsonDocument::Indented : QJsonDocument::Compact);
            } else {
                b = QJsonDocument(QJsonArray{v}).toJson(QJsonDocument::Compact);
                b = b.mid(1, b.size() - 2);
            }
            push(L, b);
        }
    }
    return why ? luaL_error(L, "studio.json.encode: %s", why) : 1;
}

// ---- Functions called later ----------------------------------------------------------------

// The function at `i`, kept for one answer.
int PluginHost::keep(lua_State *L, int i)
{
    luaL_checktype(L, i, LUA_TFUNCTION);
    lua_pushvalue(L, i);
    return luaL_ref(L, LUA_REGISTRYINDEX);
}

// Calls a kept function with what `push` puts on the stack (how many it returns), once.
// An answer that comes while the plugin is in a call waits for it to end.
void PluginHost::answer(int ref, const std::function<int(lua_State *)> &pushArgs)
{
    if (depth_ > 0) {
        QTimer::singleShot(0, this, [this, ref, pushArgs]() { answer(ref, pushArgs); });
        return;
    }
    lua_rawgeti(L_, LUA_REGISTRYINDEX, ref);
    luaL_unref(L_, LUA_REGISTRYINDEX, ref);
    const int n = pushArgs(L_);
    ran(call(n));
}

// ---- Questions and files -------------------------------------------------------------------

// studio.ask(text, {"Yes", "No"}, function(i, label)): a question; i is 0 if it was closed.
int PluginHost::lAsk(lua_State *L)
{
    need(L, nullptr);
    luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    const lua_Unsigned n = lua_rawlen(L, 2);
    luaL_argcheck(L, n >= 1 && n <= 5, 2, "1 to 5 buttons");
    if (self(L)->asking_) {
        return luaL_error(L, "studio.ask: one question at a time");
    }
    const int ref = keep(L, 3);
    PluginHost *h = self(L);
    QStringList labels;
    for (lua_Unsigned i = 1; i <= n; i++) {
        lua_rawgeti(L, 2, lua_Integer(i));
        labels << str(L, -1);
        lua_pop(L, 1);
    }
    h->asking_ = true;
    const QPointer<PluginHost> alive(h);
    h->world_->ask(h, str(L, 1), labels, [alive, ref, labels](int i) {
        if (alive) {
            alive->asking_ = false;
            alive->answer(ref, [i, labels](lua_State *l) {
                lua_pushinteger(l, i);
                push(l, labels.value(i - 1));
                return 2;
            });
        }
    });
    return 0;
}

// studio.choose_file(title, "Pictures (*.png *.jpg)", function(name, contents)): the user
// picks a file of theirs and the plugin gets what is in it; nil if they picked none.
int PluginHost::lChooseFile(lua_State *L)
{
    need(L, nullptr);
    luaL_checkstring(L, 1);
    luaL_checkstring(L, 2);
    if (self(L)->asking_) {
        return luaL_error(L, "studio.choose_file: one question at a time");
    }
    const int ref = keep(L, 3);
    PluginHost *h = self(L);
    h->asking_ = true;
    const QPointer<PluginHost> alive(h);
    h->world_->chooseFile(
        h, str(L, 1), str(L, 2),
        [alive, ref](const QString &name, const QByteArray &data, const QString &error) {
            if (alive) {
                alive->asking_ = false;
                alive->answer(ref, [name, data, error](lua_State *l) {
                    if (name.isEmpty() || !error.isEmpty()) {
                        lua_pushnil(l);
                        push(l, error);
                    } else {
                        push(l, name);
                        push(l, data);
                    }
                    return 2;
                });
            }
        });
    return 0;
}

// studio.device.screen(path): the screen as a PNG file in the project.
int PluginHost::lScreen(lua_State *L)
{
    need(L, "device");
    need(L, "project.write");
    luaL_checkstring(L, 1);
    QString err;
    if (self(L)->world_->saveScreen(str(L, 1), &err)) {
        lua_pushboolean(L, 1);
        return 1;
    }
    lua_pushnil(L);
    push(L, err);
    return 2;
}

// ---- The web -------------------------------------------------------------------------------

bool PluginHost::plainHttp = false;

static bool isHere(const QUrl &url) // a program on this computer
{
    const QString h = url.host().toLower();
    return h == "localhost" || h == "127.0.0.1" || h == "::1";
}

// A header that says who the user is: it must not follow a redirect to another address.
static bool isPrivateHeader(const QByteArray &name)
{
    const QByteArray n = name.toLower();
    return n.contains("auth") || n.contains("key") || n.contains("token") || n.contains("cookie") ||
           n.contains("secret");
}

// studio.http(url, {method=, headers={}, body=, timeout=, stream=}, function(status, body)):
// https, or http to this computer. status is nil and body says why when there was no answer.
// stream(part) gets a good answer (2xx) as it comes; body is then empty. Returns the
// request, for r:stop(): nothing more is called.
int PluginHost::lHttp(lua_State *L)
{
    need(L, nullptr);
    luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    luaL_checktype(L, 3, LUA_TFUNCTION);
    lua_settop(L, 3);
    const char *bad = nullptr;
    int id = 0;
    {
        PluginHost *h = self(L);
        const QUrl url(str(L, 1), QUrl::StrictMode);
        const bool here = isHere(url) && !plainHttp;
        lua_pushliteral(L, "timeout");
        lua_rawget(L, 2);
        const double timeout = lua_isnil(L, 4) ? 30 : double(lua_tonumber(L, 4));
        lua_settop(L, 3);
        if (!url.isValid() || url.host().isEmpty() ||
            (url.scheme() != "https" && !((here || plainHttp) && url.scheme() == "http"))) {
            bad = "studio.http: the address must start with https://";
        } else if (here && !h->info_.permissions.contains("net.local")) {
            bad = "studio.http: the address must start with https://; one on this computer needs the "
                  "permission \"net.local\" in plugin.json";
        } else if (!here && !h->info_.permissions.contains("net")) {
            bad = "this needs the permission \"net\" in plugin.json";
        } else if (h->web_.size() >= 8) {
            bad = "studio.http: at most 8 requests at once";
        } else if (!(timeout >= 1 && timeout <= 600)) {
            bad = "studio.http: timeout is 1 to 600 seconds";
        } else {
            PluginRequest ask;
            ask.url = str(L, 1);
            QNetworkRequest r(url);
            r.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
            r.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
            r.setTransferTimeout(int(timeout * 1000)); // without a byte
            r.setHeader(QNetworkRequest::UserAgentHeader, "Almanac-Studio-Plugin");
            bool stay = here;
            lua_pushliteral(L, "headers");
            if (lua_rawget(L, 2) == LUA_TTABLE) {
                lua_pushnil(L);
                while (lua_next(L, 4)) {
                    if (lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) == LUA_TSTRING) {
                        ask.headers << qMakePair(bytes(L, -2), bytes(L, -1));
                        r.setRawHeader(bytes(L, -2), bytes(L, -1));
                        stay = stay || isPrivateHeader(bytes(L, -2));
                    }
                    lua_pop(L, 1);
                }
            }
            lua_settop(L, 3);
            r.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                           stay ? QNetworkRequest::SameOriginRedirectPolicy
                                : QNetworkRequest::NoLessSafeRedirectPolicy);
            lua_pushliteral(L, "body");
            lua_rawget(L, 2);
            ask.body = lua_type(L, -1) == LUA_TSTRING ? bytes(L, -1) : QByteArray();
            lua_settop(L, 3);
            ask.method = field(L, 2, "method").toUpper().toLatin1();
            if (ask.method.isEmpty()) {
                ask.method = ask.body.isEmpty() ? "GET" : "POST";
            }
            id = ++h->lastWeb_;
            WebRequest &w = h->web_[id];
            lua_pushliteral(L, "stream");
            if (lua_rawget(L, 2) == LUA_TFUNCTION) {
                w.stream = luaL_ref(L, LUA_REGISTRYINDEX);
            }
            lua_settop(L, 3);
            w.ref = luaL_ref(L, LUA_REGISTRYINDEX);
            if (!h->world_->web(ask, [h, id](int status, const QByteArray &answer) {
                    // a test's page; a streamed one comes in two parts, cut anywhere
                    QTimer::singleShot(0, h, [h, id, status, answer]() {
                        const bool streamed =
                            h->web_.value(id).stream >= 0 && status >= 200 && status < 300;
                        if (streamed) {
                            h->webStreamed(id, answer.left(answer.size() / 2));
                            h->webStreamed(id, answer.mid(answer.size() / 2));
                        }
                        if (!h->web_.contains(id)) {
                            return; // stopped
                        }
                        const WebRequest w = h->web_.take(id);
                        luaL_unref(h->L_, LUA_REGISTRYINDEX, w.stream);
                        h->answer(w.ref, [status, streamed, answer](lua_State *l) {
                            status > 0 ? lua_pushinteger(l, status) : lua_pushnil(l);
                            push(l, streamed ? QByteArray() : answer);
                            return 2;
                        });
                    });
                })) {
                if (!h->net_) {
                    h->net_ = new QNetworkAccessManager(h);
                }
                QNetworkReply *reply = h->net_->sendCustomRequest(r, ask.method, ask.body);
                h->web_[id].reply = reply;
                connect(reply, &QNetworkReply::downloadProgress, reply,
                        [reply](qint64 got, qint64) {
                            if (got > (16 << 20)) {
                                reply->setProperty("too-big", true);
                                reply->abort();
                            }
                        });
                connect(reply, &QNetworkReply::readyRead, h, [h, id]() { h->webMore(id); });
                connect(reply, &QNetworkReply::finished, h, [h, id]() { h->webDone(id); });
            }
        }
    }
    if (bad) {
        return luaL_error(L, "%s", bad);
    }
    lua_newtable(L);
    lua_pushinteger(L, id);
    lua_rawseti(L, -2, 1);
    luaL_setmetatable(L, "studio.request");
    return 1;
}

static bool isGood(const QNetworkReply *r)
{
    return r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() / 100 == 2;
}

void PluginHost::webStreamed(int id, const QByteArray &part)
{
    const int ref = web_.value(id).stream;
    if (ref >= 0 && !part.isEmpty()) {
        lua_rawgeti(L_, LUA_REGISTRYINDEX, ref);
        push(L_, part);
        ran(call(1));
    }
}

void PluginHost::webMore(int id)
{
    const WebRequest w = web_.value(id);
    if (!w.reply || w.stream < 0 || !isGood(w.reply)) {
        return; // it waits for the end
    }
    if (depth_ > 0) {
        QTimer::singleShot(0, this, [this, id]() { webMore(id); });
        return;
    }
    webStreamed(id, w.reply->readAll());
}

void PluginHost::webDone(int id)
{
    if (depth_ > 0) {
        QTimer::singleShot(0, this, [this, id]() { webDone(id); });
        return;
    }
    webMore(id); // what came since
    const WebRequest w = web_.take(id);
    if (!w.reply) {
        return; // stopped by the last part
    }
    luaL_unref(L_, LUA_REGISTRYINDEX, w.stream); // (-1 is fine)
    QNetworkReply *reply = w.reply;
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool big = reply->property("too-big").toBool();
    const QByteArray got = reply->isOpen() ? reply->readAll() : QByteArray();
    const QString err = big ? tr("the answer is too big") : reply->errorString();
    const bool ok = status && !big && (reply->error() == QNetworkReply::NoError || status >= 400);
    answer(w.ref, [status, ok, got, err](lua_State *l) {
        if (ok) {
            lua_pushinteger(l, status);
            push(l, got);
        } else {
            lua_pushnil(l);
            push(l, err);
        }
        return 2;
    });
}

// r:stop()
int PluginHost::lHttpStop(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_rawgeti(L, 1, 1);
    const int id = int(lua_tointeger(L, -1));
    PluginHost *h = self(L);
    const WebRequest w = h->web_.take(id);
    luaL_unref(L, LUA_REGISTRYINDEX, w.ref);
    luaL_unref(L, LUA_REGISTRYINDEX, w.stream);
    if (w.reply) {
        w.reply->disconnect(h);
        w.reply->abort();
        w.reply->deleteLater();
    }
    return 0;
}

// ---- Helper programs -----------------------------------------------------------------------

// studio.helper(name): starts plugin.json's helper, or nil and why not.
int PluginHost::lHelper(lua_State *L)
{
    need(L, "helpers");
    luaL_checkstring(L, 1);
    PluginHost *h = self(L);
    const QString name = str(L, 1);
    QString program, err;
    QStringList args;
    int alive = 0;
    for (const Helper &x : std::as_const(h->helpers_)) {
        alive += x.program != nullptr;
    }
    if (alive >= 4) {
        err = tr("at most 4 helpers at once");
    } else {
        PluginHelper::find(h->info_.dir, h->info_.helpers, name, &program, &args, &err);
    }
    if (!err.isEmpty()) {
        lua_pushnil(L);
        push(L, err);
        return 2;
    }
    const int id = ++h->lastHelper_;
    auto *p = new PluginHelper(program, args, h->dataDir_, h);
    h->helpers_[id].program = p;
    connect(p, &PluginHelper::said, h,
            [h, name](const QString &line) { emit h->log(1, name + ": " + line); });
    connect(p, &PluginHelper::message, h, [h, id](const QJsonObject &m) { h->helperSaid(id, m); });
    connect(p, &PluginHelper::stopped, h, [h, id, name](const QString &why) {
        emit h->log(3, tr("the helper \"%1\" stopped: %2").arg(name, why));
        h->helperGone(id, tr("the helper stopped: %1").arg(why));
    });
    lua_newtable(L);
    lua_pushinteger(L, id);
    lua_rawseti(L, -2, 1);
    luaL_setmetatable(L, "studio.helper");
    return 1;
}

int PluginHost::helperId(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    if (lua_rawgeti(L, 1, 1) != LUA_TNUMBER) {
        return luaL_error(L, "call it as helper:call(...), with a colon");
    }
    const int id = int(lua_tointeger(L, -1));
    lua_pop(L, 1);
    return id;
}

// h:call(method, params, function(result, error))
int PluginHost::lHelperCall(lua_State *L)
{
    const int id = helperId(L);
    luaL_checkstring(L, 2);
    lua_settop(L, 4);
    const int ref = lua_isnil(L, 4) ? -1 : keep(L, 4); // no function: no answer wanted
    const char *why = nullptr;
    {
        PluginHost *h = self(L);
        QJsonValue params;
        if (!toJson(L, 3, &params, &why)) {
            luaL_unref(L, LUA_REGISTRYINDEX, ref); // (-1 is fine)
        } else {
            auto it = h->helpers_.find(id);
            if (it == h->helpers_.end() || !it->program) {
                if (ref >= 0) { // it stopped
                    h->answerSoon(ref, tr("the helper isn't running"));
                }
            } else {
                QJsonObject m{{"jsonrpc", "2.0"}, {"method", str(L, 2)}};
                if (!params.isNull()) {
                    m["params"] = params;
                }
                if (ref >= 0) {
                    const int n = ++it->last;
                    m["id"] = n;
                    it->waiting[n] = ref;
                }
                it->program->send(m);
            }
        }
    }
    return why ? luaL_error(L, "helper:call: the params: %s", why) : 0;
}

// h:on(method, function(params)): what the helper tells by itself.
int PluginHost::lHelperOn(lua_State *L)
{
    const int id = helperId(L);
    luaL_checkstring(L, 2);
    const int ref = keep(L, 3);
    PluginHost *h = self(L);
    auto it = h->helpers_.find(id);
    if (it != h->helpers_.end()) {
        it->on[str(L, 2)] = ref;
    }
    return 0;
}

// h:stop()
int PluginHost::lHelperStop(lua_State *L)
{
    const int id = helperId(L);
    PluginHost *h = self(L);
    h->helperGone(id, tr("the helper was stopped"));
    return 0;
}

void PluginHost::answerSoon(int ref, const QString &error)
{
    QTimer::singleShot(0, this, [this, ref, error]() {
        answer(ref, [error](lua_State *l) {
            lua_pushnil(l);
            push(l, error);
            return 2;
        });
    });
}

void PluginHost::helperGone(int id, const QString &why)
{
    auto it = helpers_.find(id);
    if (it == helpers_.end() || !it->program) {
        return;
    }
    it->program->disconnect(this);
    it->program->deleteLater();
    it->program = nullptr;
    const QHash<int, int> waiting = std::exchange(it->waiting, {});
    for (int ref : waiting) {
        answerSoon(ref, why);
    }
}

void PluginHost::helperSaid(int id, const QJsonObject &m)
{
    if (depth_ > 0) { // in a call: after it
        QTimer::singleShot(0, this, [this, id, m]() { helperSaid(id, m); });
        return;
    }
    auto it = helpers_.find(id);
    if (it == helpers_.end()) {
        return;
    }
    if (!m.contains("method")) { // an answer
        const int ref = it->waiting.take(m.value("id").toInt());
        if (ref) {
            answer(ref, [m](lua_State *l) {
                if (m.contains("error")) {
                    lua_pushnil(l);
                    push(l, m["error"].toObject().value("message").toString(
                                tr("the helper gave an error")));
                } else {
                    pushJson(l, m["result"]);
                    lua_pushnil(l);
                }
                return 2;
            });
        }
        return;
    }
    const int ref = it->on.value(m["method"].toString());
    if (ref) {
        lua_rawgeti(L_, LUA_REGISTRYINDEX, ref);
        pushJson(L_, m["params"]);
        ran(call(1));
    }
}
