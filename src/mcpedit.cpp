// mcpedit.cpp — StudioTools' tools that change the project (mcptools.h, docs/ai.md): files,
// forms and tests. A change is a file's whole new text. It waits in the AI Changes page
// (changereview.h) until the user accepts it, unless they turned asking off for this
// project; it is made as one Undo step where the file is open.
#include "mcptools.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QRegularExpression>
#include <QSettings>
#include <QStatusBar>
#include <QTabWidget>
#include <QTextBlock>
#include <QTimer>

#include "apptests.h"
#include "codeeditor.h"
#include "consoleview.h"
#include "form.h"
#include "formcode.h"
#include "formdesigner.h"
#include "mainwindow.h"
#include "mcpschema.h"
#include "nativebuild.h"
#include "project.h"
#include "projectsettings.h"
#include "testspanel.h"
#include "screencheck.h"
#include "textdiff.h"
#include "theme.h"

namespace
{
constexpr int kWaitMs = 45000; // many programs give a tool a minute
constexpr int kMaxText = 1024 * 1024;
constexpr int kMaxKept = 100;

bool isForm(const QString &rel)
{
    return rel.startsWith("forms/") && rel.endsWith(".form");
}
// A form's text without how far the designer's preview is scrolled (looking isn't a
// change), written as the designer writes it. Other text as it is.
QString normal(const QString &rel, const QString &text)
{
    Form f;
    QString err;
    if (!isForm(rel) || !Form::fromJson(text.toUtf8(), &f, &err)) {
        return text;
    }
    f.previewScroll.clear();
    f.previewDetails.clear();
    return QString::fromUtf8(f.toJson());
}
} // namespace

// ---- Asking ------------------------------------------------------------------------------

// The projects whose files AI programs may change without asking, by folder.
bool StudioTools::asksFirst() const
{
    return !QSettings()
                .value("ai/changeWithoutAsking")
                .toStringList()
                .contains(QDir(w_->project_.dir).canonicalPath());
}

void StudioTools::setAsksFirst(bool ask)
{
    if (!w_->project_.isOpen()) {
        return;
    }
    QString dir = QDir(w_->project_.dir).canonicalPath();
    QStringList l = QSettings().value("ai/changeWithoutAsking").toStringList();
    l.removeAll(dir);
    if (!ask) {
        l << dir;
    }
    QSettings().setValue("ai/changeWithoutAsking", l);
    if (review_) {
        review_->setAsk(ask);
    }
}

// ---- The changes ----------------------------------------------------------------------

void StudioTools::forgetOtherProject()
{
    if (changesDir_ == w_->project_.dir) {
        return;
    }
    for (AiChange &c : changes_) {
        if (c.state == AiChange::Waiting) {
            c.state = AiChange::Declined;
            c.note = tr("The user opened another project.");
            finish(c);
        }
    }
    changes_.clear();
    changesDir_ = w_->project_.dir;
}

const QList<AiChange> &StudioTools::changes()
{
    forgetOtherProject();
    return changes_;
}

AiChange *StudioTools::findChange(int id)
{
    forgetOtherProject();
    for (AiChange &c : changes_) {
        if (c.id == id) {
            return &c;
        }
    }
    return nullptr;
}

int StudioTools::waiting() const
{
    int n = 0;
    for (const AiChange &c : changes_) {
        n += c.state == AiChange::Waiting;
    }
    return n;
}

void StudioTools::refreshReview(int select)
{
    emit changesChanged();
    if (review_) {
        review_->setAsk(asksFirst());
        review_->setChanges(changes_, select);
        w_->tabs_->setTabText(w_->tabs_->indexOf(review_),
                              waiting() ? tr("AI Changes (%1)").arg(waiting()) : tr("AI Changes"));
    }
}

void StudioTools::showChanges()
{
    if (!w_->project_.isOpen()) {
        return;
    }
    forgetOtherProject();
    if (!review_) {
        review_ = new ChangeReview;
        connect(review_, &ChangeReview::decided, this, &StudioTools::decide);
        connect(review_, &ChangeReview::acceptAll, this, &StudioTools::acceptAll);
        connect(review_, &ChangeReview::undoRequested, this, &StudioTools::undoChange);
        connect(review_, &ChangeReview::askChanged, this, &StudioTools::setAsksFirst);
        // the page was closed: what still waited is declined
        connect(review_, &QObject::destroyed, this, [this]() {
            for (AiChange &c : changes_) {
                if (c.state == AiChange::Waiting) {
                    c.state = AiChange::Declined;
                    c.note = tr("The user closed the change without accepting it.");
                    finish(c);
                }
            }
        });
        w_->tabs_->addTab(review_, Theme::icon(Theme::Check), tr("AI Changes"));
    }
    refreshReview();
    w_->showTab(review_);
    review_->setFocus();
}

QString StudioTools::refusal(const QString &rel, QString *abs) const
{
    if (!w_->project_.isOpen()) {
        return tr("No project is open in Almanac Studio. Ask the user to open or make one.");
    }
    if (!insideProject(rel, abs)) {
        return tr("\"%1\" is outside the project.").arg(rel);
    }
    const QStringList parts = QDir(w_->project_.dir).relativeFilePath(*abs).split('/');
    for (const QString &p : parts) {
        if (p.startsWith('.')) {
            return tr("%1 is hidden: hidden files and folders are not the app's.").arg(rel);
        }
    }
    if (parts.first() == "build" || parts.first() == "target") {
        return tr("%1 is build output: it is made again by each build.").arg(rel);
    }
    if (QFileInfo(*abs).isDir()) {
        return tr("%1 is a folder.").arg(rel);
    }
    // the code Studio writes from a form
    for (const QString &f : QDir(w_->project_.path("forms")).entryList({"*.form"}, QDir::Files)) {
        if (formCodeFiles(w_->project_.lang, QFileInfo(f).completeBaseName())
                .contains(parts.join('/'))) {
            return tr("%1 is written by Studio from forms/%2: change the form with form_edit.")
                .arg(rel, f);
        }
    }
    QFile lua(*abs);
    if (rel.startsWith("forms/") && rel.endsWith(".lua") && lua.open(QIODevice::ReadOnly) &&
        Form::isGenerated(lua.read(1024))) {
        return tr("%1 is a form from an older Studio: ask the user to open it and save it once, "
                  "then use "
                  "form_edit.")
            .arg(rel);
    }
    // the same file with unsaved changes somewhere it can't be merged with
    if (*abs == QDir::cleanPath(w_->project_.path("manifest.json"))) {
        for (int i = 0; i < w_->tabs_->count(); i++) {
            auto *s = qobject_cast<ProjectSettings *>(w_->tabs_->widget(i));
            if (s && s->isModified()) {
                return tr("Project Settings has unsaved changes: ask the user to save them first.");
            }
        }
    }
    if (CodeEditor *ed = isForm(rel) ? w_->editorFor(rel) : nullptr; ed && ed->isModified()) {
        return tr("%1 is open as text with unsaved changes: ask the user to save it first.")
            .arg(rel);
    }
    return QString();
}

