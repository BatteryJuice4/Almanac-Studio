// screencheck.cpp — see screencheck.h.
#include "screencheck.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <cstdio>
#include <cstring>

#include "manifest.h"

extern "C" {
#include "pda.h"
#include "simlib.h"
}

const char *const kPreviewId = "studio-form";

namespace
{
// The preview app Studio puts on its own simulated device (never on a real card): it
// makes the form being designed, with stand-ins for the app's table and gadget functions.
const char *const kPreviewMain =
    R"(-- Almanac Studio's form preview: shows the form being designed. Not part of any app.
local app = {}

local function stand_in(...)
  if select("#", ...) >= 7 then -- a table cell: row, col, x, y, w, h, selected
    local row, col, x, y, w, h, sel = ...
    pda.text(x + 2, y + 1, row .. "," .. col, "small", sel and pda.SELECT_TEXT or pda.TEXT)
  else -- a gadget: id, x, y, w, h
    local _, x, y, w, h = ...
    pda.rect(x, y, w, h)
    pda.line(x, y, x + w - 1, y + h - 1)
    pda.line(x + w - 1, y, x, y + h - 1)
  end
end

function app.start()
  local s = pda.screen()
  print("area " .. s.width .. " " .. s.height)
  require("form").create(setmetatable({}, {__index = function() return stand_in end}))
end

return app
)";

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(data) == data.size();
}
} // namespace

const QList<ScreenKind> &screenKinds()
{
    // The black-and-white panels have no color screen: the OS hides that choice on them.
    static const QList<ScreenKind> kinds = {
        {"ls044", false, QObject::tr("4.4\" mono (the device)"), {240, 240}},
        {"jdi027", false, QObject::tr("2.7\" color panel, mono"), {240, 240}},
        {"jdi027", true, QObject::tr("2.7\" color panel, color"), {240, 240}},
        {"ls032", false, QObject::tr("3.2\" large mono"), {336, 336}},
    };
    return kinds;
}

bool writeFormPreview(const QString &dir, const Form &form, const QString &formName,
                      const Project &p, bool anyScreen)
{
    QDir().mkpath(dir);
    QJsonObject manifest{{"name", "Form Preview"},
                         {"version", "1"},
                         {"api", 1},
                         {"categories", QJsonArray{"System"}}};
    if (anyScreen) {
        manifest["screen"] = "any";
    }
    if (!writeFile(dir + "/main.lua", kPreviewMain) ||
        !writeFile(dir + "/manifest.json", QJsonDocument(manifest).toJson()) ||
        !writeFile(dir + "/form.lua", form.toLua(formName))) {
        return false;
    }
    // Pictures from the project's package ("pkg:path", revision 24) go along, so the
    // preview shows them as the app will.
    for (const FormControl &c : form.controls) {
        QString file = c.prop("file").toString();
        if (c.kind != "picture" || !file.startsWith("pkg:") || file.contains("..")) {
            continue;
        }
        QString rel = file.mid(4), to = dir + "/" + rel;
        QDir().mkpath(QFileInfo(to).path());
        QFile::remove(to);
        QFile::copy(p.path(rel), to);
    }
    return true;
}

// ---- What won't look right ---------------------------------------------------------------

namespace
{
// The room a control's text needs, or an empty size if it is never cut (wrapped, cut in the
// middle on purpose, or no text of its own).
QSize textRoom(const FormControl &c)
{
    if (c.kind != "label" && c.kind != "button" && c.kind != "checkbox" && c.kind != "push") {
        return {};
    }
    QString style = c.prop("style").toString(), font = c.prop("font").toString(),
            text = c.prop("text").toString();
    if (c.kind == "label") {
        for (const char *free : {"wrap", "middle", "divider", "dotted", "group", "digits"}) {
            if (style.contains(free)) {
                return {};
            }
        }
    }
    if (text.isEmpty() || (c.kind == "button" && style == "icon")) {
        return {};
    }
    pda_font_t f = font == "bold" || (style.contains("heading") && font == "std") ? PDA_FONT_BOLD
                   : font == "large"                                              ? PDA_FONT_LARGE
                   : font == "small" || (c.kind == "button" && style == "small")  ? PDA_FONT_SMALL
                                                                                  : PDA_FONT_STD;
    int box = c.kind == "checkbox" ? (style == "switch" ? 28 : 18) : 0;
    return {pda_text_width(f, text.toUtf8().constData()) + box, pda_font_height(f)};
}

// Both can be on the screen at once, placed on the app area itself.
bool together(const FormControl &a, const FormControl &b)
{
    if (!a.pane.isEmpty() || !b.pane.isEmpty() || !a.split.isEmpty() || !b.split.isEmpty()) {
        return false;
    }
    for (const FormControl *c : {&a, &b}) {
        QString st = c->prop("style").toString();
        if (c->kind == "split" || (c->kind == "label" && st == "group")) { // made to hold others
            return false;
        }
    }
    return a.tabs.isEmpty() || a.tabs != b.tabs || a.tab == b.tab;
}
} // namespace

