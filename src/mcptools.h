// mcptools.h — Studio's tools for AI programs (docs/ai.md): the open project, Problems,
// the SDK guide, the simulated device. They act on the window as the user would, and
// only on the open project. No AI program is favoured: these are plain MCP tools.
#pragma once

#include <QObject>
#include <QPointer>
#include <QStringList>

#include "changereview.h"
#include "mcpserver.h"

class MainWindow;
class Guide;

class StudioTools : public QObject
{
    Q_OBJECT
  public:
    StudioTools(MainWindow *w, McpServer *server);
    ~StudioTools() override;

    // What every AI program is told when it connects (MCP's "instructions").
    static QString instructions();

    // Changes to the open project (mcpedit.cpp): each waits for the user in the AI Changes
    // page, unless the user lets AI programs change this project without asking.
    bool asksFirst() const;
    void setAsksFirst(bool ask);
    void showChanges(); // the AI Changes page (View > AI Changes)
    const QList<AiChange> &changes();
    void decide(int id, bool accept, const QString &comment = QString());
    void acceptAll();
    bool undoChange(int id);
    // How many changes wait for the user.
    int waiting() const;
    // Makes a project file's text `text` at once, for a plugin (pluginwindow.h).
    bool writeNow(const QString &rel, const QString &text, QString *error);

  signals:
    void changesChanged(); // one more, or one decided

  private:
    friend class PluginWindow;
    bool insideProject(const QString &rel, QString *abs) const;
    QString currentText(const QString &rel, const QString &abs, bool *unsaved, bool *ok) const;
    void addProjectTools();
    void addGuideTools();
    void addDeviceTools();
    void addEditTools();
    void addFormTools();
    void addTestTools();

    // True: the user keeps this file from AIs (aiignore.h): hidden, or in .aiignore. Plugins
    // have their own permission for the project and aren't asked here.
    bool keptFromAi(const QString &rel) const;
    // The same, or outside the project: why an AI can't have it, or empty (and *abs).
    QString aiRefusal(const QString &rel, QString *abs) const;
    // Why this file isn't a program's to write, or empty (and *abs).
    QString refusal(const QString &rel, QString *abs) const;
    // Asks for the file's new text; the reply comes once it is decided, or after a while
    // saying it still waits. extra: added to the answer when it was made.
    void propose(const QString &rel, const QString &after, const QString &why, const QString &extra,
                 McpReply reply);
    // The file's text as a new change should see it: a waiting change's, else the file's.
    QString latestText(const QString &rel, const QString &abs, bool *exists, bool *ok);
    AiChange *findChange(int id);
    void forgetOtherProject(); // another project was opened: the old one's changes go
    void finish(AiChange &c);  // answers the programs waiting on it
    QString answer(const AiChange &c) const;
    void refreshReview(int select = 0);
    // Makes the file's text `to` (or removes it) if it is still `from`.
    bool putText(const QString &rel, const QString &from, bool wasThere, const QString &to,
                 bool there, QString *error);
    QString problemsText(const QString &rel = QString()) const; // all, or one file's
    void onOutput(int level, const QString &tag, const QString &message);
    QString recentOutput(int lines) const;

    MainWindow *w_;
    McpServer *server_;
    Guide *guide_ = nullptr; // made the first time a guide tool runs
    QStringList output_;     // the app's and builds' recent lines, since the last run
    int outputSeen_ = 0;     // lines already returned by "output" with since_last
    QList<AiChange> changes_;
    QString changesDir_; // the project they are for
    int nextChange_ = 1;
    struct Waiter {
        int id;
        McpReply reply;
        QString extra;
    };
    QList<Waiter> waiters_;
    QPointer<ChangeReview> review_; // a tab, while open
};
