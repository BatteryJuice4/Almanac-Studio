// gamedoc.h — what the window needs from the game editors' tabs (the map editor, mapeditor.h,
// and the sprite editor, sheeteditor.h): a file, whether it changed, saving and reading it again.
// They show in the Design workspace beside forms.
#pragma once

#include <QWidget>

class GameDoc : public QWidget
{
    Q_OBJECT
  public:
    using QWidget::QWidget;
    virtual QString path() const = 0;
    virtual bool isModified() const = 0;
    virtual bool save(QString *err) = 0;
    virtual bool load(QString *err) = 0;

  signals:
    void modifiedChanged(bool modified);
    void saved();
};
