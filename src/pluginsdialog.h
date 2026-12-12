// pluginsdialog.h — Plugins ▸ Manage Plugins...: the installed plugins, what each may do,
// turning them on (after saying what they ask for) and off, installing and removing; and
// its Browse tab, what the stores offer (pluginbrowse.h).
#pragma once

#include <QDialog>

class PluginBrowse;
class Plugins;
class PluginStore;
struct PluginInfo;
class QLabel;
class QListWidget;
class QPushButton;
class QTabWidget;

class PluginsDialog : public QDialog
{
    Q_OBJECT
  public:
    explicit PluginsDialog(Plugins *plugins, QWidget *parent = nullptr);
    void select(const QString &id);

    // Asks whether a plugin may do what it wants to, and turns it on if so.
    static bool askAndTurnOn(Plugins *plugins, const QString &id, QWidget *parent);
    // The same for the one being made (Plugins::tryOut). True: it runs.
    static bool askAndTry(Plugins *plugins, const QString &dir, QWidget *parent);
    // Installs a folder and offers to turn it on; says what went wrong. `from`: the store it
    // came from (its update then needs no question).
    static bool installFolder(Plugins *plugins, const QString &dir, QWidget *parent,
                              const QString &from = QString());
    // What the question says (rich text).
    static QString question(const PluginInfo &p, const QStringList &wants);

  private:
    void fill();
    void showPlugin(int row);
    const PluginInfo *current() const;

    Plugins *plugins_;
    PluginStore *store_;
    PluginBrowse *browse_;
    QTabWidget *tabs_;
    QListWidget *list_;
    QLabel *title_, *text_;
    QPushButton *onOff_, *reload_, *update_, *remove_;
};
