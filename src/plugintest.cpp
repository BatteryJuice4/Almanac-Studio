// plugintest.cpp — see plugintest.h.
#include "plugintest.h"

#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QMap>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>

#include "pluginlua.h"
#include "plugins.h"
#include "pluginworld.h"

using namespace pluginlua;

namespace
{
// test.equal and test.ok, in Lua: their errors point at the test's line.
const char kPrelude[] = R"LUA(
local test = ...
local function show(v, deep)
  if type(v) == "string" then
    return (string.format("%q", v):gsub("\\\n", "\\n"):gsub("\\9", "\\t"))
  end
  if type(v) ~= "table" then return tostring(v) end
  if deep > 4 then return "{...}" end
  local keys, out = {}, {}
  for k in pairs(v) do keys[#keys + 1] = k end
  table.sort(keys, function(a, b)
    if type(a) == type(b) and (type(a) == "number" or type(a) == "string") then return a < b end
    return type(a) == "number" and type(b) ~= "number"
  end)
  for _, k in ipairs(keys) do
    local name = type(k) == "number" and "" or tostring(k) .. " = "
    out[#out + 1] = name .. show(v[k], deep + 1)
  end
  return "{" .. table.concat(out, ", ") .. "}"
end
local function same(a, b, deep)
  if a == b then return true end
  if type(a) ~= "table" or type(b) ~= "table" or deep > 50 then return false end
  for k, v in pairs(a) do if not same(v, b[k], deep + 1) then return false end end
  for k in pairs(b) do if a[k] == nil then return false end end
  return true
end
function test.equal(got, want, what)
  if not same(got, want, 0) then
    error((what and what .. ": " or "") .. "got " .. show(got, 0) .. ", wanted " .. show(want, 0), 2)
  end
end
function test.ok(value, what)
  if not value then error(what or "this should be true", 2) end
  return value
end
)LUA";

// Studio as the test sets it up.
class PretendStudio : public PluginWorld
{
  public:
    PluginProject about{"myapp", "My App", "lua"};
    QMap<QString, QString> content;
    QString front, chosenText, inserted;
    QMap<QString, QVector<PluginProblem>> found;
    bool running = false;
    QStringList given; // what the device was told
    QMap<QString, PluginRows> panels;
    QString question;
    QStringList buttons;
    std::function<void(int)> answerTo;
    std::function<void(const QString &, const QByteArray &, const QString &)> fileFor;
    QMap<QString, QPair<int, QByteArray>> pages;
    QVector<PluginRequest> asked; // what it asked the web for
    QMap<QString, QString> secrets;
    struct Ai {
        AiProviderInfo info;
        QStringList models;
        QString status;
    };
    QMap<QString, Ai> ais;
    QJsonArray aiEvents; // what its provider said since test.ai

    static QString refusal(const QString &rel)
    {
        const QString clean = QDir::cleanPath(rel);
        return clean != rel || clean.isEmpty() || clean.startsWith('/') || clean.startsWith('.') ||
                       clean.contains("/.") || clean.contains('\\') || clean.contains(':')
                   ? QStringLiteral("%1 is outside the project").arg(rel)
                   : QString();
    }
    PluginItem *item(const QString &panel, const QString &id)
    {
        const auto p = panels.find(panel);
        if (p != panels.end() && !id.isEmpty()) {
            for (QVector<PluginItem> &row : *p) {
                for (PluginItem &it : row) {
                    if (it.id == id || (it.id.isEmpty() && it.kind == "button" && it.text == id)) {
                        return &it;
                    }
                }
            }
        }
        return nullptr;
    }
    static PluginValue valueOf(const PluginItem *it)
    {
        PluginValue v;
        v.known = it;
        if (it) {
            v.isCheck = it->kind == "check";
            v.isChoice = it->kind == "list" || it->kind == "choice" || it->kind == "tree";
            if (it->kind == "picture") { // its size, for a test to look at
                v.text = it->picture.isNull() ? QString()
                                              : QString("%1 x %2").arg(it->picture.width()).arg(it->picture.height());
                return v;
            }
            v.number = it->chosen;
            v.text = v.isChoice ? it->items.value(it->chosen - 1) : it->text;
        }
        return v;
    }

    PluginProject project() const override
    {
        return about;
    }
    QStringList files() const override
    {
        return content.keys();
    }
    bool read(const QString &rel, QString *text, QString *error) const override
    {
        if (const QString r = refusal(rel); !r.isEmpty() || !content.contains(rel)) {
            *error = r.isEmpty() ? QStringLiteral("there is no %1").arg(rel) : r;
            return false;
        }
        *text = content[rel];
        return true;
    }
    bool readBytes(const QString &rel, QByteArray *data, QString *error) const override
    {
        QString text;
        if (!read(rel, &text, error)) {
            return false;
        }
        *data = text.toLatin1(); // a test writes a picture's bytes as "\xNN" or a PBM's text
        return true;
    }
    bool write(const QString &rel, const QString &text, QString *error) override
    {
        if (const QString r = refusal(rel); !r.isEmpty()) {
            *error = r;
            return false;
        }
        content[rel] = text;
        return true;
    }
    bool open(const QString &rel, int) override
    {
        if (!content.contains(rel)) {
            return false;
        }
        front = rel;
        chosenText.clear();
        return true;
    }
    QString editorFile() const override
    {
        return front;
    }
    QString selection() const override
    {
        return chosenText;
    }
    bool insert(const QString &text) override
    {
        if (front.isEmpty()) {
            return false;
        }
        inserted = text;
        return true;
    }
    void problems(PluginHost *, const QString &source, const QVector<PluginProblem> &list) override
    {
        found[source] = list;
    }
    bool deviceRuns() const override
    {
        return running;
    }
    bool command(const QString &text) override
    {
        if (!pluginMayCommand(text)) {
            return false;
        }
        given << text;
        return true;
    }
    void tap(int x, int y) override
    {
        given << QString("tap %1 %2").arg(x).arg(y);
    }
    bool key(const QString &name) override
    {
        if (!pluginKeys().contains(name)) {
            return false;
        }
        given << "key " + name;
        return true;
    }
    void panel(PluginHost *, const QString &id, const QString &, const QString &) override
    {
        panels[id];
    }
    void showRows(PluginHost *, const QString &id, const PluginRows &rows) override
    {
        panels[id] = rows;
    }
    PluginValue value(PluginHost *, const QString &id, const QString &name) const override
    {
        return valueOf(const_cast<PretendStudio *>(this)->item(id, name));
    }
    bool setValue(PluginHost *, const QString &id, const QString &name,
                  const PluginValue &v) override
    {
        PluginItem *it = item(id, name);
        if (it) {
            if (it->kind == "picture") {
                it->picture = v.picture;
                return it;
            }
            (valueOf(it).isCheck || valueOf(it).isChoice) ? void(it->chosen = v.number)
                                                          : void(it->text = v.text);
        }
        return it;
    }
    void ask(PluginHost *, const QString &text, const QStringList &b,
             std::function<void(int)> done) override
    {
        question = text;
        buttons = b;
        answerTo = std::move(done);
    }
    void chooseFile(
        PluginHost *, const QString &, const QString &,
        std::function<void(const QString &, const QByteArray &, const QString &)> done) override
    {
        fileFor = std::move(done);
    }
    bool saveScreen(const QString &rel, QString *error) override
    {
        if (!running) {
            *error = QStringLiteral("the device isn't running");
            return false;
        }
        return write(rel, QStringLiteral("(a picture of the screen)"), error);
    }
    bool web(const PluginRequest &r, std::function<void(int, const QByteArray &)> done) override
    {
        const QString url = r.url;
        asked << r;
        if (pages.contains(url)) {
            done(pages[url].first, pages[url].second);
        } else { // a test never reaches the real web
            done(0, "the test has no answer for " + url.toUtf8() + " (test.web)");
        }
        return true;
    }
    void openPanel(PluginHost *, const QString &) override {}
    void secretGet(PluginHost *, const QString &, const QString &name,
                   std::function<void(const QString &, const QString &)> done) override
    {
        done(secrets.value(name), QString());
    }
    void secretSet(PluginHost *, const QString &, const QString &name, const QString &value,
                   std::function<void(const QString &)> done) override
    {
        value.isEmpty() ? void(secrets.remove(name)) : void(secrets.insert(name, value));
        done(QString());
    }
    void aiProvider(PluginHost *, const AiProviderInfo &p) override
    {
        ais[p.id].info = p;
    }
    void aiModels(PluginHost *, const QString &id, const QVector<AiModel> &models) override
    {
        ais[id].models.clear();
        for (const AiModel &m : models) {
            ais[id].models << m.id;
        }
    }
    void aiStatus(PluginHost *, const QString &id, const QString &text) override
    {
        ais[id].status = text;
    }
    void aiSaid(PluginHost *, int, const QJsonObject &event) override
    {
        aiEvents << event;
    }
    void gone(PluginHost *) override
    {
        answerTo = nullptr;
        fileFor = nullptr;
    }
};

class TestHost : public PluginHost
{
  public:
    TestHost(const PluginInfo &info, const QString &data, PretendStudio *studio)
        : PluginHost(info, data, nullptr, studio), studio_(studio)
    {
        connect(this, &PluginHost::log, this, [this](int level, const QString &text) {
            if (level >= 3 && error_.isEmpty()) {
                error_ = text;
            }
            output_ << text;
            if (say && level < 3) {
                say(text);
            }
        });
        connect(this, &PluginHost::notify, this, [this](const QString &text) { output_ << text; });
    }
    std::function<void(const QString &)> say;

    bool run(const QString &rel, QString *error)
    {
        L_ = lua_newstate(alloc, this);
        if (!L_) {
            *error = tr("not enough memory");
            return false;
        }
        openLibs();
        addTest();
        QFile f(info_.dir + "/" + rel);
        if (!f.open(QIODevice::ReadOnly)) {
            *error = tr("%1 can't be read").arg(rel);
            return false;
        }
        const QByteArray src = f.readAll();
        if (luaL_loadbufferx(L_, src.constData(), size_t(src.size()),
                             ("@" + rel.toUtf8()).constData(), "t") != LUA_OK) {
            *error = str(L_, -1);
            return false;
        }
        const bool ok = call(0) && error_.isEmpty();
        *error = error_;
        return ok;
    }

  private:
    static TestHost *me(lua_State *L)
    {
        return static_cast<TestHost *>(self(L));
    }
    // Does something the way Studio would, from inside the test: the plugin's functions run
    // as if called from outside. True: the plugin failed; what it said is on the stack.
    bool outside(const std::function<void()> &act)
    {
        const int depth = std::exchange(depth_, 0);
        error_.clear();
        act();
        fails_ = 0;
        depth_ = depth;
        lua_sethook(L_, hook, LUA_MASKCOUNT, 5000); // the outer call's limit, from now on
        clock_.start();
        if (error_.isEmpty()) {
            return false;
        }
        push(L_, "the plugin failed: " + std::exchange(error_, QString()));
        return true;
    }
    static void onlyMain(lua_State *L)
    {
        if (L != self(L)->state()) {
            luaL_error(L, "this can't be used inside a coroutine");
        }
        luaL_checkstack(L, 20, nullptr);
    }
    static int raise(lua_State *L) // the text on top, with the test's line
    {
        luaL_where(L, 1);
        lua_insert(L, -2);
        lua_concat(L, 2);
        return lua_error(L);
    }

    static int tStart(lua_State *L) // runs the plugin's main.lua
    {
        if (me(L)->started_) {
            return luaL_error(L, "test.start: the plugin runs already");
        }
        me(L)->started_ = true;
        bool bad = false;
        {
            QString err;
            const QByteArray src = me(L)->source("main", &err);
            bad = !err.isEmpty() || luaL_loadbufferx(L, src.constData(), size_t(src.size()),
                                                     "@main.lua", "t") != LUA_OK;
            if (!err.isEmpty()) {
                push(L, err);
            }
        }
        if (bad) {
            return lua_error(L);
        }
        lua_call(L, 0, 0);
        return 0;
    }
    static int tProject(lua_State *L) // {id=, name=, language=, files = {path = text}}
    {
        luaL_checktype(L, 1, LUA_TTABLE);
        lua_settop(L, 1);
        PretendStudio *s = me(L)->studio_;
        {
            const QString id = field(L, 1, "id"), name = field(L, 1, "name"),
                          lang = field(L, 1, "language");
            s->about.id = id.isEmpty() ? s->about.id : id;
            s->about.name = name.isEmpty() ? s->about.name : name;
            s->about.language = lang.isEmpty() ? s->about.language : lang;
        }
        lua_pushliteral(L, "files");
        if (lua_rawget(L, 1) == LUA_TTABLE) {
            s->content.clear();
            lua_pushnil(L);
            while (lua_next(L, 2)) {
                if (lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) == LUA_TSTRING) {
                    s->content[str(L, -2)] = str(L, -1);
                }
                lua_pop(L, 1);
            }
        }
        return 0;
    }
    static int tFile(lua_State *L) // a project file's text now, or nil
    {
        luaL_checkstring(L, 1);
        const PretendStudio *s = me(L)->studio_;
        const auto it = s->content.constFind(str(L, 1));
        it == s->content.constEnd() ? lua_pushnil(L) : push(L, it.value());
        return 1;
    }
    static int tEditor(lua_State *L) // (file, selection) puts it in front; returns what is
    {
        PretendStudio *s = me(L)->studio_;
        if (!lua_isnoneornil(L, 1)) {
            luaL_checkstring(L, 1);
            luaL_optstring(L, 2, "");
            s->front = str(L, 1);
            s->chosenText = lua_isnoneornil(L, 2) ? QString() : str(L, 2);
        }
        push(L, s->front);
        push(L, s->inserted);
        return 2;
    }
    static int tCommand(lua_State *L) // as chosen from the menu
    {
        luaL_checkstring(L, 1);
        onlyMain(L);
        bool bad = false;
        {
            TestHost *h = me(L);
            const QString id = str(L, 1);
            if (!h->runs_.contains(id)) {
                push(L, "the plugin has no command \"" + id + "\"");
                bad = true;
            } else {
                bad = h->outside([h, id]() { h->runCommand(id); });
            }
        }
        return bad ? raise(L) : 0;
    }
    static int tEvent(lua_State *L) // true, or false and why
    {
        luaL_checkstring(L, 1);
        luaL_optstring(L, 2, "");
        onlyMain(L);
        bool bad = false;
        {
            TestHost *h = me(L);
            const QString name = str(L, 1), text = lua_isnoneornil(L, 2) ? QString() : str(L, 2);
            QString why;
            bool go = true;
            bad = h->outside([&]() { go = h->event(name, text, &why); });
            if (!bad) {
                lua_pushboolean(L, go);
                go ? lua_pushnil(L) : push(L, why);
            }
        }
        return bad ? raise(L) : 2;
    }
    static int tQuestion(lua_State *L) // the open question and its buttons, or nil
    {
        const PretendStudio *s = me(L)->studio_;
        if (!s->answerTo) {
            return 0;
        }
        push(L, s->question);
        lua_newtable(L);
        for (int i = 0; i < s->buttons.size(); i++) {
            push(L, s->buttons[i]);
            lua_rawseti(L, -2, i + 1);
        }
        return 2;
    }
    static int tAnswer(lua_State *L) // presses the question's button i (0: closes it)
    {
        const int i = int(luaL_checkinteger(L, 1));
        onlyMain(L);
        if (!me(L)->studio_->answerTo) {
            return luaL_error(L, "test.answer: the plugin asks nothing now");
        }
        luaL_argcheck(L, i >= 0 && i <= me(L)->studio_->buttons.size(), 1,
                      "there is no such button");
        bool bad = false;
        {
            const auto done = std::exchange(me(L)->studio_->answerTo, nullptr);
            bad = me(L)->outside([&]() { done(i); });
        }
        return bad ? raise(L) : 0;
    }
    static int
    tChoose(lua_State *L) // (name, contents) for studio.choose_file; none: nothing chosen
    {
        luaL_optstring(L, 1, "");
        luaL_optstring(L, 2, "");
        onlyMain(L);
        if (!me(L)->studio_->fileFor) {
            return luaL_error(L, "test.choose_file: the plugin asks for no file now");
        }
        bool bad = false;
        {
            const auto done = std::exchange(me(L)->studio_->fileFor, nullptr);
            const QString name = lua_isnoneornil(L, 1) ? QString() : str(L, 1);
            const QByteArray data = lua_isnoneornil(L, 2) ? QByteArray() : bytes(L, 2);
            bad = me(L)->outside([&]() { done(name, data, QString()); });
        }
        return bad ? raise(L) : 0;
    }
    static int tWeb(lua_State *L) // (url, status, body): what studio.http gets for that address
    {
        luaL_checkstring(L, 1);
        luaL_checkinteger(L, 2);
        luaL_optstring(L, 3, "");
        me(L)->studio_->pages[str(L, 1)] = {int(lua_tointeger(L, 2)),
                                            lua_isnoneornil(L, 3) ? QByteArray() : bytes(L, 3)};
        return 0;
    }
    static int tRequests(lua_State *L) // what it asked the web for: {url=, method=, ...}
    {
        luaL_checkstack(L, 10, nullptr);
        lua_newtable(L);
        int n = 0;
        for (const PluginRequest &r : std::as_const(me(L)->studio_->asked)) {
            lua_newtable(L);
            push(L, r.url);
            lua_setfield(L, -2, "url");
            push(L, r.method);
            lua_setfield(L, -2, "method");
            push(L, r.body);
            lua_setfield(L, -2, "body");
            lua_newtable(L);
            for (const auto &h : r.headers) {
                push(L, h.first);
                push(L, h.second);
                lua_rawset(L, -3);
            }
            lua_setfield(L, -2, "headers");
            lua_rawseti(L, -2, ++n);
        }
        return 1;
    }
    static int tSecret(lua_State *L) // (name, value) keeps one; returns it
    {
        luaL_checkstring(L, 1);
        luaL_optstring(L, 2, "");
        auto &all = me(L)->studio_->secrets;
        if (!lua_isnone(L, 2)) {
            all[str(L, 1)] = lua_isnil(L, 2) ? QString() : str(L, 2);
        }
        const QString v = all.value(str(L, 1));
        v.isEmpty() ? lua_pushnil(L) : push(L, v);
        return 1;
    }
    // (id): its provider as the AI panel has it, {title=, sends_to=, models=, status=}; or
    // (id, request): sends it that.
    static int tAi(lua_State *L)
    {
        luaL_checkstring(L, 1);
        lua_settop(L, 2);
        onlyMain(L);
        const char *why = nullptr;
        bool bad = false;
        {
            TestHost *h = me(L);
            const QString id = str(L, 1);
            const auto it = h->studio_->ais.constFind(id);
            QJsonValue request;
            if (it == h->studio_->ais.constEnd()) {
                why = "the plugin has no such AI provider";
            } else if (lua_isnil(L, 2)) {
                pushJson(L, QJsonObject{{"title", it->info.title},
                                        {"sends_to", it->info.sendsTo},
                                        {"models", QJsonArray::fromStringList(it->models)},
                                        {"status", it->status}});
            } else if (toJson(L, 2, &request, &why)) {
                h->studio_->aiEvents = QJsonArray();
                bad = h->outside([&]() { h->aiSend(id, ++h->lastAi_, request.toObject()); });
                if (!bad) {
                    lua_pushnil(L);
                }
            }
        }
        return why ? luaL_error(L, "test.ai: %s", why) : bad ? raise(L) : 1;
    }
    static int tAiSaid(lua_State *L) // what it said since: {{type = "text", text = ...}, ...}
    {
        pushJson(L, me(L)->studio_->aiEvents);
        return 1;
    }
    static int tShown(lua_State *L) // a panel widget's content, as panel:get
    {
        luaL_checkstring(L, 1);
        luaL_checkstring(L, 2);
        const PluginValue v = PretendStudio::valueOf(me(L)->studio_->item(str(L, 1), str(L, 2)));
        if (!v.known) {
            lua_pushnil(L);
        } else if (v.isCheck) {
            lua_pushboolean(L, v.number);
        } else if (v.isChoice) {
            lua_pushinteger(L, v.number);
            push(L, v.text);
            return 2;
        } else {
            push(L, v.text);
        }
        return 1;
    }
    static int tUse(lua_State *L) // (panel, widget, value): taps or changes it as the user
    {
        luaL_checkstring(L, 1);
        luaL_checkstring(L, 2);
        lua_settop(L, 3);
        onlyMain(L);
        bool bad = false;
        {
            TestHost *h = me(L);
            PluginItem *it = h->studio_->item(str(L, 1), str(L, 2));
            if (!it) {
                push(L, "the panel has no \"" + str(L, 2) + "\"");
                bad = true;
            } else {
                if (it->kind == "check") {
                    it->chosen = lua_isnil(L, 3) ? !it->chosen : lua_toboolean(L, 3);
                } else if (it->kind == "list" || it->kind == "choice" || it->kind == "tree") {
                    it->chosen =
                        int(qBound(0.0, double(lua_tonumber(L, 3)), double(it->items.size())));
                } else if (it->kind != "button" && !lua_isnil(L, 3)) {
                    it->text = str(L, 3);
                }
                const int on = it->on;
                PluginValue v = PretendStudio::valueOf(it);
                if (it->kind == "picture") { // clicked at {x, y}
                    v.isPoint = true;
                    if (lua_istable(L, 3)) {
                        lua_rawgeti(L, 3, 1);
                        lua_rawgeti(L, 3, 2);
                        v.x = int(qBound(0.0, double(lua_tonumber(L, -2)), 4095.0));
                        v.y = int(qBound(0.0, double(lua_tonumber(L, -1)), 4095.0));
                        lua_settop(L, 3);
                    }
                }
                bad = h->outside([&]() { h->panelUsed(on, v); });
            }
        }
        return bad ? raise(L) : 0;
    }
    static int tProblems(lua_State *L) // every problem, or one source's
    {
        luaL_optstring(L, 1, "");
        luaL_checkstack(L, 10, nullptr);
        const PretendStudio *s = me(L)->studio_;
        const QString only = lua_isnoneornil(L, 1) ? QString() : str(L, 1);
        lua_newtable(L);
        int n = 0;
        for (auto i = s->found.constBegin(); i != s->found.constEnd(); ++i) {
            if (!only.isEmpty() && i.key() != only) {
                continue;
            }
            for (const PluginProblem &p : i.value()) {
                lua_newtable(L);
                push(L, p.file);
                lua_setfield(L, -2, "file");
                lua_pushinteger(L, p.line);
                lua_setfield(L, -2, "line");
                lua_pushstring(L, p.error ? "error" : "warning");
                lua_setfield(L, -2, "level");
                push(L, p.message);
                lua_setfield(L, -2, "message");
                lua_rawseti(L, -2, ++n);
            }
        }
        return 1;
    }
    static int texts(lua_State *L, const QStringList &l)
    {
        lua_newtable(L);
        for (int i = 0; i < l.size(); i++) {
            push(L, l[i]);
            lua_rawseti(L, -2, i + 1);
        }
        return 1;
    }
    static int tDevice(lua_State *L) // (running): whether it runs; returns what it was told
    {
        if (!lua_isnoneornil(L, 1)) {
            me(L)->studio_->running = lua_toboolean(L, 1);
        }
        return texts(L, me(L)->studio_->given);
    }
    static int tOutput(lua_State *L) // what it printed, logged and notified
    {
        return texts(L, me(L)->output_);
    }
    // wait(ms, until): lets timers, answers and helpers come, until the function returns
    // true (then true) or the time is over (then false).
    static int tWait(lua_State *L)
    {
        const lua_Integer ms = luaL_optinteger(L, 1, 1000);
        luaL_argcheck(L, ms >= 0 && ms <= 60000, 1, "0 to 60000 ms");
        if (!lua_isnoneornil(L, 2)) {
            luaL_checktype(L, 2, LUA_TFUNCTION);
        }
        lua_settop(L, 2);
        onlyMain(L);
        QElapsedTimer t; // (no destructor to jump over)
        t.start();
        for (;;) {
            if (!lua_isnil(L, 2)) {
                lua_pushvalue(L, 2);
                lua_call(L, 0, 1);
                if (lua_toboolean(L, -1)) {
                    return 1;
                }
                lua_settop(L, 2);
            }
            if (t.elapsed() >= ms) {
                lua_pushboolean(L, lua_isnil(L, 2));
                return 1;
            }
            const int left = int(qBound(qint64(1), qint64(ms) - t.elapsed(), qint64(20)));
            if (me(L)->spin(left)) {
                return raise(L);
            }
        }
    }
    bool spin(int ms)
    {
        return outside([ms]() {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        });
    }

    void addTest()
    {
        static const luaL_Reg calls[] = {
            {"start", tStart},       {"project", tProject}, {"file", tFile},
            {"editor", tEditor},     {"command", tCommand}, {"event", tEvent},
            {"question", tQuestion}, {"answer", tAnswer},   {"choose_file", tChoose},
            {"web", tWeb},           {"shown", tShown},     {"use", tUse},
            {"problems", tProblems}, {"device", tDevice},   {"output", tOutput},
            {"wait", tWait},         {"requests", tRequests}, {"secret", tSecret},
            {"ai", tAi},             {"ai_said", tAiSaid},    {nullptr, nullptr}};
        lua_newtable(L_);
        luaL_setfuncs(L_, calls, 0);
        lua_pushvalue(L_, -1);
        lua_setglobal(L_, "test");
        if (luaL_loadbufferx(L_, kPrelude, sizeof(kPrelude) - 1, "=test", "t") == LUA_OK) {
            lua_insert(L_, -2);
            lua_pcall(L_, 1, 0, 0);
        }
        lua_settop(L_, 0);
    }

    PretendStudio *studio_;
    QString error_;
    QStringList output_;
    bool started_ = false;
    int lastAi_ = 0;
};
} // namespace

