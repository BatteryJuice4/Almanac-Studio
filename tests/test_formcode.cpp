// test_formcode.cpp — forms for C, Lua and Rust (formcode.h): the design file reads back,
// saving a form writes its code and wires it into the build, handlers are added to the
// app's code once, and the same form run as a Lua, a C and a Rust app draws the same
// screens and calls the same handler (the C and Rust parts need CMake and cargo-pda).
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "form.h"
#include "formcode.h"
#include "luacheck.h"
#include "formdesigner.h"
#include "nativebuild.h"
#include "project.h"
#include "simdevice.h"

class TestFormCode : public QObject
{
    Q_OBJECT
  private:
    // Many kinds, on four tabs, anchored and in a pane: the form all three languages make.
    static Form sample()
    {
        Form f;
        f.title = "Forms \"3\"";
        auto add = [&f](const QString &kind, const QString &name, QPoint at, int tab,
                        const QVariantMap &props = {}) -> FormControl & {
            FormControl c = f.make(kind, at);
            c.name = name;
            c.props = props;
            if (tab > 0) {
                c.tabs = "PAGES";
                c.tab = tab;
            }
            f.controls << c;
            return f.controls.last();
        };
        add("tabs", "PAGES", {4, 0}, 0, {{"items", QStringList{"One", "Two", "Three", "Four"}}}).h =
            FormControl::FillW;
        add("label", "HELLO", {4, 22}, 1, {{"text", "Héllo, forms"}, {"font", "bold"}});
        FormControl &plus = add("button", "PLUS", {150, 210}, 1, {{"text", "+ Level"}});
        plus.h = FormControl::Right;
        plus.v = FormControl::Bottom;
        plus.r.setSize({80, 18});
        add("checkbox", "SOUND", {4, 40}, 1, {{"text", "Sound"}, {"on", true}});
        add("push", "SMALL", {120, 40}, 1, {{"text", "S"}, {"group", 1}, {"on", true}});
        add("push", "LARGE", {140, 40}, 1, {{"text", "L"}, {"group", 1}});
        add("field", "NAME", {4, 60}, 1, {{"text", "Ann"}, {"max", 20}, {"hint", "Name"}});
        add("popup", "SIZE", {4, 80}, 1,
            {{"items", QStringList{"Small", "Medium", "Big"}}, {"sel", 2}});
        add("slider", "LEVEL", {4, 100}, 1, {{"value", 30}, {"style", "ticks"}});
        add("progress", "DONE", {4, 120}, 1, {{"value", 70}});
        add("stepper", "COUNT", {130, 120}, 1, {{"min", 1}, {"max", 9}, {"value", 4}});
        add("icon", "BELL", {200, 22}, 1, {{"icon", "mail"}});
        add("image", "DOT", {200, 60}, 1,
            {{"width", 8}, {"height", 8}, {"bits", QByteArray::fromHex("3c7effffffff7e3c")}});
        add("timepicker", "WHEN", {4, 140}, 1, {{"none", true}});
        add("duration", "LONG", {100, 140}, 1, {{"secs", 5400}});
        add("countdown", "LEFT", {4, 160}, 1,
            {{"secs", 300}, {"font", "large"}, {"align", "center"}});
        add("repeatbutton", "MORE", {130, 160}, 1, {{"text", ">"}});

        add("list", "ITEMS", {4, 22}, 2,
            {{"items", QStringList{"Apples", "Pears", "Plums"}},
             {"sel", 1},
             {"row_menu", QStringList{"Delete"}}});
        FormControl &grid = add("table", "GRID", {110, 22}, 2,
                                {{"rows", 5},
                                 {"cols", 2},
                                 {"widths", QVariantList{40, 0}},
                                 {"heads", QStringList{"A", "B"}}});
        grid.r = QRect(110, 22, 120, 70);
        add("chart", "CHART", {4, 100}, 2,
            {{"values", QVariantList{3, 8, 5, 9, 2}}, {"style", "bar"}});
        add("gadget", "PAD", {130, 100}, 2);
        add("scrollbar", "SCROLL", {228, 100}, 2, {{"max", 10}, {"page", 3}, {"value", 2}});
        add("toolbar", "TOOLS", {4, 170}, 2, {{"items", QStringList{"Cut", "Copy", "Paste"}}});
        add("swatch", "INK", {4, 196}, 2, {{"value", 2}});

        FormControl &pane = add("pane", "PANE", {4, 22}, 3);
        pane.r.setSize({232, 110});
        FormControl &inner = add("label", "INSIDE", {4, 4}, 0, {{"text", "In the pane"}});
        inner.pane = "PANE";
        FormControl &inner2 = add("checkbox", "DEEP", {4, 150}, 0, {{"text", "Far down"}});
        inner2.pane = "PANE";
        add("textview", "HELP", {4, 136}, 3, {{"text", "# Help\nSome **bold** text."}})
            .r.setSize({150, 90});
        add("qr", "CODE", {160, 136}, 3, {{"text", "almanac"}}).r.setSize({72, 72});

        add("month", "CAL", {8, 22}, 4, {{"year", 2026}, {"month", 12}, {"day", 11}});
        add("sketch", "INKPAD", {8, 176}, 4).r.setSize({224, 40});
        return f;
    }

