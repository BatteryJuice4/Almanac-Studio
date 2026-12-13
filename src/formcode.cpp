// formcode.cpp — see formcode.h. The calls follow os/firmware/lua/lua_pda.c (add_control,
// simple, l_gadget, l_table and the kinds after them): keep them in step with it.
#include "formcode.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

#include "form_tables.h"

namespace
{
// ---- Literals ----------------------------------------------------------------------------

QString cString(const QString &s)
{
    QString out = "\"";
    for (unsigned char b : s.toUtf8()) {
        if (b == '"' || b == '\\') {
            out += '\\';
            out += QChar(b);
        } else if (b == '\n') {
            out += "\\n";
        } else if (b < 0x20 || b == 0x7f) {
            out += QString("\\%1").arg(b, 3, 8, QChar('0'));
        } else if (b >= 0x80) {
            out += QString("\\%1").arg(b, 3, 8, QChar('0')); // UTF-8 bytes, any compiler
        } else {
            out += QChar(b);
        }
    }
    return out + "\"";
}

QString rustString(const QString &s)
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
            out += QString("\\u{%1}").arg(u, 0, 16);
        } else {
            out += ch;
        }
    }
    return out + "\"";
}

QString cap(const QString &s)
{
    return s.isEmpty() ? s : s.left(1).toUpper() + s.mid(1);
}

// The binding's kind for styles (k_styles) and errors.
QString bindKind(const QString &k)
{
    static const QMap<QString, QString> m = {{"checkbox", "check"},
                                             {"repeatbutton", "repeat"},
                                             {"scrollbar", "scroll"},
                                             {"datepicker", "date"},
                                             {"timepicker", "time"}};
    return m.value(k, k);
}

// A style's words as C constants joined by |, or empty for none (classic: the default).
QStringList styleConstants(const QString &kind, const QString &words)
{
    QStringList out;
    const QString bk = bindKind(kind);
    for (const QString &w : words.split(QRegularExpression("[ ,]"), Qt::SkipEmptyParts)) {
        if (w == "classic") {
            continue;
        }
        for (const StyleName &s : kStyleNames) {
            if (bk == QLatin1String(s.kind) && w == QLatin1String(s.name)) {
                for (const QString &c : QString(s.constant).split('|')) {
                    out << c.trimmed();
                }
            }
        }
    }
    out.removeDuplicates();
    return out;
}

QString rustConst(const QString &cConst, const QString &prefix, const QString &module)
{
    return module + "::" + QString(cConst).mid(prefix.size());
}

struct Kinds {
    QString c, rust;
};
// The add() kind for each designer kind (pda_ctl_kind_t / pda::ctl::Kind).
Kinds ctlKind(const QString &k)
{
    static const QMap<QString, Kinds> m = {
        {"label", {"LABEL", "Label"}},
        {"button", {"BUTTON", "Button"}},
        {"push", {"PUSH", "Push"}},
        {"checkbox", {"CHECK", "Check"}},
        {"list", {"LIST", "List"}},
        {"popup", {"POPUP", "Popup"}},
        {"repeatbutton", {"REPEAT", "Repeat"}},
        {"scrollbar", {"SCROLL", "Scroll"}},
        {"datepicker", {"DATE", "Date"}},
        {"timepicker", {"TIME", "Time"}},
        {"slider", {"SLIDER", "Slider"}},
        {"progress", {"PROGRESS", "Progress"}},
        {"stepper", {"STEPPER", "Stepper"}},
        {"tabs", {"TABS", "Tabs"}},
        {"toolbar", {"TABS", "Tabs"}},
        {"swatch", {"TABS", "Tabs"}},
        {"image", {"BITMAP", "Bitmap"}},
        {"chart", {"CHART", "Chart"}},
        {"icon", {"ICON", "Icon"}},
        {"month", {"MONTH", "Month"}},
        {"keypad", {"KEYPAD", "Keypad"}},
        {"sketch", {"SKETCH", "Sketch"}},
        {"pane", {"PANE", "Pane"}},
        {"textview", {"TEXTVIEW", "TextView"}},
        {"qr", {"QR", "Qr"}},
        {"picture", {"PICTURE", "Picture"}},
        {"duration", {"DURATION", "Duration"}},
        {"countdown", {"COUNTDOWN", "Countdown"}},
        {"split", {"SPLIT", "Split"}},
    };
    return m.value(k);
}

QString coord(int v, bool fromEnd, const char *var)
{
    if (!fromEnd) {
        return QString::number(v);
    }
    int d = Form::kDesign - v;
    return d >= 0 ? QString("%1 - %2").arg(var).arg(d) : QString("%1 + %2").arg(var).arg(-d);
}

// ---- The writer: the same calls, in C and in Rust ----------------------------------------

struct Writer {
    const Form &form;
    QString name;                    // the form's name
    QString prefix;                  // C ids: "MAIN_"
    QStringList c, rs;               // the create function's lines
    QStringList cStatics, rsStatics; // data before it
    QStringList cHandlers, rsTrait;  // callbacks for tables and gadgets
    bool usesFont = false, usesFlags = false, usesStyle = false, usesIcon = false;

    QString cid(const FormControl &x) const
    {
        return prefix + x.name;
    }
    // A call in C and in Rust. Like the device's Lua binding, only making a control stops
    // the form when it fails (Rust: `?`); a setting it refuses is left out, as in C.
    void both(const QString &cl, const QString &rl)
    {
        c << "    " + cl + ";";
        bool makes = rl.startsWith("ctl::add(") || rl.startsWith("ctl::field(") ||
                     rl.startsWith("ctl::table(") || rl.startsWith("ctl::gadget(");
        rs << (makes ? "    " + rl + "?;" : "    let _ = " + rl + ";");
    }
    QString font(const QString &f)
    {
        usesFont = true;
        return f; // the word: std, bold, large, small
    }
    QString cFont(const QString &f) const
    {
        return "PDA_FONT_" + f.toUpper();
    }
    QString rsFont(const QString &f) const
    {
        return "Font::" + cap(f);
    }
    // A static array of strings for C and a slice for Rust; "NULL, 0" when empty.
    QPair<QString, QString> strings(const FormControl &x, const QString &what,
                                    const QStringList &items)
    {
        if (items.isEmpty()) {
            return {"NULL, 0", "&[] as &[&str]"};
        }
        QString arr = QString("%1_%2").arg(x.name.toLower(), what);
        QStringList cl, rl;
        for (const QString &s : items) {
            cl << cString(s);
            rl << rustString(s);
        }
        cStatics << QString("static const char *const %1[] = {%2};").arg(arr, cl.join(", "));
        return {QString("%1, %2").arg(arr).arg(items.size()), "&[" + rl.join(", ") + "]"};
    }
    QPair<QString, QString> bits(const FormControl &x, const QByteArray &b)
    {
        QString arr = x.name.toLower() + "_bits";
        QStringList hex;
        for (unsigned char v : b) {
            hex << QString("0x%1").arg(v, 2, 16, QChar('0'));
        }
        QStringList lines;
        for (int i = 0; i < hex.size(); i += 12) {
            lines << "    " + hex.mid(i, 12).join(", ") + ",";
        }
        cStatics << QString("static const uint8_t %1[] = {\n%2\n};").arg(arr, lines.join('\n'));
        rsStatics << QString("const %1: [u8; %2] = [\n%3\n];")
                         .arg(arr.toUpper())
                         .arg(b.size())
                         .arg(lines.join('\n'));
        return {arr, "&" + arr.toUpper()};
    }
    // The style the spec gives, or empty: set after the control is made (new_style).
    void setStyle(const FormControl &x, const QStringList &consts)
    {
        usesStyle = true;
        QString cc = consts.isEmpty() ? "PDA_STYLE_DEFAULT" : consts.join(" | ");
        QStringList r;
        for (const QString &k : consts) {
            r << rustConst(k, "PDA_STYLE_", "style");
        }
        QString rc = r.isEmpty() ? "style::CLASSIC" : r.join(" | ");
        both(QString("pda_ctl_set_style(%1, %2)").arg(cid(x), cc),
             QString("ctl::set_style(%1, %2)").arg(x.name, rc));
    }

