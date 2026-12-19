// projectmap.h — the Map dock: the app at a glance, read from its files without running it.
// Screens (each form's controls and the handler each one calls), Code (each file's functions,
// the device's callbacks marked), Device Calls (every pda.* call, how often and where first,
// with the manifest permission it needs, flagged when the manifest lacks it) and Files on the
// Card (the names the app reads and writes, where they are written in the code). Double-click a
// row to open the file at that line. Lua is read by its tokens; C and Rust by their lines.
#pragma once

#include <QList>
#include <QString>
#include <QWidget>

struct Project;
class QTreeWidget;
class QTreeWidgetItem;

struct MapNode {
    QString text;
    QString rel;  // the file it is in ("" for a heading)
    int line = 0; // from 1; 0: the file's top
    QString tip;
    bool warn = false; // drawn as a problem (a permission the manifest lacks, a missing handler)
    QList<MapNode> children;
};

namespace ProjectMap
{
// The four groups, for the project as its files are now.
QList<MapNode> build(const Project &p);
// The manifest key a device call needs ("net", "records", "mic", "bluetooth"), or "".
// `call` as written: pda.fetch, pda_http_request, pda::ble::scan.
QString permissionFor(const QString &call);
} // namespace ProjectMap

class ProjectMapPanel : public QWidget
{
    Q_OBJECT
  public:
    explicit ProjectMapPanel(QWidget *parent = nullptr);
    void setProject(const Project &p); // and read it
    void refresh();                    // read the files again (after a save)
    QTreeWidget *tree() const { return tree_; }

  signals:
    void openAt(const QString &rel, int line);

  private:
    void fill(QTreeWidgetItem *parent, const MapNode &n);

    QString dir_; // the project's folder (a Project is rebuilt from it)
    QTreeWidget *tree_;
};