    static bool write(const QString &path, const QByteArray &data)
    {
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(data) == data.size();
    }
    static QString read(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }

    // Runs an installed app: its screen on each tab, then after tapping PLUS (its handler
    // moves the slider to 80).
    QVector<QImage> screens(const Project &p, const QString &tmp, QStringList *log)
    {
        QVector<QImage> out;
        SimDevice dev(tmp + "/device-" + p.id);
        connect(&dev, &SimDevice::logLine, this,
                [log](int, const QString &tag, const QString &m) { *log << tag + ": " + m; });
        QSignalSpy frames(&dev, &SimDevice::frameReady);
        QString err;
        if (!p.installTo(dev.cardRoot(), &err)) {
            *log << "install: " + err;
            return out;
        }
        dev.start(p.id);
        if (!QTest::qWaitFor([&]() { return frames.count() > 0; }, 8000)) {
            return out;
        }
        // a screen once the device has stopped drawing (no new frame for 400 ms)
        auto settled = [&]() {
            QElapsedTimer t;
            t.start();
            int n = -1;
            QElapsedTimer quiet;
            while (t.elapsed() < 6000) {
                if (frames.count() != n) {
                    n = frames.count();
                    quiet.start();
                } else if (quiet.elapsed() > 400) {
                    break;
                }
                QTest::qWait(20);
            }
            return dev.frame();
        };
        out << settled();
        for (int tab = 1; tab < 4; tab++) {
            int x = 4 + 232 * (2 * tab + 1) / 8; // the tab row is the screen's width - 8
            dev.pen(SimDevice::PenDown, x, 9);
            dev.pen(SimDevice::PenUp, x, 9);
            out << settled();
        }
        int x = 4 + 232 / 8;
        dev.pen(SimDevice::PenDown, x, 9);
        dev.pen(SimDevice::PenUp, x, 9);
        QTest::qWait(300);
        dev.pen(SimDevice::PenDown, 190, 219);
        dev.pen(SimDevice::PenUp, 190, 219);
        out << settled();
        dev.stop();
        return out;
    }

    static void compare(const QVector<QImage> &a, const QVector<QImage> &b, const QString &what)
    {
        QCOMPARE(a.size(), 5);
        QCOMPARE(b.size(), 5);
        for (int i = 0; i < a.size(); i++) {
            if (a[i] != b[i]) {
                QString dir = QDir::tempPath() + "/formcode-diff";
                QDir().mkpath(dir);
                a[i].save(QString("%1/%2-%3-lua.png").arg(dir, what).arg(i));
                b[i].save(QString("%1/%2-%3.png").arg(dir, what).arg(i));
                QFAIL(qPrintable(QString("%1 screen %2 differs from Lua's (pictures in %3)")
                                     .arg(what)
                                     .arg(i)
                                     .arg(dir)));
            }
        }
        for (int i = 1; i < 4; i++) {
            QVERIFY(a[i] != a[i - 1]); // each tab shows its own
        }
        QVERIFY(a[0] != a[4]); // the handler moved the slider
    }