    void control(const FormControl &x);
    void placeAfter(const FormControl &x, const QString &xs, const QString &ys);
};

bool has(const FormControl &x, const QString &key)
{
    const KindDef *k = findKind(x.kind);
    if (!k) {
        return false;
    }
    for (const PropDef &p : k->props) {
        if (p.key == key) {
            return Form::written(x, p);
        }
    }
    return false;
}
int num(const FormControl &x, const QString &key, int bindingDefault)
{
    return has(x, key) ? x.prop(key).toInt() : bindingDefault;
}
bool flag(const FormControl &x, const QString &key, bool bindingDefault)
{
    return has(x, key) ? x.prop(key).toBool() : bindingDefault;
}
QString str(const FormControl &x, const QString &key, const QString &bindingDefault = QString())
{
    return has(x, key) ? x.prop(key).toString() : bindingDefault;
}

// in_pane and opt_tab: the pane, then the tab row, then the split.
void Writer::placeAfter(const FormControl &x, const QString &xs, const QString &ys)
{
    if (!x.pane.isEmpty()) {
        both(QString("pda_ctl_set_pane(%1, %2, %3, %4)").arg(cid(x), prefix + x.pane, xs, ys),
             QString("ctl::set_pane(%1, %2, %3, %4)").arg(x.name, x.pane, xs, ys));
    }
    if (!x.tabs.isEmpty() && x.tab > 0) {
        both(QString("pda_ctl_set_tab(%1, %2, %3)").arg(cid(x), prefix + x.tabs).arg(x.tab - 1),
             QString("ctl::set_tab(%1, %2, Some(%3))").arg(x.name, x.tabs).arg(x.tab - 1));
    }
    if (!x.split.isEmpty()) {
        both(QString("pda_ctl_set_side(%1, %2, %3, %4, %5)")
                 .arg(cid(x), prefix + x.split)
                 .arg(x.side - 1)
                 .arg(x.r.x())
                 .arg(x.r.y()),
             QString("ctl::set_side(%1, %2, Some(%3), %4, %5)")
                 .arg(x.name, x.split)
                 .arg(x.side - 1)
                 .arg(x.r.x())
                 .arg(x.r.y()));
    }
}

