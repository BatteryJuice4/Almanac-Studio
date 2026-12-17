// mcptools.cpp — see mcptools.h.
#include "mcptools.h"
#include "places.h"

#include <QComboBox>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>
#include <QTreeWidget>

#include "aiignore.h"
#include "codeeditor.h"
#include "formdesigner.h"
#include "guide.h"
#include "mainwindow.h"
#include "mcpschema.h"
#include "mcpserver.h"
#include "plugins.h"
#include "project.h"
#include "search.h"
#include "simdevice.h"
#include "simlib.h"

namespace
{
QString langName(Project::Lang l)
{
    return l == Project::Lang::C ? "C" : l == Project::Lang::Rust ? "Rust" : "Lua";
}

const char *const kKeys[] = {"power", "app1",  "app2", "app3", "app4", "up",  "down",
                             "left",  "right", "home", "menu", "calc", "find"};
} // namespace

QString StudioTools::instructions()
{
    return QStringLiteral(
        "Almanac Studio makes apps for Almanac, a pocket PDA in the spirit of 1990s handhelds: "
        "a 240 x 320 portrait screen, black and white by default (colour is a user option), "
        "a stylus, and weeks of battery life. The top 240 x 240 pixels are the app's area; the "
        "bottom 80 rows are the silkscreen (Home and Menu on the left, Calc and Find on the "
        "right, a writing area between). Other panels exist (2.7\" colour 240 x 400, 3.2\" large "
        "336 x 336 app area), so forms should use anchors.\n\n"
        "Apps are written in Lua, C or Rust against the app API (pda.h; pda.* in Lua). Forms "
        "made in Studio's designer live in forms/<name>.form with generated code beside them: "
        "change the .form, not the generated code. Mono must look right: draw with theme "
        "roles, not raw colours.\n\n"
        "Work in small steps: read the project (project_info, list_files, read_file), check "
        "the SDK guide (guide) for the API, then run the app (run), look at the screen "
        "(screenshot), use it (tap, key, type_text) and check Problems and output. Change code "
        "with "
        "edit_file and write_file, and forms with form_edit (form_controls lists the controls); "
        "every_screen shows a form on all the screens. "
        "The user may be asked to accept each change, and can decline it and say why: follow what "
        "they say. An app's tests (tests, run_tests) compare the screen with saved pictures. You "
        "work on the project the user has open in Studio, and the user sees what you do there.");
}

StudioTools::StudioTools(MainWindow *w, McpServer *server) : QObject(server), w_(w), server_(server)
{
    server_->setInstructions(instructions());
    connect(w_, &MainWindow::outputLine, this, &StudioTools::onOutput);
    addProjectTools();
    addGuideTools();
    addDeviceTools();
    addEditTools();
    addFormTools();
    addTestTools();
}

StudioTools::~StudioTools()
{
    delete guide_;
}

void StudioTools::onOutput(int level, const QString &tag, const QString &message)
{
    static const char *const names[] = {"debug", "info", "warning", "error"};
    output_ << QString("%1 %2: %3").arg(names[qBound(0, level, 3)], tag, message);
    if (output_.size() > 2000) {
        output_.removeFirst();
        outputSeen_ = qMax(0, outputSeen_ - 1);
    }
}

QString StudioTools::recentOutput(int lines) const
{
    QStringList last = output_.mid(qMax(0, output_.size() - lines));
    return last.isEmpty() ? QStringLiteral("(no output)") : last.join('\n');
}

// ---- The project ----------------------------------------------------------------------

// A project-relative path, checked to stay inside the project (no "..", no links out).
bool StudioTools::insideProject(const QString &rel, QString *abs) const
{
    if (!w_->project_.isOpen() || rel.isEmpty() || QDir::isAbsolutePath(rel)) {
        return false;
    }
    QString root = QDir(w_->project_.dir).canonicalPath();
    QString path = QDir::cleanPath(root + "/" + rel);
    if (!path.startsWith(root + "/")) {
        return false;
    }
    // the nearest part that exists must be inside too (a link out of the project)
    QFileInfo fi(path);
    while (!fi.exists() && fi.absolutePath() != root && fi.absolutePath().startsWith(root)) {
        fi = QFileInfo(fi.absolutePath());
    }
    QString real = fi.exists() ? fi.canonicalFilePath() : path;
    if (real != root && !real.startsWith(root + "/")) {
        return false;
    }
    *abs = path;
    return true;
}

