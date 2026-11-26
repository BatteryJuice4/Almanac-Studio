// formdesigner.h — the form designer: a palette of controls, the form as the device draws
// it (a preview app on the embedded device) with handles to place and size controls, and
// each control's fields. Saves forms/<name>.lua (form.h).
#pragma once

#include <QMap>
#include <QPointer>
#include <QWidget>

#include "form.h"

class QComboBox;
class QFormLayout;
class QLabel;
class QListWidget;
class QSpinBox;
class SimDevice;
class FormDesigner;

class FormCanvas : public QWidget
{
    Q_OBJECT
  public:
    FormCanvas(FormDesigner *designer, SimDevice *device);
    QSize sizeHint() const override;
    void setLive(bool live); // the device is showing this form's preview
    bool isLive() const
    {
        return live_;
    }

  protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;

  private:
    int zoom() const;
    QPoint origin() const;
    QPoint toApp(QPoint widget) const;
    QRect toWidget(const QRect &app) const;
    int handleAt(QPoint widget) const; // 0-7 around the selection, or -1

    FormDesigner *d_;
    SimDevice *device_;
    bool live_ = false;
    enum { None, Move, Resize } drag_ = None;
    int handle_ = -1;
    QPoint pressApp_;
    QRect pressRect_;
};

class FormDesigner : public QWidget
{
    Q_OBJECT
  public:
    FormDesigner(const QString &path, SimDevice *device, QWidget *parent = nullptr);

    QString path() const
    {
        return path_;
    }
    QString formName() const;  // forms/<name>.lua
    bool load(QString *error); // false if the file isn't a designer form
    bool save(QString *error);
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

    int selected() const
    {
        return sel_;
    }
    void select(int index);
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

    // Tabs: the designer shows one tab of each tab row at a time (the row's chosen tab
    // until another is clicked); controls on the other tabs are hidden, as on the device.
    int shownTab(const FormControl &tabs) const;
    void showTab(const QString &tabsName, int tab);
    bool isShown(const FormControl &c) const;
    // The form as the preview should draw it: each tab row on the tab shown here.
    Form previewForm() const;

  signals:
    void modificationChanged(bool modified);
    void formChanged(); // for the preview

  private:
    void buildProps();      // rebuilds the fields panel for the selection
    void refreshGeometry(); // updates x/y/w/h fields after a drag
    void setModified(bool m);
    void updateProblems();

    QString path_;
    SimDevice *device_;
    Form form_;
    QVector<Form> undo_, redo_;
    QString lastMerge_;
    bool modified_ = false;
    int sel_ = -1;
    QString placing_;
    QSize area_{Form::kDesign, Form::kDesign};
    QMap<QString, int> shown_;

    QListWidget *palette_;
    FormCanvas *canvas_;
    QWidget *props_;
    QFormLayout *propsLayout_ = nullptr;
    QPointer<QSpinBox> gx_, gy_, gw_, gh_;
    QLabel *problems_, *hint_;
};