void Writer::control(const FormControl &x)
{
    const QString k = x.kind, id = cid(x), rid = x.name;
    const bool inPane = !x.pane.isEmpty() || !x.split.isEmpty();
    const QString xs = coord(x.r.x(), !inPane && x.h == FormControl::Right, "W");
    const QString ys = coord(x.r.y(), !inPane && x.v == FormControl::Bottom, "H");
    const QString ws = !inPane && x.h == FormControl::FillW ? coord(x.r.width(), true, "W")
                                                            : QString::number(x.r.width());
    const QString hs = !inPane && x.v == FormControl::FillH ? coord(x.r.height(), true, "H")
                                                            : QString::number(x.r.height());
    const QString addY = x.pane.isEmpty() ? ys : "0"; // a pane places it afterwards
    const QString rect = QString("Rect::new(%1, %2, %3, %4)").arg(xs, addY, ws, hs);
    const QStringList style =
        has(x, "style") ? styleConstants(k, x.prop("style").toString()) : QStringList();
    const bool styled = has(x, "style");
    c << QString("    /* %1 (%2) */").arg(x.name, k);
    rs << QString("    // %1 (%2)").arg(x.name, k);

    // ---- add_control: label, button, push, check box, field, list, popup
    if (k == "label" || k == "button" || k == "push" || k == "checkbox" || k == "field" ||
        k == "list" || k == "popup") {
        QString text = str(x, "text");
        QStringList cf, rf;
        QString align = str(x, "align", "left");
        if (align == "center") {
            cf << "PDA_CTL_F_CENTER";
            rf << "flags::CENTER";
        } else if (align == "right") {
            cf << "PDA_CTL_F_RIGHT";
            rf << "flags::RIGHT";
        }
        if (!flag(x, "frame", true)) {
            cf << "PDA_CTL_F_NOFRAME";
            rf << "flags::NO_FRAME";
        }
        const QList<QPair<QString, QPair<QString, QString>>> fieldFlags = {
            {"multiline", {"PDA_CTL_F_MULTILINE", "flags::MULTILINE"}},
            {"readonly", {"PDA_CTL_F_READONLY", "flags::READ_ONLY"}},
            {"password", {"PDA_CTL_F_PASSWORD", "flags::PASSWORD"}},
            {"number", {"PDA_CTL_F_NUMBER", "flags::NUMBER"}}};
        for (const auto &f : fieldFlags) {
            if (flag(x, f.first, false)) {
                cf << f.second.first;
                rf << f.second.second;
            }
        }
        usesFlags = usesFlags || !rf.isEmpty();
        QString cfl = cf.isEmpty() ? "0" : cf.join(" | "),
                rfl = rf.isEmpty() ? "0" : rf.join(" | ");
        if (k == "field") {
            int max = qBound(1, num(x, "max", 100), 8192);
            QByteArray t = text.toUtf8().left(max);
            QString buf = cFieldText(name, x.name);
            cStatics << QString("char %1[%2] = %3;")
                            .arg(buf)
                            .arg(max + 1)
                            .arg(cString(QString::fromUtf8(t)));
            both(QString("pda_ctl_field(%1, %2, %3, %4, %5, %6, sizeof(%6), %7)")
                     .arg(id, xs, addY, ws, hs, buf, cfl),
                 QString("ctl::field(%1, %2, %3, %4, %5)")
                     .arg(rid, rect)
                     .arg(max + 1)
                     .arg(rustString(QString::fromUtf8(t)), rfl));
        } else {
            Kinds kk = ctlKind(k);
            both(QString("pda_ctl_add(%1, PDA_CTL_%2, %3, %4, %5, %6, %7, %8)")
                     .arg(id, kk.c, xs, addY, ws, hs, cString(text), cfl),
                 QString("ctl::add(%1, Kind::%2, %3, %4, %5)")
                     .arg(rid, kk.rust, rect, rustString(text), rfl));
        }
        if (!x.pane.isEmpty()) {
            both(QString("pda_ctl_set_pane(%1, %2, %3, %4)").arg(id, prefix + x.pane, xs, ys),
                 QString("ctl::set_pane(%1, %2, %3, %4)").arg(rid, x.pane, xs, ys));
        }
        if (has(x, "font")) {
            QString f = font(x.prop("font").toString());
            both(QString("pda_ctl_set_font(%1, %2)").arg(id, cFont(f)),
                 QString("ctl::set_font(%1, %2)").arg(rid, rsFont(f)));
        }
        if (k == "push" || k == "checkbox") {
            int g = num(x, "group", 0);
            both(QString("pda_ctl_set_group(%1, %2)").arg(id).arg(g),
                 QString("ctl::set_group(%1, %2)").arg(rid).arg(g));
        }
        if (styled) {
            setStyle(x, style);
        }
        if (k == "button" && has(x, "bits")) {
            auto b = bits(x, x.prop("bits").toByteArray());
            int bw = num(x, "width", 16), bh = num(x, "height", 16);
            both(QString("pda_ctl_set_bitmap(%1, %2, %3, %4)").arg(id).arg(bw).arg(bh).arg(b.first),
                 QString("ctl::set_bitmap(%1, %2, %3, %4)").arg(rid).arg(bw).arg(bh).arg(b.second));
        }
        if (k == "push" || k == "checkbox") {
            bool on = flag(x, "on", false);
            both(QString("pda_ctl_set_value(%1, %2)").arg(id).arg(on ? 1 : 0),
                 QString("ctl::set_value(%1, %2)").arg(rid).arg(on ? 1 : 0));
        }
        if (k == "field") {
            if (has(x, "hint")) {
                both(
                    QString("pda_ctl_set_hint(%1, %2)").arg(id, cString(x.prop("hint").toString())),
                    QString("ctl::set_hint(%1, %2)")
                        .arg(rid, rustString(x.prop("hint").toString())));
            }
            bool words = flag(x, "words", true);
            both(QString("pda_ctl_set_words(%1, %2)").arg(id, words ? "true" : "false"),
                 QString("ctl::set_words(%1, %2)").arg(rid, words ? "true" : "false"));
        }
        if (k == "list" || k == "popup" || k == "field") {
            if (has(x, "items")) {
                auto s = strings(x, "items", x.prop("items").toStringList());
                both(QString("pda_ctl_set_items(%1, %2)").arg(id, s.first),
                     QString("ctl::set_items(%1, %2)").arg(rid, s.second));
            }
            int sel = num(x, "sel", 0);
            if (sel > 0) {
                both(QString("pda_ctl_set_value(%1, %2)").arg(id).arg(sel - 1),
                     QString("ctl::set_value(%1, %2)").arg(rid).arg(sel - 1));
            }
        }
        if (k == "list" && has(x, "row_menu")) {
            auto s = strings(x, "row_menu", x.prop("row_menu").toStringList());
            both(QString("pda_ctl_set_row_menu(%1, %2)").arg(id, s.first),
                 QString("ctl::set_row_menu(%1, %2)").arg(rid, s.second));
        }
        QString saved = x.pane;
        FormControl y = x;
        y.pane.clear(); // set above, right after it was made
        placeAfter(y, xs, ys);
        Q_UNUSED(saved);
        return;
    }

    // ---- l_gadget
    if (k == "gadget") {
        QString fn = x.prop("draw").toString();
        if (fn.isEmpty()) {
            fn = "draw_" + x.name.toLower();
        }
        cHandlers << QString("WEAK void %1(uint16_t id, int x, int y, int w, int h, void *ctx)\n{\n"
                             "    (void)id, (void)x, (void)y, (void)w, (void)h, (void)ctx;\n}")
                         .arg(fn);
        rsTrait
            << QString(
                   "    /// Draws the gadget %1 (its rectangle).\n    fn %2(_id: u16, _r: Rect) {}")
                   .arg(x.name, fn);
        both(QString("pda_ctl_gadget(%1, %2, %3, %4, %5, %6, NULL)").arg(id, xs, addY, ws, hs, fn),
             QString("ctl::gadget(%1, %2, |id, r| A::%3(id, r))").arg(rid, rect, fn));
        placeAfter(x, xs, ys);
        return;
    }

    // ---- l_table
    if (k == "table") {
        int cols = qBound(1, num(x, "cols", 1), 32), rows = num(x, "rows", 0);
        QString fn = x.prop("cell").toString();
        if (fn.isEmpty()) {
            fn = "cell_" + x.name.toLower();
        }
        cHandlers << QString("WEAK void %1(uint16_t id, int row, int col, int x, int y, int w, int "
                             "h, bool selected,\n"
                             "        void *ctx)\n{\n"
                             "    (void)id, (void)row, (void)col, (void)x, (void)y, (void)w, "
                             "(void)h, (void)selected,\n"
                             "        (void)ctx;\n}")
                         .arg(fn);
        rsTrait << QString("    /// Draws a cell of the table %1 (cell.row, cell.col, cell.rect, "
                           "cell.selected).\n"
                           "    fn %2(_cell: ctl::Cell) {}")
                       .arg(x.name, fn);
        QString rowH = has(x, "row_h") ? QString::number(x.prop("row_h").toInt()) : QString();
        QString cRowH = rowH.isEmpty() ? "pda_font_height(PDA_FONT_STD) + 2" : rowH;
        QString rRowH = rowH.isEmpty() ? "Font::Std.height() + 2" : rowH;
        usesFont = usesFont || rowH.isEmpty();
        QString cw = "NULL", rw;
        if (has(x, "widths")) {
            QVariantList l = x.prop("widths").toList();
            QStringList v;
            for (int i = 0; i < cols; i++) {
                v << QString::number(qBound(0, i < l.size() ? l[i].toInt() : 0, 255));
            }
            cw = x.name.toLower() + "_widths";
            cStatics << QString("static const uint8_t %1[%2] = {%3};")
                            .arg(cw)
                            .arg(cols)
                            .arg(v.join(", "));
            rw = "&[" + v.join(", ") + "]";
        } else if (cols == 1) {
            rw = "&[]";
        } else {
            // the device's equal columns (none given): pda::ctl takes the count from the
            // widths, so give them, the last 0 (it takes what is left, as the device does)
            QStringList v;
            for (int i = 0; i + 1 < cols; i++) {
                v << QString("((%1) / %2) as u8").arg(ws).arg(cols);
            }
            v << "0";
            rw = "&[" + v.join(", ") + "]";
        }
        both(QString("pda_ctl_table(%1, %2, %3, %4, %5, %6, %7, %8, %9, %10, NULL)")
                 .arg(id, xs, addY, ws, hs)
                 .arg(rows)
                 .arg(cols)
                 .arg(cRowH, cw, fn),
             QString("ctl::table(%1, %2, %3, %4, %5, |cell| A::%6(cell))")
                 .arg(rid, rect)
                 .arg(rows)
                 .arg(rw, rRowH, fn));
        placeAfter(x, xs, ys);
        if (has(x, "heads")) {
            QStringList heads = x.prop("heads").toStringList();
            while (heads.size() < cols) {
                heads << QString();
            }
            heads = heads.mid(0, cols);
            QStringList cl, rl;
            for (const QString &s : heads) {
                cl << cString(s);
                rl << rustString(s);
            }
            QString arr = x.name.toLower() + "_heads";
            cStatics << QString("static const char *const %1[%2] = {%3};")
                            .arg(arr)
                            .arg(cols)
                            .arg(cl.join(", "));
            both(QString("pda_ctl_set_heads(%1, %2)").arg(id, arr),
                 QString("ctl::set_heads(%1, &[%2])").arg(rid, rl.join(", ")));
            int sort = num(x, "sort", 0);
            if (sort > 0) {
                bool desc = flag(x, "desc", false);
                both(QString("pda_ctl_set_sort(%1, %2, %3)")
                         .arg(id)
                         .arg(sort - 1)
                         .arg(desc ? "true" : "false"),
                     QString("ctl::set_sort(%1, Some(%2), %3)")
                         .arg(rid)
                         .arg(sort - 1)
                         .arg(desc ? "true" : "false"));
            }
        }
        if (has(x, "row_menu")) {
            auto s = strings(x, "row_menu", x.prop("row_menu").toStringList());
            both(QString("pda_ctl_set_row_menu(%1, %2)").arg(id, s.first),
                 QString("ctl::set_row_menu(%1, %2)").arg(rid, s.second));
        }
        return;
    }

    // ---- simple(): the rest
    Kinds kk = ctlKind(k);
    if (kk.c.isEmpty()) {
        c << QString("    /* (%1: not known to this version of Studio) */").arg(k);
        rs << QString("    // (%1: not known to this version of Studio)").arg(k);
        return;
    }
    QString text = str(x, "text");
    QStringList cf, rf;
    if (k == "timepicker" && flag(x, "none", false)) {
        cf << "PDA_CTL_F_NO_TIME";
        rf << "flags::NO_TIME";
    }
    if (k == "countdown") {
        QString align = str(x, "align", "left");
        if (align == "center") {
            cf << "PDA_CTL_F_CENTER";
            rf << "flags::CENTER";
        } else if (align == "right") {
            cf << "PDA_CTL_F_RIGHT";
            rf << "flags::RIGHT";
        }
    }
    usesFlags = usesFlags || !rf.isEmpty();
    both(QString("pda_ctl_add(%1, PDA_CTL_%2, %3, %4, %5, %6, %7, %8)")
             .arg(id, kk.c, xs, addY, ws, hs, cString(text), cf.isEmpty() ? "0" : cf.join(" | ")),
         QString("ctl::add(%1, Kind::%2, %3, %4, %5)")
             .arg(rid, kk.rust, rect, rustString(text), rf.isEmpty() ? "0" : rf.join(" | ")));
    if ((k == "duration" || k == "countdown") && has(x, "font")) {
        QString f = font(x.prop("font").toString());
        both(QString("pda_ctl_set_font(%1, %2)").arg(id, cFont(f)),
             QString("ctl::set_font(%1, %2)").arg(rid, rsFont(f)));
    }
    if (k == "slider" || k == "progress" || k == "stepper" || k == "scrollbar") {
        bool scroll = k == "scrollbar";
        int mn = num(x, "min", 0), mx = num(x, "max", scroll ? 0 : 100),
            st = num(x, scroll ? "page" : "step", 1);
        both(QString("pda_ctl_set_range(%1, %2, %3, %4)").arg(id).arg(mn).arg(mx).arg(st),
             QString("ctl::set_range(%1, %2, %3, %4)").arg(rid).arg(mn).arg(mx).arg(st));
        int v = num(x, "value", mn);
        both(QString("pda_ctl_set_value(%1, %2)").arg(id).arg(v),
             QString("ctl::set_value(%1, %2)").arg(rid).arg(v));
    }
    if (kk.c == "TABS") { // tabs, toolbars and swatches alike (simple())
        if (has(x, "items")) {
            auto s = strings(x, "items", x.prop("items").toStringList());
            both(QString("pda_ctl_set_items(%1, %2)").arg(id, s.first),
                 QString("ctl::set_items(%1, %2)").arg(rid, s.second));
        }
        int sel = num(x, "sel", 1);
        both(QString("pda_ctl_set_value(%1, %2)").arg(id).arg(sel - 1),
             QString("ctl::set_value(%1, %2)").arg(rid).arg(sel - 1));
    }
    if (k == "chart") {
        int mn = num(x, "min", 0), mx = num(x, "max", 0);
        both(QString("pda_ctl_set_range(%1, %2, %3, 1)").arg(id).arg(mn).arg(mx),
             QString("ctl::set_range(%1, %2, %3, 1)").arg(rid).arg(mn).arg(mx));
        if (has(x, "values")) {
            QStringList v;
            for (const QVariant &n : x.prop("values").toList()) {
                v << QString::number(n.toInt());
            }
            QString arr = x.name.toLower() + "_values";
            cStatics << QString("static const int16_t %1[] = {%2};").arg(arr, v.join(", "));
            both(QString("pda_ctl_set_data(%1, %2, %3)").arg(id, arr).arg(v.size()),
                 QString("ctl::set_data(%1, &[%2])").arg(rid, v.join(", ")));
        }
    }
    if (k == "icon") {
        QString name = has(x, "icon") ? x.prop("icon").toString() : QString();
        QString cc = "0", rc = "0";
        int n = 0;
        for (const char *ic : kIconConstants) {
            QString cn = ic;
            if (cn.endsWith("_COUNT")) {
                continue;
            }
            if (name.isEmpty() ? n == 0 : cn.mid(9).toLower() == name) {
                cc = cn;
                rc = rustConst(cn, "PDA_ICON_", "pda::ctl::icon");
                break;
            }
            n++;
        }
        both(QString("pda_ctl_set_value(%1, %2)").arg(id, cc),
             QString("ctl::set_value(%1, %2)").arg(rid, rc));
    }
    if (k == "month" && has(x, "year")) {
        int y = x.prop("year").toInt(), m = num(x, "month", 1), d = num(x, "day", 1);
        both(QString("pda_ctl_set_date(%1, %2, %3, %4)").arg(id).arg(y).arg(m).arg(d),
             QString("ctl::set_date(%1, %2, %3, %4)").arg(rid).arg(y).arg(m).arg(d));
    }
    if (k == "image" && has(x, "bits")) {
        auto b = bits(x, x.prop("bits").toByteArray());
        QString bw = has(x, "width") ? QString::number(x.prop("width").toInt()) : ws;
        QString bh = has(x, "height") ? QString::number(x.prop("height").toInt()) : hs;
        both(QString("pda_ctl_set_bitmap(%1, %2, %3, %4)").arg(id, bw, bh, b.first),
             QString("ctl::set_bitmap(%1, %2, %3, %4)").arg(rid, bw, bh, b.second));
    }
    if (styled) {
        setStyle(x, style);
    }
    if (k == "duration" || k == "countdown") {
        int secs = num(x, "secs", 0);
        both(QString("pda_ctl_set_value(%1, %2)").arg(id).arg(secs),
             QString("ctl::set_value(%1, %2)").arg(rid).arg(secs));
    }
    if (k == "countdown" && flag(x, "run", false)) {
        both(QString("pda_ctl_set_running(%1, true)").arg(id),
             QString("ctl::set_running(%1, true)").arg(rid));
    }
    placeAfter(x, xs, ys); // done()
    // after simple(): l_textview, l_qr, l_picture, l_toolbar, l_swatch
    if (k == "textview" || k == "qr") {
        both(QString("pda_ctl_set_long_text(%1, %2)").arg(id, cString(text)),
             QString("ctl::set_long_text(%1, %2)").arg(rid, rustString(text)));
    }
    if (k == "picture" && !str(x, "file").isEmpty()) {
        both(QString("pda_ctl_set_picture(%1, %2)").arg(id, cString(str(x, "file"))),
             QString("ctl::set_picture(%1, %2)").arg(rid, rustString(str(x, "file"))));
    }
    if (k == "toolbar" || k == "swatch") {
        usesStyle = true;
        QString cs = k == "toolbar" ? "PDA_STYLE_TABS_TOOLBAR" : "PDA_STYLE_TABS_SWATCH";
        both(QString("pda_ctl_set_style(%1, %2)").arg(id, cs),
             QString("ctl::set_style(%1, %2)").arg(rid, rustConst(cs, "PDA_STYLE_", "style")));
        if (k == "swatch") {
            int v = num(x, "value", 0);
            both(QString("pda_ctl_set_value(%1, %2)").arg(id).arg(v),
                 QString("ctl::set_value(%1, %2)").arg(rid).arg(v));
        }
    }
}

