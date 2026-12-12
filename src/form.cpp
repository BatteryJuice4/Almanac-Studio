// form.cpp — forms: kinds, Lua generation, reading back with the device's Lua.
#include "form.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <QObject>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
#include "pda.h"
}

namespace
{

const char *kMarker = "-- almanac-studio-form 1";

PropDef text(const QString &def = QString())
{
    return {"text", PropType::Text, def, QObject::tr("Text")};
}
PropDef font()
{
    return {
        "font", PropType::Choice, "std", QObject::tr("Font"), {"std", "bold", "large", "small"}};
}
PropDef boolean(const QString &key, bool def, const QString &label)
{
    return {key, PropType::Bool, def, label};
}
PropDef integer(const QString &key, int def, const QString &label, int min = -100000,
                int max = 100000)
{
    PropDef p{key, PropType::Int, def, label};
    p.min = min;
    p.max = max;
    return p;
}
// Revision 15: the menu a list's or table's rows open when the pen is held on one.
PropDef rowMenu()
{
    return {"row_menu", PropType::Items, QStringList{}, QObject::tr("Row menu (hold a row)")};
}

PropDef items(const QStringList &def)
{
    return {"items", PropType::Items, def, QObject::tr("Items")};
}
// Revision 8: how it looks ("classic" is the original; the device also takes names
// joined by spaces on labels, lists and sliders, offered here as ready combinations).
PropDef style(const QStringList &more)
{
    return {"style", PropType::Choice, "classic", QObject::tr("Style"),
            QStringList{"classic"} + more};
}
PropDef handler(const QString &key, const QString &label)
{
    return {key, PropType::Handler, QString(), label};
}

} // namespace