  private slots:
    void designFile()
    {
        Form f = sample();
        f.controls[2].handler = "level_up";
        f.previewScroll["PANE"] = 20;
        QByteArray json = f.toJson();
        QVERIFY(Form::isDesignFile(json));
        QVERIFY(!Form::isDesignFile(f.toLua("main")));
        Form back;
        QString err;
        QVERIFY2(Form::fromJson(json, &back, &err), qPrintable(err));
        QCOMPARE(back.toJson(), json);
        QCOMPARE(back.toLua("main"), f.toLua("main"));
        QCOMPARE(back.controls[2].handlerName(), QString("level_up"));
        QCOMPARE(back.controls[3].handlerName(), QString("sound_changed"));
        QCOMPARE(back.controls[1].handlerName(), QString()); // a label sends nothing
        QVERIFY(!Form::fromJson("{\"almanac-studio-form\": 2}", &back, &err));
        QVERIFY(err.contains("newer"));
    }

    // "Use This Form in main.lua"
    void connects()
    {
        const QString plain = "local ID = 1\n\nlocal app = {}\n\nfunction app.start()\n  pda.title(\"A\")\nend\n\n"
                              "function app.control(id, value)\nend\n\nreturn app\n";
        QString s = plain, err;
        QVERIFY2(connectForm("main", &s, &err), qPrintable(err));
        QCOMPARE(s, QString("local ID = 1\n\nlocal form = require(\"forms.main\")\nlocal app = {}\n\n"
                            "function app.start()\n  form.create(app)\n  pda.title(\"A\")\nend\n\n"
                            "function app.control(id, value, col)\n"
                            "  if form.control(app, id, value, col) then return end\nend\n\nreturn app\n"));
        QCOMPARE(luaSyntaxError(s.toUtf8(), "a/main.lua"), QString());
        // once is enough; a second form gets a name of its own
        const QString once = s;
        QVERIFY(connectForm("main", &s, &err));
        QCOMPARE(s, once);
        QVERIFY(connectForm("more", &s, &err));
        QVERIFY(s.contains("local more_form = require(\"forms.more\")"));
        QVERIFY(s.contains("  more_form.create(app)\n"));
        QVERIFY(s.contains("  if more_form.control(app, id, value, col) then return end\n"));
        QCOMPARE(luaSyntaxError(s.toUtf8(), "a/main.lua"), QString());
        // no control function yet, and other names
        s = "local me = {}\nfunction me.start()\nend\nreturn me\n";
        QVERIFY(connectForm("main", &s, &err));
        QVERIFY(s.contains("function me.control(id, value, col)\n  if form.control(me, id, value, col) then return end\nend\n\nreturn me\n"));
        QCOMPARE(luaSyntaxError(s.toUtf8(), "a/main.lua"), QString());
        s = "local me = {}\nfunction me.start()\nend\nfunction me.control(...)\nend\nreturn me\n";
        QVERIFY(connectForm("main", &s, &err));
        QVERIFY(s.contains("form.control(me, ...)"));
        // laid out in another way: said, and left alone
        const QString other = "return {start = function() end}\n";
        s = other;
        QVERIFY(!connectForm("main", &s, &err));
        QVERIFY(!err.isEmpty());
        QCOMPARE(s, other);
    }