QString header(const QString &comment, const QString &name, const QString &keepIn)
{
    return QString(
               "%1 src/forms/%2: made by Almanac Studio's form designer from forms/%3.form.\n"
               "%1 Studio writes this file again when the form is saved: keep your code in %4.\n")
        .arg(comment, name, QFileInfo(name).completeBaseName(), keepIn);
}

QString handlerArgs(const EventDef *e, bool rust)
{
    if (!e->value) {
        return rust ? "&mut self" : "void";
    }
    if (rust) {
        return e->boolean ? "&mut self, _on: bool" : "&mut self, _value: i32";
    }
    return e->boolean ? "int on" : "int value";
}

bool writeFile(const QString &path, const QByteArray &data, QString *error)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    if (f.exists() && f.open(QIODevice::ReadOnly) && f.readAll() == data) {
        return true; // unchanged: keep its time, so builds don't redo it
    }
    f.close();
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(data) != data.size()) {
        *error = QObject::tr("Cannot write %1.").arg(path);
        return false;
    }
    return true;
}

QString readText(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}
} // namespace

QString cIdName(const QString &form, const QString &control)
{
    return form.toUpper() + "_" + control;
}

QString cFieldText(const QString &form, const QString &control)
{
    return form + "_" + control.toLower() + "_text";
}

