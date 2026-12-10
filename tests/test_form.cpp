// test_form.cpp — forms: generated Lua compiles with the device's Lua and reads back the
// same (places, anchors, tabs, fields, handlers); problems are found.
#include <QtTest>

#include "form.h"
#include "luacheck.h"
#include "pbmicon.h"

extern "C" {
#include "pda.h"
}

class TestForm : public QObject
{
    Q_OBJECT
  private:
    static Form sample()
    {
        Form f;
        f.title = "Tally \"Pro\"";
        FormControl tabs = f.make("tabs", {4, 18});
        tabs.name = "PAGES";
        tabs.props["items"] = QStringList{"Count", "Laps", "Notes"};
        tabs.h = FormControl::FillW; // 228 wide on 240, grows with the screen
        f.controls << tabs;
        FormControl plus = f.make("button", {150, 200});
        plus.name = "PLUS";
        plus.props["text"] = "+";
        plus.props["font"] = "large";
        plus.h = FormControl::Right;
        plus.v = FormControl::Bottom;
        plus.tabs = "PAGES";
        plus.tab = 1;
        f.controls << plus;
        FormControl list = f.make("list", {8, 40});
        list.name = "LAPS";
        list.props["items"] = QStringList{"Lap 1", "Lap, 2", "Ünïcode\nline"};
        list.props["sel"] = 2;
        list.v = FormControl::FillH;
        list.tabs = "PAGES";
        list.tab = 2;
        f.controls << list;
        FormControl t = f.make("table", {8, 40});
        t.name = "GRID";
        t.props["rows"] = 12;
        t.props["cols"] = 2;
        t.props["widths"] = QVariantList{80, 0};
        t.props["cell"] = "grid_cell";
        t.tabs = "PAGES";
        t.tab = 3;
        f.controls << t;
        FormControl g = f.make("gadget", {170, 40});
        g.name = "PAD"; // draw function left to its default name
        f.controls << g;
        FormControl fld = f.make("field", {60, 60});
        fld.name = "NOTE";
        fld.props["multiline"] = true;
        fld.props["max"] = 500;
        f.controls << fld;
        return f;
    }

  private slots:
    void roundTrip()
    {
        Form f = sample();
        QVERIFY2(f.problems().isEmpty(), qPrintable(f.problems().join("; ")));
        QByteArray lua = f.toLua("main");
        QVERIFY(Form::isGenerated(lua));
        QCOMPARE(luaSyntaxError(lua, "app/forms/main.lua"), QString());
        QVERIFY(lua.contains("x = W - "));
        QVERIFY(lua.contains("w = W - 12")); // 228 = W - 12
        QVERIFY(lua.contains("cell = on.grid_cell"));
        QVERIFY(lua.contains("draw = on.draw_pad"));

        Form g;
        QString err;
        QVERIFY2(Form::fromLua(lua, &g, &err), qPrintable(err));
        QCOMPARE(g.title, f.title);
        QCOMPARE(g.controls.size(), f.controls.size());
        for (const FormControl &a : f.controls) {
            int i = g.indexOf(a.name);
            QVERIFY2(i >= 0, qPrintable(a.name));
            const FormControl &b = g.controls[i];
            QCOMPARE(b.kind, a.kind);
            QCOMPARE(b.id, a.id);
            QCOMPARE(b.r, a.r);
            QCOMPARE((int)b.h, (int)a.h);
            QCOMPARE((int)b.v, (int)a.v);
            QCOMPARE(b.tabs, a.tabs);
            if (!a.tabs.isEmpty()) {
                QCOMPARE(b.tab, a.tab);
            }
            for (auto it = a.props.begin(); it != a.props.end(); ++it) {
                QCOMPARE(b.prop(it.key()), it.value());
            }
        }
        QCOMPARE(g.controls[g.indexOf("PAD")].prop("draw").toString(), QString("draw_pad"));
        // Saving what was read gives the same file.
        QCOMPARE(QString(g.toLua("main")), QString(lua));
    }

