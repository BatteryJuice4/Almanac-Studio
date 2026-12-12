// pluginhelper.h — a plugin's helper program (docs/plugins.md): started from the plugin's
// folder, it talks JSON-RPC over its input and output, each message after a
// "Content-Length: N" header, as language servers do.
#pragma once

#include <QJsonObject>
#include <QObject>
#include <QProcess>

class PluginHelper : public QObject
{
    Q_OBJECT
  public:
    // What to run for `name` in plugin.json's "helpers" on this computer: the program for
    // its system ("linux-x86_64"), else the script and its interpreter. False: *error.
    static bool find(const QString &pluginDir, const QJsonObject &helpers, const QString &name,
                     QString *program, QStringList *args, QString *error);

    PluginHelper(const QString &program, const QStringList &args, const QString &workDir,
                 QObject *parent = nullptr);
    ~PluginHelper() override; // stops it
    void send(const QJsonObject &message);

  signals:
    void message(const QJsonObject &message);
    void said(const QString &line);   // on its error output
    void stopped(const QString &why); // by itself

  private:
    void read();
    QProcess proc_;
    QByteArray in_, err_;
    bool over_ = false;
};
