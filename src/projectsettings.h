// projectsettings.h — Project Settings (user, 2026-12-11, like Godot's): one page in the
// Script workspace with the app's details (manifest.json, the App Details form), its
// launcher icon (icon.pbm) and its languages' string files, in place of separate
// dialogs. Saved with Save (or Save All); its tab shows * while changed.
#pragma once

#include <QWidget>

#include "project.h"

class IconEditor;
class ManifestDialog;
class QListWidget;
class QStackedWidget;
class QTimer;

class ProjectSettings : public QWidget
{
    Q_OBJECT
  public:
    enum Section { App, Icon, Languages };
    explicit ProjectSettings(const Project &project, QWidget *parent = nullptr);
    void showSection(Section s);
    QString path() const; // manifest.json: the page stands for it
    bool isModified() const
    {
        return modified_;
    }
    bool save(QString *error);
    void revert();       // reads the files again
    void refreshLanguages(); // the string files on disk

  signals:
    void modificationChanged(bool modified);
    void saved();                          // the project should be read again
    void openFile(const QString &rel);     // a string file, in an editor
    void addStringFiles();

  private:
    void build(); // the embedded App Details and icon editor, from the files
    void check(); // modified?

    Project project_;
    QListWidget *sections_;
    QStackedWidget *pages_;
    QWidget *appHost_, *iconHost_;
    ManifestDialog *details_ = nullptr;
    IconEditor *icon_ = nullptr;
    QListWidget *langFiles_;
    QByteArray manifestBase_, iconBase_;
    bool modified_ = false;
    QTimer *poll_;
};