    void aligns()
    {
        Form f;
        for (QRect r : {QRect(10, 10, 50, 20), QRect(40, 60, 30, 10), QRect(100, 100, 80, 40)}) {
            FormControl c = f.make("button", r.topLeft());
            c.r = r;
            f.controls << c;
        }
        Form g = f;
        g.align({0, 1, 2}, 0, Align::Left);
        QCOMPARE(g.controls[1].r.x(), 10);
        QCOMPARE(g.controls[2].r.x(), 10);
        QCOMPARE(g.controls[0].r, f.controls[0].r); // the reference stays
        g = f;
        g.align({0, 2}, 2, Align::Right);
        QCOMPARE(g.controls[0].r.x() + 50, 180);
        QCOMPARE(g.controls[1].r, f.controls[1].r); // not in the selection
        g = f;
        g.align({0, 1}, 0, Align::VCenter);
        QCOMPARE(g.controls[1].r.y(), 15);
        g = f;
        g.align({0, 1, 2}, 2, Align::SameWidth);
        QCOMPARE(g.controls[0].r.width(), 80);
        QCOMPARE(g.controls[1].r.size(), QSize(80, 10));
        // Spread: outermost stay, equal gaps between.
        g = f;
        g.align({2, 0, 1}, 0, Align::SpreadH);
        QCOMPARE(g.controls[0].r.x(), 10);
        QCOMPARE(g.controls[2].r.x(), 100);
        // span 10..180 = 170, widths 160, gaps 5: 10-60, 65-95, 100-180
        QCOMPARE(g.controls[1].r.x(), 65);
        g = f;
        g.align({0, 1}, 0, Align::SpreadV); // needs three
        QCOMPARE(g.controls[1].r, f.controls[1].r);
        // Stays inside the design area.
        g = f;
        g.controls[0].r = QRect(200, 0, 40, 10);
        g.align({0, 2}, 0, Align::Left);
        QCOMPARE(g.controls[2].r.x(), Form::kDesign - 80);
    }

    void images()
    {
        Form f;
        FormControl img = f.make("image", {100, 60});
        img.name = "LOGO";
        QByteArray bits;
        for (int i = 0; i < 2 * 12; i++) {
            bits += char(i % 3 == 0 ? 0x00 : i % 3 == 1 ? 0xff : 0x5a);
        }
        img.props["bits"] = bits;
        img.props["width"] = 12;
        img.props["height"] = 12;
        f.controls << img;
        QVERIFY(f.problems().isEmpty());
        QByteArray lua = f.toLua("main");
        if (!lua.contains("hex(\"00ff5a")) {
            qWarning("%s", lua.constData());
        }
        QVERIFY(lua.contains("local function hex(s)"));
        QVERIFY(lua.contains("bits = hex(\"00ff5a"));
        QCOMPARE(luaSyntaxError(lua, "app/forms/main.lua"), QString());
        Form g;
        QString err;
        QVERIFY2(Form::fromLua(lua, &g, &err), qPrintable(err));
        QCOMPARE(g.controls[0].prop("bits").toByteArray(), bits);
        QCOMPARE(g.controls[0].prop("width").toInt(), 12);
        QCOMPARE(QString(g.toLua("main")), QString(lua));
        // Too few bytes for the size is a problem.
        f.controls[0].props["height"] = 40;
        QVERIFY(f.problems().join(" ").contains("bitmap is smaller"));
        // No image, no helper.
        QVERIFY(!Form().toLua("x").contains("hex("));
    }