QString cHandler(const QString &handler)
{
    return "on_" + handler;
}

FormCode formToC(const Form &form, const QString &name)
{
    Writer w{form, name, name.toUpper() + "_"};
    for (int i : form.writeOrder()) {
        w.control(form.controls[i]);
    }
    FormCode out;
    // the header: ids, the two functions, the handlers
    QString h = header(" *", name + ".h", "your own .c files").replace(0, 2, "/*");
    h += " */\n#ifndef FORM_" + name.toUpper() + "_H\n#define FORM_" + name.toUpper() + "_H\n\n";
    h += "#include \"pda_native.h\"\n\n";
    if (!form.controls.isEmpty()) {
        h += "/* The controls' ids. */\nenum {\n";
        for (const FormControl &c : form.controls) {
            h += QString("    %1 = %2,\n").arg(cIdName(name, c.name)).arg(c.id);
        }
        h += "};\n\n";
    }
    h += QString("/* Makes the form's controls: call it from your start(). */\nvoid "
                 "%1_form_create(void);\n")
             .arg(name);
    h += QString(
             "/* A control was used (PDA_EVT_CONTROL): calls its handler below and returns 1, or\n"
             " * returns 0 if the control has none. Call it from your event(). */\n"
             "int %1_form_control(int id, int value);\n")
             .arg(name);
    QStringList decls;
    QSet<QString> declared; // two controls may share a handler: declared once
    for (const FormControl &c : form.controls) {
        const EventDef *e = eventFor(c.kind);
        if (e && !declared.contains(c.handlerName())) {
            declared << c.handlerName();
            decls << QString("void %1(%2); /* %3 */")
                         .arg(cHandler(c.handlerName()), handlerArgs(e, false), c.name);
        }
    }
    QStringList cbDecls, texts;
    for (const FormControl &c : form.controls) {
        if (c.kind == "field") {
            texts << QString("extern char %1[%2]; /* %3 */")
                         .arg(cFieldText(name, c.name))
                         .arg(qBound(1, c.prop("max").toInt(), 8192) + 1)
                         .arg(c.name);
        }
        if (c.kind == "gadget") {
            QString fn = c.prop("draw").toString().isEmpty() ? "draw_" + c.name.toLower()
                                                             : c.prop("draw").toString();
            cbDecls
                << QString("void %1(uint16_t id, int x, int y, int w, int h, void *ctx);").arg(fn);
        } else if (c.kind == "table") {
            QString fn = c.prop("cell").toString().isEmpty() ? "cell_" + c.name.toLower()
                                                             : c.prop("cell").toString();
            cbDecls << QString("void %1(uint16_t id, int row, int col, int x, int y, int w, int h, "
                               "bool selected,\n"
                               "        void *ctx);")
                           .arg(fn);
        }
    }
    if (!texts.isEmpty()) {
        h += "\n/* What is in the text fields now (pda_ctl_set_text() changes it). */\n" + texts.join('\n') + "\n";
    }
    if (!decls.isEmpty() || !cbDecls.isEmpty()) {
        h += "\n/* The handlers it calls: write the ones you need in your code (the others do\n"
             " * nothing). Studio's Events (double-click a control) adds one for you. */\n";
        h += (decls + cbDecls).join('\n') + "\n";
    }
    h += "\n#endif\n";
    out.h = h.toUtf8();

    QString c = header(" *", name + ".c", "your own .c files").replace(0, 2, "/*");
    c += " */\n#include \"" + name + ".h\"\n\n";
    c += "#define WEAK __attribute__((weak))\n\n";
    if (!w.cStatics.isEmpty()) {
        c += w.cStatics.join('\n') + "\n\n";
    }
    c += QString("void %1_form_create(void)\n{\n").arg(name);
    c += "    pda_screen_t s;\n    pda_screen(&s);\n    const int W = s.width, H = s.height;\n    "
         "(void)W, (void)H;\n";
    if (!form.title.isEmpty()) {
        c += QString("    pda_title(%1);\n").arg(cString(form.title));
    }
    c += w.c.join('\n') + (w.c.isEmpty() ? "" : "\n");
    c += "}\n\n";
    // the dispatcher, then weak empty handlers
    c += QString("int %1_form_control(int id, int value)\n{\n    (void)value;\n    switch (id) {\n")
             .arg(name);
    QStringList weak;
    QSet<QString> made;
    for (const FormControl &ctl : form.controls) {
        const EventDef *e = eventFor(ctl.kind);
        if (!e) {
            continue;
        }
        QString h = cHandler(ctl.handlerName());
        c += QString("    case %1:\n        %2(%3);\n        return 1;\n")
                 .arg(cIdName(name, ctl.name), h, e->value ? "value" : "");
        if (made.contains(h)) {
            continue;
        }
        made << h;
        weak << QString("WEAK void %1(%2)\n{\n%3}")
                    .arg(h, handlerArgs(e, false),
                         e->value ? QString("    (void)%1;\n").arg(e->boolean ? "on" : "value")
                                  : QString());
    }
    c += "    }\n    return 0;\n}\n";
    if (!weak.isEmpty() || !w.cHandlers.isEmpty()) {
        c += "\n/* Empty handlers: yours replace them. */\n" + (weak + w.cHandlers).join("\n\n") +
             "\n";
    }
    out.c = c.toUtf8();
    return out;
}

