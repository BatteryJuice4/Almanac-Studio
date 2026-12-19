// projectmap.cpp — see projectmap.h.
#include "projectmap.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QHeaderView>
#include <QMap>
#include <QRegularExpression>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "form.h"
#include "formcode.h"
#include "luacode.h"
#include "manifest.h"
#include "project.h"

namespace
{
QString readText(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

struct Use {
    QString rel;
    int line = 0;
    int count = 0;
};

struct Found {
    QList<MapNode> functions; // per file, filled by the readers
    QMap<QString, Use> calls; // "pda.fetch" -> where first, how often
    QMap<QString, Use> files; // "scores.txt" -> where first written in the code
    QMap<QString, Use> defs;  // a function's name -> where (to find handlers)
};

void noteUse(QMap<QString, Use> &m, const QString &key, const QString &rel, int line)
{
    Use &u = m[key];
    if (u.count++ == 0) {
        u.rel = rel;
        u.line = line;
    }
}

// The device's file calls whose first argument is a file name of the app's own folder.
bool isFileCall(const QString &name)
{
    static const QStringList k = {"read", "write", "append", "write_at", "remove", "rename", "exists", "size",
                                  "file_read", "file_write", "file_append", "file_write_at", "file_remove",
                                  "file_rename", "file_size", "file_read_at", "read_at"};
    return k.contains(name);
}

// Lua: by its tokens.
void readLua(const QString &rel, const QString &text, Found *f, MapNode *file)
{
    const QList<LuaToken> t = luaTokens(text);
    auto isSym = [&](int i, const char *s) { return i >= 0 && i < t.size() && t[i].type == LuaToken::Symbol && t[i].text == s; };
    auto isName = [&](int i) { return i >= 0 && i < t.size() && t[i].type == LuaToken::Name; };
    auto isKw = [&](int i, const char *s) { return i >= 0 && i < t.size() && t[i].type == LuaToken::Keyword && t[i].text == s; };
    auto addFunction = [&](const QString &name, int line) {
        MapNode n;
        n.text = name;
        n.rel = rel;
        n.line = line;
        if (name.startsWith("app.")) {
            n.tip = QObject::tr("The device or a form calls it");
        }
        file->children << n;
        if (!f->defs.contains(name)) {
            f->defs[name] = Use{rel, line, 1};
        }
    };
    for (int i = 0; i < t.size(); i++) {
        if (t[i].type == LuaToken::Comment) {
            continue;
        }
        // function a.b:c(  /  local function a(
        if (isKw(i, "function") && isName(i + 1)) {
            QString name = t[i + 1].text;
            int j = i + 2;
            while ((isSym(j, ".") || isSym(j, ":")) && isName(j + 1)) {
                name += t[j].text + t[j + 1].text;
                j += 2;
            }
            addFunction(name, t[i].line);
            continue;
        }
        // a.b = function(
        if (isName(i) && !isSym(i - 1, ".") && !isSym(i - 1, ":")) {
            QString name = t[i].text;
            int j = i + 1;
            while (isSym(j, ".") && isName(j + 1)) {
                name += "." + t[j + 1].text;
                j += 2;
            }
            if (isSym(j, "=") && isKw(j + 1, "function")) {
                addFunction(name, t[i].line);
            }
        }
        // pda.name(  ... and a file name as its first argument
        // (a call: pda.x(...), pda.x{...} or pda.x"..."; pda.BG and pda.SCREEN_W are values)
        const bool called = isSym(i + 3, "(") || isSym(i + 3, "{") || (i + 3 < t.size() && t[i + 3].type == LuaToken::String);
        if (isName(i) && t[i].text == "pda" && isSym(i + 1, ".") && isName(i + 2) && !isSym(i - 1, ".") && called) {
            const QString call = "pda." + t[i + 2].text;
            noteUse(f->calls, call, rel, t[i].line);
            if (isFileCall(t[i + 2].text) && isSym(i + 3, "(") && i + 4 < t.size() &&
                t[i + 4].type == LuaToken::String) {
                QString s = t[i + 4].text;
                if (s.size() >= 2) {
                    s = s.mid(1, s.size() - 2);
                }
                noteUse(f->files, s, rel, t[i].line);
            }
        }
    }
}

// C and Rust: by their lines.
void readNative(const QString &rel, const QString &text, bool rust, Found *f, MapNode *file)
{
    static const QRegularExpression cFn(R"re(^[A-Za-z_][\w\s\*]*?\b([A-Za-z_]\w*)\s*\([^;]*\)\s*\{?\s*$)re");
    static const QRegularExpression rsFn(R"re(^\s*(?:pub(?:\([^)]*\))?\s+)?(?:unsafe\s+)?fn\s+([A-Za-z_]\w*))re");
    static const QRegularExpression cCall(R"re(\b(pda_[a-z0-9_]+)\s*\(\s*(?:"([^"]*)")?)re");
    static const QRegularExpression rsCall(R"re(\b(pda::[a-z0-9_:]+)\s*\(\s*(?:"([^"]*)")?)re");
    static const QStringList notFunctions = {"if", "for", "while", "switch", "return", "sizeof"};
    const QStringList lines = text.split('\n');
    bool comment = false;
    for (int n = 0; n < lines.size(); n++) {
        QString line = lines[n];
        if (comment) { // C's /* ... */ over lines
            const int end = line.indexOf("*/");
            if (end < 0) {
                continue;
            }
            line = line.mid(end + 2);
            comment = false;
        }
        if (const int start = line.indexOf("/*"); start >= 0 && line.indexOf("*/", start) < 0) {
            line = line.left(start);
            comment = true;
        }
        if (const int c = line.indexOf("//"); c >= 0) {
            line = line.left(c);
        }
        const QRegularExpressionMatch fm = (rust ? rsFn : cFn).match(line);
        if (fm.hasMatch() && !notFunctions.contains(fm.captured(1)) && !line.trimmed().startsWith("#")) {
            MapNode node;
            node.text = fm.captured(1);
            node.rel = rel;
            node.line = n + 1;
            file->children << node;
            if (!f->defs.contains(node.text)) {
                f->defs[node.text] = Use{rel, n + 1, 1};
            }
        }
        auto it = (rust ? rsCall : cCall).globalMatch(line);
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            const QString call = m.captured(1);
            if (call.endsWith("_t") || (!rust && fm.hasMatch() && fm.captured(1) == call)) {
                continue; // a type, or the definition of a function named pda_*
            }
            noteUse(f->calls, call, rel, n + 1);
            QString last = call.section(rust ? "::" : "pda_", -1);
            if (isFileCall(last) && !m.captured(2).isEmpty()) {
                noteUse(f->files, m.captured(2), rel, n + 1);
            }
        }
    }
}

QList<QPair<QString, QString>> formFiles(const Project &p) // name, forms/<name>.form or .lua
{
    QList<QPair<QString, QString>> out;
    QDir d(p.path("forms"));
    QStringList done;
    for (const QString &f : d.entryList({"*.form"}, QDir::Files, QDir::Name)) {
        out << qMakePair(QFileInfo(f).completeBaseName(), "forms/" + f);
        done << QFileInfo(f).completeBaseName();
    }
    if (p.lang == Project::Lang::Lua) { // older projects: generated Lua without a .form
        for (const QString &f : d.entryList({"*.lua"}, QDir::Files, QDir::Name)) {
            if (!done.contains(QFileInfo(f).completeBaseName())) {
                out << qMakePair(QFileInfo(f).completeBaseName(), "forms/" + f);
            }
        }
    }
    return out;
}
} // namespace

QString ProjectMap::permissionFor(const QString &call)
{
    QString n = call;
    n.replace("::", "_").replace('.', '_');
    if (n.startsWith("pda_")) {
        n = n.mid(4);
    }
    if (n == "fetch" || n == "connect" || n.startsWith("http_") || n.startsWith("net_")) {
        return "net";
    }
    if (n == "records" || n.startsWith("record_")) {
        return "records";
    }
    if (n.startsWith("mic_")) {
        return "mic";
    }
    if (n.startsWith("ble_")) {
        return "bluetooth";
    }
    return QString();
}

QList<MapNode> ProjectMap::build(const Project &p)
{
    Found f;
    MapNode code{QObject::tr("Code"), {}, 0, QObject::tr("Each file's functions")};
    for (const QString &rel : p.sourceFiles()) {
        const bool lua = rel.endsWith(".lua"), rust = rel.endsWith(".rs");
        if (!lua && !rust && !rel.endsWith(".c") && !rel.endsWith(".h")) {
            continue; // CMakeLists.txt, Cargo.toml
        }
        if (lua && rel.startsWith("forms/")) {
            continue; // made by the designer: shown under Screens
        }
        MapNode file{rel, rel, 0};
        const QString text = readText(p.path(rel));
        if (lua) {
            readLua(rel, text, &f, &file);
        } else {
            readNative(rel, text, rust, &f, &file);
        }
        file.tip = QObject::tr("%n function(s)", nullptr, int(file.children.size()));
        code.children << file;
    }

    MapNode screens{QObject::tr("Screens"), {}, 0, QObject::tr("The forms made in the designer")};
    for (const auto &ff : formFiles(p)) {
        Form form;
        QString err;
        const QByteArray data = readText(p.path(ff.second)).toUtf8();
        const bool ok = ff.second.endsWith(".form") ? Form::fromJson(data, &form, &err) : Form::fromLua(data, &form, &err);
        MapNode s{form.title.isEmpty() ? ff.first : QString("%1 — %2").arg(ff.first, form.title), ff.second, 0};
        if (!ok) {
            s.warn = true;
            s.tip = err;
        }
        for (const FormControl &c : form.controls) {
            MapNode cn{QString("%1 %2").arg(c.kind, c.name), ff.second, 0};
            cn.tip = QObject::tr("id %1").arg(c.id);
            const QString h = c.handlerName();
            if (!h.isEmpty()) {
                const QString fn = p.lang == Project::Lang::Lua ? "app." + h
                                   : p.lang == Project::Lang::C ? cHandler(h)
                                                                : h;
                cn.text += QString("  →  %1").arg(fn);
                if (f.defs.contains(fn)) {
                    cn.rel = f.defs[fn].rel;
                    cn.line = f.defs[fn].line;
                } else {
                    cn.tip += " · " + QObject::tr("%1 isn't written yet: the control does nothing").arg(fn);
                }
            }
            s.children << cn;
        }
        screens.children << s;
    }

    Manifest m;
    QString err;
    Manifest::load(p.path("manifest.json"), &m, &err);
    MapNode calls{QObject::tr("Device Calls"), {}, 0, QObject::tr("The pda calls the app makes")};
    for (auto it = f.calls.cbegin(); it != f.calls.cend(); ++it) {
        MapNode c{it.value().count > 1 ? QString("%1  ×%2").arg(it.key()).arg(it.value().count) : it.key(),
                  it.value().rel, it.value().line};
        const QString need = permissionFor(it.key());
        if (!need.isEmpty()) {
            const bool has = (need == "net" && m.net) || (need == "records" && m.records) || (need == "mic" && m.mic) ||
                             (need == "bluetooth" && m.bluetooth);
            c.text += QString("  [%1]").arg(need);
            c.warn = !has;
            c.tip = has ? QObject::tr("Needs \"%1\": true in the manifest, which it has").arg(need)
                        : QObject::tr("Needs \"%1\": true in the manifest (App Details), which it lacks: the device "
                                      "refuses the call")
                              .arg(need);
        }
        calls.children << c;
    }

    MapNode files{QObject::tr("Files on the Card"), {}, 0,
                  QObject::tr("Names the code reads and writes in the app's own folder, PDA/appdata/<id>/")};
    for (auto it = f.files.cbegin(); it != f.files.cend(); ++it) {
        files.children << MapNode{it.key(), it.value().rel, it.value().line};
    }
    return {screens, code, calls, files};
}

// ---- ProjectMapPanel -------------------------------------------------------------------

ProjectMapPanel::ProjectMapPanel(QWidget *parent) : QWidget(parent)
{
    setObjectName("projectMap");
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    tree_ = new QTreeWidget;
    tree_->setObjectName("mapTree");
    tree_->setHeaderHidden(true);
    tree_->setUniformRowHeights(true);
    v->addWidget(tree_);
    connect(tree_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *it) {
        const QString rel = it->data(0, Qt::UserRole).toString();
        if (!rel.isEmpty()) {
            emit openAt(rel, it->data(0, Qt::UserRole + 1).toInt());
        }
    });
}

void ProjectMapPanel::setProject(const Project &p)
{
    dir_ = p.dir;
    refresh();
}

void ProjectMapPanel::fill(QTreeWidgetItem *parent, const MapNode &n)
{
    auto *it = new QTreeWidgetItem(parent, {n.text});
    it->setData(0, Qt::UserRole, n.rel);
    it->setData(0, Qt::UserRole + 1, n.line);
    QString tip = n.tip;
    if (!n.rel.isEmpty()) {
        tip += (tip.isEmpty() ? "" : "\n") + (n.line > 0 ? QString("%1:%2").arg(n.rel).arg(n.line) : n.rel);
    }
    it->setToolTip(0, tip);
    if (n.warn) {
        it->setForeground(0, QColor(0xe0, 0x60, 0x50));
    }
    for (const MapNode &c : n.children) {
        fill(it, c);
    }
}

void ProjectMapPanel::refresh()
{
    // keep what was open open
    QStringList open;
    for (int i = 0; i < tree_->topLevelItemCount(); i++) {
        QTreeWidgetItem *top = tree_->topLevelItem(i);
        const QString key = top->data(0, Qt::UserRole + 2).toString(); // the group's name, without its count
        if (top->isExpanded()) {
            open << key;
        }
        for (int j = 0; j < top->childCount(); j++) {
            if (top->child(j)->isExpanded()) {
                open << key + "/" + top->child(j)->text(0);
            }
        }
    }
    const bool first = tree_->topLevelItemCount() == 0;
    tree_->clear();
    Project p;
    QString err;
    if (dir_.isEmpty() || !Project::open(dir_, &p, &err)) {
        return;
    }
    for (const MapNode &n : ProjectMap::build(p)) {
        auto *top = new QTreeWidgetItem(tree_, {n.children.isEmpty() ? tr("%1 (none)").arg(n.text)
                                                                     : QString("%1 (%2)").arg(n.text).arg(n.children.size())});
        top->setToolTip(0, n.tip);
        top->setData(0, Qt::UserRole + 2, n.text);
        QFont b = top->font(0);
        b.setBold(true);
        top->setFont(0, b);
        for (const MapNode &c : n.children) {
            fill(top, c);
        }
        top->setExpanded(first || open.contains(n.text));
        for (int j = 0; j < top->childCount(); j++) {
            top->child(j)->setExpanded(open.contains(n.text + "/" + top->child(j)->text(0)));
        }
    }
}