QString StudioTools::latestText(const QString &rel, const QString &abs, bool *exists, bool *ok)
{
    forgetOtherProject();
    *exists = QFileInfo::exists(abs);
    for (const AiChange &c : changes_) {
        if (c.rel == rel && c.state == AiChange::Waiting) {
            *ok = true;
            return c.after;
        }
    }
    bool unsaved;
    *ok = true;
    return *exists ? currentText(rel, abs, &unsaved, ok) : QString();
}

void StudioTools::propose(const QString &rel, const QString &text, const QString &why,
                          const QString &extra, McpReply reply)
{
    QString abs, no = refusal(rel, &abs);
    if (no.isEmpty()) {
        no = aiRefusal(rel, &abs);
    }
    if (no.isEmpty() && text.size() > kMaxText) {
        no = tr("That is too long for one file here (1 MB at most).");
    }
    if (no.isEmpty() && text.contains(QChar(0))) {
        no = tr("Only text files can be written.");
    }
    Form form;
    QString err;
    if (no.isEmpty() && isForm(rel) && !Form::fromJson(text.toUtf8(), &form, &err)) {
        no = err;
    }
    if (no.isEmpty() && isForm(rel) && !Form::validFormName(QFileInfo(rel).completeBaseName())) {
        no = tr("A form's name uses a-z, 0-9 and _.");
    }
    if (!no.isEmpty()) {
        reply(McpServer::error(no));
        return;
    }
    forgetOtherProject();
    QString who =
        server_->callingClient().isEmpty() ? tr("An AI program") : server_->callingClient();
    QString after = normal(rel, text);

    // another change to a file that has one waiting: they become one
    AiChange *c = nullptr;
    for (AiChange &o : changes_) {
        if (o.rel == rel && o.state == AiChange::Waiting) {
            c = &o;
        }
    }
    if (c && c->who != who) {
        reply(McpServer::error(
            tr("A change to %1 from %2 waits for the user's decision.").arg(rel, c->who)));
        return;
    }
    if (c) {
        c->after = after;
        if (!why.isEmpty() && !c->why.contains(why)) {
            c->why += (c->why.isEmpty() ? "" : "\n") + why;
        }
    } else {
        AiChange n;
        n.rel = rel;
        n.who = who;
        n.why = why;
        n.after = after;
        n.isNew = !QFileInfo::exists(abs);
        bool unsaved, ok = true;
        n.before = n.isNew ? QString() : normal(rel, currentText(rel, abs, &unsaved, &ok));
        if (!ok) {
            reply(McpServer::error(tr("%1 is not a text file.").arg(rel)));
            return;
        }
        if (!n.isNew && n.before == n.after) {
            reply(McpServer::text(tr("%1 is already like that: nothing to change.").arg(rel)));
            return;
        }
        n.id = nextChange_++;
        for (int i = 0; i < changes_.size() && changes_.size() >= kMaxKept; i++) {
            if (changes_[i].state != AiChange::Waiting) {
                changes_.removeAt(i--);
            }
        }
        changes_.append(n);
        c = &changes_.last();
    }
    diffHunks(diffLines(c->before, c->after), 0, &c->added, &c->removed);
    if (c->isNew) {
        c->removed = 0;
    }
    int id = c->id;
    waiters_.append({id, reply, extra});
    if (!asksFirst()) {
        decide(id, true);
        return;
    }
    bool first = true; // the page comes to the front; later ones only join its list
    for (const AiChange &o : changes_) {
        first = first && (o.id == id || o.state != AiChange::Waiting);
    }
    if (!review_ || first) {
        showChanges();
    } else {
        refreshReview();
    }
    w_->statusBar()->showMessage(tr("%1 wants to change %2: see AI Changes.").arg(who, rel), 10000);
    QApplication::alert(w_);
    if (server_->callingIsPatient()) {
        return;
    }
    QTimer::singleShot(kWaitMs, this, [this, id, reply]() {
        AiChange *c = findChange(id);
        if (c && c->state == AiChange::Waiting) {
            reply(McpServer::text(
                tr("Change %1 (%2) still waits for the user to accept or decline it. Call "
                   "changes to wait for the answer, or go on with something else.")
                    .arg(id)
                    .arg(c->rel)));
        }
    });
}

QString StudioTools::answer(const AiChange &c) const
{
    switch (c.state) {
    case AiChange::Waiting:
        return tr("waits for the user");
    case AiChange::Accepted:
        return c.note.isEmpty() ? tr("made") : tr("made. %1").arg(c.note);
    case AiChange::Declined:
        return c.note.isEmpty() ? tr("the user declined it")
                                : tr("the user declined it: %1").arg(c.note);
    case AiChange::Undone:
        return tr("made, then undone by the user");
    default:
        return tr("not made: %1").arg(c.note);
    }
}