QStringList screenIssues(const Form &form, bool anyScreen)
{
    QStringList out;
    for (const FormControl &c : form.controls) {
        QSize need = textRoom(c);
        if (need.width() > c.r.width()) {
            out << QObject::tr("%1: its text is cut: it needs %2 pixels and has %3.")
                       .arg(c.name)
                       .arg(need.width())
                       .arg(c.r.width());
        } else if (need.height() > c.r.height()) {
            out << QObject::tr("%1 is too low for its text: it needs %2 pixels and has %3.")
                       .arg(c.name)
                       .arg(need.height())
                       .arg(c.r.height());
        }
    }
    if (!anyScreen) {
        return out;
    }
    const int edge = 12; // "at the edge": as near as forms usually go
    const QStringList fixed{"image", "icon", "qr", "picture", "keypad", "gadget", "split"};
    for (const FormControl &c : form.controls) {
        if (!c.pane.isEmpty() || !c.split.isEmpty() || c.kind == "split") {
            continue; // placed in those, which follow the screen themselves
        }
        int right = Form::kDesign - c.r.x() - c.r.width(),
            bottom = Form::kDesign - c.r.y() - c.r.height();
        bool sizes = !fixed.contains(c.kind);
        QStringList todo;
        if (c.h == FormControl::Left && right <= edge && c.r.x() > edge && c.r.width() < 120) {
            todo << QObject::tr("follow the right edge");
        } else if (c.h == FormControl::Left && right <= edge && c.r.width() >= 120 && sizes) {
            todo << QObject::tr("stretch to the right edge");
        }
        if (c.v == FormControl::Top && bottom <= edge) {
            todo << (c.r.height() >= 80 && sizes ? QObject::tr("stretch to the bottom")
                                                 : QObject::tr("follow the bottom edge"));
        }
        if (!todo.isEmpty()) {
            out << QObject::tr("%1 stays where it is on a bigger screen: let it %2.")
                       .arg(c.name, todo.join(QObject::tr(" and ")));
        }
    }
    const QSize small(Form::kDesign, Form::kDesign);
    for (const ScreenKind &k : screenKinds()) {
        if (k.area == small) {
            continue;
        }
        for (int i = 0; i < form.controls.size(); i++) {
            for (int j = i + 1; j < form.controls.size(); j++) {
                const FormControl &a = form.controls[i], &b = form.controls[j];
                if (together(a, b) && !a.r.intersects(b.r) &&
                    a.rectFor(k.area).intersects(b.rectFor(k.area))) {
                    out << QObject::tr("%1 and %2 overlap on the %3 screen.")
                               .arg(a.name, b.name, k.label);
                }
            }
        }
    }
    return out;
}

// ---- Drawing -------------------------------------------------------------------------------

namespace
{
struct DrawLog {
    bool failed = false;
};
void onDrawLog(void *ctx, int level, const char *tag, const char *msg)
{
    if (std::strcmp(tag, "cut") == 0 && msg[0] != '\0' && std::strchr(msg, '"')) {
        std::printf("cut %s\n", msg); // the language check reads these (os/sim/README.md `cuts`)
        return;
    }
    const char *stop = std::strstr(msg, " stopped: ");
    if (level >= 3 && std::strcmp(tag, "lua") == 0 && stop) {
        static_cast<DrawLog *>(ctx)->failed = true;
        std::fprintf(stderr, "%s\n", stop + 10);
    }
}
} // namespace

