// manifestdialog.h — "App Details": edits manifest.json with the device's checks.
#pragma once

#include <QDialog>

#include "manifest.h"

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QSpinBox;
class QTableWidget;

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
    void updateNames(); // a row per language after the default, keeping typed names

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
    QCheckBox *mic_;
    QCheckBox *bluetooth_;
    QCheckBox *background_;
    QLineEdit *find_;
    QLineEdit *opens_;
    QLineEdit *sync_;
    QCheckBox *receives_;
    QTableWidget *uses_; // a row per part, with a choice
    QLineEdit *langs_;
    QTableWidget *names_;
    QLabel *problems_;
};