void StudioTools::finish(AiChange &c)
{
    QList<Waiter> mine;
    for (int i = 0; i < waiters_.size(); i++) {
        if (waiters_[i].id == c.id) {
            mine << waiters_.takeAt(i--);
        }
    }
    QString text = tr("Change %1, %2 (+%3 -%4): %5.")
                       .arg(QString::number(c.id), c.rel, QString::number(c.added),
                            QString::number(c.removed), answer(c));
    QString problems = c.state == AiChange::Accepted ? problemsText(c.rel) : QString();
    for (const Waiter &w : mine) {
        QString t = text;
        if (c.state == AiChange::Accepted && !w.extra.isEmpty()) {
            t += "\n" + w.extra;
        }
        if (!problems.isEmpty()) {
            t += "\n" + tr("Problems in this file now:") + "\n" + problems;
        }
        w.reply(McpServer::text(t, c.state == AiChange::Failed));
    }
}

void StudioTools::decide(int id, bool accept, const QString &comment)
{
    AiChange *c = findChange(id);
    if (!c || c->state != AiChange::Waiting) {
        return;
    }
    if (!accept) {
        c->state = AiChange::Declined;
        c->note = comment;
    } else {
        QString err, abs, no = refusal(c->rel, &abs);
        if (!no.isEmpty()) {
            c->state = AiChange::Failed;
            c->note = no;
        } else if (!putText(c->rel, c->before, !c->isNew, c->after, true, &err)) {
            c->state = AiChange::Failed;
            c->note = err;
        } else {
            c->state = AiChange::Accepted;
            c->note = err; // what else it changed
            w_->console_->addNote(tr("AI (%1) changed %2").arg(c->who, c->rel));
        }
    }
    finish(*c);
    refreshReview();
}

void StudioTools::acceptAll()
{
    QList<int> ids;
    for (const AiChange &c : changes()) {
        if (c.state == AiChange::Waiting) {
            ids << c.id;
        }
    }
    for (int id : ids) {
        decide(id, true);
    }
}

bool StudioTools::undoChange(int id)
{
    AiChange *c = findChange(id);
    if (!c || c->state != AiChange::Accepted) {
        return false;
    }
    QString err;
    bool ok = putText(c->rel, c->after, true, c->before, !c->isNew, &err);
    if (ok) {
        c->state = AiChange::Undone;
        c->note.clear();
        w_->console_->addNote(tr("Undid the AI's change to %1").arg(c->rel));
    } else {
        w_->statusBar()->showMessage(tr("Not undone: %1").arg(err), 8000);
    }
    refreshReview();
    return ok;
}

bool StudioTools::writeNow(const QString &rel, const QString &text, QString *error)
{
    QString abs;
    const QString no = refusal(rel, &abs);
    if (!no.isEmpty()) {
        *error = no.section(": ", 0, 0); // what follows is for AI programs
        return false;
    }
    bool unsaved = false, ok = true;
    const bool there = QFileInfo::exists(abs);
    const QString before = there ? normal(rel, currentText(rel, abs, &unsaved, &ok)) : QString();
    if (!ok) {
        *error = tr("%1 is not a text file").arg(rel);
        return false;
    }
    if (there && before == normal(rel, text)) {
        return true;
    }
    return putText(rel, before, there, normal(rel, text), true, error);
}

// On success *error holds what else was changed (a form's code files), if anything.
bool StudioTools::putText(const QString &rel, const QString &from, bool wasThere, const QString &to,
                          bool there, QString *error)
{
    const Project &p = w_->project_;
    QString abs = QDir::cleanPath(p.path(rel));
    bool unsaved = false, ok = true, exists = QFileInfo::exists(abs);
    if (exists != wasThere) {
        *error = exists ? tr("%1 was made meanwhile; read it again").arg(rel)
                        : tr("%1 is gone").arg(rel);
        return false;
    }
    if (exists && normal(rel, currentText(rel, abs, &unsaved, &ok)) != from) {
        *error = tr("%1 was changed meanwhile; read it again").arg(rel);
        return false;
    }
    QString name = QFileInfo(rel).completeBaseName();
    QStringList notes;

    if (!there) { // undoing a new file: its tabs (nothing in them is unsaved but this) go too
        if (unsaved) {
            *error = tr("%1 has unsaved changes").arg(rel);
            return false;
        }
        w_->closeTabsOf(abs);
        if (!QFile::remove(abs)) {
            *error = tr("cannot remove %1").arg(rel);
            return false;
        }
        if (isForm(rel)) {
            for (const QString &f : formCodeFiles(p.lang, name)) {
                w_->closeTabsOf(p.path(f));
            }
            removeFormCode(p, name);
        }
    } else if (isForm(rel)) {
        Form f;
        if (!Form::fromJson(to.toUtf8(), &f, error)) {
            return false;
        }
        auto *d = qobject_cast<FormDesigner *>(w_->tabOf(abs));
        if (d) { // one step for its Undo
            d->edit([&f](Form &form) { form = f; });
            d->select(-1);
            if (!unsaved && !d->save(error)) {
                return false;
            }
            notes = d->lastNotes();
        } else {
            QDir().mkpath(QFileInfo(abs).path());
            if (!saveForm(p, name, f, error, &notes)) {
                return false;
            }
        }
        w_->reloadFile(rel);
        for (const QString &code : formCodeFiles(p.lang, name)) {
            w_->reloadFile(code);
        }
        for (const char *also : {"CMakeLists.txt", "src/forms/mod.rs", "src/lib.rs"}) {
            if (CodeEditor *ed = w_->editorFor(also); ed && !ed->isModified()) {
                w_->reloadFile(also);
            }
        }
    } else if (CodeEditor *ed = w_->editorFor(rel)) {
        ed->replaceText(to);
        if (!unsaved && !ed->save(error)) { // the user's own unsaved changes stay unsaved
            return false;
        }
    } else {
        QDir().mkpath(QFileInfo(abs).path());
        QFile f(abs);
        QByteArray data = to.toUtf8();
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(data) != data.size()) {
            *error = tr("cannot write %1").arg(rel);
            return false;
        }
    }

    if (rel == "manifest.json" || rel == "icon.pbm") {
        for (int i = 0; i < w_->tabs_->count(); i++) {
            if (auto *s = qobject_cast<ProjectSettings *>(w_->tabs_->widget(i));
                s && !s->isModified()) {
                s->revert();
            }
        }
        Project now;
        QString err;
        if (Project::open(p.dir, &now, &err)) {
            w_->project_ = now;
            w_->updateTitle();
        }
    }
    if (rel.startsWith("tests/")) {
        w_->tests_->refresh();
    }
    w_->refreshProblems();
    *error = notes.join(' ');
    return true;
}

