// publishdialog.h — Project > Publish to Store...: the store's address, an API token, and
// the notes the store shows (<id>.md beside the project, storeclient.h) and what's new in
// this version (<id>.<version>.changes.md beside it).
#pragma once

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class StoreClient;
struct Project;

class PublishDialog : public QDialog
{
    Q_OBJECT
  public:
    PublishDialog(const Project &p, const QString &version, QWidget *parent = nullptr);

    QString store() const; // normalized, ends in '/'
    QString token() const;
    QString notes() const;
    QString changes() const;
    // Saves the notes file and remembers the address (and the token if asked).
    bool saveChoices(QString *error);
    void accept() override;

  private:
    void check();
    void tokenChanged();

    QString notesPath_, changesPath_;
    QComboBox *store_;
    QLineEdit *token_;
    QCheckBox *remember_;
    QLabel *who_;
    QPushButton *checkBtn_;
    QPlainTextEdit *notes_, *changes_;
    StoreClient *client_;
};