    void styles()
    {
        // Revision 8: a style per kind, password and number fields, an icon button.
        Form f;
        FormControl sw = f.make("checkbox", {8, 20});
        QSize box = sw.r.size();
        sw.props["style"] = "switch";
        QCOMPARE(Form::defaultSize(sw), box + QSize(10, 0)); // a switch is wider
        sw.r.setSize(Form::defaultSize(sw));
        f.controls << sw;
        FormControl lab = f.make("label", {8, 40});
        lab.props["style"] = "wrap reversed";
        lab.r.setSize({200, 30});
        f.controls << lab;
        FormControl fld = f.make("field", {8, 80});
        fld.props["style"] = "boxed";
        fld.props["password"] = true;
        f.controls << fld;
        FormControl bar = f.make("progress", {8, 110});
        bar.props["style"] = "chomp";
        f.controls << bar;
        QVERIFY(f.problems().join(" ").contains("chomp bar needs a height"));
        f.controls.last().r.setHeight(pda_font_height(PDA_FONT_STD) + 3);
        FormControl btn = f.make("button", {8, 140});
        btn.props["style"] = "icon";
        btn.r.setSize({40, 36});
        f.controls << btn;
        QVERIFY(f.problems().join(" ").contains("needs an icon"));
        PbmIcon sun(16, 16);
        sun.flood(0, 0, true);
        f.controls.last().props["bits"] = sun.toBits();
        QVERIFY2(f.problems().isEmpty(), qPrintable(f.problems().join("; ")));
        QByteArray lua = f.toLua("main");
        QVERIFY(lua.contains("style = \"switch\""));
        QVERIFY(lua.contains("style = \"wrap reversed\""));
        QVERIFY(lua.contains("password = true"));
        QVERIFY(lua.contains("style = \"chomp\""));
        QVERIFY(lua.contains("bits = hex(\"ffff"));
        QVERIFY(!lua.contains("width = 16")); // the device's default for an icon
        QCOMPARE(luaSyntaxError(lua, "app/forms/main.lua"), QString());
        Form g;
        QString err;
        QVERIFY2(Form::fromLua(lua, &g, &err), qPrintable(err));
        QCOMPARE(g.controls[1].prop("style").toString(), QString("wrap reversed"));
        QCOMPARE(g.controls[2].prop("password").toBool(), true);
        QCOMPARE(QString(g.toLua("main")), QString(lua));
        // The classic look writes nothing.
        QVERIFY(!Form().toLua("x").contains("style"));
    }

    void widgets()
    {
        // Revision 9: charts, month calendars, keypads, icons and the new styles.
        Form f;
        FormControl ch = f.make("chart", {8, 20});
        QCOMPARE(ch.r.size(), QSize(120, 60));
        ch.props["style"] = "bar";
        ch.props["values"] = QVariantList{1, -2, 3};
        f.controls << ch;
        FormControl mo = f.make("month", {8, 84});
        mo.props["month"] = 3;
        f.controls << mo;
        QVERIFY(f.problems().join(" ").contains("give a year"));
        f.controls.last().props["year"] = 2027;
        FormControl ic = f.make("icon", {140, 20});
        ic.props["icon"] = "wifi";
        f.controls << ic;
        FormControl lab = f.make("label", {160, 20});
        lab.props["style"] = "badge";
        f.controls << lab;
        FormControl fld = f.make("field", {130, 40});
        fld.props["style"] = "search";
        fld.r.setWidth(100);
        f.controls << fld;
        QVERIFY2(f.problems().isEmpty(), qPrintable(f.problems().join("; ")));
        QByteArray lua = f.toLua("main");
        QVERIFY(lua.contains("pda.chart{"));
        QVERIFY(lua.contains("values = {1, -2, 3}"));
        QVERIFY(lua.contains("style = \"bar\""));
        QVERIFY(lua.contains("year = 2027"));
        QVERIFY(lua.contains("icon = \"wifi\""));
        QVERIFY(lua.contains("style = \"badge\""));
        QVERIFY(lua.contains("style = \"search\""));
        QCOMPARE(luaSyntaxError(lua, "app/forms/main.lua"), QString());
        Form g;
        QString err;
        QVERIFY2(Form::fromLua(lua, &g, &err), qPrintable(err));
        QCOMPARE(g.controls[0].prop("values").toList().size(), 3);
        QCOMPARE(g.controls[2].prop("icon").toString(), QString("wifi"));
        QCOMPARE(QString(g.toLua("main")), QString(lua));
        // A keypad's digits and a chart's line are the defaults: nothing written.
        Form k;
        k.controls << k.make("keypad", {8, 8});
        QVERIFY(!k.toLua("k").contains("style"));
        // A new chart's sample values reach the device.
        Form c;
        c.controls << c.make("chart", {8, 8});
        QVERIFY(c.toLua("c").contains("values = {3, 5, 4, 7, 6, 9}"));
    }

