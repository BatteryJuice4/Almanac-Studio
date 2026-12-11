// projectmanager.h — the start screen (user, 2026-12-11, like Godot's Project Manager):
// the user's recent projects and the SDK's examples, with New, Open and Import. Shown at
// start (unless Preferences says to open the last project) and from File ▸ Project
// Manager.
#pragma once

#include <QStringList>
#include <QWidget>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTabBar;

class ProjectManager : public QWidget
{
    Q_OBJECT
  public:
    explicit ProjectManager(QWidget *parent = nullptr);
    // The recent projects (QSettings "recentProjects", newest first, at most 30).
    static QStringList recent();
    static void addRecent(const QString &dir);
    static void removeRecent(const QString &dir);
    void refresh(); // reads the list and the projects again
    void showExamples(bool on); // the Examples tab, or Your Projects

  signals:
    void openProject(const QString &dir);
    void newProject();
    void browse();
    void openExample(const QString &name); // a folder name in os/sdk/examples

  private:
    void fill();
    void updateButtons();
    QString chosen() const;

    QTabBar *tabs_;
    QLineEdit *find_;
    QListWidget *list_;
    QPushButton *open_, *remove_, *show_;
    QLabel *empty_;
};
