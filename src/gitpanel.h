// gitpanel.h — the Git dock: the project's changed files, commit, pull and push, and the
// project's history (gitrepo.h does the work), and the page a change is shown on.
//
// What leaves this computer does so only by Push, pressed by the user.
#pragma once

#include <QSet>
#include <QWidget>
#include <functional>

#include "gitrepo.h"

class DiffView;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;
class QTabWidget;
class QTreeWidget;

class GitPanel : public QWidget
{
    Q_OBJECT
  public:
    explicit GitPanel(GitRepo *repo, QWidget *parent = nullptr);

    // Saves what is open before Git looks at the files; false stops (a file can't be saved,
    // or the user doesn't want to).
    void setSaver(std::function<bool()> save)
    {
        save_ = std::move(save);
    }
    QTreeWidget *files() const
    {
        return files_;
    }
    QListWidget *history() const
    {
        return history_;
    }
    QPlainTextEdit *message() const
    {
        return message_;
    }
    QString said() const; // the last thing it told
    QStringList ticked() const;

    void commit();
    void pull();
    void push();
    void discard(const GitChange &c); // asks first

    static QColor colorOf(GitChange::Kind k);
    static QString letterOf(const GitChange &c); // "M", "A", "D", "!"

  signals:
    void showChange(const QString &rel);                         // a file's, since the last commit
    void showCommit(const QString &title, const QString &patch); // a commit's
    void openFile(const QString &rel);
    void filesChanged(); // on disk, by Git: what is open is out of date

  private:
    void fill();
    void fillHistory();
    void say(const QString &text, bool bad = false);
    void working(const QString &text);
    void askIdentity();
    void merge();

    GitRepo *repo_;
    std::function<bool()> save_;
    QSet<QString> unticked_;
    QString historyFor_; // the state the list shows
    QStackedWidget *stack_;
    QLabel *none_, *branch_, *said_, *merging_;
    QPushButton *start_, *pull_, *push_, *commit_, *cancel_, *abort_;
    QTabWidget *tabs_;
    class QTimer *fade_;
    QTreeWidget *files_;
    QListWidget *history_;
    QPlainTextEdit *message_;
};

// A document tab: one file's change, or a commit.
class GitDiffPage : public QWidget
{
    Q_OBJECT
  public:
    explicit GitDiffPage(QWidget *parent = nullptr);
    void setFile(const QString &rel, bool isNew, const QString &before, const QString &after);
    void setNote(const QString &rel, const QString &note); // nothing to compare
    void setCommit(const QString &title, const QString &patch);
    QString rel() const // the file shown, or ""
    {
        return rel_;
    }
    DiffView *view() const
    {
        return view_;
    }

  private:
    QString rel_;
    QLabel *title_;
    DiffView *view_;
};