    void panes()
    {
        // Revision 11: a pane first, the controls in it after, with pane = and no anchors.
        Form f;
        FormControl ck = f.make("checkbox", {8, 8});
        ck.pane = "PANE1";
        ck.r.moveTo(8, 400);
        ck.h = FormControl::Right; // ignored in a pane
        f.controls << ck;
        FormControl p = f.make("pane", {0, 20});
        p.name = "PANE1";
        f.controls << p;
        QVERIFY2(f.problems().isEmpty(), qPrintable(f.problems().join("; ")));
        QCOMPARE(f.paneContent("PANE1"), 400 + ck.r.height() + 2);
        QByteArray lua = f.toLua("main");
        QVERIFY(lua.indexOf("pda.pane{") < lua.indexOf("pda.checkbox{"));
        QVERIFY(lua.contains("pane = F.PANE1, x = 8, y = 400"));
        QCOMPARE(luaSyntaxError(lua, "app/forms/main.lua"), QString());
        Form g;
        QString err;
        QVERIFY2(Form::fromLua(lua, &g, &err), qPrintable(err));
        QCOMPARE(g.controls[1].pane, QString("PANE1")); // in the file's order
        QCOMPARE(g.controls[1].r.topLeft(), QPoint(8, 400));
        QCOMPARE(g.controls[1].h, FormControl::Left);
        // Too wide for the pane's view (its scroll bar takes 9 of its 232).
        f.controls[0].r.setWidth(230);
        QVERIFY(f.problems().join(" ").contains("scroll bar"));
    }

    void toolkit()
    {
        // Revision 10: ink pads, toolbars, swatches and the new styles.
        Form f;
        FormControl sk = f.make("sketch", {8, 8});
        QCOMPARE(sk.r.size(), QSize(224, 80));
        sk.props["style"] = "sign";
        f.controls << sk;
        FormControl tb = f.make("toolbar", {8, 92});
        f.controls << tb;
        FormControl sw = f.make("swatch", {8, 118});
        sw.props["value"] = 4;
        f.controls << sw;
        FormControl fld = f.make("field", {8, 144});
        fld.props["style"] = "combo";
        f.controls << fld;
        QVERIFY(f.problems().join(" ").contains("needs choices"));
        f.controls.last().props["items"] = QStringList{"Apples", "Pears"};
        FormControl g = f.make("progress", {8, 164});
        g.props["style"] = "gauge";
        f.controls << g;
        QVERIFY(f.problems().join(" ").contains("gauge needs"));
        f.controls.last().r.setSize({110, 72});
        f.controls.last().r.moveTo(120, 140);
        QVERIFY2(f.problems().isEmpty(), qPrintable(f.problems().join("; ")));
        QByteArray lua = f.toLua("main");
        QVERIFY(lua.contains("pda.sketch{"));
        QVERIFY(lua.contains("style = \"sign\""));
        QVERIFY(lua.contains("pda.toolbar{"));
        QVERIFY(lua.contains("value = 4"));
        QVERIFY(lua.contains("items = {\"Apples\", \"Pears\"}"));
        QVERIFY(lua.contains("style = \"gauge\""));
        QCOMPARE(luaSyntaxError(lua, "app/forms/main.lua"), QString());
        Form h;
        QString err;
        QVERIFY2(Form::fromLua(lua, &h, &err), qPrintable(err));
        QCOMPARE(QString(h.toLua("main")), QString(lua));
    }