const QVector<KindDef> &formKinds()
{
    static const QVector<KindDef> kinds = {
        {"label",
         QObject::tr("Label"),
         0,
         true,
         {},
         {text("Label"),
          font(),
          {"align", PropType::Choice, "left", QObject::tr("Align"), {"left", "center", "right"}},
          style({"wrap", "heading", "reversed", "wrap reversed", "heading reversed",
                 // revision 9: shapes
                 "badge", "divider", "dotted", "group", "digits",
                 // revision 13
                 "middle", "middle reversed"})}},
        {"button",
         QObject::tr("Button"),
         0,
         true,
         {},
         {text("Button"),
          font(),
          boolean("frame", true, QObject::tr("Frame")),
          style({"default", "square", "small", "icon", "hold"}),
          integer("width", 16, QObject::tr("Icon width"), 1, 240),
          integer("height", 16, QObject::tr("Icon height"), 1, 240),
          {"bits", PropType::Bitmap, QByteArray(), QObject::tr("Icon")}}},
        {"checkbox",
         QObject::tr("Check box"),
         0,
         true,
         {},
         {text("Check box"), font(), boolean("on", false, QObject::tr("Ticked")),
          integer("group", 0, QObject::tr("Group (radios)"), 0, 255), style({"radio", "switch"})}},
        {"push",
         QObject::tr("Push button"),
         0,
         true,
         {},
         {text("Push"), font(), integer("group", 0, QObject::tr("Group"), 0, 255),
          boolean("on", false, QObject::tr("On")), style({"segment"})}},
        {"field",
         QObject::tr("Text field"),
         0,
         false,
         {120, 15},
         {text(),
          font(),
          integer("max", 100, QObject::tr("Max characters"), 1, 8192),
          boolean("multiline", false, QObject::tr("Several lines")),
          boolean("readonly", false, QObject::tr("Read only")),
          boolean("password", false, QObject::tr("Password (shown as *)")),
          boolean("number", false, QObject::tr("Numbers only")),
          style({"boxed", "search", "combo", "suggest", "view"}),
          {"items", PropType::Items, QStringList{}, QObject::tr("Choices (combo, suggest)")},
          // Revision 25: words shown small while the field is empty.
          {"hint", PropType::Text, QString(), QObject::tr("Hint (while empty)")},
          // Revision 34: word suggestions and spelling correction (off for names, codes).
          boolean("words", true, QObject::tr("Word suggestions"))}},
        {"list",
         QObject::tr("List"),
         0,
         false,
         {100, 60},
         {items({"One", "Two", "Three"}),
          integer("sel", 0, QObject::tr("Selected (0: none)"), 0, 1000),
          style({"checks", "columns", "checks columns", "details", "checks details", "grid",
                 "outline", "icons", "icons columns", "icons checks", "reorder", "checks reorder",
                 "columns reorder", "icons reorder", "multi", "multi columns", "multi icons",
                 "tree"}),
          rowMenu()}},
        {"popup",
         QObject::tr("Popup"),
         0,
         false,
         {80, 15},
         {items({"One", "Two"}), integer("sel", 0, QObject::tr("Selected (0: none)"), 0, 1000),
          style({"button"})}},
        {"repeatbutton",
         QObject::tr("Repeat button"),
         3,
         false,
         {30, 16},
         {text("+"), style({"up", "down", "left", "right"})}},
        {"datepicker", QObject::tr("Date selector"), 3, false, {80, 16}, {}},
        {"timepicker",
         QObject::tr("Time selector"),
         3,
         false,
         {70, 16},
         {boolean("none", false, QObject::tr("Offers No Time"))}},
        {"stepper",
         QObject::tr("Stepper"),
         3,
         false,
         {50, 18},
         {integer("min", 0, QObject::tr("Min")), integer("max", 100, QObject::tr("Max")),
          integer("step", 1, QObject::tr("Step"), 1), integer("value", 0, QObject::tr("Value")),
          style({"inline", "wheel", "pages"})}},
        {"slider",
         QObject::tr("Slider"),
         3,
         false,
         {120, 15},
         {integer("min", 0, QObject::tr("Min")), integer("max", 100, QObject::tr("Max")),
          integer("step", 1, QObject::tr("Step"), 1), integer("value", 0, QObject::tr("Value")),
          style({"ticks", "value", "ticks value", "vertical", "vertical ticks", "vertical value",
                 "vertical ticks value", "stars", "hearts", "dots"})}},
        {"progress",
         QObject::tr("Progress bar"),
         3,
         false,
         {120, 10},
         {integer("min", 0, QObject::tr("Min")), integer("max", 100, QObject::tr("Max")),
          integer("value", 0, QObject::tr("Value")),
          style({"segment", "chomp", "gauge", "dots", "meter", "busy"})}},
        {"tabs",
         QObject::tr("Tabs"),
         3,
         false,
         {228, 18},
         {items({"One", "Two"}), integer("sel", 1, QObject::tr("Chosen tab"), 1, 16),
          style({"segment", "bottom", "path"})}},
        {"table",
         QObject::tr("Table"),
         3,
         false,
         {228, 132},
         {integer("rows", 0, QObject::tr("Rows"), 0, 100000),
          integer("cols", 1, QObject::tr("Columns"), 1, 8),
          integer("row_h", 0, QObject::tr("Row height (0: auto)"), 0, 60),
          {"widths", PropType::IntList, QVariantList{}, QObject::tr("Widths (0: share)")},
          handler("cell", QObject::tr("Cell function")),
          rowMenu(),
          // Revision 25: column titles; a tap on one calls sort(id, col, desc).
          {"heads", PropType::Items, QStringList{}, QObject::tr("Column titles")},
          integer("sort", 0, QObject::tr("Sorted by column (0: none)"), 0, 32),
          boolean("desc", false, QObject::tr("From the end"))}},
        {"scrollbar",
         QObject::tr("Scroll bar"),
         3,
         false,
         {7, 100},
         {integer("min", 0, QObject::tr("Min")), integer("max", 0, QObject::tr("Max")),
          integer("page", 1, QObject::tr("Page"), 1), integer("value", 0, QObject::tr("Value")),
          style({"arrows"})}},
        {"gadget",
         QObject::tr("Gadget"),
         3,
         false,
         {60, 60},
         {handler("draw", QObject::tr("Draw function"))}},
        {"image",
         QObject::tr("Image"),
         3,
         false,
         {32, 32},
         {integer("width", 0, QObject::tr("Bitmap width"), 0, 240),
          integer("height", 0, QObject::tr("Bitmap height"), 0, 240),
          {"bits", PropType::Bitmap, QByteArray(), QObject::tr("Bitmap")}}},
        // Revision 9.
        {"chart",
         QObject::tr("Chart"),
         9,
         false,
         {120, 60},
         {{"values", PropType::IntList, QVariantList{3, 5, 4, 7, 6, 9}, QObject::tr("Values")},
          integer("min", 0, QObject::tr("Min (= max: from the values)"), -32768, 32767),
          integer("max", 0, QObject::tr("Max"), -32768, 32767),
          {"style",
           PropType::Choice,
           "line",
           QObject::tr("Style"),
           {"line", "bar", "spark", "dots"}}}},
        {"month",
         QObject::tr("Month calendar"),
         9,
         false,
         {224, 150},
         {integer("year", 0, QObject::tr("Year (0: today's month)"), 0, 2099),
          integer("month", 1, QObject::tr("Month"), 1, 12),
          integer("day", 1, QObject::tr("Day chosen"), 1, 31),
          style({"week"})}}, // revision 26: a week strip
        {"keypad",
         QObject::tr("Keypad"),
         9,
         false,
         {120, 100},
         {{"style", PropType::Choice, "digits", QObject::tr("Keys"), {"digits", "phone", "hex"}}}},
        {"icon",
         QObject::tr("Icon"),
         9,
         false,
         {16, 16},
         {{"icon",
           PropType::Choice,
           "alarm",
           QObject::tr("Icon"),
           {"alarm", "battery", "lock",   "star",  "mail", "warning", "signal", "wifi",
            "info",  "check",   "cross",  "heart", "home", "search",  "gear",   "calendar",
            "clock", "note",    "person", "trash", "plus", "minus",   "folder", "flag"}}}},
        // Revision 10.
        {"sketch",
         QObject::tr("Ink pad"),
         10,
         false,
         {224, 80},
         {{"style", PropType::Choice, "classic", QObject::tr("Style"), {"classic", "sign"}}}},
        // Revision 11.
        {"pane",
         QObject::tr("Scroll pane"),
         11,
         false,
         {232, 180},
         {{"style", PropType::Choice, "classic", QObject::tr("Style"), {"classic", "frame"}}}},
        {"toolbar",
         QObject::tr("Toolbar"),
         10,
         false,
         {120, 22},
         {items({"plus", "minus", "trash"})}},
        {"swatch",
         QObject::tr("Colour swatches"),
         10,
         false,
         {192, 22},
         {integer("value", 0, QObject::tr("Colour (0 black .. 7 white)"), 0, 7)}},
        // Revision 22.
        {"textview",
         QObject::tr("Text view"),
         22,
         false,
         {232, 180},
         {{"text", PropType::LongText, QString("# Title\nSome **bold** text and a [link](here)."),
           QObject::tr("Text (light Markdown)")},
          style({"frame"})}},
        // Revision 23.
        {"qr",
         QObject::tr("QR code"),
         23,
         false,
         {120, 120},
         {text("https://example.org"), style({"low", "quartile", "high"})}},
        // Revision 24.
        {"picture",
         QObject::tr("Picture"),
         24,
         false,
         {120, 120},
         {{"file", PropType::Text, QString(), QObject::tr("File (name or pkg:path)")},
          style({"plain", "frame", "plain frame"})}},
        // Revision 27: two sides (the controls on them say split = F.X, side = N).
        {"split",
         QObject::tr("Two sides"),
         27,
         false,
         {240, 222},
         {text("Back"), style({"one", "both"})}},
        // Revision 26.
        {"duration",
         QObject::tr("Duration selector"),
         26,
         false,
         {90, 16},
         {integer("secs", 0, QObject::tr("Seconds"), 0, 359999), style({"seconds"})}},
        {"countdown",
         QObject::tr("Countdown"),
         26,
         false,
         {90, 16},
         {integer("secs", 0, QObject::tr("Seconds"), 0, 359999),
          boolean("run", false, QObject::tr("Running at the start")),
          font(),
          {"align", PropType::Choice, "left", QObject::tr("Align"), {"left", "center", "right"}},
          style({"up", "digits", "up digits"})}},
    };
    return kinds;
}

const EventDef *eventFor(const QString &kind)
{
    static const QMap<QString, EventDef> events = {
        {"button", {"tapped"}},           {"repeatbutton", {"tapped"}},
        {"checkbox", {"changed", true, true}}, {"push", {"changed", true, true}},
        {"field", {"changed"}},           {"list", {"chosen", true}},
        {"popup", {"chosen", true}},      {"tabs", {"chosen", true}},
        {"toolbar", {"chosen", true}},    {"swatch", {"chosen", true}},
        {"table", {"chosen", true}},      {"datepicker", {"changed"}},
        {"timepicker", {"changed", true}}, {"month", {"chosen", true}},
        {"stepper", {"changed", true}},   {"slider", {"changed", true}},
        {"scrollbar", {"changed", true}}, {"duration", {"changed", true}},
        {"countdown", {"finished"}},      {"sketch", {"drawn"}},
        {"textview", {"linked", true}},   {"picture", {"zoomed", true}},
    };
    auto it = events.constFind(kind);
    return it == events.constEnd() ? nullptr : &it.value();
}

