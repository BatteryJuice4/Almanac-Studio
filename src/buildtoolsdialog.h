// buildtoolsdialog.h — Help ▸ Build Tools...: each tool C and Rust apps use, found (its
// version) or not (how to install it here, with Copy), and Check Again (buildtools.h).
#pragma once

#include <QDialog>

class BuildToolsCheck;
class QGridLayout;
class QLabel;

class BuildToolsDialog : public QDialog
{
    Q_OBJECT
  public:
    explicit BuildToolsDialog(QWidget *parent = nullptr);
    BuildToolsCheck *check()
    {
        return check_;
    }

  private:
    void showRows();

    BuildToolsCheck *check_;
    QWidget *rows_;
    QGridLayout *grid_;
    QLabel *summary_;
};