    void extras()
    {
        // Revision 13: the styles of the Extras example.
        Form f;
        FormControl tabs = f.make("tabs", {4, 2});
        tabs.props["style"] = "segment";
        f.controls << tabs;
        FormControl list = f.make("list", {4, 24});
        list.props["style"] = "icons columns";
        list.props["items"] = QStringList{"mail\tInbox\t12", "flag\tFlagged\t3"};
        f.controls << list;
        FormControl pop = f.make("popup", {4, 90});
        pop.props["style"] = "button";
        f.controls << pop;
        FormControl fld = f.make("field", {4, 110});
        fld.props["style"] = "suggest";
        f.controls << fld;
        QVERIFY(f.problems().join(" ").contains("suggest field needs choices"));
        f.controls.last().props["items"] = QStringList{"Bath", "York"};
        FormControl wheel = f.make("stepper", {180, 24});
        wheel.props["style"] = "wheel";
        f.controls << wheel;
        QVERIFY(f.problems().join(" ").contains("wheel needs"));
        f.controls.last().r.setSize({46, 54});
        FormControl bar = f.make("scrollbar", {220, 130});
        bar.props["style"] = "arrows";
        bar.r.setSize({12, 26});
        f.controls << bar;
        FormControl meter = f.make("progress", {4, 140});
        meter.props["style"] = "meter";
        meter.r.setSize({22, 90});
        f.controls << meter;
        FormControl hearts = f.make("slider", {40, 140});
        hearts.props["style"] = "hearts";
        f.controls << hearts;
        QVERIFY2(f.problems().isEmpty(), qPrintable(f.problems().join("; ")));
        QByteArray lua = f.toLua("main");
        for (const char *s : {"style = \"segment\"", "style = \"icons columns\"",
                              "style = \"button\"", "style = \"suggest\"", "style = \"wheel\"",
                              "style = \"arrows\"", "style = \"meter\"", "style = \"hearts\""}) {
            QVERIFY2(lua.contains(s), s);
        }
        QCOMPARE(luaSyntaxError(lua, "app/forms/main.lua"), QString());
        Form h;
        QString err;
        QVERIFY2(Form::fromLua(lua, &h, &err), qPrintable(err));
        QCOMPARE(QString(h.toLua("main")), QString(lua));
    }

    void textQrPicture()
    {
        // Revisions 22-24: a text view with several lines of Markdown, a QR code and a
        // picture from the package survive the trip through Lua.
        Form f;
        FormControl tv = f.make("textview", {0, 0});
        tv.props["text"] = QString("# Help\nA \"quoted\" word, a [link](next).\n- one\n- two");
        tv.props["style"] = "frame";
        f.controls << tv;
        FormControl qr = f.make("qr", {60, 184});
        qr.props["style"] = "high";
        qr.r.setSize({56, 56});
        f.controls << qr;
        FormControl pic = f.make("picture", {120, 184});
        pic.props["file"] = "pkg:images/map.png";
        pic.props["style"] = "plain frame";
        pic.r.setSize({100, 56});
        f.controls << pic;
        QVERIFY2(f.problems().isEmpty(), qPrintable(f.problems().join("; ")));
        QByteArray lua = f.toLua("main");
        for (const char *s : {"pda.textview{", "\\n- one\\n- two\"", "pda.qr{",
                              "text = \"https://example.org\"", "style = \"high\"", "pda.picture{",
                              "file = \"pkg:images/map.png\"", "style = \"plain frame\""}) {
            QVERIFY2(lua.contains(s), s);
        }
        QCOMPARE(luaSyntaxError(lua, "app/forms/main.lua"), QString());
        Form h;
        QString err;
        QVERIFY2(Form::fromLua(lua, &h, &err), qPrintable(err));
        QCOMPARE(h.controls[0].prop("text").toString(), tv.props["text"].toString());
        QCOMPARE(QString(h.toLua("main")), QString(lua));
    }

    void sortTreePathHint()
    {
        // Revision 25: column titles and a sort order on a table, several rows chosen, a
        // tree, a path bar and a field hint survive the trip through Lua; a table without
        // titles writes none (an empty list would show a header). (Tab rows are written
        // first, so the path bar comes first here too.)
        Form f;
        FormControl p = f.make("tabs", {0, 192});
        p.props["style"] = "path";
        p.props["items"] = QStringList{"Card", "PDA"};
        f.controls << p;
        FormControl t = f.make("table", {0, 0});
        t.props["cols"] = 2;
        t.props["heads"] = QStringList{"Name", "Size"};
        t.props["sort"] = 2;
        t.props["desc"] = true;
        t.r.setSize({228, 80});
        f.controls << t;
        FormControl plain = f.make("table", {0, 84});
        plain.r.setSize({228, 40});
        f.controls << plain;
        FormControl m = f.make("list", {0, 128});
        m.props["style"] = "multi";
        f.controls << m;
        FormControl tr = f.make("list", {110, 128});
        tr.props["style"] = "tree";
        tr.props["items"] = QStringList{"folder\tPDA", "  note\tmemo.md"};
        f.controls << tr;
        FormControl fd = f.make("field", {0, 214});
        fd.props["hint"] = "Search";
        f.controls << fd;
        FormControl nm = f.make("field", {120, 214});
        nm.props["words"] = false; // revision 34
        f.controls << nm;
        QVERIFY2(f.problems().isEmpty(), qPrintable(f.problems().join("; ")));
        QByteArray lua = f.toLua("main");
        for (const char *s :
             {"heads = {\"Name\", \"Size\"}", "sort = 2", "desc = true", "style = \"multi\"",
              "style = \"tree\"", "style = \"path\"", "hint = \"Search\"", "words = false"}) {
            QVERIFY2(lua.contains(s), s);
        }
        QCOMPARE(lua.count("heads ="), 1);
        QCOMPARE(luaSyntaxError(lua, "app/forms/main.lua"), QString());
        Form h;
        QString err;
        QVERIFY2(Form::fromLua(lua, &h, &err), qPrintable(err));
        QStringList got;
        for (const FormControl &c : h.controls) {
            if (c.kind == "table" && !c.prop("heads").toStringList().isEmpty()) {
                got = c.prop("heads").toStringList();
            }
        }
        QCOMPARE(got, (QStringList{"Name", "Size"}));
        QCOMPARE(QString(h.toLua("main")), QString(lua));
    }