QString FormControl::handlerName() const
{
    const EventDef *e = eventFor(kind);
    if (!e) {
        return QString();
    }
    return handler.isEmpty() ? name.toLower() + "_" + e->verb : handler;
}

const KindDef *findKind(const QString &kind)
{
    for (const KindDef &k : formKinds()) {
        if (k.kind == kind) {
            return &k;
        }
    }
    return nullptr;
}

QVariant FormControl::prop(const QString &key) const
{
    if (props.contains(key)) {
        return props.value(key);
    }
    if (const KindDef *k = findKind(kind)) {
        for (const PropDef &p : k->props) {
            if (p.key == key) {
                return p.def;
            }
        }
    }
    return QVariant();
}

QRect FormControl::rectFor(QSize area) const
{
    int dw = area.width() - Form::kDesign, dh = area.height() - Form::kDesign;
    QRect out = r;
    if (h == Right) {
        out.moveLeft(r.x() + dw);
    } else if (h == FillW) {
        out.setWidth(r.width() + dw);
    }
    if (v == Bottom) {
        out.moveTop(r.y() + dh);
    } else if (v == FillH) {
        out.setHeight(r.height() + dh);
    }
    return out;
}

// ---- Making controls -------------------------------------------------------------------

namespace
{
pda_font_t fontOf(const QString &name)
{
    return name == "bold"    ? PDA_FONT_BOLD
           : name == "large" ? PDA_FONT_LARGE
           : name == "small" ? PDA_FONT_SMALL
                             : PDA_FONT_STD;
}
} // namespace

QSize Form::defaultSize(const FormControl &c)
{
    const KindDef *k = findKind(c.kind);
    if (!k) {
        return {40, 16};
    }
    if (!k->textSized) {
        return k->size;
    }
    // As the device sizes them (os/firmware/lua/lua_pda.c add_control()).
    pda_font_t f = fontOf(c.prop("font").toString());
    QByteArray t = c.prop("text").toString().toUtf8();
    int extra = c.kind == "label" ? 1 : c.kind == "checkbox" ? 20 : 16;
    if (c.kind == "checkbox" && c.prop("style").toString() == "switch") {
        extra += 10; // a switch is wider than a box
    }
    int w = pda_text_width(f, t.constData()) + extra;
    int h = pda_font_height(f) + (c.kind == "label" ? 0 : 4);
    return {w, h};
}

QString Form::freeName(const QString &base) const
{
    QString b = base.toUpper().remove(QRegularExpression("[^A-Z0-9_]"));
    if (b.isEmpty() || b[0].isDigit()) {
        b.prepend("C");
    }
    for (int n = 1;; n++) {
        QString name = b + QString::number(n);
        if (indexOf(name) < 0) {
            return name;
        }
    }
}

int Form::freeId() const
{
    QSet<int> used;
    for (const FormControl &c : controls) {
        used.insert(c.id);
    }
    int id = 1;
    while (used.contains(id)) {
        id++;
    }
    return id;
}

int Form::indexOf(const QString &name) const
{
    for (int i = 0; i < controls.size(); i++) {
        if (controls[i].name == name) {
            return i;
        }
    }
    return -1;
}

FormControl Form::make(const QString &kind, QPoint at) const
{
    FormControl c;
    c.kind = kind;
    c.name = freeName(kind == "checkbox" ? "check" : kind == "repeatbutton" ? "repeat" : kind);
    c.id = freeId();
    c.r = QRect(at, defaultSize(c));
    // Keep it inside the design area.
    c.r.moveLeft(qBound(0, c.r.x(), qMax(0, kDesign - c.r.width())));
    c.r.moveTop(qBound(0, c.r.y(), qMax(0, kDesign - c.r.height())));
    if (kind == "split") { // two sides fill a bigger screen: side by side from 320 wide
        c.h = FormControl::FillW;
        c.v = FormControl::FillH;
    }
    return c;
}

bool Form::validName(const QString &name)
{
    static const QRegularExpression re("^[A-Z_][A-Z0-9_]{0,31}$");
    return re.match(name).hasMatch();
}

bool Form::validFormName(const QString &name)
{
    static const QRegularExpression re("^[a-z_][a-z0-9_]{0,31}$");
    return re.match(name).hasMatch() && name != "create";
}

QRect Form::paneView(const FormControl &pane, QSize area)
{
    QRect r = pane.rectFor(area);
    int in = pane.prop("style").toString() == "frame" ? 1 : 0;
    return QRect(r.x() + in, r.y() + in, qMax(0, r.width() - 2 * in - kPaneBar),
                 r.height() - 2 * in);
}

QRect Form::sideRect(const FormControl &split, int side, QSize area)
{
    // As ui_split_side() in the device's ui/form.c.
    QRect r = split.rectFor(area);
    QString st = split.prop("style").toString();
    bool both = st == "both" || (st != "one" && r.width() >= 320);
    if (both) {
        int lw = qMax(120, r.width() * 2 / 5);
        lw = qMin(lw, r.width() - 121);
        return side == 1 ? QRect(r.x(), r.y(), lw, r.height())
                         : QRect(r.x() + lw + 1, r.y(), r.width() - lw - 1, r.height());
    }
    const int bar = 16 + 4; // the bold font's line and 4: the Back bar
    return side == 2 ? QRect(r.x(), r.y() + bar, r.width(), r.height() - bar) : r;
}

int Form::paneContent(const QString &pane) const
{
    int bottom = 0;
    for (const FormControl &c : controls) {
        if (c.pane == pane && c.kind != "pane") {
            bottom = qMax(bottom, c.r.y() + c.r.height());
        }
    }
    return bottom > 0 ? bottom + 2 : 0;
}

