// renamedialog.h — Edit ▸ Rename...: the new name, and every place it will change, before
// anything is touched. Places that may be another name spelled the same (a Lua field of
// some other table) are listed unticked.
#pragma once

#include <QDialog>
#include <functional>

#include "luacode.h"

class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;

class RenameDialog : public QDialog
{
    Q_OBJECT
  public:
    // choose: the places can be ticked (Lua); check: why `name` won't do, or empty
    RenameDialog(const QString &name, const QString &what, const QList<CodePlace> &places,
                 bool choose,
                 std::function<QString(const QString &name, const QList<CodePlace> &)> check,
                 QWidget *parent = nullptr);
    QString name() const;
    QList<CodePlace> places() const; // the ticked ones
    QLineEdit *edit() const
    {
        return edit_;
    }
    QTreeWidget *list() const
    {
        return list_;
    }
    void setNote(const QString &text); // under the list

  private:
    void update();
    QString was_;
    QList<CodePlace> all_;
    std::function<QString(const QString &, const QList<CodePlace> &)> check_;
    QLineEdit *edit_;
    QTreeWidget *list_;
    QLabel *count_, *why_, *note_;
    QPushButton *ok_;
};