bool StudioTools::keptFromAi(const QString &rel) const
{
    const QDir root(w_->project_.dir);
    const AiIgnore ignore = AiIgnore::read(root.path());
    const QString path = QDir::cleanPath(QDir::fromNativeSeparators(rel));
    if (path != "." && ignore.hides(path)) {
        return true;
    }
    // a link in the project to a file that is kept
    const QString real = QFileInfo(root.filePath(path)).canonicalFilePath();
    const QString base = root.canonicalPath() + "/";
    return real.startsWith(base) && ignore.hides(real.mid(base.size()));
}

QString StudioTools::aiRefusal(const QString &rel, QString *abs) const
{
    if (!insideProject(rel, abs)) {
        return tr("\"%1\" is outside the project.").arg(rel);
    }
    return keptFromAi(rel) ? tr("The user keeps %1 from AI programs (.aiignore, or a hidden file).")
                                 .arg(rel)
                           : QString();
}

// A file's text: the open editor's (unsaved changes and all), else the file's.
QString StudioTools::currentText(const QString &rel, const QString &abs, bool *unsaved,
                                 bool *ok) const
{
    *unsaved = false;
    *ok = true;
    if (auto *d = rel.endsWith(".form") ? qobject_cast<FormDesigner *>(w_->tabOf(abs)) : nullptr) {
        *unsaved = d->isModified();
        return QString::fromUtf8(d->form().toJson());
    }
    if (CodeEditor *ed = w_->editorFor(rel)) {
        *unsaved = ed->document()->isModified();
        return ed->toPlainText();
    }
    QFile f(abs);
    if (!f.open(QIODevice::ReadOnly)) {
        *ok = false;
        return QString();
    }
    QByteArray b = f.readAll();
    if (b.left(8192).contains('\0')) {
        *ok = false;
        return QString();
    }
    return QString::fromUtf8(b);
}

// The Problems list as text, "" for none; with a file, only what's about it.
QString StudioTools::problemsText(const QString &rel) const
{
    QStringList out;
    for (int i = 0; i < w_->problems_->topLevelItemCount(); i++) {
        QTreeWidgetItem *it = w_->problems_->topLevelItem(i);
        if (!it->data(0, Qt::UserRole + 3).isValid() ||
            (!rel.isEmpty() && it->data(0, Qt::UserRole).toString() != rel) ||
            keptFromAi(it->data(0, Qt::UserRole).toString())) {
            continue; // "No problems found.", another file's, or one kept from AIs
        }
        QString where = it->text(1);
        out << QString("%1%2 [%3] %4")
                   .arg(it->data(0, Qt::UserRole + 3).toInt() >= 3 ? "error" : "warning",
                        where.isEmpty() ? QString() : " " + where, it->text(2), it->toolTip(0));
    }
    return out.join('\n');
}