// ---- The tools: files -------------------------------------------------------------------

void StudioTools::addEditTools()
{
    const QJsonObject reason =
        prop("string", "Why, in a few words, for the user who decides about the change");

    server_->addTool(
        {"edit_file", tr("Change a file"),
         "Replaces old_text with new_text in a project file. old_text must be in the file exactly "
         "once (give enough of the lines around it), unless replace_all. Copy it from read_file "
         "without the line numbers. The user may be shown the change to accept or decline first.",
         schema({{"path", prop("string", "Relative to the project, e.g. \"main.lua\"")},
                 {"old_text", prop("string", "The text to replace, exactly as in the file")},
                 {"new_text", prop("string", "The text to put there")},
                 {"replace_all", prop("boolean", "Replace every place old_text is")},
                 {"reason", reason}},
                {"path", "old_text", "new_text"}),
         false, false, [this](const QJsonObject &a, McpReply reply) {
             QString rel = QDir::cleanPath(QDir::fromNativeSeparators(a.value("path").toString())),
                     abs;
             QString no = refusal(rel, &abs);
             if (no.isEmpty()) {
                 no = aiRefusal(rel, &abs);
             }
             if (!no.isEmpty()) {
                 reply(McpServer::error(no));
                 return;
             }
             bool exists, ok;
             QString text = latestText(rel, abs, &exists, &ok);
             if (!ok || (!exists && text.isEmpty())) {
                 reply(McpServer::error(ok ? tr("There is no %1 in the project.").arg(rel)
                                           : tr("%1 is not a text file.").arg(rel)));
                 return;
             }
             QString from = a.value("old_text").toString(), to = a.value("new_text").toString();
             if (text.contains("\r\n") && !from.contains('\r')) { // a file from Windows
                 from.replace("\n", "\r\n");
                 to.replace("\n", "\r\n");
             }
             int n = from.isEmpty() ? 0 : text.count(from);
             if (n == 0 || (n > 1 && !a.value("replace_all").toBool())) {
                 reply(McpServer::error(
                     n == 0
                         ? tr("old_text was not found in %1. Read the file again and copy the text "
                              "exactly, with its spaces.")
                               .arg(rel)
                         : tr("old_text is in %1 %2 times: give more of the text around it, or "
                              "replace_all.")
                               .arg(rel)
                               .arg(n)));
                 return;
             }
             propose(rel, text.replace(from, to), a.value("reason").toString().trimmed(), QString(),
                     reply);
         }});

    server_->addTool(
        {"write_file", tr("Write a file"),
         "Writes a whole text file in the project: a new one, or in place of all that an existing "
         "one "
         "holds (edit_file is better for a small change). Folders are made as needed. The user may "
         "be "
         "shown the change to accept or decline first.",
         schema({{"path", prop("string", "Relative to the project, e.g. \"lib/scores.lua\"")},
                 {"content", prop("string", "The file's whole text")},
                 {"reason", reason}},
                {"path", "content"}),
         false, true, [this](const QJsonObject &a, McpReply reply) {
             propose(QDir::cleanPath(QDir::fromNativeSeparators(a.value("path").toString())),
                     a.value("content").toString(), a.value("reason").toString().trimmed(),
                     QString(), reply);
         }});

    server_->addTool(
        {"changes", tr("Changes"),
         "The changes asked for in this project and what the user decided about each. If some "
         "still "
         "wait, this waits up to wait_seconds for the user first.",
         schema({{"wait_seconds", prop("integer", "0 to 50 (default 40)")}}), true, false,
         [this](const QJsonObject &a, McpReply reply) {
             auto say = [this, reply]() {
                 QStringList out;
                 for (const AiChange &c : changes()) {
                     out << QString("%1. %2 (+%3 -%4): %5")
                                .arg(QString::number(c.id), c.rel, QString::number(c.added),
                                     QString::number(c.removed), answer(c));
                 }
                 reply(McpServer::text(out.isEmpty() ? tr("No changes yet.") : out.join('\n')));
             };
             auto waiting = [this]() {
                 for (const AiChange &c : changes()) {
                     if (c.state == AiChange::Waiting) {
                         return true;
                     }
                 }
                 return false;
             };
             int ms = qBound(0, a.value("wait_seconds").toInt(40), 50) * 1000;
             if (ms == 0 || !waiting()) {
                 say();
                 return;
             }
             auto *t = new QTimer(this);
             auto left = std::make_shared<int>(ms);
             connect(t, &QTimer::timeout, this, [t, left, say, waiting]() {
                 *left -= 250;
                 if (*left <= 0 || !waiting()) {
                     t->stop();
                     t->deleteLater();
                     say();
                 }
             });
             t->start(250);
         }});
}

// ---- The tools: forms ---------------------------------------------------------------------

