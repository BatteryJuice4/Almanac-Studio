// pluginwindow.h — Studio's window for plugins (pluginworld.h): the project through the
// same checks as the AI tools (mcptools.h: nothing outside the project, hidden, built or
// written from a form), the editors, Problems, the device, and plugins' panels.
#pragma once

#include <QDialog>
#include <QHash>
#include <QObject>
#include <QPointer>

#include "pluginworld.h"

class MainWindow;
class QDockWidget;

class PluginWindow : public QObject, public PluginWorld
{
    Q_OBJECT
  public:
    explicit PluginWindow(MainWindow *w);

    PluginProject project() const override;
    QStringList files() const override;
    bool read(const QString &rel, QString *text, QString *error) const override;
    bool readBytes(const QString &rel, QByteArray *data, QString *error) const override;
    bool write(const QString &rel, const QString &text, QString *error) override;
    bool open(const QString &rel, int line) override;
    QString editorFile() const override;
    QString selection() const override;
    bool insert(const QString &text) override;
    void problems(PluginHost *host, const QString &source,
                  const QVector<PluginProblem> &list) override;
    bool deviceRuns() const override;
    bool command(const QString &text) override;
    void tap(int x, int y) override;
    bool key(const QString &name) override;
    void panel(PluginHost *host, const QString &id, const QString &title,
               const QString &dock) override;
    void showRows(PluginHost *host, const QString &id, const PluginRows &rows) override;
    PluginValue value(PluginHost *host, const QString &id, const QString &item) const override;
    bool setValue(PluginHost *host, const QString &id, const QString &item,
                  const PluginValue &v) override;
    void ask(PluginHost *host, const QString &text, const QStringList &buttons,
             std::function<void(int)> done) override;
    void chooseFile(
        PluginHost *host, const QString &title, const QString &filter,
        std::function<void(const QString &, const QByteArray &, const QString &)> done) override;
    bool saveScreen(const QString &rel, QString *error) override;
    void openPanel(PluginHost *host, const QString &id) override;
    void secretGet(PluginHost *host, const QString &owner, const QString &name,
                   std::function<void(const QString &, const QString &)> done) override;
    void secretSet(PluginHost *host, const QString &owner, const QString &name,
                   const QString &value, std::function<void(const QString &)> done) override;
    void aiProvider(PluginHost *host, const AiProviderInfo &p) override;
    void aiModels(PluginHost *host, const QString &id, const QVector<AiModel> &models) override;
    void aiStatus(PluginHost *host, const QString &id, const QString &text) override;
    void aiSaid(PluginHost *host, int request, const QJsonObject &event) override;
    void gone(PluginHost *host) override;

    struct Found {
        QString plugin;
        PluginProblem problem;
    };
    QVector<Found> allProblems() const;
    void clearProblems(); // another project
    QList<QDockWidget *> docks(PluginHost *host) const;

  private:
    QWidget *widget(PluginHost *host, const QString &id, const QString &item) const;
    static PluginValue valueOf(const QWidget *w);

    MainWindow *w_;
    QHash<PluginHost *, QMap<QString, QVector<PluginProblem>>> problems_; // by source
    QHash<PluginHost *, QList<QPointer<QDialog>>> dialogs_;
    QHash<PluginHost *, QMap<QString, QPointer<QDockWidget>>> panels_; // by id
};