QByteArray formToRust(const Form &form, const QString &name)
{
    Writer w{form, name, QString()};
    for (int i : form.writeOrder()) {
        w.control(form.controls[i]);
    }
    QString r = header("//!", name + ".rs", "lib.rs");
    r += "#![allow(dead_code, unused_imports, clippy::all)]\n\n";
    r += "use pda::ctl::{self, flags, style, Kind, Rect};\nuse pda::Font;\n\n";
    if (!form.controls.isEmpty()) {
        r += "// The controls' ids.\n";
        for (const FormControl &c : form.controls) {
            r += QString("pub const %1: u16 = %2;\n").arg(c.name).arg(c.id);
        }
        r += "\n";
    }
    if (!w.rsStatics.isEmpty()) {
        r += w.rsStatics.join('\n') + "\n\n";
    }
    r +=
        "/// What the form's controls do: write the ones you need in `impl Events for` your app\n"
        "/// (the others do nothing). Studio's Events (double-click a control) adds one for you.\n";
    r += "pub trait Events {\n";
    QStringList methods;
    QSet<QString> named;
    for (const FormControl &c : form.controls) {
        const EventDef *e = eventFor(c.kind);
        if (e && !named.contains(c.handlerName())) {
            named << c.handlerName();
            methods << QString("    /// %1 (%2).\n    fn %3(%4) {}")
                           .arg(c.name, c.kind, c.handlerName(), handlerArgs(e, true));
        }
    }
    r += (methods + w.rsTrait).join('\n') + (methods.isEmpty() && w.rsTrait.isEmpty() ? "" : "\n");
    r += "}\n\n";
    r += "/// Makes the form's controls: call `forms::" + name +
         "::create::<YourApp>()?` from `start`.\n";
    r += "#[allow(non_snake_case)]\npub fn create<A: Events>() -> pda::Result<()> {\n";
    r += "    let s = pda::screen();\n    let (W, H) = (s.width, s.height);\n    let _ = (W, H);\n";
    if (!form.title.isEmpty()) {
        r += QString("    pda::title(%1);\n").arg(rustString(form.title));
    }
    r += w.rs.join('\n') + (w.rs.isEmpty() ? "" : "\n");
    r += "    Ok(())\n}\n\n";
    r += "/// A control was used (`Event::Control`): calls its handler and returns true, or false "
         "if\n"
         "/// the control has none.\n";
    r += "pub fn control<A: Events>(app: &mut A, id: u16, value: i32) -> bool {\n    let _ = "
         "value;\n    match id {\n";
    for (const FormControl &c : form.controls) {
        const EventDef *e = eventFor(c.kind);
        if (!e) {
            continue;
        }
        QString arg = !e->value ? QString() : e->boolean ? "value != 0" : "value";
        r += QString("        %1 => app.%2(%3),\n").arg(c.name, c.handlerName(), arg);
    }
    r += "        _ => return false,\n    }\n    true\n}\n";
    return r.toUtf8();
}

QStringList formCodeFiles(Project::Lang lang, const QString &name)
{
    switch (lang) {
    case Project::Lang::C:
        return {"src/forms/" + name + ".c", "src/forms/" + name + ".h"};
    case Project::Lang::Rust:
        return {"src/forms/" + name + ".rs"};
    default:
        return {"forms/" + name + ".lua"};
    }
}