namespace
{
const char *const kPlaceKeys[] = {"x",    "y",   "w",    "h",     "follow_x", "follow_y",
                                  "tabs", "tab", "pane", "split", "side",     "handler"};

const char *typeName(PropType t)
{
    switch (t) {
    case PropType::Int:
        return "integer";
    case PropType::Bool:
        return "boolean";
    case PropType::Items:
        return "list of strings";
    case PropType::IntList:
        return "list of integers";
    case PropType::Bitmap:
        return "bits as hex digits";
    default:
        return "string";
    }
}

// Puts an edit's fields on a control's JSON (form.h's file format); false and *error for
// one it doesn't have (the file format would quietly skip it).
bool putFields(QJsonObject *control, const QJsonObject &edit, QString *error)
{
    const KindDef *k = findKind(control->value("kind").toString());
    QJsonObject props = control->value("props").toObject();
    QJsonObject given = edit.value("props").toObject();
    for (auto it = edit.begin(); it != edit.end(); ++it) {
        if (it.key() == "kind" || it.key() == "name" || it.key() == "new_name" ||
            it.key() == "props") {
            continue;
        }
        bool place = false;
        for (const char *pk : kPlaceKeys) {
            place = place || it.key() == pk;
        }
        if (place) {
            (*control)[it.key()] = it.value();
        } else {
            given[it.key()] = it.value(); // a property given beside x and y: meant the same
        }
    }
    const struct {
        const char *key;
        QStringList values;
    } follows[] = {{"follow_x", {"", "left", "right", "fill"}},
                   {"follow_y", {"", "top", "bottom", "fill"}}};
    for (const auto &f : follows) {
        if (!f.values.contains(control->value(f.key).toString())) {
            *error = QObject::tr("%1 is one of: %2.").arg(f.key, f.values.mid(1).join(", "));
            return false;
        }
    }
    for (auto it = given.begin(); it != given.end(); ++it) {
        const PropDef *def = nullptr;
        QStringList names;
        for (const PropDef &p : k->props) {
            names << p.key;
            if (p.key == it.key()) {
                def = &p;
            }
        }
        if (!def) {
            *error = QObject::tr("A %1 has no \"%2\". It has: %3.")
                         .arg(k->kind, it.key(), names.join(", "));
            return false;
        }
        bool list = def->type == PropType::Items || def->type == PropType::IntList;
        bool right = def->type == PropType::Int    ? it.value().isDouble()
                     : def->type == PropType::Bool ? it.value().isBool()
                     : list                        ? it.value().isArray()
                                                   : it.value().isString();
        if (!right) {
            *error =
                QObject::tr("%1's \"%2\" is a %3.").arg(k->kind, it.key(), typeName(def->type));
            return false;
        }
        if (def->type == PropType::Choice && !def->choices.contains(it.value().toString())) {
            *error = QObject::tr("%1's \"%2\" is one of: %3.")
                         .arg(k->kind, it.key(), def->choices.join(", "));
            return false;
        }
        if (def->type == PropType::Int && def->max > def->min &&
            (it.value().toInt() < def->min || it.value().toInt() > def->max)) {
            *error = QObject::tr("%1's \"%2\" is %3 to %4.")
                         .arg(k->kind, it.key())
                         .arg(def->min)
                         .arg(def->max);
            return false;
        }
        props[it.key()] = it.value();
    }
    if (!props.isEmpty()) {
        (*control)["props"] = props;
    }
    return true;
}

// What the app's code gives each control, for a tool's answer.
QString handlerList(const Form &f)
{
    QStringList out;
    for (const FormControl &c : f.controls) {
        if (const EventDef *e = eventFor(c.kind)) {
            out << QString("%1 -> %2(%3)")
                       .arg(c.name, c.handlerName(),
                            !e->value    ? ""
                            : e->boolean ? "on"
                                         : "value");
        }
    }
    return out.join('\n');
}
} // namespace