void StudioTools::addProjectTools()
{
    MainWindow *w = w_;
    auto textOf = [this](const QString &rel, const QString &abs, bool *unsaved, bool *ok) {
        return currentText(rel, abs, unsaved, ok);
    };
    const QString noProject =
        tr("No project is open in Almanac Studio. Ask the user to open or make one.");

    server_->addTool(
        {"project_info", tr("Project info"),
         "The project open in Almanac Studio: id, name, language (Lua, C or Rust), folder, "
         "the simulated panel, whether the app is running, and its main files.",
         schema(), true, false, [this, w, noProject](const QJsonObject &, McpReply reply) {
             if (!w->project_.isOpen()) {
                 reply(McpServer::error(noProject));
                 return;
             }
             const Project &p = w->project_;
             QJsonObject o{{"id", p.id},
                           {"name", p.name},
                           {"kind", p.plugin ? "plugin for Almanac Studio" : "app"},
                           {"language", langName(p.lang)},
                           {"folder", QDir::toNativeSeparators(p.dir)},
                           {"panel", w->panel_->currentData().toString()},
                           {"panel_description", w->panel_->currentText()},
                           {"running", w->device_->isRunning()},
                           {"user_approves_changes", asksFirst()}};
             QJsonArray forms;
             for (const QString &f : QDir(p.path("forms")).entryList({"*.form"}, QDir::Files)) {
                 forms.append("forms/" + f);
             }
             o["forms"] = forms;
             if (p.lang == Project::Lang::Lua) {
                 o["lua_files"] = QJsonArray::fromStringList(p.luaFiles());
             }
             QJsonArray open;
             for (int i = 0; i < w->tabs_->count(); i++) {
                 QString path;
                 if (auto *ed = qobject_cast<CodeEditor *>(w->tabs_->widget(i))) {
                     path = ed->path();
                 } else if (auto *d = qobject_cast<FormDesigner *>(w->tabs_->widget(i))) {
                     path = d->path();
                 }
                 if (!path.isEmpty() && !keptFromAi(QDir(p.dir).relativeFilePath(path))) {
                     open.append(QDir(p.dir).relativeFilePath(path));
                 }
             }
             o["open_in_editor"] = open;
             reply(json(o));
         }});

    server_->addTool(
        {"list_files", tr("List files"),
         "The project's files with their sizes (relative paths), without build output "
         "(build/, target/) or hidden folders. Optionally only under one folder.",
         schema({{"folder", prop("string", "A folder in the project, e.g. \"src\" or \"forms\"")}}),
         true, false, [this, w, noProject](const QJsonObject &a, McpReply reply) {
             if (!w->project_.isOpen()) {
                 reply(McpServer::error(noProject));
                 return;
             }
             QString root = w->project_.dir, start = root;
             const QString folder = a.value("folder").toString();
             if (const QString no = folder.isEmpty() ? QString() : aiRefusal(folder, &start);
                 !no.isEmpty()) {
                 reply(McpServer::error(no));
                 return;
             }
             const AiIgnore ignore = AiIgnore::read(root);
             QStringList lines;
             QDirIterator it(start, QDir::Files | QDir::NoDotAndDotDot,
                             QDirIterator::Subdirectories);
             while (it.hasNext() && lines.size() < 2000) {
                 QString rel = QDir(root).relativeFilePath(it.next());
                 if (rel.startsWith("build/") || rel.startsWith("target/") || ignore.hides(rel)) {
                     continue;
                 }
                 lines << QString("%1  (%2 bytes)").arg(rel).arg(it.fileInfo().size());
             }
             lines.sort();
             reply(McpServer::text(lines.isEmpty() ? tr("(no files)") : lines.join('\n')));
         }});

    server_->addTool(
        {"read_file", tr("Read a file"),
         "A project file's text with line numbers (\"12| text\"). If the file is open in Studio's "
         "editor, this is the editor's text, unsaved changes included. PNG pictures come back as "
         "images. Long files: give start_line and lines.",
         schema({{"path",
                  prop("string", "Relative to the project, e.g. \"main.lua\" or \"src/main.rs\"")},
                 {"start_line", prop("integer", "The first line to return, from 1 (default 1)")},
                 {"lines", prop("integer", "How many lines (default 2000)")}},
                {"path"}),
         true, false, [this, w, noProject, textOf](const QJsonObject &a, McpReply reply) {
             if (!w->project_.isOpen()) {
                 reply(McpServer::error(noProject));
                 return;
             }
             QString rel = QDir::fromNativeSeparators(a.value("path").toString()), abs;
             if (const QString no = aiRefusal(rel, &abs); !no.isEmpty()) {
                 reply(McpServer::error(no));
                 return;
             }
             if (rel.endsWith(".png", Qt::CaseInsensitive)) {
                 QImage img(abs);
                 reply(
                     img.isNull()
                         ? McpServer::error(tr("Cannot read %1.").arg(rel))
                         : McpServer::image(
                               img,
                               QString("%1, %2 x %3").arg(rel).arg(img.width()).arg(img.height())));
                 return;
             }
             bool unsaved, ok;
             QString text = textOf(rel, abs, &unsaved, &ok);
             if (!ok) {
                 reply(McpServer::error(QFileInfo::exists(abs)
                                            ? tr("%1 is not a text file.").arg(rel)
                                            : tr("There is no %1 in the project.").arg(rel)));
                 return;
             }
             QStringList all = text.split('\n');
             int start = qMax(1, a.value("start_line").toInt(1));
             int count = qMax(1, a.value("lines").toInt(2000));
             QStringList out;
             for (int i = start; i <= all.size() && i < start + count; i++) {
                 out << QString("%1| %2").arg(i).arg(all[i - 1]);
             }
             QString head = QString("%1, lines %2-%3 of %4%5\n")
                                .arg(rel)
                                .arg(start)
                                .arg(qMin(all.size(), start + count - 1))
                                .arg(all.size())
                                .arg(unsaved ? ", with unsaved changes in Studio's editor" : "");
             reply(McpServer::text(head + out.join('\n')));
         }});

    server_->addTool(
        {"search", tr("Search the project"),
         "Finds text in the project's files (open editors' unsaved text included): each match as "
         "file:line: text. Plain text by default; regex for a regular expression.",
         schema({{"query", prop("string", "What to find")},
                 {"regex", prop("boolean", "query is a regular expression")},
                 {"case_sensitive", prop("boolean", "match case")},
                 {"whole_word", prop("boolean", "whole words only")}},
                {"query"}),
         true, false, [this, w, noProject, textOf](const QJsonObject &a, McpReply reply) {
             if (!w->project_.isOpen()) {
                 reply(McpServer::error(noProject));
                 return;
             }
             SearchOptions o;
             o.regex = a.value("regex").toBool();
             o.caseSensitive = a.value("case_sensitive").toBool();
             o.wholeWord = a.value("whole_word").toBool();
             QString err;
             QRegularExpression re = searchPattern(a.value("query").toString(), o, &err);
             if (!re.isValid()) {
                 reply(McpServer::error(err));
                 return;
             }
             QStringList out;
             int total = 0;
             for (const QString &rel : searchableFiles(w->project_.dir)) {
                 bool unsaved, ok;
                 QString text = textOf(rel, w->project_.path(rel), &unsaved, &ok);
                 if (!ok || keptFromAi(rel)) {
                     continue;
                 }
                 for (const SearchHit &h : searchText(rel, text, re, 500)) {
                     total++;
                     if (out.size() < 300) {
                         out << QString("%1:%2: %3").arg(h.rel).arg(h.line).arg(h.text.trimmed());
                     }
                 }
             }
             if (total > out.size()) {
                 out << QString("... and %1 more").arg(total - out.size());
             }
             reply(McpServer::text(out.isEmpty() ? tr("No matches.") : out.join('\n')));
         }});

    server_->addTool(
        {"problems", tr("Problems"),
         "Studio's Problems list now: syntax errors, the package check, form problems, "
         "the code-help server's errors (C, Rust) and the last run's or build's errors.",
         schema(), true, false, [this, w, noProject](const QJsonObject &, McpReply reply) {
             if (!w->project_.isOpen()) {
                 reply(McpServer::error(noProject));
                 return;
             }
             w->refreshProblems();
             QString text = problemsText();
             reply(McpServer::text(text.isEmpty() ? tr("No problems found.") : text));
         }});
}