bool saveForm(const Project &p, const QString &name, const Form &form, QString *error,
              QStringList *notes)
{
    if (!writeFile(p.path("forms/" + name + ".form"), form.toJson(), error)) {
        return false;
    }
    if (p.lang == Project::Lang::Lua) {
        return writeFile(p.path("forms/" + name + ".lua"), form.toLua(name), error);
    }
    if (p.lang == Project::Lang::C) {
        FormCode fc = formToC(form, name);
        if (!writeFile(p.path("src/forms/" + name + ".c"), fc.c, error) ||
            !writeFile(p.path("src/forms/" + name + ".h"), fc.h, error)) {
            return false;
        }
        // its .c in the build
        QString cm = readText(p.path("CMakeLists.txt"));
        QString src = "src/forms/" + name + ".c";
        static const QRegularExpression call("pda_native_app\\(([^)]*)\\)");
        auto m = call.match(cm);
        if (m.hasMatch() && !m.captured(1).split(QRegularExpression("\\s+")).contains(src)) {
            cm.replace(m.capturedStart(1), m.capturedLength(1), m.captured(1) + " " + src);
            if (!writeFile(p.path("CMakeLists.txt"), cm.toUtf8(), error)) {
                return false;
            }
            if (notes) {
                *notes << QObject::tr("Added %1 to CMakeLists.txt.").arg(src);
            }
            // the app's headers find the form's: src/forms is next to them
        }
        return true;
    }
    // Rust
    if (!writeFile(p.path("src/forms/" + name + ".rs"), formToRust(form, name), error)) {
        return false;
    }
    QString mod = readText(p.path("src/forms/mod.rs"));
    QString line = "pub mod " + name + ";";
    if (!mod.split('\n').contains(line)) {
        if (mod.isEmpty()) {
            mod =
                "//! The app's forms, made by Almanac Studio's form designer (one module each).\n";
        }
        if (!mod.endsWith('\n')) {
            mod += '\n';
        }
        mod += line + "\n";
        if (!writeFile(p.path("src/forms/mod.rs"), mod.toUtf8(), error)) {
            return false;
        }
    }
    QString lib = readText(p.path("src/lib.rs"));
    static const QRegularExpression modForms("^\\s*(pub\\s+)?mod\\s+forms\\s*;",
                                             QRegularExpression::MultilineOption);
    if (!lib.isEmpty() && !modForms.match(lib).hasMatch()) {
        // after the inner attributes and doc comments at the top
        QStringList lines = lib.split('\n');
        int at = 0;
        while (at < lines.size() && (lines[at].startsWith("//!") || lines[at].startsWith("#![") ||
                                     lines[at].trimmed().isEmpty())) {
            at++;
        }
        lines.insert(at, "mod forms;");
        if (at > 0 && !lines[at - 1].trimmed().isEmpty()) {
            lines.insert(at, QString());
            at++;
        }
        if (!writeFile(p.path("src/lib.rs"), lines.join('\n').toUtf8(), error)) {
            return false;
        }
        if (notes) {
            *notes << QObject::tr("Added \"mod forms;\" to src/lib.rs.");
        }
    }
    return true;
}

void removeFormCode(const Project &p, const QString &name)
{
    for (const QString &f : formCodeFiles(p.lang, name)) {
        QFile::remove(p.path(f));
    }
    if (p.lang == Project::Lang::C) {
        QString cm = readText(p.path("CMakeLists.txt"));
        QString src = " src/forms/" + name + ".c";
        if (cm.contains(src)) {
            cm.remove(src);
            QString err;
            writeFile(p.path("CMakeLists.txt"), cm.toUtf8(), &err);
        }
    } else if (p.lang == Project::Lang::Rust) {
        QString mod = readText(p.path("src/forms/mod.rs"));
        QStringList lines = mod.split('\n');
        lines.removeAll("pub mod " + name + ";");
        QString err;
        writeFile(p.path("src/forms/mod.rs"), lines.join('\n').toUtf8(), &err);
    }
}

// ---- Handlers in the app's code ------------------------------------------------------------

QString handlerFile(const Project &p)
{
    return p.lang == Project::Lang::C      ? "src/main.c"
           : p.lang == Project::Lang::Rust ? "src/lib.rs"
                                           : "main.lua";
}

namespace
{
int lineOf(const QString &s, int pos)
{
    return s.left(pos).count('\n') + 1;
}

// The end of the block whose '{' is at `open` (the matching '}'), or -1.
int blockEnd(const QString &s, int open)
{
    int depth = 0;
    bool inStr = false, inLine = false;
    for (int i = open; i < s.size(); i++) {
        QChar ch = s[i];
        if (inLine) {
            if (ch == '\n') {
                inLine = false;
            }
            continue;
        }
        if (inStr) {
            if (ch == '\\') {
                i++;
            } else if (ch == '"') {
                inStr = false;
            }
            continue;
        }
        if (ch == '/' && i + 1 < s.size() && s[i + 1] == '/') {
            inLine = true;
        } else if (ch == '"') {
            inStr = true;
        } else if (ch == '{') {
            depth++;
        } else if (ch == '}' && --depth == 0) {
            return i;
        }
    }
    return -1;
}
} // namespace