void StudioTools::addFormTools()
{
    server_->addTool(
        {"form_controls", tr("Form controls"),
         "The kinds of control a form can have. With no argument: their names. kind: one kind's "
         "default size, event and properties, with their types, choices and defaults.",
         schema({{"kind", prop("string", "e.g. \"button\"")}}), true, false,
         [](const QJsonObject &a, McpReply reply) {
             QString kind = a.value("kind").toString();
             if (kind.isEmpty()) {
                 QStringList out;
                 for (const KindDef &k : formKinds()) {
                     out << QString("%1 — %2").arg(k.kind, k.label);
                 }
                 reply(McpServer::text(out.join('\n')));
                 return;
             }
             const KindDef *k = findKind(kind);
             if (!k) {
                 reply(McpServer::error(
                     tr("No control kind \"%1\": form_controls with no argument lists "
                        "them.")
                         .arg(kind)));
                 return;
             }
             QJsonArray props;
             for (const PropDef &p : k->props) {
                 QJsonObject o{{"key", p.key}, {"type", typeName(p.type)}, {"label", p.label}};
                 if (p.def.isValid()) {
                     o["default"] =
                         p.type == PropType::Bitmap
                             ? QJsonValue(QString::fromLatin1(p.def.toByteArray().toHex()))
                             : QJsonValue::fromVariant(p.def);
                 }
                 if (p.type == PropType::Choice) {
                     o["choices"] = QJsonArray::fromStringList(p.choices);
                 }
                 if (p.max > p.min) {
                     o["min"] = p.min;
                     o["max"] = p.max;
                 }
                 props.append(o);
             }
             QJsonObject o{{"kind", k->kind}, {"label", k->label}, {"props", props}};
             if (k->textSized) {
                 o["default_size"] = "fits its text";
             } else {
                 o["default_size"] = QString("%1 x %2").arg(k->size.width()).arg(k->size.height());
             }
             const EventDef *e = eventFor(k->kind);
             o["event"] = !e           ? QString("none")
                          : !e->value  ? QString("%1()").arg(e->verb)
                          : e->boolean ? QString("%1(on)").arg(e->verb)
                                       : QString("%1(value)").arg(e->verb);
             reply(json(o));
         }});

    server_->addTool(
        {"form_read", tr("Read a form"),
         "A form made in Studio's designer: its title, its controls (name, kind, place in the 240 "
         "x "
         "240 app area, properties), the handler each control calls in the app's code, and its "
         "problems. project_info lists the forms.",
         schema({{"form", prop("string", "The form's name: \"main\" for forms/main.form")}},
                {"form"}),
         true, false, [this](const QJsonObject &a, McpReply reply) {
             QString name = a.value("form").toString(), rel = "forms/" + name + ".form", abs;
             bool exists = false, ok = false;
             QString text;
             if (Form::validFormName(name) && aiRefusal(rel, &abs).isEmpty()) {
                 text = latestText(rel, abs, &exists, &ok);
             }
             if (text.isEmpty()) {
                 reply(McpServer::error(tr("There is no form \"%1\" in the project.").arg(name)));
                 return;
             }
             Form f;
             QString err;
             if (!Form::fromJson(text.toUtf8(), &f, &err)) {
                 reply(McpServer::error(err));
                 return;
             }
             QString handlers = handlerList(f), out = normal(rel, text);
             if (!handlers.isEmpty()) {
                 out += "\n" +
                        tr("Handlers (control -> function in %1):").arg(handlerFile(w_->project_)) +
                        "\n" + handlers;
             }
             if (QStringList bad = f.problems() + screenIssues(f, w_->anyScreen());
                 !bad.isEmpty()) {
                 out += "\n" + tr("Problems:") + "\n" + bad.join('\n');
             }
             reply(McpServer::text(out));
         }});

    auto list = [](const QString &what) {
        return QJsonObject{
            {"type", "array"}, {"description", what}, {"items", QJsonObject{{"type", "object"}}}};
    };
    server_->addTool(
        {"form_edit", tr("Change a form"),
         "Changes a form made in Studio's designer, or makes a new one, and writes its code. "
         "Places are "
         "in the 240 x 240 app area. A control's fields: name (A-Z, 0-9, _), x, y, w, h, follow_x "
         "(right or fill) and follow_y (bottom or fill) for bigger screens, tabs and tab (the tab "
         "row it "
         "is on), pane (the scroll pane it is in), split and side, handler, and props (see "
         "form_controls). All in one call is one change. The user may be shown it to accept first.",
         schema(
             {{"form", prop("string", "The form's name: \"main\" for forms/main.form")},
              {"new", prop("boolean", "Make the form")},
              {"title", prop("string", "The form's title")},
              {"add",
               list("Controls to add: {kind, x, y, and any other field}. Without name, w or h "
                    "they get the usual ones")},
              {"change",
               list("Controls to change: {name, and the fields to change}; new_name renames it")},
              {"remove", QJsonObject{{"type", "array"},
                                     {"description", "Names of the controls to take away"},
                                     {"items", QJsonObject{{"type", "string"}}}}},
              {"reason", prop("string", "Why, in a few words, for the user who decides")}},
             {"form"}),
         false, false, [this](const QJsonObject &a, McpReply reply) {
             QString name = a.value("form").toString(), rel = "forms/" + name + ".form", abs;
             QString no = !Form::validFormName(name) ? tr("A form's name uses a-z, 0-9 and _.")
                                                     : refusal(rel, &abs);
             if (no.isEmpty()) {
                 no = aiRefusal(rel, &abs);
             }
             if (!no.isEmpty()) {
                 reply(McpServer::error(no));
                 return;
             }
             bool exists, ok, make = a.value("new").toBool();
             QString text = latestText(rel, abs, &exists, &ok), err;
             if (make && (!text.isEmpty() ||
                          QFileInfo::exists(w_->project_.path("forms/" + name + ".lua")))) {
                 reply(McpServer::error(tr("There is a form \"%1\" already.").arg(name)));
                 return;
             }
             if (!make && text.isEmpty()) {
                 reply(McpServer::error(
                     tr("There is no form \"%1\" in the project; new: true makes it.").arg(name)));
                 return;
             }
             Form f;
             f.title = w_->project_.name;
             if (!make && !Form::fromJson(text.toUtf8(), &f, &err)) {
                 reply(McpServer::error(err));
                 return;
             }
             if (a.contains("title")) {
                 f.title = a.value("title").toString();
             }
             for (const QJsonValue &v : a.value("remove").toArray()) {
                 int i = f.indexOf(v.toString());
                 if (i < 0) {
                     reply(McpServer::error(tr("The form has no control %1.").arg(v.toString())));
                     return;
                 }
                 f.controls.removeAt(i);
             }
             // One control at a time through the file format's fields, which checks them.
             auto edit = [&err](Form &form, int i, const QJsonObject &e) {
                 QJsonObject root = QJsonDocument::fromJson(form.toJson()).object();
                 QJsonArray all = root["controls"].toArray();
                 QJsonObject o = all[i].toObject();
                 QString was = o.value("name").toString(), now = e.value("new_name").toString(was);
                 if (!putFields(&o, e, &err)) {
                     err = was + ": " + err;
                     return false;
                 }
                 o["name"] = now;
                 all[i] = o;
                 if (now != was) {
                     if (form.indexOf(now) >= 0) {
                         err = tr("Two controls can't both be called %1.").arg(now);
                         return false;
                     }
                     for (int j = 0; j < all.size(); j++) { // the controls on it or in it follow
                         QJsonObject x = all[j].toObject();
                         for (const char *k : {"tabs", "pane", "split"}) {
                             if (x.value(k).toString() == was) {
                                 x[k] = now;
                             }
                         }
                         all[j] = x;
                     }
                 }
                 root["controls"] = all;
                 return Form::fromJson(QJsonDocument(root).toJson(), &form, &err);
             };
             for (const QJsonValue &v : a.value("change").toArray()) {
                 QJsonObject e = v.toObject();
                 int i = f.indexOf(e.value("name").toString());
                 if (i < 0) {
                     reply(McpServer::error(
                         tr("The form has no control \"%1\".").arg(e.value("name").toString())));
                     return;
                 }
                 if (!edit(f, i, e)) {
                     reply(McpServer::error(err));
                     return;
                 }
             }
             for (const QJsonValue &v : a.value("add").toArray()) {
                 QJsonObject e = v.toObject();
                 if (!findKind(e.value("kind").toString())) {
                     reply(McpServer::error(tr("No control kind \"%1\": form_controls lists them.")
                                                .arg(e.value("kind").toString())));
                     return;
                 }
                 FormControl c = f.make(e.value("kind").toString(), QPoint(0, 0));
                 if (e.contains("name")) {
                     e["new_name"] = e.value("name");
                 }
                 f.controls.append(c);
                 int i = f.controls.size() - 1;
                 if (!edit(f, i, e)) {
                     reply(McpServer::error(err));
                     return;
                 }
                 QSize usual = Form::defaultSize(f.controls[i]); // for the text it has now
                 if (!e.contains("w")) {
                     f.controls[i].r.setWidth(usual.width());
                 }
                 if (!e.contains("h")) {
                     f.controls[i].r.setHeight(usual.height());
                 }
             }
             QString extra;
             if (!handlerList(f).isEmpty()) {
                 extra = tr("Handlers (control -> function to write in %1):")
                             .arg(handlerFile(w_->project_)) +
                         "\n" + handlerList(f);
             }
             if (make) {
                 extra += (extra.isEmpty() ? "" : "\n") + wiringHint(w_->project_.lang, name);
             }
             if (QStringList bad = f.problems() + screenIssues(f, w_->anyScreen());
                 !bad.isEmpty()) {
                 extra += (extra.isEmpty() ? "" : "\n") + tr("Problems:") + "\n" + bad.join('\n');
             }
             propose(rel, QString::fromUtf8(f.toJson()), a.value("reason").toString().trimmed(),
                     extra, reply);
         }});

    server_->addTool(
        {"every_screen", tr("On every screen"),
         "Pictures of a form (or, with no form, of the app's first screen) on every screen an "
         "Almanac may "
         "have, in mono and in color, and for a form what won't look right: cut text, controls "
         "that don't "
         "follow a bigger screen, overlaps. The app itself isn't disturbed. A C or Rust app's "
         "first screen "
         "is as last built.",
         schema({{"form", prop("string", "The form's name: \"main\" for forms/main.form")}}), true,
         false, [this](const QJsonObject &a, McpReply reply) {
             if (!w_->project_.isOpen()) {
                 reply(McpServer::error(tr("No project is open in Almanac Studio.")));
                 return;
             }
             QString name = a.value("form").toString(), abs, text;
             Form f;
             if (!name.isEmpty()) {
                 QString rel = "forms/" + name + ".form", err;
                 bool unsaved, ok = false;
                 if (Form::validFormName(name) && aiRefusal(rel, &abs).isEmpty() &&
                     QFileInfo::exists(abs)) {
                     text = currentText(rel, abs, &unsaved, &ok);
                 }
                 if (!ok || !Form::fromJson(text.toUtf8(), &f, &err)) {
                     reply(McpServer::error(
                         ok ? err : tr("There is no form \"%1\" in the project.").arg(name)));
                     return;
                 }
             }
             auto *d = new ScreenDrawer(this);
             if (w_->tests_) { // the same program the tests run (Studio itself)
                 d->setProgram(w_->tests_->runner()->program());
             }
             bool any = w_->anyScreen();
             connect(d, &ScreenDrawer::done, this, [d, f, name, any, reply]() {
                 QStringList issues =
                     name.isEmpty() ? QStringList() : f.problems() + screenIssues(f, any);
                 QJsonObject r = McpServer::text(
                     (any ? tr("The app uses the whole app area of a bigger screen.")
                          : tr("The app keeps to 240 x 240 on a bigger screen (its manifest has no "
                               "\"screen\": \"any\").")) +
                     (name.isEmpty()     ? QString()
                      : issues.isEmpty() ? "\n" + tr("No problems found.")
                                         : "\n" + tr("Problems:") + "\n" + issues.join('\n')));
                 QJsonArray content = r["content"].toArray();
                 for (int i = 0; i < d->pictures().size(); i++) {
                     const ScreenPicture &p = d->pictures()[i];
                     QString label =
                         screenKinds()[i].label + (p.error.isEmpty() ? QString() : ": " + p.error);
                     const QJsonArray part =
                         (p.image.isNull() ? McpServer::text(label)
                                           : McpServer::image(p.image, label))["content"]
                             .toArray();
                     for (const QJsonValue &v : part) {
                         content.append(v);
                     }
                 }
                 r["content"] = content;
                 reply(r);
                 d->deleteLater();
             });
             if (name.isEmpty()) {
                 d->drawApp(w_->project_);
             } else {
                 d->drawForm(f, name, w_->project_);
             }
         }});
}

