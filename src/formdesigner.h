// formdesigner.h — the form designer: a palette of controls, the form as the device draws
// it (a preview app on the embedded device) with handles to place and size controls, and
// each control's fields, and the handler each control's event calls (Events). Keeps the
// form in forms/<name>.form and writes its code for the project's language (formcode.h);
// a Lua form from before the design file opens from its forms/<name>.lua.
#pragma once

#include <QMap>
#include <QPointer>
#include <QWidget>

#include "form.h"
#include "project.h"

class QComboBox;
class QFormLayout;
class QLabel;
class QListWidget;
class QSpinBox;
class QTreeWidget;
class QSplitter;
class SimDevice;
class FormDesigner;

class FormCanvas : public QWidget
{
    Q_OBJECT
  public:
    FormCanvas(FormDesigner *designer, SimDevice *device);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override; // the zoomed form, when zoomed
    void refreshSize();                     // after the zoom or the form's area changed
    void setLive(bool live); // the device is showing this form's preview
    // 0: fit the view (whole steps, 1x to 3x); else that many screen pixels a pixel, the
    // view scrolling (Ctrl+wheel, Ctrl+= / Ctrl+- / Ctrl+0, the zoom box under it)
    void setUserZoom(int z);
    int userZoom() const
    {
        return userZoom_;
    }
    int zoom() const; // what it draws at
    bool isLive() const
    {
        return live_;
    }

  protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override; // a control: its handler
    void keyPressEvent(QKeyEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;
    void wheelEvent(QWheelEvent *) override; // over a pane: scrolls it

  signals:
    void zoomChanged(int userZoom);

  private:
    QPoint origin() const;
    QPoint toApp(QPoint widget) const;
    QRect toWidget(const QRect &app) const;
    int handleAt(QPoint widget) const; // 0-7 around the selection, or -1

    FormDesigner *d_;
    SimDevice *device_;
    bool live_ = false;
    int userZoom_ = 0;
    enum { None, Move, Resize, Band } drag_ = None;
    int handle_ = -1;
    QPoint pressApp_;
    QRect pressRect_;
    QMap<int, QRect> pressRects_; // every selected control, when moving several
    QRect band_;                  // the rubber band, in app pixels
};

class FormDesigner : public QWidget
{
    Q_OBJECT
  public:
    FormDesigner(const QString &path, SimDevice *device, QWidget *parent = nullptr);
    ~FormDesigner() override;

    // Docked (Studio's window, 2026-12-11): the palette, the fields (Inspector) and the
    // Scene tree leave this widget for the window's docks, which show the current
    // designer's; the designer still owns them (deleted with it). Undocked (the default,
    // and the tests), the palette and fields sit beside the canvas.
    void setDocked(bool docked);
    // Plugins' groups of controls (form files), at the palette's end.
    struct Group {
        QString name, plugin, path;
    };
    void setGroups(const QVector<Group> &groups);
    QWidget *paletteWidget() const
    {
        return left_;
    }
    QWidget *inspectorWidget() const
    {
        return right_;
    }
    QWidget *sceneWidget() const
    {
        return sceneBox_;
    }

    QString path() const
    {
        return path_;
    }
    QString formName() const;  // forms/<name>.form
    // The project whose language the code is written in. Without one (tests), save()
    // writes the design file and the Lua module beside it.
    void setProject(const Project &p)
    {
        project_ = p;
    }
    bool load(QString *error); // false if the file isn't a designer form
    bool save(QString *error);
    QStringList lastNotes() const // what the last save changed besides the form's files
    {
        return notes_;
    }
    bool isModified() const
    {
        return modified_;
    }
    const Form &form() const
    {
        return form_;
    }
    QSize area() const
    {
        return area_;
    }
    void setArea(QSize area); // the app area the preview reported
    FormCanvas *canvas() const
    {
        return canvas_;
    }