    void twoSides()
    {
        // Revision 27: a split and controls on its sides survive the trip through Lua, the
        // split written first, the controls' places from their side's corner (no
        // anchors); the side rectangles follow the device's rules.
        Form f;
        FormControl sp = f.make("split", {0, 18});
        sp.name = "SPLIT1";
        sp.props["text"] = "Birds";
        f.controls << sp; // first: it is written first
        FormControl l = f.make("list", {0, 0});
        l.split = "SPLIT1";
        l.side = 1;
        l.r = QRect(2, 2, 236, 200);
        f.controls << l;
        FormControl b = f.make("label", {0, 0});
        b.split = "SPLIT1";
        b.side = 2;
        b.r.moveTo(4, 6);
        f.controls << b;
        QVERIFY2(f.problems().isEmpty(), qPrintable(f.problems().join("; ")));
        QByteArray lua = f.toLua("main");
        QVERIFY(lua.indexOf("pda.split{") < lua.indexOf("pda.list{"));
        for (const char *s : {"split = F.SPLIT1, side = 1", "split = F.SPLIT1, side = 2",
                              "text = \"Birds\"", "x = 4, y = 6"}) {
            QVERIFY2(lua.contains(s), s);
        }
        QCOMPARE(luaSyntaxError(lua, "app/forms/main.lua"), QString());
        Form h;
        QString err;
        QVERIFY2(Form::fromLua(lua, &h, &err), qPrintable(err));
        int n = 0;
        for (const FormControl &c : h.controls) {
            n += c.split == "SPLIT1" ? 1 : 0;
        }
        QCOMPARE(n, 2);
        QCOMPARE(QString(h.toLua("main")), QString(lua));
        // One at a time at 240 wide: the details under the 20-pixel Back bar.
        QCOMPARE(Form::sideRect(sp, 2, QSize(240, 240)), QRect(0, 38, 240, 202));
        // Side by side at 336: the list two fifths (134), a line, the details.
        QCOMPARE(Form::sideRect(sp, 1, QSize(336, 336)).width(), 134);
        QCOMPARE(Form::sideRect(sp, 2, QSize(336, 336)).x(), 135);
        FormControl bad = f.make("button", {0, 0});
        bad.split = "NOPE";
        f.controls << bad;
        QVERIFY(!f.problems().isEmpty());
    }

    void durationCountdownWeek()
    {
        // Revision 26: a duration selector, a countdown and a week strip survive the trip
        // through Lua.
        Form f;
        FormControl w = f.make("month", {0, 0});
        w.props["style"] = "week";
        w.r.setSize({232, 46});
        f.controls << w;
        FormControl d = f.make("duration", {0, 50});
        d.props["secs"] = 150;
        d.props["style"] = "seconds";
        f.controls << d;
        FormControl c = f.make("countdown", {0, 70});
        c.props["secs"] = 300;
        c.props["style"] = "up digits";
        c.props["align"] = "center";
        c.props["run"] = true;
        c.r.setSize({232, 48});
        f.controls << c;
        QVERIFY2(f.problems().isEmpty(), qPrintable(f.problems().join("; ")));
        QByteArray lua = f.toLua("main");
        for (const char *s : {"pda.duration{", "pda.countdown{", "style = \"week\"",
                              "secs = 150", "style = \"seconds\"", "secs = 300",
                              "style = \"up digits\"", "align = \"center\"", "run = true"}) {
            QVERIFY2(lua.contains(s), s);
        }
        QCOMPARE(luaSyntaxError(lua, "app/forms/main.lua"), QString());
        Form h;
        QString err;
        QVERIFY2(Form::fromLua(lua, &h, &err), qPrintable(err));
        QCOMPARE(h.controls.size(), 3);
        QCOMPARE(QString(h.toLua("main")), QString(lua));
    }

