// pluginbrowse.h — Manage Plugins' Browse tab: what the stores offer (pluginstore.h), a
// plugin's page, installing and updating, and the window with the stores themselves.
#pragma once

#include <QHash>
#include <QPixmap>
#include <QWidget>

#include "pluginstore.h"

class Plugins;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTextBrowser;

class PluginBrowse : public QWidget
{
    Q_OBJECT
  public:
    PluginBrowse(Plugins *plugins, PluginStore *store, QWidget *parent = nullptr);

    void select(const QString &id, const QString &shop);
    void update(const QString &id); // installs the newer version there is
    void updateAll();
    // Asks for an address, then whether its key is the right one.
    void addShop(const QString &address);
    void editShops();

  private:
    const PluginOffer *current() const;
    void fill();
    void showOffer();
    void showVersions();
    void showPage();
    void install(const PluginOffer &o, const PluginVersion &v);
    void next();
    void say(const QString &text);
    static QString key(const PluginOffer &o)
    {
        return o.shop + '\n' + o.id;
    }

    Plugins *plugins_;
    PluginStore *store_;
    QLineEdit *find_;
    QListWidget *list_;
    QLabel *icon_, *title_, *about_, *status_;
    QComboBox *versions_;
    QPushButton *install_, *updateAll_, *refresh_;
    QTextBrowser *text_;
    QHash<QString, PluginPage> pages_;
    QHash<QString, QPixmap> icons_;
    QStringList toUpdate_, failed_;
    int updated_ = 0;
    bool busy_ = false, all_ = false;
    QString adding_; // the store being added
};
