// cardpanel.h — the Card dock: the simulated device's microSD card (its PDA/ folder) as files,
// updated as the app writes them. App's Folder goes to the running project's own data
// (PDA/appdata/<id>/); files can be added (Add Files..., or dropped on a folder), made, deleted,
// and opened: text in a small editor, pictures shown, anything else in the computer's own app.
// What an app sees on the card is what this shows, so a file it should have written can be
// looked at, and one it reads can be put there.
#pragma once

#include <QDialog>
#include <QWidget>

class QFileSystemModel;
class QLabel;
class QPlainTextEdit;
class QTreeView;

class CardPanel : public QWidget
{
    Q_OBJECT
  public:
    explicit CardPanel(const QString &cardRoot, QWidget *parent = nullptr);
    void setApp(const QString &id); // the open project's id: App's Folder goes there
    void resetRoot();                // the card was erased: PDA/ made again and shown
    QString pdaDir() const;          // <card>/PDA
    QString appFolder() const;       // <card>/PDA/appdata/<id> ("" without a project)
    QTreeView *view() const { return view_; }
    QFileSystemModel *model() const { return model_; }

    // What the buttons do, without asking (for tests and drops).
    bool addFiles(const QStringList &files, const QString &folder, QString *error = nullptr);
    bool removePath(const QString &path);
    void showPath(const QString &path); // expanded to it and chosen
    void openPath(const QString &path);  // as a double-click does

  signals:
    void note(const QString &text); // for the Output tab

  private:
    QString chosenFolder() const; // the folder chosen, or the chosen file's, or PDA/
    QString chosenPath() const;
    void goToApp();
    void askAdd();
    void askNewFolder();
    void askRemove();
    void reveal();

    QString root_, app_;
    QFileSystemModel *model_;
    QTreeView *view_;
    QLabel *where_;
};

// A file of the card: text to read and change, or a picture.
class CardFileDialog : public QDialog
{
    Q_OBJECT
  public:
    explicit CardFileDialog(const QString &path, QWidget *parent = nullptr);
    QPlainTextEdit *editor() const { return text_; }
    bool save(QString *error);
    // Whether it is shown here (text under 1 MB, or a picture) rather than outside.
    static bool shownHere(const QString &path);

  private:
    QString path_;
    QPlainTextEdit *text_ = nullptr;
};
