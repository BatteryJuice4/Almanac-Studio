// form.h — a form for the designer: controls with their places and fields, saved as a
// generated Lua module (forms/<name>.lua) that makes them with the ordinary pda.* calls
// (os/docs/decisions.md 2026-11-26, "Studio's form designer saves generated Lua").
//
// Forms are designed at 240 x 240; a control may follow the right or bottom edge of a
// bigger app area, or stretch with it (only apps with "screen": "any" get one).
#pragma once

#include <QByteArray>
#include <QMap>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

// LongText: several lines (a text view's Markdown), written as one Lua string.
enum class PropType { Text, Int, Bool, Items, Choice, Handler, IntList, Bitmap, LongText };

struct PropDef {
    QString key; // the Lua field
    PropType type;
    QVariant def; // the device's default (fields equal to it are not written)
    QString label;
    QStringList choices;  // Choice
    int min = 0, max = 0; // Int (when max > min)
};

struct KindDef {
    QString kind;   // the pda.* function
    QString label;  // shown in the palette
    int revision;   // PDA_API_REVISION that added it
    bool textSized; // default size from its text (like the device)
    QSize size;     // default size otherwise
    QVector<PropDef> props;
};

const QVector<KindDef> &formKinds();
const KindDef *findKind(const QString &kind);

struct FormControl {
    enum HAnchor { Left, Right, FillW };
    enum VAnchor { Top, Bottom, FillH };

    QString kind, name; // name: the id's constant in the module (F.NAME)
    int id = 0;
    QRect r; // at 240 x 240
    HAnchor h = Left;
    VAnchor v = Top;
    QString tabs; // the name of the tab row it sits on, or empty
    int tab = 1;
    QString pane; // the name of the scroll pane it is in, or empty: then r is in the
                  // pane's content (0, 0 = its top left; y may pass its bottom)
    QString split; // revision 27: the split it is on, or empty: then r is from the
    int side = 1;  // corner of that side (1 the list, 2 the details)
    QVariantMap props;

    QVariant prop(const QString &key) const; // the value or the kind's default
    // Its place in an app area of the given size (anchors applied).
    QRect rectFor(QSize area) const;
};

// Lining up several controls (the designer's Align actions).
enum class Align {
    Left,
    HCenter,
    Right, // with the reference control's edge or centre
    Top,
    VCenter,
    Bottom,
    SameWidth,
    SameHeight, // as the reference control
    SpreadH,
    SpreadV // equal gaps between the outermost two (3 or more controls)
};

struct Form {
    static constexpr int kDesign = 240;      // forms are designed at 240 x 240
    static constexpr int kMaxControls = 256; // the device's limit per app (32 before rev 12)

    static constexpr int kPaneBar = 9;      // a pane's scroll bar, on its right
    static constexpr int kPaneMaxY = 30000; // the device's limit for y in a pane

    QString title;
    QVector<FormControl> controls;
    // The preview only: how far each pane is scrolled (pda.set after making them).
    QMap<QString, int> previewScroll;
    // The preview only: the splits showing their details side (pda.set(F.X, 2)).
    QStringList previewDetails;

    // Where a pane's content shows, in an app area of `area`.
    static QRect paneView(const FormControl &pane, QSize area);
    int paneContent(const QString &pane) const; // its content's height, as the device
    // A split's side (1, 2) in an app area of `area`, as the device lays it out.
    static QRect sideRect(const FormControl &split, int side, QSize area);

    // A new control of `kind` at `at`: free name and id, the device's default size.
    FormControl make(const QString &kind, QPoint at) const;
    QString freeName(const QString &base) const;
    int freeId() const;
    int indexOf(const QString &name) const;
    // Keeps the default size of text-sized controls in step with their text and font.
    static QSize defaultSize(const FormControl &c);
    QStringList problems() const;
    // The order the controls are written in (splits, tab rows, panes, then the rest as
    // listed): the order the device makes them, so the keyboard's Tab order (revision 28).
    QVector<int> writeOrder() const;
    // Revision 28: can the keyboard focus reach this control on the device?
    static bool keyFocusable(const FormControl &c);
    // The controls the keyboard reaches, in Tab order.
    QVector<int> tabOrder() const;

    QByteArray toLua(const QString &formName) const;
    static bool isGenerated(const QByteArray &source);
    // Reads a file toLua() wrote, by running it with the device's Lua.
    static bool fromLua(const QByteArray &source, Form *out, QString *error);
    static bool validName(const QString &name);     // F.NAME: A-Z, 0-9, _
    static bool validFormName(const QString &name); // forms/<name>.lua: a-z, 0-9, _
    // Lines up the controls at `which` (indexes) with the one at `ref` (one of them).
    // Rectangles stay inside the 240 x 240 design area.
    void align(const QList<int> &which, int ref, Align how);
};
