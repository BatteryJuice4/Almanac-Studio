// screensdialog.h — Device ▸ On Every Screen...: a form, or the app's first screen, side by
// side on every screen an Almanac may have, with what won't look right (screencheck.h).
// The window stays open beside the designer, and draws a form again as it is changed.
#pragma once

#include <QDialog>
#include <QList>
#include <QPointer>

#include "project.h"

class FormDesigner;
class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QTimer;
class ScreenDrawer;

class ScreensDialog : public QDialog
{
    Q_OBJECT
  public:
    explicit ScreensDialog(QWidget *parent = nullptr);
    void setProject(const Project &p);
    // The form in this designer, with its unsaved changes; nullptr: the app's first screen.
    void setForm(FormDesigner *d);
    void draw();
    ScreenDrawer *drawer() const
    {
        return drawer_;
    }

  private:
    void showPicture(int kind);

    Project project_;
    QPointer<FormDesigner> form_;
    ScreenDrawer *drawer_;
    QLabel *what_, *note_;
    QPushButton *app_, *again_;
    QList<QLabel *> pictures_, errors_;
    QListWidget *issues_;
    QTimer *timer_;
};
