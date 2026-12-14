// gitrepo.cpp — see gitrepo.h.
#include "gitrepo.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

const QString GitRepo::kNoIdentity = QStringLiteral("no identity");

GitRepo::GitRepo(QObject *parent)
    : QObject(parent), soon_(new QTimer(this)), watcher_(new QFileSystemWatcher(this))
{
    soon_->setSingleShot(true);
    soon_->setInterval(300);
    connect(soon_, &QTimer::timeout, this, &GitRepo::refresh);
    // commits and pulls made elsewhere (a terminal) change the files in .git
    connect(watcher_, &QFileSystemWatcher::directoryChanged, this, &GitRepo::refreshSoon);
}

GitRepo::~GitRepo()
{
    turn_++;
    jobs_.clear();
    cancel();
}

QString GitRepo::program()
{
    static const QString p = QStandardPaths::findExecutable("git");
    return p;
}

void GitRepo::setFolder(const QString &dir)
{
    turn_++;
    jobs_.clear();
    cancel();
    busy_ = 0;
    reading_ = again_ = false;
    soon_->stop();
    if (!watcher_->directories().isEmpty()) {
        watcher_->removePaths(watcher_->directories());
    }
    dir_ = dir;
    state_ = GitState();
    emit changed();
    if (!dir.isEmpty()) {
        refresh();
    }
}

void GitRepo::cancel()
{
    if (proc_) {
        proc_->terminate();
        if (!proc_->waitForFinished(1000)) {
            proc_->kill();
            proc_->waitForFinished(1000);
        }
    }
}

// ---- Running git ---------------------------------------------------------------------------

void GitRepo::run(const QStringList &args, Then then, const QByteArray &input, bool asked)
{
    jobs_.append({args, input, std::move(then), asked});
    busy_ += asked;
    next();
}

void GitRepo::next()
{
    if (proc_ || jobs_.isEmpty()) {
        return;
    }
    const Job job = jobs_.takeFirst();
    const int turn = turn_;
    auto finish = [this, job, turn](const Result &r) {
        if (turn != turn_) {
            next();
            return;
        }
        busy_ -= job.asked;
        job.then(r);
        next();
    };
    if (program().isEmpty() || dir_.isEmpty()) {
        Result r;
        r.err = tr("Git isn't installed.");
        QTimer::singleShot(0, this, [finish, r]() { finish(r); });
        return;
    }
    auto *p = proc_ = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    for (const char *k : {"GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_PREFIX"}) {
        env.remove(k); // Studio started from a Git hook or alias
    }
    env.insert("GIT_TERMINAL_PROMPT", "0"); // no terminal here to ask in
    env.insert("GIT_EDITOR", "true");
    env.insert("LC_ALL", "C.UTF-8");
#ifdef Q_OS_WIN
    // MSYS2's git would expand * [ ] { } in what it is given, as a shell does: @{upstream}, a[1].lua
    env.insert("MSYS", (env.value("MSYS") + " noglob").trimmed());
#endif
    if (!job.asked) {
        env.insert("GIT_OPTIONAL_LOCKS", "0"); // reading never gets in the way of another git
    }
    p->setProcessEnvironment(env);
    p->setWorkingDirectory(dir_);
#ifdef Q_OS_UNIX
    // a session of its own: ssh asks through the desktop's password window or fails, and
    // never waits in the terminal Studio was started from
    p->setChildProcessModifier([]() { ::setsid(); });
#endif
    connect(p, &QProcess::finished, this, [this, p, finish](int code, QProcess::ExitStatus st) {
        Result r;
        r.code = st == QProcess::NormalExit ? code : -1;
        r.out = p->readAllStandardOutput();
        r.err = QString::fromUtf8(p->readAllStandardError()).trimmed();
        if (st != QProcess::NormalExit) {
            r.err = tr("Stopped.");
        }
        p->deleteLater();
        proc_ = nullptr;
        finish(r);
    });
    connect(p, &QProcess::errorOccurred, this, [this, p, finish](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            Result r;
            r.err = p->errorString();
            p->deleteLater();
            proc_ = nullptr;
            finish(r);
        }
    });
    // File names are only names, whatever is in them. A project's own settings must not
    // start programs when Studio just looks at it.
    p->start(program(), QStringList{"--literal-pathspecs", "-c", "core.fsmonitor=false", "-c",
                                    "core.quotePath=false"} +
                            job.args);
    if (!job.input.isEmpty()) {
        p->write(job.input);
    }
    p->closeWriteChannel();
}