bool addHandler(Project::Lang lang, const QString &form, const FormControl &c, QString *source,
                int *line, QString *error)
{
    const EventDef *e = eventFor(c.kind);
    if (!e) {
        *error = QObject::tr("%1 sends no events.").arg(c.name);
        return false;
    }
    const QString h = c.handlerName();
    QString &s = *source;
    if (lang == Project::Lang::Lua) {
        QRegularExpression there(
            QString("function\\s+app\\.%1\\s*\\(").arg(QRegularExpression::escape(h)));
        auto m = there.match(s);
        if (m.hasMatch()) {
            *line = lineOf(s, m.capturedStart()) + 1;
            return true;
        }
        QString args = e->value ? (e->boolean ? "on" : "value") : QString();
        if (c.kind == "table") {
            args = "row, col";
        }
        QString fn = QString("-- %1 (forms/%2): %3\nfunction app.%4(%5)\n  \nend\n\n")
                         .arg(c.name, form, e->verb, h, args);
        // before the final `return app`, if there is one, else at the end
        static const QRegularExpression ret("^return\\s+app\\s*$",
                                            QRegularExpression::MultilineOption);
        int at = -1;
        auto it = ret.globalMatch(s);
        while (it.hasNext()) {
            at = it.next().capturedStart();
        }
        if (at < 0) {
            if (!s.isEmpty() && !s.endsWith('\n')) {
                s += '\n';
            }
            at = s.size();
            fn.chop(1);
        }
        if (at > 0 && !s.left(at).endsWith("\n\n")) {
            fn.prepend('\n');
        }
        s.insert(at, fn);
        *line = lineOf(s, at + fn.indexOf("function")) + 1;
        return true;
    }
    if (lang == Project::Lang::C) {
        QString name = cHandler(h);
        QRegularExpression there(
            QString("\\bvoid\\s+%1\\s*\\(").arg(QRegularExpression::escape(name)));
        auto m = there.match(s);
        if (m.hasMatch()) {
            *line = lineOf(s, m.capturedStart()) + 2;
            return true;
        }
        QString include = QString("#include \"forms/%1.h\"").arg(form);
        if (!s.contains(include)) {
            // after the last #include at the top
            static const QRegularExpression inc("^#include[^\\n]*\\n",
                                                QRegularExpression::MultilineOption);
            int at = 0;
            auto it = inc.globalMatch(s);
            while (it.hasNext()) {
                at = it.next().capturedEnd();
            }
            s.insert(at, include + "\n");
        }
        QString arg = e->value ? (e->boolean ? "int on" : "int value") : "void";
        if (!s.endsWith('\n')) {
            s += '\n';
        }
        int at = s.size();
        s += QString("\n/* %1 (forms/%2): %3 */\nvoid %4(%5)\n{\n    \n}\n")
                 .arg(c.name, form, e->verb, name, arg);
        *line = lineOf(s, at) + 4;
        return true;
    }
    // Rust: a method in `impl forms::<form>::Events for App`
    static const QRegularExpression appMacro("pda::app!\\s*\\(\\s*([A-Za-z_][A-Za-z0-9_]*)");
    auto am = appMacro.match(s);
    if (!am.hasMatch()) {
        *error = QObject::tr("No pda::app!(...) in src/lib.rs: Studio can't tell the app's type.");
        return false;
    }
    const QString app = am.captured(1);
    QRegularExpression implRe(
        QString("impl\\s+(crate::)?forms::%1::Events\\s+for\\s+%2\\s*\\{")
            .arg(QRegularExpression::escape(form), QRegularExpression::escape(app)));
    auto im = implRe.match(s);
    if (!im.hasMatch()) {
        if (!s.endsWith('\n')) {
            s += '\n';
        }
        s +=
            QString("\n/// What the controls of forms/%1 do.\nimpl forms::%1::Events for %2 {\n}\n")
                .arg(form, app);
        im = implRe.match(s);
    }
    int open = im.capturedEnd() - 1, close = blockEnd(s, open);
    if (close < 0) {
        *error = QObject::tr("The impl block for forms::%1::Events doesn't end.").arg(form);
        return false;
    }
    QString block = s.mid(open, close - open);
    QRegularExpression there(QString("\\bfn\\s+%1\\s*\\(").arg(QRegularExpression::escape(h)));
    auto m = there.match(block);
    if (m.hasMatch()) {
        *line = lineOf(s, open + m.capturedStart()) + 1;
        return true;
    }
    QString args =
        e->value ? (e->boolean ? "&mut self, on: bool" : "&mut self, value: i32") : "&mut self";
    QString fn = QString("    /// %1: %2.\n    fn %3(%4) {\n        \n    }\n")
                     .arg(c.name, e->verb, h, args);
    // a blank line between methods
    QString before = s.left(close);
    bool emptyBlock = block.trimmed() == "{";
    QString insert = (emptyBlock ? QString() : QString("\n")) + fn;
    if (!before.endsWith('\n')) {
        insert.prepend('\n');
    }
    s.insert(close, insert);
    *line = lineOf(s, close + insert.indexOf("fn ")) + 1;
    return true;
}

bool connectForm(const QString &form, QString *source, QString *error)
{
    QString s = *source;
    if (s.contains(QRegularExpression("require\\s*\\(?\\s*[\"']forms\\." + form + "[\"']"))) {
        return true;
    }
    // the app's table: what the file returns
    static const QRegularExpression last("^return[ \\t]+([A-Za-z_]\\w*)[ \\t]*;?\\s*$",
                                         QRegularExpression::MultilineOption);
    QString app;
    qsizetype end = -1;
    for (auto it = last.globalMatch(s); it.hasNext();) {
        const auto m = it.next();
        app = m.captured(1);
        end = m.capturedStart();
    }
    const auto function = [&](const char *name) {
        return QRegularExpression("^function[ \\t]+" + app + "\\." + name + "[ \\t]*\\(([^)]*)\\)[ \\t]*(--[^\\n]*)?\\n",
                                  QRegularExpression::MultilineOption);
    };
    const auto start = app.isEmpty() ? QRegularExpressionMatch() : function("start").match(s);
    if (!start.hasMatch()) {
        *error = QObject::tr("Studio can't tell where main.lua starts the app (\"function app.start()\" "
                             "and \"return app\" on lines of their own).");
        return false;
    }
    // a name of its own for a second form
    const QString var = s.contains(QRegularExpression("\\blocal[ \\t]+form\\b")) ? form + "_form" : "form";
    const auto control = function("control").match(s);
    // from the bottom up: places stay true
    struct At {
        qsizetype pos, cut;
        QString text;
    };
    QVector<At> edits;
    const QString pass = "  if " + var + ".control(" + app + ", %1) then return end\n";
    if (control.hasMatch()) {
        QStringList args;
        for (const QString &a : control.captured(1).split(',', Qt::SkipEmptyParts)) {
            args << a.trimmed();
        }
        if (args.contains("...")) {
            args = {"..."};
        } else {
            for (const char *more : {"id", "value", "col"}) {
                if (args.size() < 3 && (args.size() == 0 || args.size() == QStringList({"id", "value", "col"}).indexOf(more))) {
                    args << more;
                }
            }
            edits << At{control.capturedStart(1), control.capturedLength(1), args.join(", ")};
        }
        edits << At{control.capturedEnd(), 0, pass.arg(args.join(", "))};
    } else {
        edits << At{end, 0, "function " + app + ".control(id, value, col)\n" + pass.arg("id, value, col") + "end\n\n"};
    }
    edits << At{start.capturedEnd(), 0, "  " + var + ".create(" + app + ")\n"};
    const auto t = QRegularExpression("^local[ \\t]+" + app + "\\b", QRegularExpression::MultilineOption).match(s);
    if (!t.hasMatch() || t.capturedStart() > start.capturedStart()) {
        *error = QObject::tr("main.lua has no \"local %1 = {}\" above its functions.").arg(app);
        return false;
    }
    edits << At{t.capturedStart(), 0, "local " + var + " = require(\"forms." + form + "\")\n"};
    std::stable_sort(edits.begin(), edits.end(), [](const At &a, const At &b) { return a.pos > b.pos; });
    for (const At &e : std::as_const(edits)) {
        s.replace(e.pos, e.cut, e.text);
    }
    *source = s;
    return true;
}

QString wiringHint(Project::Lang lang, const QString &form)
{
    switch (lang) {
    case Project::Lang::C:
        return QObject::
            tr("In src/main.c: #include \"forms/%1.h\", call %1_form_create() in start(), and in "
               "event(): case PDA_EVT_CONTROL: if (%1_form_control(e->id, e->value)) break;")
                .arg(form);
    case Project::Lang::Rust:
        return QObject::
            tr("In src/lib.rs: forms::%1::create::<YourApp>()? in start, and in event: "
               "Event::Control { id, value } => if forms::%1::control(self, id, value) { return; }")
                .arg(form);
    default:
        return QObject::tr("In main.lua: local form = require(\"forms.%1\"); form.create(app) in "
                           "app.start(), and "
                           "in app.control(id, value, col): if form.control(app, id, value, col) "
                           "then return end")
            .arg(form);
    }
}
