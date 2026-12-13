// projectmanager.h — the start screen (user, 2026-12-11, like Godot's Project Manager):
// the user's recent projects and the SDK's examples, with New, Open and Import. Shown at
// start (unless Preferences says to open the last project) and from File ▸ Project
// Manager.
#pragma once

#include <QList>
#include <QStringList>
#include <QWidget>

#include <QHash>

#include "examples.h"

class QButtonGroup;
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
    void refresh();             // reads the list and the projects again
    void showExamples(bool on); // the Examples tab, or Your Projects
    // The language filter: -1 all, else a Project::Lang (saved as "manager/lang").
    void setLanguage(int lang);
    int language() const;

  signals:
    void showGuide(const QString &page);
    void openProject(const QString &dir);
    void newProject();
    void firstApp(); // the lesson (lesson.h)
    void browse();
    void openExample(const QString &dir); // an example's folder (examples.h)
    void versionsAnswered();              // whether Studio may look for new versions

  private:
    QWidget *askAboutVersions();
    void fill();
    void updateButtons();
    void updatePreview(); // the chosen example's pictures
    void showPicture(int i);
    QString chosen() const;

    QTabBar *tabs_;
    QButtonGroup *langs_;
    QList<Example> examples_;
    bool examplesRead_ = false;
    QLineEdit *find_;
    QListWidget *list_;
    QPushButton *open_, *remove_, *show_;
    QLabel *empty_;
    static constexpr int kPreviewW = 260, kPreviewH = 400;
    QWidget *preview_;
    QLabel *picture_, *pictureInfo_;
    class QToolButton *prev_, *next_;
    class QCheckBox *previewColor_;
    QStringList pics_;
    int pic_ = 0;
    QHash<QString, QStringList> picCache_; // example folder + colour -> pictures
};
