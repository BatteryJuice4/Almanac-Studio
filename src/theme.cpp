// theme.cpp — see theme.h.
#include "theme.h"

#include <QApplication>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QSettings>
#include <QStyle>
#include <QProxyStyle>
#include <QStyleOption>
#include <QStyleFactory>
#include <QTemporaryDir>

namespace
{
QString s_systemStyle;
QPalette s_systemPalette;
bool s_haveSystem = false;
QHash<int, QIcon> s_icons;

QPalette darkPalette()
{
    QPalette p;
    const QColor window("#262c36"), base("#1c2128"), alt("#2c333e"), text("#dfe3ea"),
        dim("#8a94a3"), button("#2f3642"), hi("#3d7ec9");
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, alt);
    p.setColor(QPalette::ToolTipBase, "#323a47");
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::PlaceholderText, dim);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, button);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::BrightText, "#ff6b6b");
    p.setColor(QPalette::Highlight, hi);
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::Link, "#6fb0f0");
    p.setColor(QPalette::LinkVisited, "#a98ee8");
    p.setColor(QPalette::Light, "#3a4250");
    p.setColor(QPalette::Midlight, "#323946");
    p.setColor(QPalette::Mid, "#20252d");
    p.setColor(QPalette::Dark, "#171b21");
    p.setColor(QPalette::Shadow, "#0e1115");
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
        p.setColor(QPalette::Disabled, role, "#6a7381");
    }
    p.setColor(QPalette::Disabled, QPalette::Highlight, "#3a4250");
    return p;
}

QPalette lightPalette()
{
    QPalette p;
    const QColor window("#eceef2"), base("#ffffff"), alt("#f3f5f8"), text("#1f2430"),
        dim("#7b8494"), button("#e4e7ec"), hi("#3d7ec9");
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, alt);
    p.setColor(QPalette::ToolTipBase, "#ffffff");
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::PlaceholderText, dim);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, button);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::Highlight, hi);
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::Link, "#1a5fb4");
    p.setColor(QPalette::Light, "#ffffff");
    p.setColor(QPalette::Midlight, "#f4f5f7");
    p.setColor(QPalette::Mid, "#c5cad3");
    p.setColor(QPalette::Dark, "#a5acb8");
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
        p.setColor(QPalette::Disabled, role, "#a0a7b3");
    }
    return p;
}

// Small pictures the style sheet names by file: written once per theme.
QString imageDir()
{
    static QTemporaryDir dir;
    QColor ink = QApplication::palette().color(QPalette::WindowText);
    ink.setAlpha(200);
    auto save = [&](const QString &name, auto draw) {
        QPixmap pm(32, 32);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(2, 2);
        draw(p);
        p.end();
        pm.save(dir.path() + "/" + name);
    };
    save("close.png", [&](QPainter &p) {
        p.setPen(QPen(ink, 1.4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(4.5, 4.5), QPointF(11.5, 11.5));
        p.drawLine(QPointF(11.5, 4.5), QPointF(4.5, 11.5));
    });
    save("float.png", [&](QPainter &p) {
        p.setPen(QPen(ink, 1.2));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(5.5, 3.5, 7, 6));
        p.drawRect(QRectF(3.5, 6.5, 7, 6));
    });
    return dir.path();
}