// What git said about a failure, without its hints.
QString GitRepo::said(const Result &r)
{
    QStringList keep;
    const QString all = r.err + "\n" + (r.err.isEmpty() ? QString::fromUtf8(r.out) : QString());
    for (const QString &l : all.split('\n')) {
        const QString t = l.trimmed();
        if (!t.isEmpty() && !t.startsWith("hint:") && !t.startsWith("remote: ")) {
            keep << t;
        }
    }
    QString text = keep.mid(0, 8).join('\n');
    for (const char *ask :
         {"could not read Username", "could not read Password", "terminal prompts disabled",
          "Permission denied (", "Host key verification failed", "Authentication failed"}) {
        if (text.contains(QLatin1String(ask))) { // it wanted to ask something
            text += "\n" + tr("If Git has to ask for a password, do it once in the Terminal tab, "
                              "where it can.");
            break;
        }
    }
    return text.isEmpty() ? tr("Git failed (%1).").arg(r.code) : text;
}

GitRepo::Done GitRepo::ending(Done done)
{
    return [this, done](const QString &error) {
        done(error);
        refresh();
    };
}

// ---- Reading -------------------------------------------------------------------------------

void GitRepo::refreshSoon()
{
    if (!dir_.isEmpty()) {
        soon_->start();
    }
}

void GitRepo::refresh()
{
    if (dir_.isEmpty()) {
        return;
    }
    if (reading_) {
        again_ = true;
        return;
    }
    reading_ = true;
    auto s = std::make_shared<GitState>();
    auto over = [this, s]() {
        reading_ = false;
        auto key = [](const GitState &a) {
            QStringList k{
                a.top,
                a.prefix,
                a.branch,
                a.upstream,
                a.head,
                a.remotes.join(' '),
                QString("%1 %2 %3 %4").arg(a.isRepo).arg(a.ahead).arg(a.behind).arg(a.merging)};
            for (const GitChange &c : a.changes) {
                k << QString("%1 %2 ").arg(int(c.kind)).arg(c.tracked) + c.rel;
            }
            return k;
        };
        const bool differs = key(*s) != key(state_);
        const bool moved = s->top != state_.top;
        state_ = *s;
        if (moved) {
            watch();
        }
        if (differs) {
            emit changed();
        }
        if (again_) {
            again_ = false;
            refreshSoon();
        }
    };
    run(
        {"rev-parse", "--show-prefix", "--show-cdup"},
        [this, s, over](const Result &r) {
            if (r.code != 0) {
                over();
                return;
            }
            const QStringList l = QString::fromUtf8(r.out).split('\n');
            s->isRepo = true;
            s->prefix = l.value(0);
            // the way up, not --show-toplevel: MSYS2's git names Windows folders /c/Users/...
            s->top = QDir::cleanPath(QFileInfo(dir_).canonicalFilePath() + "/" + l.value(1));
            run(
                {"remote"},
                [this, s, over](const Result &r) {
                    s->remotes = QString::fromUtf8(r.out).split('\n', Qt::SkipEmptyParts);
                    run(
                        {"rev-parse", "-q", "--verify", "MERGE_HEAD"},
                        [this, s, over](const Result &r) {
                            s->merging = r.code == 0;
                            run(
                                {"status", "--porcelain=v2", "--branch", "-z", "--no-renames",
                                 "--untracked-files=all", "--", "."},
                                [this, s, over](const Result &r) {
                                    readStatus(r.out, s.get());
                                    over();
                                },
                                {}, false);
                        },
                        {}, false);
                },
                {}, false);
        },
        {}, false);
}

void GitRepo::readStatus(const QByteArray &out, GitState *s) const
{
    for (const QByteArray &raw : out.split('\0')) {
        const QString l = QString::fromUtf8(raw);
        if (l.startsWith("# branch.oid ")) {
            s->head = l.mid(13) == "(initial)" ? QString() : l.mid(13);
        } else if (l.startsWith("# branch.head ")) {
            s->branch = l.mid(14) == "(detached)" ? QString() : l.mid(14);
        } else if (l.startsWith("# branch.upstream ")) {
            s->upstream = l.mid(18);
        } else if (l.startsWith("# branch.ab ")) {
            const QStringList ab = l.mid(12).split(' ');
            s->ahead = ab.value(0).mid(1).toInt();
            s->behind = ab.value(1).mid(1).toInt();
        }
        GitChange c;
        QString path;
        if (l.startsWith("? ")) {
            path = l.mid(2);
            c.kind = GitChange::Added;
        } else if (l.startsWith("1 ")) {
            path = l.section(' ', 8);
            c.tracked = true;
            const QString xy = l.mid(2, 2);
            const bool there = QFileInfo::exists(s->top + "/" + path);
            c.kind = !there         ? GitChange::Deleted
                     : xy[0] == 'A' ? GitChange::Added
                     : l.section(' ', 6, 6).count('0') == l.section(' ', 6, 6).size()
                         ? GitChange::Added
                         : GitChange::Modified;
        } else if (l.startsWith("u ")) {
            path = l.section(' ', 10);
            c.tracked = true;
            c.kind = GitChange::Conflict;
        }
        if (path.isEmpty() || !path.startsWith(s->prefix) || path.endsWith('/')) {
            continue; // '/': another repository inside the project
        }
        c.rel = path.mid(s->prefix.size());
        s->changes << c;
    }
    std::sort(s->changes.begin(), s->changes.end(),
              [](const GitChange &a, const GitChange &b) { return a.rel < b.rel; });
}