    void savesAndWires()
    {
        QTemporaryDir tmp;
        Form f = sample();
        QString err;
        // C: the .c in CMakeLists.txt once; the handler added once, with the include
        Project c;
        QVERIFY2(Project::create(tmp.path(), "fc", "FC", &c, &err, Project::Lang::C),
                 qPrintable(err));
        QStringList notes;
        QVERIFY2(saveForm(c, "main", f, &err, &notes), qPrintable(err));
        QVERIFY2(saveForm(c, "main", f, &err), qPrintable(err));
        QCOMPARE(notes.size(), 1);
        QCOMPARE(read(c.path("CMakeLists.txt")).count("src/forms/main.c"), 1);
        QVERIFY(QFileInfo::exists(c.path("forms/main.form")));
        QVERIFY(read(c.path("src/forms/main.h")).contains("MAIN_PLUS = "));
        QVERIFY(!c.packageFiles(false).contains("forms/main.form"));
        QString src = read(c.path("src/main.c")), before;
        int line = 0;
        QVERIFY2(addHandler(Project::Lang::C, "main", f.controls[2], &src, &line, &err),
                 qPrintable(err));
        QVERIFY(src.contains("#include \"forms/main.h\"\n"));
        QVERIFY(src.contains("void on_plus_tapped(void)\n{"));
        QCOMPARE(src.split('\n')[line - 1], QString("    "));
        before = src;
        int again = 0;
        QVERIFY(addHandler(Project::Lang::C, "main", f.controls[2], &src, &again, &err));
        QCOMPARE(src, before);
        QCOMPARE(again, line);
        removeFormCode(c, "main");
        QVERIFY(!read(c.path("CMakeLists.txt")).contains("src/forms/main.c"));
        QVERIFY(!QFileInfo::exists(c.path("src/forms/main.c")));

        // Rust: mod.rs and `mod forms;`, the handler in an impl block for the app
        if (cargoPdaPath().isEmpty()) {
            QSKIP("no cargo-pda: Rust left out");
        }
        Project r;
        QVERIFY2(Project::create(tmp.path(), "fr", "FR", &r, &err, Project::Lang::Rust),
                 qPrintable(err));
        if (!QFileInfo::exists(r.path("src/lib.rs"))) {
            write(r.path("src/lib.rs"), "//! FR\n#![no_std]\n\nstruct MyApp;\npda::app!(MyApp);\n");
        }
        notes.clear();
        QVERIFY2(saveForm(r, "main", f, &err, &notes), qPrintable(err));
        QVERIFY2(saveForm(r, "main", f, &err), qPrintable(err));
        QCOMPARE(read(r.path("src/forms/mod.rs")).count("pub mod main;"), 1);
        QString lib = read(r.path("src/lib.rs"));
        QCOMPARE(lib.count("mod forms;"), 1);
        QVERIFY(lib.indexOf("mod forms;") > lib.indexOf("#![no_std]"));
        QVERIFY2(addHandler(Project::Lang::Rust, "main", f.controls[2], &lib, &line, &err),
                 qPrintable(err));
        QVERIFY(lib.contains("impl forms::main::Events for MyApp {\n    /// PLUS: tapped.\n    fn "
                             "plus_tapped(&mut self) {"));
        QVERIFY(addHandler(Project::Lang::Rust, "main", f.controls[3], &lib, &line, &err));
        QVERIFY(lib.contains("fn sound_changed(&mut self, on: bool)"));
        QCOMPARE(lib.count("impl forms::main::Events"), 1);
        before = lib;
        QVERIFY(addHandler(Project::Lang::Rust, "main", f.controls[2], &lib, &again, &err));
        QCOMPARE(lib, before);

        // Lua: the module and the design file; the handler before `return app`
        Project l;
        QVERIFY2(Project::create(tmp.path(), "fl", "FL", &l, &err), qPrintable(err));
        QVERIFY2(saveForm(l, "main", f, &err), qPrintable(err));
        QVERIFY(read(l.path("forms/main.lua")).contains("function F.control(on, id, value, col)"));
        QVERIFY(l.packageFiles(false).contains("forms/main.lua"));
        QVERIFY(!l.packageFiles(false).contains("forms/main.form"));
        QString m = read(l.path("main.lua"));
        QVERIFY(addHandler(Project::Lang::Lua, "main", f.controls[3], &m, &line, &err));
        QVERIFY(m.contains("function app.sound_changed(on)\n  \nend\n\nreturn app"));
        QCOMPARE(m.split('\n')[line - 1], QString("  "));
    }

    // A Lua form from before the design file opens from its .lua and gains a .form when
    // saved; the Lua it writes is the same.
    void oldLuaForm()
    {
        QTemporaryDir tmp;
        Project l;
        QString err;
        QVERIFY2(Project::create(tmp.path(), "old", "Old", &l, &err), qPrintable(err));
        Form f = sample();
        QVERIFY(write(l.path("forms/main.lua"), f.toLua("main")));
        SimDevice dev(tmp.path() + "/device");
        FormDesigner d(l.path("forms/main.form"), &dev);
        d.setProject(l);
        QVERIFY2(d.load(&err), qPrintable(err));
        QCOMPARE(d.form().controls.size(), f.controls.size());
        d.edit([](Form &x) { x.title = "Old"; });
        QVERIFY2(d.save(&err), qPrintable(err));
        QVERIFY(Form::isDesignFile(read(l.path("forms/main.form")).toUtf8()));
        Form g; // (read from Lua, the controls come in the order it makes them)
        QVERIFY(Form::fromLua(f.toLua("main"), &g, &err));
        g.title = "Old";
        QCOMPARE(read(l.path("forms/main.lua")).toUtf8(), g.toLua("main"));
        QVERIFY(d.load(&err)); // now from the design file
        QCOMPARE(d.form().title, QString("Old"));
    }