QStringList Form::problems() const
{
    QStringList out;
    if (controls.size() > kMaxControls) {
        out << QObject::tr("%1 controls: an app may have at most %2.")
                   .arg(controls.size())
                   .arg(kMaxControls);
    }
    QSet<QString> names;
    QSet<int> ids;
    for (const FormControl &c : controls) {
        if (!validName(c.name)) {
            out << QObject::tr("\"%1\" can't be a name: use A-Z, 0-9 and _.").arg(c.name);
        } else if (names.contains(c.name)) {
            out << QObject::tr("Two controls are called %1.").arg(c.name);
        }
        if (c.id < 1 || c.id > 65535) {
            out << QObject::tr("%1: ids are 1 to 65535.").arg(c.name);
        } else if (ids.contains(c.id)) {
            out << QObject::tr("%1: id %2 is used twice.").arg(c.name).arg(c.id);
        }
        names.insert(c.name);
        ids.insert(c.id);
        if (c.pane.isEmpty() && !QRect(0, 0, kDesign, kDesign).contains(c.r)) {
            out << QObject::tr("%1 goes outside the 240 × 240 app area.").arg(c.name);
        }
        if (c.kind == "progress" && c.prop("style").toString() == "chomp" &&
            c.r.height() < pda_font_height(PDA_FONT_STD) + 3) {
            out << QObject::tr("%1: a chomp bar needs a height of %2 or more.")
                       .arg(c.name)
                       .arg(pda_font_height(PDA_FONT_STD) + 3);
        }
        if (c.kind == "progress" && c.prop("style").toString() == "gauge" &&
            (c.r.width() < 60 || c.r.height() < 40)) {
            out << QObject::tr("%1: a gauge needs about 110 × 72 to be read.").arg(c.name);
        }
        if (c.kind == "field" &&
            (c.prop("style").toString() == "combo" || c.prop("style").toString() == "suggest") &&
            c.prop("items").toStringList().isEmpty()) {
            out << QObject::tr("%1: a %2 field needs choices.")
                       .arg(c.name, c.prop("style").toString());
        }
        if (c.kind == "stepper" && c.prop("style").toString() == "wheel" &&
            c.r.height() < 3 * pda_font_height(PDA_FONT_STD)) {
            out << QObject::tr("%1: a wheel needs three lines' height (%2 or more).")
                       .arg(c.name)
                       .arg(3 * pda_font_height(PDA_FONT_STD));
        }
        if (c.kind == "month" && c.prop("year").toInt() == 0 &&
            (c.prop("month").toInt() != 1 || c.prop("day").toInt() != 1)) {
            out << QObject::tr("%1: give a year, or the month and day are not used.").arg(c.name);
        }
        if (c.kind == "month" && c.prop("year").toInt() != 0 && c.prop("year").toInt() < 1970) {
            out << QObject::tr("%1: years are 1970 to 2099.").arg(c.name);
        }
        if (c.kind == "button" && c.prop("style").toString() == "icon" &&
            c.prop("bits").toByteArray().isEmpty()) {
            out << QObject::tr("%1: an icon button needs an icon.").arg(c.name);
        }
        if (c.kind == "image" || c.kind == "button") {
            QByteArray b = c.prop("bits").toByteArray();
            int bw = c.prop("width").toInt() > 0 ? c.prop("width").toInt() : c.r.width();
            int bh = c.prop("height").toInt() > 0 ? c.prop("height").toInt() : c.r.height();
            if (!b.isEmpty() && b.size() < (bw + 7) / 8 * bh) {
                out << QObject::tr("%1: the bitmap is smaller than %2 × %3.")
                           .arg(c.name)
                           .arg(bw)
                           .arg(bh);
            }
        }
        if (!c.pane.isEmpty()) {
            int p = indexOf(c.pane);
            if (p < 0 || controls[p].kind != "pane") {
                out << QObject::tr("%1 is in pane %2, which isn't in the form.")
                           .arg(c.name, c.pane);
            } else if (c.kind == "pane") {
                out << QObject::tr("%1: a pane can't go in a pane.").arg(c.name);
            } else if (c.r.x() + c.r.width() >
                       paneView(controls[p], QSize(kDesign, kDesign)).width()) {
                out << QObject::tr("%1 runs into %2's scroll bar.").arg(c.name, c.pane);
            }
        }
        if (!c.split.isEmpty()) {
            int sp = indexOf(c.split);
            if (sp < 0 || controls[sp].kind != "split") {
                out << QObject::tr("%1 is on the sides %2, which aren't in the form.")
                           .arg(c.name, c.split);
            } else if (c.kind == "split") {
                out << QObject::tr("%1: two sides can't go on a side.").arg(c.name);
            } else if (c.side < 1 || c.side > 2) {
                out << QObject::tr("%1 is on side %2: a split has sides 1 and 2.")
                           .arg(c.name)
                           .arg(c.side);
            }
        }
        if (!c.tabs.isEmpty()) {
            int t = indexOf(c.tabs);
            if (t < 0 || controls[t].kind != "tabs") {
                out << QObject::tr("%1 is on tab row %2, which isn't in the form.")
                           .arg(c.name, c.tabs);
            } else if (c.tab < 1 || c.tab > controls[t].prop("items").toStringList().size()) {
                out << QObject::tr("%1 is on tab %2, but %3 has fewer tabs.")
                           .arg(c.name)
                           .arg(c.tab)
                           .arg(c.tabs);
            }
        }
    }
    return out;
}

// ---- Lua out -----------------------------------------------------------------------------

namespace
{
QString luaString(const QString &s)
{
    QString out = "\"";
    for (QChar ch : s) {
        ushort u = ch.unicode();
        if (ch == '"' || ch == '\\') {
            out += '\\';
            out += ch;
        } else if (ch == '\n') {
            out += "\\n";
        } else if (u < 0x20 || u == 0x7f) {
            out += QString("\\%1").arg(u, 3, 10, QChar('0'));
        } else {
            out += ch;
        }
    }
    return out + "\"";
}

QString coord(int v, int design, bool fromEnd, const char *var)
{
    if (!fromEnd) {
        return QString::number(v);
    }
    int d = design - v;
    return d >= 0 ? QString("%1 - %2").arg(var).arg(d) : QString("%1 + %2").arg(var).arg(-d);
}
} // namespace

bool Form::isGenerated(const QByteArray &source)
{
    // The marker is in the header comment (the first lines).
    return source.left(1024).contains(kMarker);
}

bool Form::written(const FormControl &c, const PropDef &p)
{
    QVariant v = c.prop(p.key);
    // (a chart's values and a control's items are always written: the device starts with
    // none, whatever the designer's sample)
    bool isDefault = v == p.def && p.key != "text" && p.key != "values" && p.type != PropType::Items &&
                     p.type != PropType::Handler;
    // (a row menu only when it has items: revision 15, and none is the usual)
    isDefault = isDefault || (p.key == "row_menu" && v.toStringList().isEmpty());
    // (column titles likewise: revision 25, and an empty list would show a header)
    isDefault = isDefault || (p.key == "heads" && v.toStringList().isEmpty());
    // (an empty list of numbers or bits is never written)
    isDefault = isDefault || (p.type == PropType::IntList && v.toList().isEmpty()) ||
                (p.type == PropType::Bitmap && v.toByteArray().isEmpty());
    return !isDefault;
}