void GitRepo::watch()
{
    if (!watcher_->directories().isEmpty()) {
        watcher_->removePaths(watcher_->directories());
    }
    if (state_.top.isEmpty()) {
        return;
    }
    run(
        {"rev-parse", "--absolute-git-dir"},
        [this](const Result &r) {
            const QString d = QString::fromUtf8(r.out).trimmed();
            if (r.code == 0 && QFileInfo(d).isDir()) {
                watcher_->addPath(d);
            }
        },
        {}, false);
}

void GitRepo::headText(const QString &rel, std::function<void(bool, const QString &)> done)
{
    run(
        {"cat-file", "blob", "HEAD:./" + rel},
        [done](const Result &r) {
            const bool ok =
                r.code == 0 && !r.out.left(8000).contains('\0') && r.out.size() < 4 * 1024 * 1024;
            done(ok, ok ? QString::fromUtf8(r.out).replace("\r\n", "\n") : QString());
        },
        {}, false);
}

void GitRepo::log(int max, std::function<void(const QList<GitCommit> &)> done)
{
    if (state_.head.isEmpty()) {
        done({});
        return;
    }
    auto list = std::make_shared<QList<GitCommit>>();
    QStringList args{"log", "-z", "-n", QString::number(max),
                     "--format=%H%x1f%h%x1f%an%x1f%at%x1f%s"};
    if (!state_.prefix.isEmpty()) {
        args << "--" << "."; // the project's own commits
    }
    const bool upstream = !state_.upstream.isEmpty();
    run(
        args,
        [this, list, done, upstream](const Result &r) {
            for (const QByteArray &raw : r.out.split('\0')) {
                const QStringList f = QString::fromUtf8(raw).split(QChar(0x1f));
                if (f.size() >= 5) {
                    list->append({f[0], f[1], f[2], f.mid(4).join(' '),
                                  QDateTime::fromSecsSinceEpoch(f[3].toLongLong()), true});
                }
            }
            if (!upstream) {
                done(*list);
                return;
            }
            run(
                {"rev-list", "@{upstream}..HEAD"},
                [list, done](const Result &r) {
                    const QList<QByteArray> mine = r.out.split('\n');
                    const QSet<QByteArray> here(mine.begin(), mine.end());
                    for (GitCommit &c : *list) {
                        c.pushed = !here.contains(c.hash.toLatin1());
                    }
                    done(*list);
                },
                {}, false);
        },
        {}, false);
}

void GitRepo::show(const QString &hash, std::function<void(const QString &)> done)
{
    run(
        {"show", "--no-ext-diff", "--no-textconv", "--no-color", "--first-parent", "-m",
         "--date=iso", "--format=%an, %ad%n%n%B", "--stat=100", "-p", hash, "--", "."},
        [done](const Result &r) {
            const int most = 1024 * 1024;
            QString t = QString::fromUtf8(r.out.left(most));
            if (r.out.size() > most) {
                t += "\n...\n" + tr("(The rest isn't shown: it is too long.)");
            }
            done(r.code == 0 ? t : said(r));
        },
        {}, false);
}

bool GitRepo::hasConflictMarks(const QString &text)
{
    return text.startsWith("<<<<<<< ") || text.contains("\n<<<<<<< ") ||
           text.contains("\n>>>>>>> ");
}

// ---- Changing ------------------------------------------------------------------------------

void GitRepo::init(Done done)
{
    run({"config", "init.defaultBranch"}, [this, done](const Result &r) {
        QStringList args{"init"};
        if (r.out.trimmed().isEmpty()) {
            args << "-b" << "main";
        }
        run(args, [this, done](const Result &r) {
            // what builds make isn't the project's (a Rust app comes with this file)
            QFile f(dir_ + "/.gitignore");
            if (r.code == 0 && !f.exists() && f.open(QIODevice::WriteOnly)) {
                f.write("/build\n/target\n/app.so\n/app.bin\n/app.*.bin\n");
            }
            f.close();
            ending(done)(r.code == 0 ? QString() : said(r));
        });
    });
}