// ---- The tools: tests ----------------------------------------------------------------------

namespace
{
// The pictures a test's checks compare with ("check NAME", $THEME either way).
QStringList testPictures(const Project &p, const QString &test)
{
    QStringList out;
    QFile f(testScript(p, test));
    if (!f.open(QIODevice::ReadOnly)) {
        return out;
    }
    static const QRegularExpression check("^\\s*check\\s+(\\S+)");
    for (const QString &l : QString::fromUtf8(f.readAll()).split('\n')) {
        auto m = check.match(l);
        if (m.hasMatch()) {
            for (const char *theme : {"mono", "color"}) {
                QString n = QString(m.captured(1)).replace("$THEME", theme);
                if (!out.contains(n)) {
                    out << n;
                }
            }
        }
    }
    return out;
}
} // namespace

void StudioTools::addTestTools()
{
    server_->addTool(
        {"tests", tr("The app's tests"),
         "The app's tests: scripts in tests/ that use the app and compare its screen with pictures "
         "in "
         "tests/ref/. Read or write them as files (tests/<name>.txt); the guide's testing.md has "
         "the "
         "commands.",
         schema(), true, false, [this](const QJsonObject &, McpReply reply) {
             if (!w_->project_.isOpen()) {
                 reply(McpServer::error(tr("No project is open in Almanac Studio.")));
                 return;
             }
             QStringList out;
             for (const QString &t : listTests(w_->project_)) {
                 QStringList have;
                 for (const QString &n : testPictures(w_->project_, t)) {
                     if (QFileInfo::exists(testRefDir(w_->project_) + "/" + n + ".png")) {
                         have << n;
                     }
                 }
                 out << QString("%1: %2").arg(
                     t, have.isEmpty()
                            ? tr("no pictures yet (run_tests with make_pictures makes them)")
                            : tr("pictures %1").arg(have.join(", ")));
             }
             reply(McpServer::text(out.isEmpty() ? tr("The project has no tests yet.")
                                                 : out.join('\n')));
         }});

    server_->addTool(
        {"run_tests", tr("Run the tests"),
         "Runs the app's tests, each on a fresh simulated device, and answers with what passed "
         "and, for "
         "a failed check, where and what the screen showed. make_pictures: saves the pictures of a "
         "test "
         "that has none yet, for you and the user to look at (read_file shows them); only the user "
         "replaces pictures that are there, in the Tests panel.",
         schema({{"names", QJsonObject{{"type", "array"},
                                       {"description", "The tests to run (default all)"},
                                       {"items", QJsonObject{{"type", "string"}}}}},
                 {"make_pictures", prop("boolean", "Save the pictures of tests that have none")}}),
         false, false, [this](const QJsonObject &a, McpReply reply) {
             if (!w_->project_.isOpen()) {
                 reply(McpServer::error(tr("No project is open in Almanac Studio.")));
                 return;
             }
             if (w_->project_.plugin) {
                 auto once = std::make_shared<QMetaObject::Connection>();
                 *once = connect(w_, &MainWindow::pluginTestsDone, this,
                                 [once, reply](int failed, const QString &output) {
                                     QObject::disconnect(*once);
                                     reply(failed ? McpServer::error(output) : McpServer::text(output));
                                 });
                 w_->runPluginTests();
                 return;
             }
             const QStringList all = listTests(w_->project_);
             QStringList names;
             for (const QJsonValue &v : a.value("names").toArray()) {
                 names << v.toString();
                 if (!all.contains(names.last())) {
                     reply(McpServer::error(tr("There is no test \"%1\".").arg(names.last())));
                     return;
                 }
             }
             if (names.isEmpty()) {
                 names = all;
             }
             if (names.isEmpty()) {
                 reply(McpServer::error(tr("The project has no tests yet.")));
                 return;
             }
             bool make = a.value("make_pictures").toBool();
             for (const QString &t : make ? names : QStringList()) {
                 for (const QString &n : testPictures(w_->project_, t)) {
                     if (QFileInfo::exists(testRefDir(w_->project_) + "/" + n + ".png")) {
                         reply(McpServer::error(
                             tr("Test %1 has pictures already (%2): only the user replaces "
                                "them, in the Tests panel.")
                                 .arg(t, n)));
                         return;
                     }
                 }
             }
             if (w_->tests_->runner()->isRunning() || w_->build_->isRunning()) {
                 reply(
                     McpServer::error(tr("Studio is running tests or building: try again soon.")));
                 return;
             }
             struct State {
                 QList<QMetaObject::Connection> links;
                 QStringList lines;
                 QJsonArray picture; // the first failed check's screen
                 int failed = 0;
                 bool done = false;
             };
             auto st = std::make_shared<State>();
             auto finish = [st, reply](const QString &head) {
                 if (st->done) {
                     return;
                 }
                 st->done = true;
                 for (const auto &l : st->links) {
                     QObject::disconnect(l);
                 }
                 QJsonObject r =
                     McpServer::text((QStringList{head} + st->lines).join('\n'), st->failed > 0);
                 QJsonArray content = r["content"].toArray();
                 for (const QJsonValue &v : st->picture) {
                     content.append(v);
                 }
                 r["content"] = content;
                 reply(r);
             };
             st->links << connect(
                 w_->tests_->runner(), &TestRunner::testFinished, this, [st](const TestResult &r) {
                     auto slower = [&]() {
                         for (const SlowStep &s : r.slower) {
                             QString at = s.line ? QString("tests/%1.txt:%2: ").arg(r.name).arg(s.line)
                                                 : QString();
                             st->lines << "  " + at + slowText(s);
                         }
                     };
                     if (r.failed == 0) {
                         st->lines << QString("%1: %2").arg(r.name, r.updated ? tr("pictures saved")
                                                                              : tr("passed"));
                         slower();
                         return;
                     }
                     st->failed++;
                     st->lines << QString("%1: %2").arg(r.name, tr("FAILED"));
                     for (const TestFailure &f : r.failures) {
                         st->lines << (f.line ? QString("  tests/%1.txt:%2: %3")
                                                    .arg(r.name)
                                                    .arg(f.line)
                                                    .arg(f.message)
                                              : "  " + f.message);
                         QImage seen(f.actual);
                         if (!seen.isNull() && st->picture.isEmpty()) {
                             st->picture = McpServer::image(seen, tr("What %1's line %2 saw:")
                                                                      .arg(r.name)
                                                                      .arg(f.line))["content"]
                                               .toArray();
                         }
                     }
                     slower();
                 });
             st->links << connect(w_->tests_, &TestsPanel::finished, this,
                                  [finish](int passed, int failed) {
                                      finish(tr("%1 passed, %2 failed.").arg(passed).arg(failed));
                                  });
             st->links << connect(
                 w_, &MainWindow::buildFinished, this, [this, st, finish](bool ok) {
                     if (!ok) {
                         st->failed++;
                         finish(tr("The build failed, so no test ran.") + "\n" + recentOutput(40));
                     }
                 });
             w_->runTests(names, make);
             if (!w_->tests_->runner()->isRunning() && !w_->build_->isRunning() && !st->done) {
                 st->failed++;
                 w_->refreshProblems();
                 finish(tr("The tests didn't start.") + "\n" + problemsText());
             }
         }});
}