QByteArray Form::toLua(const QString &formName) const
{
    QString o;
    o += QString("-- forms/%1.lua: a form made with Almanac Studio's form designer.\n")
             .arg(formName);
    o += "-- Studio rewrites this file when the form is saved: keep your code in main.lua.\n";
    o += "--\n";
    o += QString("--   local form = require(\"forms.%1\")\n").arg(formName);
    o += "--   function app.start() form.create(on) end\n";
    o += "--\n";
    o += "-- form.NAME is a control's id (for control(id, value), pda.get, pda.set); `on`\n";
    o += "-- holds the functions that tables and gadgets name (on.cell_x, on.draw_x).\n";
    o += "-- In app.control(id, value, col): if form.control(app, id, value, col) then return end\n";
    o += "-- calls app.<handler>(value, col), the handler named for the control (plus_tapped).\n";
    o += QString(kMarker) + "\n\n";
    o += "local F = {\n";
    for (const FormControl &c : controls) {
        o += QString("  %1 = %2,\n").arg(c.name).arg(c.id);
    }
    o += "}\n\n";
    bool images = false;
    for (const FormControl &c : controls) {
        images = images || ((c.kind == "image" || c.kind == "button") &&
                            !c.prop("bits").toByteArray().isEmpty());
    }
    if (images) {
        o += "-- Images' bits, written as hex: two digits a byte.\n";
        o += "local function hex(s)\n";
        o += "  return (s:gsub(\"%x%x\", function(h) return string.char(tonumber(h, 16)) end))\n";
        o += "end\n\n";
    }
    o += "function F.create(on)\n";
    o += "  on = on or {}\n";
    o += "  local S = pda.screen()\n";
    o += "  local W, H = S.width, S.height\n";
    if (!title.isEmpty()) {
        o += QString("  pda.title(%1)\n").arg(luaString(title));
    }
    QVector<const FormControl *> order;
    for (int i : writeOrder()) {
        order << &controls[i];
    }
    for (const FormControl *c : order) {
        const KindDef *k = findKind(c->kind);
        if (!k) {
            continue;
        }
        QStringList f;
        f << QString("id = F.%1").arg(c->name);
        bool inPane = !c->pane.isEmpty() || !c->split.isEmpty(); // no anchors
        if (!c->pane.isEmpty()) {
            f << QString("pane = F.%1").arg(c->pane);
        } else if (!c->split.isEmpty()) {
            f << QString("split = F.%1").arg(c->split) << QString("side = %1").arg(c->side);
        }
        f << "x = " + coord(c->r.x(), kDesign, !inPane && c->h == FormControl::Right, "W");
        f << "y = " + coord(c->r.y(), kDesign, !inPane && c->v == FormControl::Bottom, "H");
        f << "w = " + (!inPane && c->h == FormControl::FillW
                           ? coord(c->r.width(), kDesign, true, "W")
                           : QString::number(c->r.width()));
        f << "h = " + (!inPane && c->v == FormControl::FillH
                           ? coord(c->r.height(), kDesign, true, "H")
                           : QString::number(c->r.height()));
        for (const PropDef &p : k->props) {
            QVariant v = c->prop(p.key);
            if (!written(*c, p)) {
                continue;
            }
            switch (p.type) {
            case PropType::Text:
            case PropType::LongText:
            case PropType::Choice:
                f << QString("%1 = %2").arg(p.key, luaString(v.toString()));
                break;
            case PropType::Int:
                f << QString("%1 = %2").arg(p.key).arg(v.toInt());
                break;
            case PropType::Bool:
                f << QString("%1 = %2").arg(p.key, v.toBool() ? "true" : "false");
                break;
            case PropType::Items: {
                QStringList q;
                for (const QString &s : v.toStringList()) {
                    q << luaString(s);
                }
                f << QString("%1 = {%2}").arg(p.key, q.join(", "));
                break;
            }
            case PropType::IntList: {
                QStringList q;
                for (const QVariant &n : v.toList()) {
                    q << QString::number(n.toInt());
                }
                if (!q.isEmpty()) {
                    f << QString("%1 = {%2}").arg(p.key, q.join(", "));
                }
                break;
            }
            case PropType::Bitmap: {
                QByteArray b = v.toByteArray();
                if (!b.isEmpty()) {
                    f << QString("%1 = hex(\"%2\")").arg(p.key, QString::fromLatin1(b.toHex()));
                }
                break;
            }
            case PropType::Handler: {
                QString fn = v.toString();
                if (fn.isEmpty()) {
                    fn = p.key + "_" + c->name.toLower();
                }
                f << QString("%1 = on.%2").arg(p.key, fn);
                break;
            }
            }
        }
        if (!c->tabs.isEmpty()) {
            f << QString("tabs = F.%1").arg(c->tabs) << QString("tab = %1").arg(c->tab);
        }
        // Wrap long calls between fields.
        QString head = QString("  pda.%1{").arg(c->kind);
        QString indent(head.size(), ' ');
        QString line = head;
        for (int i = 0; i < f.size(); i++) {
            QString part = f[i] + (i + 1 < f.size() ? "," : "");
            if (i > 0 && line.size() + 1 + part.size() > 92) {
                o += line + "\n";
                line = indent + part;
            } else {
                line += (i > 0 ? " " : "") + part;
            }
        }
        o += line + "}\n";
    }
    for (const QString &sp : previewDetails) {
        if (indexOf(sp) >= 0) {
            o += QString("  pda.set(F.%1, 2)\n").arg(sp);
        }
    }
    for (auto it = previewScroll.begin(); it != previewScroll.end(); ++it) {
        if (it.value() > 0 && indexOf(it.key()) >= 0) {
            o += QString("  pda.set(F.%1, %2)\n").arg(it.key()).arg(it.value());
        }
    }
    o += "end\n\n";
    // The dispatcher: a control's event to the handler named for it.
    QStringList handlers;
    for (const FormControl &c : controls) {
        if (!c.handlerName().isEmpty()) {
            handlers << QString("  [F.%1] = %2,\n").arg(c.name, luaString(c.handlerName()));
        }
    }
    o += "-- Each control's handler (Studio's Events), called by F.control.\n";
    o += "F.handlers = {\n" + handlers.join(QString()) + "}\n\n";
    o += "-- Runs on[handler](value, col) for the control's event; false if it has none.\n";
    o += "function F.control(on, id, value, col)\n";
    o += "  local h = F.handlers[id]\n";
    o += "  if h and on and on[h] then\n";
    o += "    on[h](value, col)\n";
    o += "    return true\n";
    o += "  end\n";
    o += "  return false\n";
    o += "end\n\nreturn F\n";
    return o.toUtf8();
}

// ---- Lua in ------------------------------------------------------------------------------