    void anchorsPlace()
    {
        Form f = sample();
        const FormControl &plus = f.controls[f.indexOf("PLUS")];
        QRect r = plus.rectFor({336, 336});
        QCOMPARE(r.topLeft(), plus.r.topLeft() + QPoint(96, 96));
        QCOMPARE(r.size(), plus.r.size());
        const FormControl &tabs = f.controls[f.indexOf("PAGES")];
        QCOMPARE(tabs.rectFor({336, 336}).width(), 228 + 96);
    }

    void defaults()
    {
        Form f;
        FormControl b = f.make("button", {0, 0});
        QVERIFY(b.r.width() > 16 && b.r.height() > 8); // sized from its text by the OS's fonts
        QCOMPARE(b.name, QString("BUTTON1"));
        f.controls << b;
        FormControl b2 = f.make("button", {230, 230});
        QCOMPARE(b2.name, QString("BUTTON2"));
        QCOMPARE(b2.id, 2);
        QVERIFY(QRect(0, 0, 240, 240).contains(b2.r));               // kept inside
        QCOMPARE(f.make("table", {0, 0}).r.size(), QSize(228, 132)); // the device's default
    }

    void problems()
    {
        Form f = sample();
        f.controls[1].name = "PAGES";
        f.controls[2].id = f.controls[0].id;
        f.controls[3].r.moveLeft(200);
        f.controls[4].tabs = "NOPE";
        f.controls[3].tab = 9;
        QString all = f.problems().join("\n");
        QVERIFY(all.contains("Two controls are called PAGES"));
        QVERIFY(all.contains("used twice"));
        QVERIFY(all.contains("outside"));
        QVERIFY(all.contains("NOPE"));
        QVERIFY(all.contains("fewer tabs"));
        QVERIFY(!Form::validName("lower"));
        QVERIFY(Form::validFormName("main"));
        QVERIFY(!Form::validFormName("Main"));
    }

    void rowMenus()
    {
        // Revision 15: a row menu on a list and a table, written only when it has items.
        Form f;
        FormControl l = f.make("list", {8, 20});
        l.props["row_menu"] = QStringList{"Edit", "Delete"};
        l.props["style"] = "reorder"; // revision 16: dragging rows
        f.controls << l;
        f.controls << f.make("table", {8, 90});
        f.controls << f.make("list", {120, 20});
        QVERIFY2(f.problems().isEmpty(), qPrintable(f.problems().join("; ")));
        QByteArray lua = f.toLua("main");
        QCOMPARE(lua.count("row_menu = "), 1);
        QVERIFY(lua.contains("row_menu = {\"Edit\", \"Delete\"}"));
        QVERIFY(lua.contains("style = \"reorder\""));
        QCOMPARE(luaSyntaxError(lua, "app/forms/main.lua"), QString());
        Form h;
        QString err;
        QVERIFY2(Form::fromLua(lua, &h, &err), qPrintable(err));
        QCOMPARE(QString(h.toLua("main")), QString(lua));
    }

    void badFiles()
    {
        Form f;
        QString err;
        QVERIFY(!Form::isGenerated("local F = {}\nreturn F\n"));
        QVERIFY(!Form::fromLua("return 1", &f, &err));
        QVERIFY(!Form::fromLua("local F = {}\nfunction F.create() while true do end end\nreturn F",
                               &f, &err));
        QVERIFY(err.contains("too long"));
        QVERIFY(!Form::fromLua(
            "local F = {}\nfunction F.create() pda.draw_stuff{id = 1} end\nreturn F", &f, &err));
    }
};

QTEST_GUILESS_MAIN(TestForm)
#include "test_form.moc"