// ---- The SDK guide ---------------------------------------------------------------------

void StudioTools::addGuideTools()
{
    server_->addTool(
        {"guide", tr("The SDK guide"),
         "Almanac's app-making guide (the SDK documentation, with the API reference). With no "
         "arguments: its pages. page: one page's Markdown. query: pages that mention the words, "
         "with the lines that do; an API name such as \"pda.button\" finds its reference page.",
         schema({{"page", prop("string", "A page's file, e.g. \"controls.md\"")},
                 {"query", prop("string", "Words to find, or an API name like pda.list")}}),
         true, false, [this](const QJsonObject &a, McpReply reply) {
             if (!guide_) {
                 guide_ = new Guide(osDir());
             }
             if (!guide_->isValid()) {
                 reply(McpServer::error(tr("The SDK guide was not found with this Studio.")));
                 return;
             }
             QString page = a.value("page").toString(),
                     query = a.value("query").toString().trimmed();
             if (!page.isEmpty()) {
                 QString md = guide_->markdown(page);
                 reply(md.isEmpty()
                           ? McpServer::error(
                                 tr("No page %1; call guide with no arguments for the list.")
                                     .arg(page))
                           : McpServer::text(md));
                 return;
             }
             if (query.isEmpty()) {
                 QStringList out;
                 for (const GuidePage &p : guide_->pages()) {
                     out << QString("%1%2 — %3").arg(QString(p.level * 2, ' '), p.file, p.title);
                 }
                 reply(McpServer::text(out.join('\n')));
                 return;
             }
             QStringList out;
             QString ref = guide_->pageFor(query);
             if (!ref.isEmpty()) {
                 out << QString("%1 is documented on %2.").arg(query, ref);
             }
             QStringList words =
                 query.toLower().split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
             struct Hit {
                 int score;
                 QString file, title;
                 QStringList lines;
             };
             QList<Hit> hits;
             for (const GuidePage &p : guide_->pages()) {
                 QString md = guide_->markdown(p.file);
                 QString low = md.toLower();
                 int score = 0;
                 for (const QString &wd : words) {
                     score += low.count(wd);
                     if (!low.contains(wd)) {
                         score = 0;
                         break;
                     }
                 }
                 if (!score) {
                     continue;
                 }
                 Hit h{score, p.file, p.title, {}};
                 for (const QString &l : md.split('\n')) {
                     if (h.lines.size() < 4 && l.toLower().contains(words.first()) &&
                         l.size() < 300) {
                         h.lines << "    " + l.trimmed();
                     }
                 }
                 hits << h;
             }
             std::sort(hits.begin(), hits.end(),
                       [](const Hit &x, const Hit &y) { return x.score > y.score; });
             for (int i = 0; i < hits.size() && i < 8; i++) {
                 out << QString("%1 — %2").arg(hits[i].file, hits[i].title) << hits[i].lines;
             }
             reply(McpServer::text(out.isEmpty() ? tr("Nothing in the guide mentions that.")
                                                 : out.join('\n')));
         }});
}