namespace
{

// A pda table that records the controls made instead of making them. `...` is the
// screen size to report.
const char *kRecorder = R"(
local w, h = ...
local calls = {}
local function rec(kind) return function(t) calls[#calls + 1] = {kind = kind, t = t} end end
pda = setmetatable({
  screen = function() return {width = w, height = h, pitch_um = 284, color = false} end,
  title = function(s) calls.title = s end,
  SCREEN_W = 240, SCREEN_H = 240, API_VERSION = 1, API_REVISION = 3,
}, {__index = function(_, k) return rec(k) end})
local on = setmetatable({}, {__index = function(_, k) return {__handler = k} end})
return calls, on
)";

struct Rec {
    QString kind;
    QVariantMap t;
};
struct Run {
    QString title;
    QVector<Rec> calls;
    QMap<int, QString> names; // id -> F.NAME
};

QVariant toVariant(lua_State *L, int idx, int depth = 0)
{
    idx = lua_absindex(L, idx);
    switch (lua_type(L, idx)) {
    case LUA_TNUMBER:
        return lua_isinteger(L, idx) ? QVariant((int)lua_tointeger(L, idx))
                                     : QVariant(qRound(lua_tonumber(L, idx)));
    case LUA_TSTRING:
        return QString::fromUtf8(lua_tostring(L, idx));
    case LUA_TBOOLEAN:
        return (bool)lua_toboolean(L, idx);
    case LUA_TTABLE: {
        if (lua_getfield(L, idx, "__handler") == LUA_TSTRING) {
            QVariantMap m{{"handler", QString::fromUtf8(lua_tostring(L, -1))}};
            lua_pop(L, 1);
            return m;
        }
        lua_pop(L, 1);
        QVariantList list;
        if (depth < 2) {
            lua_Integer n = luaL_len(L, idx);
            for (lua_Integer i = 1; i <= n && i <= 1000; i++) {
                lua_geti(L, idx, i);
                list << toVariant(L, -1, depth + 1);
                lua_pop(L, 1);
            }
        }
        return list;
    }
    default:
        return QVariant();
    }
}

void countHook(lua_State *L, lua_Debug *)
{
    luaL_error(L, "the form takes too long to run");
}

bool runForm(const QByteArray &src, int w, int h, Run *out, QString *error)
{
    lua_State *L = luaL_newstate();
    if (!L) {
        *error = "out of memory";
        return false;
    }
    luaL_requiref(L, "_G", luaopen_base, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
    luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
    lua_settop(L, 0);
    lua_sethook(L, countHook, LUA_MASKCOUNT, 5000000);
    bool ok = false;
    if (luaL_loadbufferx(L, kRecorder, strlen(kRecorder), "=recorder", "t") != LUA_OK) {
        *error = lua_tostring(L, -1);
    } else {
        lua_pushinteger(L, w);
        lua_pushinteger(L, h);
        lua_call(L, 2, 2); // calls (1), on (2)
        if (luaL_loadbufferx(L, src.constData(), (size_t)src.size(), "@form", "t") != LUA_OK ||
            lua_pcall(L, 0, 1, 0) != LUA_OK) {
            *error = lua_tostring(L, -1);
        } else if (!lua_istable(L, 3)) {
            *error = QObject::tr("the file doesn't return a table");
        } else if (lua_getfield(L, 3, "create") != LUA_TFUNCTION) {
            *error = QObject::tr("the file has no create()");
        } else {
            lua_pushvalue(L, 2);
            if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
                *error = lua_tostring(L, -1);
            } else {
                ok = true;
            }
        }
    }
    if (ok) {
        // Names: every NAME = <integer> in the returned table.
        lua_pushnil(L);
        while (lua_next(L, 3)) {
            if (lua_type(L, -2) == LUA_TSTRING && lua_isinteger(L, -1)) {
                out->names[(int)lua_tointeger(L, -1)] = QString::fromUtf8(lua_tostring(L, -2));
            }
            lua_pop(L, 1);
        }
        if (lua_getfield(L, 1, "title") == LUA_TSTRING) {
            out->title = QString::fromUtf8(lua_tostring(L, -1));
        }
        lua_pop(L, 1);
        lua_Integer n = luaL_len(L, 1);
        for (lua_Integer i = 1; i <= n; i++) {
            lua_geti(L, 1, i);
            Rec r;
            lua_getfield(L, -1, "kind");
            r.kind = QString::fromUtf8(lua_tostring(L, -1));
            lua_pop(L, 1);
            if (lua_getfield(L, -1, "t") == LUA_TTABLE) {
                lua_pushnil(L);
                while (lua_next(L, -2)) {
                    if (lua_type(L, -2) == LUA_TSTRING) {
                        QString key = QString::fromUtf8(lua_tostring(L, -2));
                        if (key == "bits" && lua_type(L, -1) == LUA_TSTRING) {
                            size_t n;
                            const char *b = lua_tolstring(L, -1, &n);
                            r.t[key] = QByteArray(b, (int)n); // bytes, not text
                        } else {
                            r.t[key] = toVariant(L, -1);
                        }
                    }
                    lua_pop(L, 1);
                }
            }
            lua_pop(L, 2);
            out->calls << r;
        }
    }
    lua_close(L);
    return ok;
}

} // namespace

