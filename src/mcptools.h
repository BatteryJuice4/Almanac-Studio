// mcptools.h — Studio's tools for AI programs (docs/ai.md): the open project, Problems,
// the SDK guide, the simulated device. They act on the window as the user would, and
// only on the open project. No AI program is favoured: these are plain MCP tools.
#pragma once

#include <QObject>
#include <QStringList>

class MainWindow;
class McpServer;
class Guide;

class StudioTools : public QObject
{
    Q_OBJECT
  public:
    StudioTools(MainWindow *w, McpServer *server);
    ~StudioTools() override;

    // What every AI program is told when it connects (MCP's "instructions").
    static QString instructions();

  private:
    void addProjectTools();
    void addGuideTools();
    void addDeviceTools();
    void onOutput(int level, const QString &tag, const QString &message);
    QString recentOutput(int lines) const;

    MainWindow *w_;
    McpServer *server_;
    Guide *guide_ = nullptr; // made the first time a guide tool runs
    QStringList output_;     // the app's and builds' recent lines, since the last run
    int outputSeen_ = 0;     // lines already returned by "output" with since_last
};
