// gitrepo.h — the project's Git repository, for the Git panel (docs/plugins.md, round 3):
// what changed, commit, push, pull and history, by running the `git` program, so its
// settings, hooks, keys and saved passwords are the user's own.
//
// The repository may be bigger than the project (an app in a folder of one): only the
// project's files are listed, committed and shown. Pulling and pushing are the whole
// repository's, as Git has it. Nothing here ever forces a push or rewrites a commit.
//
// Commands run one after another; every result comes by signal or callback.
#pragma once

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <functional>
#include <memory>

class QFileSystemWatcher;
class QProcess;
class QTimer;

struct GitChange {
    enum Kind { Modified, Added, Deleted, Conflict } kind = Modified;
    QString rel;          // relative to the project
    bool tracked = false; // Git knows the file (an Added one may be new to it)
};

struct GitState {
    bool isRepo = false;
    QString top;      // the repository's folder
    QString prefix;   // the project in it: "" or "apps/tally.pda/"
    QString branch;   // "" when not on one
    QString upstream; // "origin/main", or "" if none
    QString head;     // the last commit, "" before the first
    QStringList remotes;
    int ahead = 0, behind = 0;
    bool merging = false;
    QList<GitChange> changes; // by name
};

struct GitCommit {
    QString hash, shortHash, author, subject;
    QDateTime when;
    bool pushed = true; // the upstream has it (or there is none)
};

class GitRepo : public QObject
{
    Q_OBJECT
  public:
    explicit GitRepo(QObject *parent = nullptr);
    ~GitRepo() override;

    static QString program(); // git, or empty if it isn't installed

    void setFolder(const QString &dir); // the project's, or "" for none
    const GitState &state() const
    {
        return state_;
    }
    bool isBusy() const // something the user asked for is running
    {
        return busy_ > 0;
    }
    void cancel(); // ends what is running (a pull that hangs)

    void refresh(); // now; refreshSoon() a moment later, once
    void refreshSoon();

    // Each ends with done(error): empty if it worked.
    using Done = std::function<void(const QString &error)>;
    void init(Done done);
    // Commits these files as they are on disk, and nothing else that is staged. While a
    // merge is going on it finishes the merge, with everything that came with it.
    void commit(const QStringList &files, const QString &message, Done done);
    void setIdentity(const QString &name, const QString &email, bool everywhere, Done done);
    // error is kNoIdentity when Git doesn't know who commits
    static const QString kNoIdentity;
    // Puts a file back as it was in the last commit. The version there now goes to the
    // trash first; a file Git doesn't have just goes there.
    void discard(const GitChange &c, Done done);
    void addRemote(const QString &url, Done done); // "origin"
    void push(Done done);
    void fetch(Done done);
    // After a fetch: takes the upstream's commits. With commits on both sides this makes a
    // merge, which may stop with conflicts (state().merging, Conflict changes).
    void mergeUpstream(Done done);
    void abortMerge(Done done);

    // The file's text in the last commit; ok is false if it isn't there (or isn't text).
    void headText(const QString &rel, std::function<void(bool ok, const QString &text)> done);
    void log(int max, std::function<void(const QList<GitCommit> &)> done);
    void show(const QString &hash, std::function<void(const QString &patch)> done); // a commit

    // Places in `text` still marked by a merge ("<<<<<<< ").
    static bool hasConflictMarks(const QString &text);

  signals:
    void changed(); // state() was read again and differs

  private:
    struct Result {
        int code = -1;
        QByteArray out;
        QString err;
    };
    using Then = std::function<void(const Result &)>;
    struct Job {
        QStringList args;
        QByteArray input;
        Then then;
        bool asked; // counts as busy
    };
    void run(const QStringList &args, Then then, const QByteArray &input = QByteArray(),
             bool asked = true);
    void next();
    void readStatus(const QByteArray &out, GitState *s) const;
    void watch();
    Done ending(Done done); // done, then a refresh
    static QString said(const Result &r);

    QString dir_;
    GitState state_;
    QList<Job> jobs_;
    QProcess *proc_ = nullptr;
    int busy_ = 0;
    int turn_ = 0; // folders seen: answers about an earlier one are dropped
    bool reading_ = false, again_ = false;
    QTimer *soon_;
    QFileSystemWatcher *watcher_;
};