bool Form::fromLua(const QByteArray &source, Form *out, QString *error)
{
    // Two runs, at 240 x 240 and a bigger area: what moves with the area is anchored.
    const int kW = 340, kH = 330;
    Run a, b;
    if (!runForm(source, kDesign, kDesign, &a, error) || !runForm(source, kW, kH, &b, error)) {
        return false;
    }
    if (a.calls.size() != b.calls.size()) {
        *error = QObject::tr("the form makes different controls on different screens");
        return false;
    }
    Form f;
    f.title = a.title;
    for (int i = 0; i < a.calls.size(); i++) {
        const Rec &ra = a.calls[i], &rb = b.calls[i];
        const KindDef *k = findKind(ra.kind);
        if (!k || ra.kind != rb.kind) {
            *error = QObject::tr("pda.%1 isn't a control the designer knows").arg(ra.kind);
            return false;
        }
        FormControl c;
        c.kind = ra.kind;
        c.id = ra.t.value("id").toInt();
        c.name = a.names.value(c.id, f.freeName(c.kind));
        int x = ra.t.value("x").toInt(), y = ra.t.value("y").toInt();
        int w = ra.t.value("w", -1).toInt(), h = ra.t.value("h", -1).toInt();
        int dx = rb.t.value("x").toInt() - x, dy = rb.t.value("y").toInt() - y;
        int dw = rb.t.value("w", -1).toInt() - w, dh = rb.t.value("h", -1).toInt() - h;
        c.h = dx == kW - kDesign   ? FormControl::Right
              : dw == kW - kDesign ? FormControl::FillW
                                   : FormControl::Left;
        c.v = dy == kH - kDesign   ? FormControl::Bottom
              : dh == kH - kDesign ? FormControl::FillH
                                   : FormControl::Top;
        for (const PropDef &p : k->props) {
            if (!ra.t.contains(p.key)) {
                continue;
            }
            QVariant v = ra.t.value(p.key);
            switch (p.type) {
            case PropType::Items: {
                QStringList s;
                for (const QVariant &e : v.toList()) {
                    s << e.toString();
                }
                c.props[p.key] = s;
                break;
            }
            case PropType::Handler:
                c.props[p.key] = v.toMap().value("handler").toString();
                break;
            case PropType::IntList:
                c.props[p.key] = v.toList();
                break;
            case PropType::Bitmap:
                c.props[p.key] = v.toByteArray();
                break;
            case PropType::Int:
                c.props[p.key] = v.toInt();
                break;
            case PropType::Bool:
                c.props[p.key] = v.toBool();
                break;
            default:
                c.props[p.key] = v.toString();
            }
        }
        QSize def = defaultSize(c);
        c.r = QRect(x, y, w < 0 ? def.width() : w, h < 0 ? def.height() : h);
        if (ra.t.contains("pane")) {
            c.pane = a.names.value(ra.t.value("pane").toInt());
            c.h = FormControl::Left;
            c.v = FormControl::Top;
        }
        if (ra.t.contains("split")) {
            c.split = a.names.value(ra.t.value("split").toInt());
            c.side = ra.t.value("side", 1).toInt();
            c.h = FormControl::Left;
            c.v = FormControl::Top;
        }
        if (ra.t.contains("tabs")) {
            c.tabs = a.names.value(ra.t.value("tabs").toInt());
            c.tab = ra.t.value("tab", 1).toInt();
        }
        f.controls << c;
    }
    *out = f;
    return true;
}

void Form::align(const QList<int> &which, int ref, Align how)
{
    if (which.size() < 2 || ref < 0 || ref >= controls.size()) {
        return;
    }
    const QRect R = controls[ref].r;
    auto inside = [](QRect r) {
        r.setWidth(qMin(r.width(), kDesign));
        r.setHeight(qMin(r.height(), kDesign));
        r.moveLeft(qBound(0, r.x(), kDesign - r.width()));
        r.moveTop(qBound(0, r.y(), kDesign - r.height()));
        return r;
    };
    if (how == Align::SpreadH || how == Align::SpreadV) {
        if (which.size() < 3) {
            return;
        }
        bool h = how == Align::SpreadH;
        QList<int> order = which;
        std::sort(order.begin(), order.end(), [&](int a, int b) {
            const QRect &ra = controls[a].r, &rb = controls[b].r;
            return h ? ra.x() < rb.x() : ra.y() < rb.y();
        });
        const QRect &first = controls[order.first()].r, &last = controls[order.last()].r;
        int span = h ? last.x() + last.width() - first.x() : last.y() + last.height() - first.y();
        int sizes = 0;
        for (int i : order) {
            sizes += h ? controls[i].r.width() : controls[i].r.height();
        }
        double gap = double(span - sizes) / (order.size() - 1);
        double at = h ? first.x() : first.y();
        for (int i : order) {
            QRect &r = controls[i].r;
            if (h) {
                r.moveLeft(qRound(at));
                at += r.width() + gap;
            } else {
                r.moveTop(qRound(at));
                at += r.height() + gap;
            }
            r = controls[i].pane.isEmpty() ? inside(r) : r; // a pane's content is taller
        }
        return;
    }
    for (int i : which) {
        if (i < 0 || i >= controls.size() || i == ref) {
            continue;
        }
        QRect &r = controls[i].r;
        switch (how) {
        case Align::Left:
            r.moveLeft(R.left());
            break;
        case Align::HCenter:
            r.moveLeft(R.x() + (R.width() - r.width()) / 2);
            break;
        case Align::Right:
            r.moveLeft(R.x() + R.width() - r.width());
            break;
        case Align::Top:
            r.moveTop(R.top());
            break;
        case Align::VCenter:
            r.moveTop(R.y() + (R.height() - r.height()) / 2);
            break;
        case Align::Bottom:
            r.moveTop(R.y() + R.height() - r.height());
            break;
        case Align::SameWidth:
            r.setWidth(R.width());
            break;
        case Align::SameHeight:
            r.setHeight(R.height());
            break;
        default:
            break;
        }
        r = controls[i].pane.isEmpty() ? inside(r) : r; // a pane's content is taller
    }
}

// Splits first, then tab rows: the controls on them name them; panes next: the controls in
// them name them; then the rest in the order listed.
QVector<int> Form::writeOrder() const
{
    QVector<int> order;
    for (const char *k : {"split", "tabs", "pane"}) {
        for (int i = 0; i < controls.size(); i++) {
            if (controls[i].kind == k) {
                order << i;
            }
        }
    }
    for (int i = 0; i < controls.size(); i++) {
        const QString &k = controls[i].kind;
        if (k != "tabs" && k != "pane" && k != "split") {
            order << i;
        }
    }
    return order;
}

bool Form::keyFocusable(const FormControl &c)
{
    static const QStringList kinds = {"button",   "repeatbutton", "push",     "checkbox",
                                      "popup",    "datepicker",   "timepicker", "duration",
                                      "list",     "table",        "slider",   "stepper",
                                      "month",    "swatch"};
    if (kinds.contains(c.kind)) {
        return true;
    }
    if (c.kind == "tabs") { // not a path bar: nothing in it stays chosen
        return c.prop("style").toString() != "path";
    }
    if (c.kind == "field") {
        return !c.prop("readonly").toBool() && c.prop("style").toString() != "view";
    }
    return false;
}

QVector<int> Form::tabOrder() const
{
    QVector<int> out;
    for (int i : writeOrder()) {
        if (keyFocusable(controls[i])) {
            out << i;
        }
    }
    return out;
}

// ---- The design file ----------------------------------------------------------------------

namespace
{
const char *kJsonMarker = "almanac-studio-form";

QString anchorName(FormControl::HAnchor h)
{
    return h == FormControl::Right ? "right" : h == FormControl::FillW ? "fill" : "left";
}
QString anchorName(FormControl::VAnchor v)
{
    return v == FormControl::Bottom ? "bottom" : v == FormControl::FillH ? "fill" : "top";
}
} // namespace

bool Form::isDesignFile(const QByteArray &data)
{
    return data.left(200).contains(kJsonMarker);
}