QStringList listPluginTests(const QString &dir)
{
    QStringList out;
    for (const QString &f : QDir(dir + "/tests").entryList({"*.lua"}, QDir::Files, QDir::Name)) {
        out << "tests/" + f;
    }
    return out;
}

bool runPluginTest(const QString &dir, const QString &rel, QString *error,
                   const std::function<void(const QString &)> &say)
{
    const PluginInfo info = PluginInfo::read(dir);
    if (!info.error.isEmpty()) {
        *error = info.error;
        return false;
    }
    QTemporaryDir data; // its settings start empty each time
    PretendStudio studio;
    TestHost host(info, data.path(), &studio);
    host.say = say;
    return host.run(rel, error);
}

int runPluginTestsCommand(const QString &dir)
{
    const PluginInfo info = PluginInfo::read(QDir(dir).absolutePath());
    const QStringList tests = listPluginTests(dir);
    if (!info.error.isEmpty() || tests.isEmpty()) {
        std::fprintf(stderr, "%s\n",
                     qPrintable(info.error.isEmpty()
                                    ? QStringLiteral("There are no tests (tests/*.lua).")
                                    : info.error));
        return 100;
    }
    int failed = 0;
    for (const QString &t : tests) {
        QString error;
        const bool ok = runPluginTest(info.dir, t, &error, [](const QString &line) {
            std::printf("  %s\n", qPrintable(line));
        });
        failed += !ok;
        std::printf("%s %s%s\n", ok ? "passed" : "FAILED", qPrintable(t),
                    ok ? "" : qPrintable("\n  " + error));
        std::fflush(stdout);
    }
    std::printf("%d of %d passed\n", int(tests.size()) - failed, int(tests.size()));
    return qMin(failed, 99);
}
