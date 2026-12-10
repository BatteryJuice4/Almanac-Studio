// manifestdialog.h — "App Details": edits manifest.json with the device's checks.
#pragma once

#include <QDialog>

#include "manifest.h"

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QSpinBox;

class ManifestDialog : public QDialog
{
    Q_OBJECT
  public:
    ManifestDialog(const QString &path, const QString &id, QWidget *parent = nullptr);
    bool loadedOk() const
    {
        return loaded_;
    }
    void accept() override;
    Manifest current() const;

  private:
    void updateProblems();

    QString path_;
    bool loaded_ = true;
    Manifest base_;
    QLineEdit *name_, *version_, *author_, *custom_;
    QSpinBox *api_;
    QListWidget *cats_;
    QCheckBox *anyScreen_;
    QCheckBox *net_;
    QCheckBox *records_;
    QCheckBox *tracks_;
    QLabel *problems_;
};