int drawScreenCommand(const QString &dir, const QString &panel, bool color, const QString &out,
                      const QString &work, const QString &lang)
{
    Project p;
    QString err;
    if (!Project::open(dir, &p, &err)) {
        std::fprintf(stderr, "%s\n", qPrintable(err));
        return 100;
    }
    QString data = work + "/device";
    QDir(data).removeRecursively();
    QDir().mkpath(data + "/sd");
    if (p.isNative() && !QFileInfo::exists(p.path(p.hostBinary()))) {
        std::fprintf(stderr, "%s\n", qPrintable(QObject::tr("Not built yet: run the app once.")));
        return 100;
    }
    if (!p.installTo(data + "/sd", &err)) {
        std::fprintf(stderr, "%s\n", qPrintable(err));
        return 100;
    }
    // A one-line test whose picture is saved, not compared: the test code's virtual clock
    // makes this quick and the same every time.
    QString script = work + "/draw.txt";
    QByteArray steps = QByteArray("mode ") + (color ? "color" : "mono") + "\nwait 600\ncheck screen\n";
    if (!lang.isEmpty()) {
        // The user's language first; the packages read again (a card app's language is chosen
        // then), the app started again, and what is cut short told (`cuts`).
        steps = "setting lang " + lang.toLatin1() + (lang == "en" ? "" : ",en") +
                "\nusb connect\nusb eject\nwait 100\ncuts clear\napp " + p.id.toUtf8() + "\n" + steps +
                "cuts show\n";
    }
    if (!writeFile(script, steps)) {
        std::fprintf(stderr, "Cannot write %s\n", qPrintable(script));
        return 100;
    }
    QByteArray dataU = data.toUtf8(), appU = p.id.toUtf8(), panelU = panel.toUtf8(),
               scriptU = script.toUtf8(), workU = work.toUtf8();
    simlib_options_t opt = {};
    opt.data_dir = dataU.constData();
    opt.app = appU.constData();
    opt.panel = panelU.constData();
    simlib_script_t sc = {};
    sc.path = scriptU.constData();
    sc.ref_dir = workU.constData();
    sc.out_dir = workU.constData();
    sc.update_refs = true;
    DrawLog log;
    simlib_host_t host = {&log, nullptr, &onDrawLog, nullptr, nullptr};
    int failed = simlib_run_script(&opt, &sc, &host);
    QFile::remove(out);
    if (failed != 0 || !QFile::rename(work + "/screen.png", out)) {
        std::fprintf(stderr, "%s\n", qPrintable(QObject::tr("The device could not start.")));
        return 100;
    }
    return log.failed ? 1 : 0;
}

ScreenDrawer::ScreenDrawer(QObject *parent)
    : QObject(parent), program_(QCoreApplication::applicationFilePath())
{
}

ScreenDrawer::~ScreenDrawer()
{
    cancel();
}

void ScreenDrawer::cancel()
{
    if (proc_) {
        proc_->disconnect(this);
        proc_->kill();
        proc_->waitForFinished(2000);
        delete proc_;
        proc_ = nullptr;
    }
    pictures_.clear();
}

void ScreenDrawer::drawForm(const Form &form, const QString &formName, const Project &p)
{
    cancel();
    Manifest m;
    QString err;
    bool any = Manifest::load(p.path("manifest.json"), &m, &err) && m.anyScreen;
    tmp_.reset(new QTemporaryDir);
    package_ = tmp_->path() + "/" + kPreviewId + ".pda";
    writeFormPreview(package_, form, formName, p, any); // a failure shows as the first error
    next();
}

void ScreenDrawer::drawApp(const Project &p)
{
    cancel();
    tmp_.reset(new QTemporaryDir);
    package_ = p.dir;
    next();
}

void ScreenDrawer::next()
{
    int i = pictures_.size();
    if (i >= screenKinds().size()) {
        emit done();
        return;
    }
    const ScreenKind &k = screenKinds()[i];
    const QString out = tmp_->path() + QString("/%1.png").arg(i);
    QStringList args{"--draw-screen",        out,       "--project", package_, "--work",
                     tmp_->path() + "/work", "--panel", k.panel};
    if (k.color) {
        args << "--color";
    }
    proc_ = new QProcess(this);
    auto ended = [this, out, i](const QString &error) {
        ScreenPicture pic;
        pic.image = QImage(out);
        pic.error = error;
        if (pic.image.isNull() && pic.error.isEmpty()) {
            pic.error = tr("It could not be drawn.");
        }
        proc_->deleteLater();
        proc_ = nullptr;
        pictures_ << pic;
        emit drawn(i);
        if (!proc_ && pictures_.size() == i + 1) { // unless a listener started over
            next();
        }
    };
    connect(proc_, &QProcess::finished, this, [this, ended](int code, QProcess::ExitStatus st) {
        QString err = QString::fromUtf8(proc_->readAllStandardError()).trimmed();
        ended(st == QProcess::NormalExit && code == 0 ? QString() : err);
    });
    connect(proc_, &QProcess::errorOccurred, this, [this, ended](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            ended(proc_->errorString());
        }
    });
    proc_->start(program_, args);
}
