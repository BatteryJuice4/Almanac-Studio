// mainwindow.h — Studio's window: the project's files, editors, the running device and
// its console.
#pragma once

#include <QMainWindow>

#include "project.h"

class CodeEditor;
class ConsoleView;
class QComboBox;
class QCheckBox;
class QFileSystemModel;
class QLabel;
class QLineEdit;
class QTabWidget;
class QTreeView;
class SimDevice;
class SimView;

class MainWindow : public QMainWindow
{
    Q_OBJECT
  public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    bool openProject(const QString &dir);
    CodeEditor *openFile(const QString &rel); // package-relative
    bool run();                               // save, check, install, start
    void setPanel(const QString &name);
    void editIcon();
    void editDetails();
    bool checkPackageNow(bool quietIfClean); // false if an error would stop the device
    void installToCard();
    SimDevice *device() const
    {
        return device_;
    }

  protected:
    void closeEvent(QCloseEvent *e) override;

  private:
    void buildMenus();
    void newProject();
    void chooseProject();
    void openExample();
    bool saveAll();
    bool checkSyntax(); // false (and the first error shown) if a .lua file fails
    void stopDevice();
    void onLog(int level, const QString &tag, const QString &msg);
    void showError(const QString &file, int line, const QString &message);
    void clearErrors();
    bool confirmUnsaved();
    void updateTitle();
    void runCommand(const QString &line);
    QString projectsFolder() const;
    void reloadFile(const QString &rel); // an open editor, after a dialog changed the file

    Project project_;
    SimDevice *device_;
    SimView *view_;
    QTabWidget *tabs_;
    QTreeView *tree_;
    QFileSystemModel *files_;
    ConsoleView *console_;
    QLineEdit *command_;
    QComboBox *panel_;
    QCheckBox *color_;
    QLabel *state_;
    QAction *runAct_, *stopAct_;
};