void GitRepo::commit(const QStringList &files, const QString &message, Done done)
{
    const bool merging = state_.merging;
    if (files.isEmpty() && !merging) {
        done(tr("Choose the files to commit."));
        return;
    }
    auto make = [this, files, message, merging, done](const Result &added) {
        if (added.code != 0) {
            ending(done)(said(added));
            return;
        }
        QStringList args{"commit", "-F", "-"};
        if (!merging) { // only these, whatever else is staged
            args << "--only" << "--" << files;
        }
        run(
            args,
            [this, done](const Result &r) {
                const bool who = r.err.contains("Please tell me who you are") ||
                                 r.err.contains("empty ident") ||
                                 r.err.contains("auto-detect email");
                ending(done)(r.code == 0 ? QString() : who ? kNoIdentity : said(r));
            },
            message.toUtf8() + "\n");
    };
    if (files.isEmpty()) {
        make(Result{0, {}, {}});
    } else {
        run(QStringList{"add", "-A", "--"} + files, make); // new and removed files too
    }
}

void GitRepo::setIdentity(const QString &name, const QString &email, bool everywhere, Done done)
{
    const QString where = everywhere ? "--global" : "--local";
    run({"config", where, "user.name", name}, [this, where, email, done](const Result &r) {
        if (r.code != 0) {
            done(said(r));
            return;
        }
        run({"config", where, "user.email", email},
            [done](const Result &r) { done(r.code == 0 ? QString() : said(r)); });
    });
}

void GitRepo::discard(const GitChange &c, Done done)
{
    const QString abs = dir_ + "/" + c.rel;
    if (QFileInfo::exists(abs) && !QFile::moveToTrash(abs)) {
        done(tr("Cannot move %1 to the trash, so it was left as it is.").arg(c.rel));
        return;
    }
    if (!c.tracked) {
        ending(done)(QString());
        return;
    }
    if (c.kind == GitChange::Added) { // staged, but in no commit yet
        run({"rm", "--cached", "-f", "-q", "--", c.rel},
            [this, done](const Result &r) { ending(done)(r.code == 0 ? QString() : said(r)); });
        return;
    }
    run({"checkout", "HEAD", "--", c.rel},
        [this, done](const Result &r) { ending(done)(r.code == 0 ? QString() : said(r)); });
}

void GitRepo::addRemote(const QString &url, Done done)
{
    if (url.startsWith('-') || url.contains("ext::")) {
        done(tr("That isn't a repository's address."));
        return;
    }
    run({"remote", "add", "origin", url}, [this, done](const Result &r) {
        if (r.code == 0) {
            state_.remotes << "origin"; // a push may follow at once
        }
        ending(done)(r.code == 0 ? QString() : said(r));
    });
}

void GitRepo::push(Done done)
{
    QStringList args{"push"};
    if (state_.upstream.isEmpty()) {
        args << "-u" << (state_.remotes.contains("origin") ? "origin" : state_.remotes.value(0))
             << "HEAD";
    }
    run(args, [this, done](const Result &r) {
        QString why = r.code == 0 ? QString() : said(r);
        if (r.err.contains("[rejected]")) {
            why =
                tr("The other side has commits this computer doesn't have. Pull first, then push.");
        }
        ending(done)(why);
    });
}

void GitRepo::fetch(Done done)
{
    run({"fetch"}, [this, done](const Result &r) {
        if (r.code != 0) {
            ending(done)(said(r));
            return;
        }
        // how far apart the two are now, before anybody decides on a merge
        run({"rev-list", "--left-right", "--count", "HEAD...@{upstream}"},
            [this, done](const Result &r) {
                const QStringList n = QString::fromUtf8(r.out).trimmed().split('\t');
                if (r.code == 0 && n.size() == 2) {
                    state_.ahead = n[0].toInt();
                    state_.behind = n[1].toInt();
                }
                ending(done)(r.code == 0 ? QString() : said(r));
            });
    });
}

void GitRepo::mergeUpstream(Done done)
{
    // its name from Git itself: state_ may be a reading from before a push or a fetch
    run({"rev-parse", "--abbrev-ref", "@{upstream}"}, [this, done](const Result &r) {
        const QString from = QString::fromUtf8(r.out).trimmed();
        if (r.code != 0 || from.isEmpty()) {
            ending(done)(said(r));
            return;
        }
        run({"merge", "--no-edit", from}, [this, done](const Result &r) { // moves ahead if it can
            const bool conflict = r.out.contains("CONFLICT");
            ending(done)(r.code == 0 || conflict ? QString() : said(r));
        });
    });
}

void GitRepo::abortMerge(Done done)
{
    run({"merge", "--abort"},
        [this, done](const Result &r) { ending(done)(r.code == 0 ? QString() : said(r)); });
}