// Fusion draws an empty check box in shades of the background: on the dark theme nobody can
// see it. A plain outline in the text's colour instead, and a filled box when ticked.
class BoxStyle : public QProxyStyle
{
  public:
    BoxStyle() : QProxyStyle("Fusion")
    {
    }
    void drawPrimitive(PrimitiveElement el, const QStyleOption *o, QPainter *p, const QWidget *w) const override
    {
        if (el != PE_IndicatorCheckBox && el != PE_IndicatorItemViewItemCheck) {
            QProxyStyle::drawPrimitive(el, o, p, w);
            return;
        }
        const qreal side = qMin(qMin(o->rect.width(), o->rect.height()), 14) - 1;
        QRectF box(0, 0, side, side);
        box.moveCenter(QRectF(o->rect).center());
        const bool on = o->state & State_On, some = o->state & State_NoChange;
        const bool works = o->state & State_Enabled;
        QColor ink = o->palette.color(works ? QPalette::Active : QPalette::Disabled, QPalette::Text);
        QColor edge = ink;
        edge.setAlphaF(works ? 0.6 : 0.4);
        const QColor fill = o->palette.color(works ? QPalette::Active : QPalette::Disabled, QPalette::Highlight);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        if (o->state & State_HasFocus || (works && o->state & State_MouseOver)) {
            edge = o->palette.color(QPalette::Link);
        }
        p->setPen(QPen(on || some ? fill.lighter(130) : edge, 1));
        p->setBrush(on || some ? fill : o->palette.color(QPalette::Base));
        p->drawRoundedRect(box, 2, 2);
        if (on || some) {
            p->setPen(QPen(o->palette.color(QPalette::HighlightedText), 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p->setBrush(Qt::NoBrush);
            const auto at = [&box](qreal x, qreal y) {
                return QPointF(box.left() + box.width() * x, box.top() + box.height() * y);
            };
            if (on) {
                p->drawPolyline(QPolygonF({at(0.22, 0.52), at(0.42, 0.74), at(0.79, 0.28)}));
            } else {
                p->drawLine(at(0.25, 0.5), at(0.75, 0.5));
            }
        }
        p->restore();
    }
};

// Tabs, docks and toolbars a little flatter, as in Godot; colours come from the palette.
QString styleSheet(bool dark)
{
    QString line = dark ? "#171b21" : "#c5cad3", tab = dark ? "#1f242c" : "#e1e4ea",
            sel = dark ? "#2f3642" : "#ffffff", hover = dark ? "#353d4a" : "#d6dae2",
            title = dark ? "#20252d" : "#dfe2e8";
    return QString(R"(
QMainWindow::separator { background: %1; width: 3px; height: 3px; }
QDockWidget { titlebar-close-icon: url(%6/close.png); titlebar-normal-icon: url(%6/float.png); }
QDockWidget::close-button, QDockWidget::float-button { border: none; padding: 1px; }
QDockWidget::close-button:hover, QDockWidget::float-button:hover { background: %4; }
QTabBar::close-button { image: url(%6/close.png); subcontrol-position: right; margin: 2px; }
QTabBar::close-button:hover { background: %4; border-radius: 2px; }
QDockWidget::title { background: %5; padding: 4px 6px; text-align: left; }
QTabBar::tab { background: %2; padding: 5px 12px; border: 1px solid %1; border-bottom: none;
               margin-right: 1px; }
QTabBar::tab:selected { background: %3; }
QTabBar::tab:hover:!selected { background: %4; }
QToolBar { border: none; spacing: 2px; padding: 2px; }
QToolButton { border: 1px solid transparent; border-radius: 3px; padding: 3px; }
QToolButton:hover { background: %4; border-color: %1; }
QToolButton:checked { background: %3; border-color: palette(highlight); }
QStatusBar { border-top: 1px solid %1; }
QSplitter::handle { background: %1; }
)")
        .arg(line, tab, sel, hover, title, imageDir());
}

QColor iconInk()
{
    return QApplication::palette().color(QPalette::WindowText);
}

// One icon at 16 and 32 pixels, drawn on a 16-unit grid by `draw`.
template <typename F> QIcon drawn(F draw)
{
    QIcon icon;
    for (int px : {16, 24, 32, 48}) {
        QPixmap pm(px, px);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(px / 16.0, px / 16.0);
        draw(p);
        p.end();
        icon.addPixmap(pm);
        // a disabled look: the same, faint
        QPixmap off(px, px);
        off.fill(Qt::transparent);
        QPainter q(&off);
        q.setOpacity(0.35);
        q.drawPixmap(0, 0, pm);
        q.end();
        icon.addPixmap(off, QIcon::Disabled);
    }
    return icon;
}

QPen pen(const QColor &c, double w = 1.4)
{
    return QPen(c, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
}

void page(QPainter &p, const QColor &ink, const QColor &tag)
{
    QPainterPath path;
    path.moveTo(3.5, 1.5);
    path.lineTo(9.5, 1.5);
    path.lineTo(12.5, 4.5);
    path.lineTo(12.5, 14.5);
    path.lineTo(3.5, 14.5);
    path.closeSubpath();
    p.setPen(pen(ink, 1.1));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
    p.drawLine(QPointF(9.5, 1.5), QPointF(9.5, 4.5));
    p.drawLine(QPointF(9.5, 4.5), QPointF(12.5, 4.5));
    if (tag.isValid()) {
        p.setPen(Qt::NoPen);
        p.setBrush(tag);
        p.drawRoundedRect(QRectF(1, 8.5, 9, 5), 1, 1);
    }
}
} // namespace

Theme *Theme::instance()
{
    static Theme *t = new Theme;
    return t;
}

void Theme::applySaved()
{
    QString s = QSettings().value("ui/theme", "dark").toString();
    apply(s == "light" ? Light : s == "system" ? System : Dark);
}

void Theme::apply(Kind k)
{
    if (!s_haveSystem) {
        s_systemStyle = QApplication::style()->name();
        s_systemPalette = QApplication::palette();
        s_haveSystem = true;
    }
    instance()->kind_ = k;
    if (k == System) {
        QApplication::setStyle(QStyleFactory::create(s_systemStyle));
        QApplication::setPalette(s_systemPalette);
        qApp->setStyleSheet(QString());
    } else {
        QApplication::setStyle(new BoxStyle);
        QApplication::setPalette(k == Dark ? darkPalette() : lightPalette());
        qApp->setStyleSheet(styleSheet(k == Dark));
    }
    s_icons.clear();
    emit instance()->changed();
}

Theme::Kind Theme::kind()
{
    return instance()->kind_;
}

bool Theme::isDark()
{
    return QApplication::palette().color(QPalette::Base).lightness() < 128;
}

QString Theme::name(Kind k)
{
    return k == Dark ? tr("Dark") : k == Light ? tr("Light") : tr("The System's");
}

QColor Theme::errorColor()
{
    return isDark() ? QColor("#ff7b72") : QColor("#c62828");
}

QColor Theme::warningColor()
{
    return isDark() ? QColor("#e3b341") : QColor("#a86200");
}

QColor Theme::accent()
{
    return QApplication::palette().color(QPalette::Highlight);
}

QIcon Theme::icon(Icon which)
{
    if (s_icons.contains(which)) {
        return s_icons[which];
    }
    const QColor ink = iconInk();
    const bool dark = isDark();
    const QColor green = dark ? QColor("#6cc97a") : QColor("#2e8b3e"),
                 red = dark ? QColor("#ff7b72") : QColor("#c62828"),
                 blue = dark ? QColor("#6fb0f0") : QColor("#1a5fb4"),
                 yellow = dark ? QColor("#e3b341") : QColor("#a86200"),
                 purple = dark ? QColor("#c792ea") : QColor("#7a1fa2");
    QIcon out;
    switch (which) {
    case Play:
        out = drawn([&](QPainter &p) {
            p.setPen(pen(ink, 1));
            p.setBrush(ink);
            p.drawPolygon(QPolygonF({QPointF(4.5, 2.5), QPointF(13, 8), QPointF(4.5, 13.5)}));
        });
        break;
    case Stop:
        out = drawn([&](QPainter &p) {
            p.setPen(Qt::NoPen);
            p.setBrush(ink);
            p.drawRoundedRect(QRectF(3.5, 3.5, 9, 9), 1, 1);
        });
        break;
    case Pause:
        out = drawn([&](QPainter &p) {
            p.setPen(Qt::NoPen);
            p.setBrush(ink);
            p.drawRoundedRect(QRectF(4, 3, 3, 10), 0.8, 0.8);
            p.drawRoundedRect(QRectF(9, 3, 3, 10), 0.8, 0.8);
        });
        break;
    case Continue:
        out = drawn([&](QPainter &p) {
            p.setPen(Qt::NoPen);
            p.setBrush(ink);
            p.drawRect(QRectF(3, 3, 2.2, 10));
            p.drawPolygon(QPolygonF({QPointF(7, 3), QPointF(13.5, 8), QPointF(7, 13)}));
        });
        break;
    case StepOver:
        out = drawn([&](QPainter &p) {
            p.setPen(pen(ink));
            p.setBrush(Qt::NoBrush);
            QPainterPath a;
            a.moveTo(2.5, 9);
            a.cubicTo(3, 3, 12, 3, 12.5, 8.5);
            p.drawPath(a);
            p.drawPolyline(QPolygonF({QPointF(10, 7), QPointF(12.5, 9), QPointF(14.5, 6.5)}));
            p.setPen(Qt::NoPen);
            p.setBrush(ink);
            p.drawEllipse(QPointF(8, 13), 1.6, 1.6);
        });
        break;
    case StepIn:
    case StepOut:
        out = drawn([&, which](QPainter &p) {
            p.setPen(pen(ink));
            bool in = which == StepIn;
            p.drawLine(QPointF(8, 1.5), QPointF(8, 9.5));
            if (in) {
                p.drawPolyline(QPolygonF({QPointF(4.5, 6.5), QPointF(8, 10), QPointF(11.5, 6.5)}));
            } else {
                p.drawPolyline(QPolygonF({QPointF(4.5, 5), QPointF(8, 1.5), QPointF(11.5, 5)}));
            }
            p.setPen(Qt::NoPen);
            p.setBrush(ink);
            p.drawEllipse(QPointF(8, 13.5), 1.6, 1.6);
        });
        break;
    case Design:
        out = drawn([&](QPainter &p) {
            p.setPen(pen(ink, 1.1));
            p.setBrush(Qt::NoBrush);
            p.drawRect(QRectF(3.5, 3.5, 9, 9));
            p.setPen(Qt::NoPen);
            p.setBrush(blue);
            for (QPointF c : {QPointF(3.5, 3.5), QPointF(12.5, 3.5), QPointF(3.5, 12.5), QPointF(12.5, 12.5)}) {
                p.drawRect(QRectF(c.x() - 1.6, c.y() - 1.6, 3.2, 3.2));
            }
        });
        break;
    case Script:
        out = drawn([&](QPainter &p) {
            p.setPen(pen(ink));
            p.drawPolyline(QPolygonF({QPointF(5, 4), QPointF(1.8, 8), QPointF(5, 12)}));
            p.drawPolyline(QPolygonF({QPointF(11, 4), QPointF(14.2, 8), QPointF(11, 12)}));
            p.setPen(pen(blue));
            p.drawLine(QPointF(9.3, 3), QPointF(6.7, 13));
        });
        break;
    case Device:
        out = drawn([&](QPainter &p) {
            p.setPen(pen(ink, 1.1));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(3.5, 1.5, 9, 13), 1.5, 1.5);
            p.setBrush(blue);
            p.setPen(Qt::NoPen);
            p.drawRect(QRectF(5, 3, 6, 6.5));
            p.setBrush(ink);
            p.drawRect(QRectF(5, 11, 1.6, 1.6));
            p.drawRect(QRectF(9.4, 11, 1.6, 1.6));
        });
        break;
    case Guide:
        out = drawn([&](QPainter &p) {
            p.setPen(pen(ink, 1.1));
            p.setBrush(Qt::NoBrush);
            QPainterPath b;
            b.moveTo(8, 4);
            b.cubicTo(6, 2.5, 3.5, 2.5, 1.5, 3.5);
            b.lineTo(1.5, 13);
            b.cubicTo(3.5, 12, 6, 12, 8, 13.5);
            b.cubicTo(10, 12, 12.5, 12, 14.5, 13);
            b.lineTo(14.5, 3.5);
            b.cubicTo(12.5, 2.5, 10, 2.5, 8, 4);
            b.lineTo(8, 13.5);
            p.drawPath(b);
        });
        break;
    case Folder:
        out = drawn([&](QPainter &p) {
            p.setPen(Qt::NoPen);
            p.setBrush(dark ? QColor("#7a8aa3") : QColor("#8796ad"));
            QPainterPath f;
            f.moveTo(1.5, 3.5);
            f.lineTo(6, 3.5);
            f.lineTo(7.5, 5);
            f.lineTo(14.5, 5);
            f.lineTo(14.5, 13);
            f.lineTo(1.5, 13);
            f.closeSubpath();
            p.drawPath(f);
        });
        break;
    case FileLua:
        out = drawn([&](QPainter &p) { page(p, ink, blue); });
        break;
    case FileForm:
        out = drawn([&](QPainter &p) {
            page(p, ink, QColor());
            p.setPen(Qt::NoPen);
            p.setBrush(blue);
            p.drawRect(QRectF(1, 8, 4, 3));
            p.drawRect(QRectF(6.5, 11, 4.5, 2));
        });
        break;
    case FileCode:
        out = drawn([&](QPainter &p) { page(p, ink, purple); });
        break;
    case FileJson:
        out = drawn([&](QPainter &p) { page(p, ink, yellow); });
        break;
    case FileImage:
        out = drawn([&](QPainter &p) {
            page(p, ink, QColor());
            p.setPen(Qt::NoPen);
            p.setBrush(green);
            p.drawPolygon(QPolygonF({QPointF(4.5, 13), QPointF(7.5, 8.5), QPointF(11.5, 13)}));
            p.drawEllipse(QPointF(9.5, 6.5), 1.2, 1.2);
        });
        break;
    case FileText:
        out = drawn([&](QPainter &p) {
            page(p, ink, QColor());
            p.setPen(pen(ink, 0.9));
            for (double y : {7.0, 9.5, 12.0}) {
                p.drawLine(QPointF(5.5, y), QPointF(10.5, y));
            }
        });
        break;
    case File:
        out = drawn([&](QPainter &p) { page(p, ink, QColor()); });
        break;
    case Settings:
        out = drawn([&](QPainter &p) {
            p.setPen(pen(ink, 2.2));
            for (int k = 0; k < 8; k++) {
                p.save();
                p.translate(8, 8);
                p.rotate(k * 45);
                p.drawLine(QPointF(0, 4.5), QPointF(0, 6.3));
                p.restore();
            }
            p.setPen(pen(ink, 1.4));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(QPointF(8, 8), 4, 4);
            p.drawEllipse(QPointF(8, 8), 1.5, 1.5);
        });
        break;
    case Check:
        out = drawn([&](QPainter &p) {
            p.setPen(pen(green, 2));
            p.drawPolyline(QPolygonF({QPointF(3, 8.5), QPointF(6.5, 12), QPointF(13, 4)}));
        });
        break;
    case Problem:
        out = drawn([&](QPainter &p) {
            p.setPen(Qt::NoPen);
            p.setBrush(red);
            p.drawEllipse(QPointF(8, 8), 6.5, 6.5);
            p.setPen(pen(dark ? QColor("#1c2128") : QColor(Qt::white), 1.8));
            p.drawLine(QPointF(5.5, 5.5), QPointF(10.5, 10.5));
            p.drawLine(QPointF(10.5, 5.5), QPointF(5.5, 10.5));
        });
        break;
    case Warning:
        out = drawn([&](QPainter &p) {
            p.setPen(pen(yellow, 1));
            p.setBrush(yellow);
            p.drawPolygon(QPolygonF({QPointF(8, 1.5), QPointF(15, 14), QPointF(1, 14)}));
            p.setPen(pen(dark ? QColor("#1c2128") : QColor(Qt::white), 1.6));
            p.drawLine(QPointF(8, 6), QPointF(8, 9.5));
            p.drawPoint(QPointF(8, 12));
        });
        break;
    case Info:
        out = drawn([&](QPainter &p) {
            p.setPen(Qt::NoPen);
            p.setBrush(blue);
            p.drawEllipse(QPointF(8, 8), 6.5, 6.5);
            p.setPen(pen(dark ? QColor("#1c2128") : QColor(Qt::white), 1.6));
            p.drawLine(QPointF(8, 7), QPointF(8, 11.5));
            p.drawPoint(QPointF(8, 4.5));
        });
        break;
    case Output:
        out = drawn([&](QPainter &p) {
            p.setPen(pen(ink, 1.1));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(1.5, 2.5, 13, 11), 1.5, 1.5);
            p.setPen(pen(ink, 1.3));
            p.drawPolyline(QPolygonF({QPointF(4, 6), QPointF(6.5, 8), QPointF(4, 10)}));
            p.drawLine(QPointF(8, 10.5), QPointF(11.5, 10.5));
        });
        break;
    case Debugger:
        out = drawn([&](QPainter &p) {
            p.setPen(pen(ink, 1.2));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(QRectF(4.5, 4.5, 7, 9));
            p.drawLine(QPointF(8, 4.5), QPointF(8, 13.5));
            for (double y : {6.5, 9.0, 11.5}) {
                p.drawLine(QPointF(1.5, y), QPointF(4.5, y));
                p.drawLine(QPointF(11.5, y), QPointF(14.5, y));
            }
            p.drawLine(QPointF(6, 2), QPointF(7, 4.5));
            p.drawLine(QPointF(10, 2), QPointF(9, 4.5));
        });
        break;
    case Scene:
        out = drawn([&](QPainter &p) {
            p.setPen(pen(ink, 1.1));
            p.drawLine(QPointF(3.5, 4), QPointF(3.5, 12.5));
            p.drawLine(QPointF(3.5, 8), QPointF(7, 8));
            p.drawLine(QPointF(3.5, 12.5), QPointF(7, 12.5));
            p.setPen(Qt::NoPen);
            p.setBrush(blue);
            p.drawRect(QRectF(1.5, 1.5, 4, 3));
            p.setBrush(ink);
            p.drawRect(QRectF(8, 6.5, 6.5, 3));
            p.drawRect(QRectF(8, 11, 6.5, 3));
        });
        break;
    case Inspector:
        out = drawn([&](QPainter &p) {
            p.setPen(pen(ink, 1.2));
            for (double y : {4.0, 8.0, 12.0}) {
                p.drawLine(QPointF(1.5, y), QPointF(5.5, y));
                p.drawLine(QPointF(8, y), QPointF(14.5, y));
            }
            p.setPen(Qt::NoPen);
            p.setBrush(blue);
            p.drawEllipse(QPointF(11, 8), 1.8, 1.8);
        });
        break;
    case Add:
        out = drawn([&](QPainter &p) {
            p.setPen(pen(green, 1.8));
            p.drawLine(QPointF(8, 3), QPointF(8, 13));
            p.drawLine(QPointF(3, 8), QPointF(13, 8));
        });
        break;
    case Package:
        out = drawn([&](QPainter &p) {
            p.setPen(pen(ink, 1.1));
            p.setBrush(Qt::NoBrush);
            p.drawPolygon(QPolygonF({QPointF(8, 1.5), QPointF(14, 4.5), QPointF(14, 11.5), QPointF(8, 14.5),
                                     QPointF(2, 11.5), QPointF(2, 4.5)}));
            p.drawPolyline(QPolygonF({QPointF(2, 4.5), QPointF(8, 7.5), QPointF(14, 4.5)}));
            p.drawLine(QPointF(8, 7.5), QPointF(8, 14.5));
        });
        break;
    case Git: // a branch leaving a line
        out = drawn([&](QPainter &p) {
            p.setPen(pen(ink, 1.3));
            p.drawLine(QPointF(4.5, 4), QPointF(4.5, 12));
            p.drawPolyline(QPolygonF({QPointF(4.5, 10), QPointF(11.5, 8), QPointF(11.5, 5)}));
            p.setPen(Qt::NoPen);
            p.setBrush(ink);
            p.drawEllipse(QPointF(4.5, 3.2), 1.9, 1.9);
            p.drawEllipse(QPointF(4.5, 12.8), 1.9, 1.9);
            p.setBrush(blue);
            p.drawEllipse(QPointF(11.5, 4.2), 1.9, 1.9);
        });
        break;
    case Publish:
        out = drawn([&](QPainter &p) {
            p.setPen(pen(ink, 1.3));
            p.drawLine(QPointF(8, 2), QPointF(8, 10));
            p.drawPolyline(QPolygonF({QPointF(4.5, 5.5), QPointF(8, 2), QPointF(11.5, 5.5)}));
            p.drawPolyline(QPolygonF({QPointF(2.5, 9.5), QPointF(2.5, 13.5), QPointF(13.5, 13.5), QPointF(13.5, 9.5)}));
        });
        break;
    case Card:
        out = drawn([&](QPainter &p) {
            p.setPen(pen(ink, 1.1));
            p.setBrush(Qt::NoBrush);
            p.drawPolygon(QPolygonF({QPointF(4.5, 1.5), QPointF(12.5, 1.5), QPointF(12.5, 14.5), QPointF(3.5, 14.5),
                                     QPointF(3.5, 2.5)}));
            for (double x : {6.0, 8.0, 10.0}) {
                p.drawLine(QPointF(x, 3), QPointF(x, 5.5));
            }
        });
        break;
    }
    s_icons[which] = out;
    return out;
}