// ---- The simulated device -------------------------------------------------------------

void StudioTools::addDeviceTools()
{
    MainWindow *w = w_;
    QPointer<StudioTools> self(this);
    auto screenText = [w]() {
        QImage f = w->device_->frame();
        return QString(
                   "The device's screen is %1 x %2 pixels; taps use these pixels (x 0-%3, y 0-%4). "
                   "The bottom 80 rows are the silkscreen: Home and Menu on the left, Calc and "
                   "Find "
                   "on the right, the writing area between.")
            .arg(f.width())
            .arg(f.height())
            .arg(f.width() - 1)
            .arg(f.height() - 1);
    };
    // The screen, scaled up so its pixels can be seen.
    auto shot = [w, screenText](int scale, const QString &before) -> QJsonObject {
        QImage f = w->device_->frame();
        if (f.isNull()) {
            return McpServer::error(
                QStringLiteral("Nothing is on the device's screen yet: use run first."));
        }
        scale = qBound(1, scale, 4);
        QImage big =
            scale == 1 ? f
                       : f.scaled(f.size() * scale, Qt::IgnoreAspectRatio, Qt::FastTransformation);
        return McpServer::image(big,
                                (before.isEmpty() ? QString() : before + "\n") + screenText() +
                                    (scale > 1 ? QString(" Shown at %1x.").arg(scale) : QString()));
    };
    // After input: a short pause for the app to draw, then "done" or the screen.
    auto settle = [self, shot](const QJsonObject &a, const QString &what, McpReply reply) {
        QTimer::singleShot(
            qBound(0, a.value("wait_ms").toInt(400), 10000), self, [a, what, reply, shot]() {
                reply(a.value("screenshot").toBool() ? shot(a.value("scale").toInt(2), what)
                                                     : McpServer::text(what));
            });
    };
    auto needRunning = [w](McpReply &reply) {
        if (!w->device_->isRunning()) {
            reply(McpServer::error(
                QStringLiteral("The app isn't running on the simulated device: use run first.")));
            return false;
        }
        return true;
    };
    QJsonObject after{
        {"screenshot", prop("boolean", "Return the screen afterwards")},
        {"wait_ms", prop("integer", "How long to wait for the app to draw first (default 400)")}};
    auto with = [](QJsonObject props, const QJsonObject &more) {
        for (auto it = more.begin(); it != more.end(); ++it) {
            props[it.key()] = it.value();
        }
        return props;
    };

    server_->addTool(
        {"run", tr("Run the app"),
         "Saves the open files, checks the app (and builds a C or Rust app), installs it on the "
         "simulated device and starts it, as the Run button does. Answers when the app is "
         "running, with its first output, or with what stopped it.",
         schema(), false, false, [this, w, self](const QJsonObject &, McpReply reply) {
             if (!w->project_.isOpen()) {
                 reply(McpServer::error(tr("No project is open in Almanac Studio.")));
                 return;
             }
             output_.clear();
             outputSeen_ = 0;
             if (w->project_.plugin) { // into this Studio, not onto the device
                 const bool ok = w->run();
                 const QString text =
                     (ok ? QStringLiteral("The plugin runs in this Studio, and loads again after each change.")
                         : QStringLiteral("The plugin doesn't run.")) +
                     "\n\nOutput:\n" + recentOutput(60);
                 reply(ok ? McpServer::text(text) : McpServer::error(text));
                 return;
             }
             struct State {
                 QMetaObject::Connection running, build;
                 QTimer timeout;
                 bool done = false;
             };
             auto st = std::make_shared<State>();
             auto finish = [this, w, st, reply](bool ok, const QString &why) {
                 if (st->done) {
                     return;
                 }
                 st->done = true;
                 QObject::disconnect(st->running);
                 QObject::disconnect(st->build);
                 st->timeout.stop();
                 QString text = why + "\n\nOutput:\n" + recentOutput(60);
                 if (!ok) {
                     w->refreshProblems();
                     QStringList errs;
                     for (int i = 0; i < w->problems_->topLevelItemCount() && errs.size() < 20;
                          i++) {
                         QTreeWidgetItem *it = w->problems_->topLevelItem(i);
                         if (it->data(0, Qt::UserRole + 3).toInt() >= 3) {
                             errs << QString("%1 %2").arg(it->text(1), it->toolTip(0));
                         }
                     }
                     if (!errs.isEmpty()) {
                         text += "\n\nProblems:\n" + errs.join('\n');
                     }
                 }
                 reply(McpServer::text(text, !ok));
             };
             st->running =
                 connect(w->device_, &SimDevice::runningChanged, this, [self, finish](bool on) {
                     if (on) { // give it a moment to draw and print
                         QTimer::singleShot(800, self, [finish]() {
                             finish(true, QStringLiteral("The app is running."));
                         });
                     } else {
                         finish(false, QStringLiteral("The app stopped."));
                     }
                 });
             st->build = connect(w, &MainWindow::buildFinished, this, [finish](bool ok) {
                 if (!ok) {
                     finish(false, QStringLiteral("The build failed."));
                 }
             });
             st->timeout.setSingleShot(true);
             connect(&st->timeout, &QTimer::timeout, this, [finish]() {
                 finish(false, QStringLiteral("The app didn't start within 3 minutes."));
             });
             st->timeout.start(180000);
             if (!w->run()) {
                 finish(false,
                        QStringLiteral(
                            "Studio couldn't run the app (a syntax error, a package problem, "
                            "or no build tools)."));
             }
         }});

    server_->addTool({"stop", tr("Stop the app"), "Stops the app on the simulated device.",
                      schema(), false, false, [w](const QJsonObject &, McpReply reply) {
                          if (w->project_.plugin) {
                              w->plugins_->endTrial();
                          }
                          w->stopDevice();
                          reply(McpServer::text(QStringLiteral("Stopped.")));
                      }});

    server_->addTool(
        {"screenshot", tr("Screenshot"),
         "The simulated device's screen as a picture, as the user sees it in Studio.",
         schema({{"scale", prop("integer", "Show each device pixel this big, 1-4 (default 2)")}}),
         true, false, [shot](const QJsonObject &a, McpReply reply) {
             reply(shot(a.value("scale").toInt(2), {}));
         }});

    server_->addTool(
        {"output", tr("App output"),
         "What the app printed and the device and builds logged since the last run (newest last).",
         schema(
             {{"lines", prop("integer", "How many of the last lines (default 100)")},
              {"since_last_call", prop("boolean", "Only lines new since the last output call")}}),
         true, false, [this](const QJsonObject &a, McpReply reply) {
             int n = qBound(1, a.value("lines").toInt(100), 2000);
             if (a.value("since_last_call").toBool()) {
                 QStringList fresh = output_.mid(outputSeen_);
                 outputSeen_ = output_.size();
                 fresh = fresh.mid(qMax(0, fresh.size() - n));
                 reply(McpServer::text(fresh.isEmpty() ? tr("(nothing new)") : fresh.join('\n')));
                 return;
             }
             outputSeen_ = output_.size();
             reply(McpServer::text(recentOutput(n)));
         }});

    server_->addTool(
        {"tap", tr("Tap the screen"),
         "Taps the simulated device's screen with the stylus at x, y (device pixels; the "
         "screenshot "
         "tool says the size). hold_ms holds the stylus down (a long press).",
         schema(with({{"x", prop("integer", "From the left, in device pixels")},
                      {"y", prop("integer", "From the top, in device pixels")},
                      {"hold_ms", prop("integer", "Hold this long before lifting (default 60)")}},
                     after),
                {"x", "y"}),
         false, false, [w, self, settle, needRunning](const QJsonObject &a, McpReply reply) {
             if (!needRunning(reply)) {
                 return;
             }
             int x = a.value("x").toInt(), y = a.value("y").toInt();
             QSize s = w->device_->frame().size();
             if (x < 0 || y < 0 || x >= s.width() || y >= s.height()) {
                 reply(McpServer::error(QString("(%1, %2) is off the %3 x %4 screen.")
                                            .arg(x)
                                            .arg(y)
                                            .arg(s.width())
                                            .arg(s.height())));
                 return;
             }
             w->device_->pen(SimDevice::PenDown, x, y);
             QTimer::singleShot(qBound(10, a.value("hold_ms").toInt(60), 5000), self, [=]() {
                 w->device_->pen(SimDevice::PenUp, x, y);
                 settle(a, QString("Tapped (%1, %2).").arg(x).arg(y), reply);
             });
         }});

    server_->addTool(
        {"stroke", tr("Draw a stroke"),
         "Moves the stylus through points on the screen without lifting: a drag, a scroll, or a "
         "letter in the writing area. Points are [x, y] pairs in device pixels.",
         schema(with({{"points",
                       QJsonObject{
                           {"type", "array"},
                           {"description", "At least two [x, y] points"},
                           {"items", QJsonObject{{"type", "array"},
                                                 {"items", QJsonObject{{"type", "integer"}}}}}}}},
                     after),
                {"points"}),
         false, false, [w, self, settle, needRunning](const QJsonObject &a, McpReply reply) {
             if (!needRunning(reply)) {
                 return;
             }
             QList<QPoint> pts;
             for (const QJsonValue &v : a.value("points").toArray()) {
                 QJsonArray p = v.toArray();
                 if (p.size() == 2) {
                     pts << QPoint(p[0].toInt(), p[1].toInt());
                 }
             }
             if (pts.size() < 2) {
                 reply(McpServer::error(
                     QStringLiteral("A stroke needs at least two [x, y] points.")));
                 return;
             }
             // one point every 15 ms, as a hand would
             auto step = std::make_shared<std::function<void(int)>>();
             *step = [=](int i) {
                 if (i == 0) {
                     w->device_->pen(SimDevice::PenDown, pts[0].x(), pts[0].y());
                 } else if (i < pts.size()) {
                     w->device_->pen(SimDevice::PenMove, pts[i].x(), pts[i].y());
                 } else {
                     w->device_->pen(SimDevice::PenUp, pts.last().x(), pts.last().y());
                     settle(a, QString("Drew a stroke through %1 points.").arg(pts.size()), reply);
                     *step = nullptr; // breaks the cycle
                     return;
                 }
                 QTimer::singleShot(15, self, [step, i]() {
                     if (*step) {
                         (*step)(i + 1);
                     }
                 });
             };
             (*step)(0);
         }});

    QJsonArray keyNames;
    for (const char *k : kKeys) {
        keyNames.append(k);
    }
    server_->addTool(
        {"key", tr("Press a button"),
         "Presses one of the device's buttons: power, app1-app4 (the app buttons), up, down, left, "
         "right, home, menu, calc, find.",
         schema(with({{"name", QJsonObject{{"type", "string"},
                                           {"enum", keyNames},
                                           {"description", "The button"}}}},
                     after),
                {"name"}),
         false, false, [w, self, settle, needRunning](const QJsonObject &a, McpReply reply) {
             if (!needRunning(reply)) {
                 return;
             }
             QString name = a.value("name").toString().toLower();
             int key = -1;
             for (int i = 0; i < int(std::size(kKeys)); i++) {
                 if (name == kKeys[i]) {
                     key = SIMLIB_KEY_POWER + i;
                 }
             }
             if (key < 0) {
                 reply(McpServer::error(QString("No button \"%1\".").arg(name)));
                 return;
             }
             w->device_->key(key, true);
             QTimer::singleShot(80, self, [=]() {
                 w->device_->key(key, false);
                 settle(a, QString("Pressed %1.").arg(name), reply);
             });
         }});

    server_->addTool(
        {"type_text", tr("Type text"),
         "Types text into the app's focused field, as if written with the stylus. \\n is Enter.",
         schema(with({{"text", prop("string", "What to type")}}, after), {"text"}), false, false,
         [w, settle, needRunning](const QJsonObject &a, McpReply reply) {
             if (!needRunning(reply)) {
                 return;
             }
             QString t = a.value("text").toString();
             QString esc;
             for (QChar c : t) {
                 esc += c == '\n'               ? QStringLiteral("\\n")
                        : c == ' ' || c == '\t' ? QStringLiteral("\\s")
                                                : QString(c);
             }
             w->device_->command("type " + esc);
             settle(a, QString("Typed %1 characters.").arg(t.size()), reply);
         }});

    server_->addTool(
        {"device_command", tr("Simulator command"),
         "A command for the simulated device, as typed under Studio's Output: e.g. \"settime "
         "2026-12-25T09:00\", \"power battery 3700\", \"power source usb\", \"wait 500\", \"mode "
         "color\", \"jack in\", \"btaudio near\", \"ble heart 90\", \"setting glance.on 1\". "
         "Answers with any output it caused.",
         schema({{"command", prop("string", "The command line")}}, {"command"}), false, false,
         [this, w, self](const QJsonObject &a, McpReply reply) {
             int before = output_.size();
             w->runCommand(a.value("command").toString());
             QTimer::singleShot(300, self, [this, before, reply]() {
                 QStringList fresh = output_.mid(qMin(before, int(output_.size())));
                 reply(
                     McpServer::text(fresh.isEmpty() ? QStringLiteral("Done.") : fresh.join('\n')));
             });
         }});
}