    // The selection: `selected()` is the main control (its fields show, others line up
    // with it); `selection()` is all of them, the main one last.
    int selected() const
    {
        return sel_;
    }
    QList<int> selection() const
    {
        return multi_;
    }
    // Whether there is an AI to ask about the form (the AI panel): askAi().
    void setAiThere(const std::function<bool()> &there)
    {
        aiThere_ = there;
    }
    bool isAiThere() const
    {
        return aiThere_ && aiThere_();
    }
    void select(int index);
    void toggleSelect(int index);                // Shift/Ctrl+click
    void selectArea(const QRect &app, bool add); // the rubber band
    void selectAll();
    void align(Align how);
    QString placing() const
    {
        return placing_;
    }
    void place(QPoint app); // puts the palette's chosen control at `app`
    // One undo step; `merge` joins it to the last one when it edits the same field.
    void edit(const std::function<void(Form &)> &change, const QString &merge = QString());
    void undo();
    void redo();
    void removeSelected();
    void duplicateSelected();
    void nudge(int dx, int dy);
    // Revision 28: the keyboard's Tab order. The canvas numbers the controls it reaches
    // while showTabOrder() is on; moveInTabOrder(-1 or 1) moves the selected control
    // before the one ahead of it or after the one behind (one undo step).
    bool showTabOrder() const
    {
        return showTabOrder_;
    }
    void setShowTabOrder(bool on);
    bool canMoveInTabOrder(int dir) const;
    void moveInTabOrder(int dir);

    // Tabs: the designer shows one tab of each tab row at a time (the row's chosen tab
    // until another is clicked); controls on the other tabs are hidden, as on the device.
    int shownTab(const FormControl &tabs) const;
    void showTab(const QString &tabsName, int tab);
    // Revision 27: the side a split shows here (1 the list, 2 the details), and whether
    // its sides are side by side in this app area.
    int shownSide(const FormControl &split) const;
    void showSide(const QString &splitName, int side);
    bool splitBoth(const FormControl &split) const;
    const FormControl *splitOf(const FormControl &c) const; // its split, or null
    bool isShown(const FormControl &c) const;
    // The form as the preview should draw it: each tab row on the tab shown here.
    Form previewForm() const;

    // Panes: the designer shows each scrolled as far as the mouse wheel put it, and the
    // controls in one where they are then (their r is in its content).
    QRect rectOf(int index) const;   // where a control shows on the canvas (app pixels)
    QRect limitOf(int index) const;  // where its r may go
    QString paneAt(QPoint app) const; // the pane whose view is at `app`, or empty
    int paneScroll(const QString &pane) const;
    void scrollPane(const QString &pane, int dy);
    // The delta (dx, dy) cut so that every rectangle stays inside its limit.
    void clampMove(const QMap<int, QRect> &rects, int *dx, int *dy) const;

    // Whether the app's code makes this form: if not, a button offers it (Lua).
    void setConnected(bool yes);

  signals:
    void modificationChanged(bool modified);
    void saved();
    void selectionChanged();
    void formChanged(); // for the preview
    // Go to (or add) the handler of control `index`'s event in the app's code: a
    // double-click on it, or Events' Go to Code.
    void handlerRequested(int index);
    void askAi(); // about this form
    void connectRequested(); // put it into main.lua

  private:
    std::function<bool()> aiThere_;
    class QPushButton *connect_;
    void buildProps(); // rebuilds the fields panel for the selection
    void buildAlignPanel(QFormLayout *form);
    void fixSelection();    // after undo/redo: drop indexes that are gone
    void refreshGeometry(); // updates x/y/w/h fields after a drag
    void setModified(bool m);
    void placeGroup(const QString &path, QPoint at);
    void updateProblems();
    void fillScene(); // the Scene tree, from the form and the selection

    QString path_;
    Project project_;
    QStringList notes_;
    SimDevice *device_;
    Form form_;
    QVector<Form> undo_, redo_;
    QString lastMerge_;
    bool modified_ = false;
    bool showTabOrder_ = false;
    int sel_ = -1;
    QList<int> multi_;
    QString placing_;
    QSize area_{Form::kDesign, Form::kDesign};
    QMap<QString, int> shown_;
    QMap<QString, int> scroll_; // each pane's scroll in the designer

    QListWidget *palette_;
    QPointer<QWidget> left_, right_, sceneBox_;
    QTreeWidget *scene_;
    QSplitter *split_;
    bool docked_ = false, filling_ = false;
    FormCanvas *canvas_;
    class QComboBox *zoomBox_ = nullptr;
    QWidget *props_;
    QFormLayout *propsLayout_ = nullptr;
    QPointer<QSpinBox> gx_, gy_, gw_, gh_;
    QLabel *problems_, *hint_;
};