    void sameInAllThree()
    {
        QTemporaryDir tmp;
        if (qEnvironmentVariableIsSet("FORMCODE_KEEP")) { // to look at the projects
            tmp.setAutoRemove(false);
            qInfo() << "projects in" << tmp.path();
        }
        Form f = sample();
        QString err;
        QStringList log;

        Project l;
        QVERIFY2(Project::create(tmp.path(), "fl", "FL", &l, &err), qPrintable(err));
        QVERIFY2(saveForm(l, "main", f, &err), qPrintable(err));
        QVERIFY(write(l.path("main.lua"), R"(local form = require("forms.main")
local app = {}
function app.start() form.create(app) end
function app.control(id, value, col)
  if form.control(app, id, value, col) then return end
end
function app.plus_tapped() pda.set(form.LEVEL, 80) end
return app
)"));
        QVector<QImage> lua = screens(l, tmp.path(), &log);
        QVERIFY2(lua.size() == 5, qPrintable(log.join('\n')));
        QVERIFY2(!log.join('\n').contains("Error"), qPrintable(log.join('\n')));

        if (NativeBuild::missingTool(Project{{}, {}, {}, Project::Lang::C, {}}, false).isEmpty()) {
            Project c;
            QVERIFY2(Project::create(tmp.path(), "fc", "FC", &c, &err, Project::Lang::C),
                     qPrintable(err));
            QVERIFY(write(c.path("src/main.c"), R"(#include "pda_native.h"
#include "forms/main.h"

void on_plus_tapped(void)
{
    pda_ctl_set_value(MAIN_LEVEL, 80);
    pda_ctl_draw(MAIN_LEVEL);
}

static void start(void)
{
    main_form_create();
}

static void event(const pda_event_t *e)
{
    if (e->type == PDA_EVT_CONTROL) {
        main_form_control(e->id, e->value);
    }
}

static void stop(void)
{
}

PDA_APP(start, event, stop);
)"));
            QVERIFY2(saveForm(c, "main", f, &err), qPrintable(err));
            NativeBuild b;
            QStringList out;
            connect(&b, &NativeBuild::line, this, [&out](int, const QString &s) { out << s; });
            QVERIFY2(b.start(c, false) && b.waitForFinished(240000), qPrintable(out.join('\n')));
            log.clear();
            compare(lua, screens(c, tmp.path(), &log), "c");
        }

        if (!cargoPdaPath().isEmpty()) {
            Project r;
            QVERIFY2(Project::create(tmp.path(), "fr", "FR", &r, &err, Project::Lang::Rust),
                     qPrintable(err));
            QVERIFY(write(r.path("src/lib.rs"), R"(//! The form test in Rust.
#![no_std]

use pda::{App, Event};

struct FormApp;

impl forms::main::Events for FormApp {
    fn plus_tapped(&mut self) {
        let _ = pda::ctl::set_value(forms::main::LEVEL, 80);
        pda::ctl::draw(forms::main::LEVEL);
    }
}

impl App for FormApp {
    fn start() -> Self {
        let _ = forms::main::create::<FormApp>();
        FormApp
    }

    fn event(&mut self, e: &Event) {
        if let Event::Control { id, value, .. } = *e {
            forms::main::control(self, id, value);
        }
    }
}

pda::app!(FormApp);
)"));
            QVERIFY2(saveForm(r, "main", f, &err), qPrintable(err));
            NativeBuild b;
            QStringList out;
            connect(&b, &NativeBuild::line, this, [&out](int, const QString &s) { out << s; });
            QVERIFY2(b.start(r, false) && b.waitForFinished(600000), qPrintable(out.join('\n')));
            QVERIFY2(!out.join('\n').contains("warning:"), qPrintable(out.join('\n')));
            log.clear();
            compare(lua, screens(r, tmp.path(), &log), "rust");
        }
    }
};

QTEST_MAIN(TestFormCode)
#include "test_formcode.moc"