QList<int> Form::add(const Form &group, QPoint at)
{
    if (group.controls.isEmpty() || controls.size() + group.controls.size() > kMaxControls) {
        return {};
    }
    const auto onForm = [](const FormControl &c) { return c.pane.isEmpty() && c.split.isEmpty(); };
    QRect box;
    for (const FormControl &c : group.controls) {
        if (onForm(c)) {
            box |= c.r;
        }
    }
    QMap<QString, QString> names; // old -> new
    QList<int> out;
    for (FormControl c : group.controls) {
        // "plus2" may make room for "plus3": the number at its end is made again
        QString base = c.name;
        if (indexOf(base) >= 0) {
            while (base.size() > 1 && base.back().isDigit()) {
                base.chop(1);
            }
            base = freeName(base);
        }
        names[c.name] = base;
        c.name = base;
        c.id = freeId();
        if (onForm(c)) {
            c.r.translate(at - box.topLeft());
        }
        out << int(controls.size());
        controls << c;
    }
    for (int i : std::as_const(out)) {
        FormControl &c = controls[i];
        for (QString *ref : {&c.tabs, &c.pane, &c.split}) {
            if (!ref->isEmpty()) {
                *ref = names.value(*ref);
            }
        }
    }
    return out;
}

QByteArray Form::toJson() const
{
    QJsonArray list;
    for (const FormControl &c : controls) {
        QJsonObject o;
        o["kind"] = c.kind;
        o["name"] = c.name;
        o["id"] = c.id;
        o["x"] = c.r.x();
        o["y"] = c.r.y();
        o["w"] = c.r.width();
        o["h"] = c.r.height();
        if (c.h != FormControl::Left) {
            o["follow_x"] = anchorName(c.h);
        }
        if (c.v != FormControl::Top) {
            o["follow_y"] = anchorName(c.v);
        }
        if (!c.tabs.isEmpty()) {
            o["tabs"] = c.tabs;
            o["tab"] = c.tab;
        }
        if (!c.pane.isEmpty()) {
            o["pane"] = c.pane;
        }
        if (!c.split.isEmpty()) {
            o["split"] = c.split;
            o["side"] = c.side;
        }
        if (!c.handler.isEmpty()) {
            o["handler"] = c.handler;
        }
        QJsonObject props;
        const KindDef *k = findKind(c.kind);
        for (auto it = c.props.begin(); it != c.props.end(); ++it) {
            PropType t = PropType::Text;
            if (k) {
                for (const PropDef &p : k->props) {
                    if (p.key == it.key()) {
                        t = p.type;
                    }
                }
            }
            if (t == PropType::Bitmap) {
                props[it.key()] = QString::fromLatin1(it.value().toByteArray().toHex());
            } else {
                props[it.key()] = QJsonValue::fromVariant(it.value());
            }
        }
        if (!props.isEmpty()) {
            o["props"] = props;
        }
        list.append(o);
    }
    QJsonObject root;
    root[kJsonMarker] = 1;
    root["title"] = title;
    root["controls"] = list;
    QJsonObject scroll;
    for (auto it = previewScroll.begin(); it != previewScroll.end(); ++it) {
        if (it.value() > 0) {
            scroll[it.key()] = it.value();
        }
    }
    if (!scroll.isEmpty() || !previewDetails.isEmpty()) {
        root["preview"] = QJsonObject{{"scroll", scroll}, {"details", QJsonArray::fromStringList(previewDetails)}};
    }
    // (keys come out sorted: the marker is first, where isDesignFile() looks)
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

bool Form::fromJson(const QByteArray &data, Form *out, QString *error)
{
    QJsonParseError pe;
    QJsonDocument doc = QJsonDocument::fromJson(data, &pe);
    if (!doc.isObject()) {
        *error = QObject::tr("Not a form file: %1.").arg(pe.errorString());
        return false;
    }
    QJsonObject root = doc.object();
    int version = root.value(kJsonMarker).toInt();
    if (version < 1) {
        *error = QObject::tr("Not a form file made by Almanac Studio.");
        return false;
    }
    if (version > 1) {
        *error = QObject::tr("This form was made by a newer Almanac Studio (form file version %1).").arg(version);
        return false;
    }
    Form f;
    f.title = root.value("title").toString();
    for (const QJsonValue &v : root.value("controls").toArray()) {
        QJsonObject o = v.toObject();
        FormControl c;
        c.kind = o.value("kind").toString();
        const KindDef *k = findKind(c.kind);
        if (!k) {
            *error = QObject::tr("Unknown control kind \"%1\".").arg(c.kind);
            return false;
        }
        c.name = o.value("name").toString();
        c.id = o.value("id").toInt();
        c.r = QRect(o.value("x").toInt(), o.value("y").toInt(), o.value("w").toInt(), o.value("h").toInt());
        QString fx = o.value("follow_x").toString(), fy = o.value("follow_y").toString();
        c.h = fx == "right" ? FormControl::Right : fx == "fill" ? FormControl::FillW : FormControl::Left;
        c.v = fy == "bottom" ? FormControl::Bottom : fy == "fill" ? FormControl::FillH : FormControl::Top;
        c.tabs = o.value("tabs").toString();
        c.tab = o.value("tab").toInt(1);
        c.pane = o.value("pane").toString();
        c.split = o.value("split").toString();
        c.side = o.value("side").toInt(1);
        c.handler = o.value("handler").toString();
        QJsonObject props = o.value("props").toObject();
        for (const PropDef &p : k->props) {
            if (!props.contains(p.key)) {
                continue;
            }
            QJsonValue pv = props.value(p.key);
            switch (p.type) {
            case PropType::Int:
                c.props[p.key] = pv.toInt();
                break;
            case PropType::Bool:
                c.props[p.key] = pv.toBool();
                break;
            case PropType::Items: {
                QStringList l;
                for (const QJsonValue &s : pv.toArray()) {
                    l << s.toString();
                }
                c.props[p.key] = l;
                break;
            }
            case PropType::IntList: {
                QVariantList l;
                for (const QJsonValue &n : pv.toArray()) {
                    l << n.toInt();
                }
                c.props[p.key] = l;
                break;
            }
            case PropType::Bitmap:
                c.props[p.key] = QByteArray::fromHex(pv.toString().toLatin1());
                break;
            default:
                c.props[p.key] = pv.toString();
            }
        }
        if (!validName(c.name) || c.id < 1 || c.id > 65535) {
            *error = QObject::tr("A control has a bad name or id (%1, %2).").arg(c.name).arg(c.id);
            return false;
        }
        f.controls << c;
    }
    QJsonObject preview = root.value("preview").toObject();
    QJsonObject scroll = preview.value("scroll").toObject();
    for (auto it = scroll.begin(); it != scroll.end(); ++it) {
        f.previewScroll[it.key()] = it.value().toInt();
    }
    for (const QJsonValue &d : preview.value("details").toArray()) {
        f.previewDetails << d.toString();
    }
    *out = f;
    return true;
}
