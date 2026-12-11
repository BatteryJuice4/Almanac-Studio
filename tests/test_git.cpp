// test_git.cpp — gitrepo.h on real repositories in a temporary folder (no network: the
// "server" is another folder), and the Git panel in the window.
// STUDIO_SHOT_DIR=<folder> saves pictures of the panel.
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

#include <QAbstractButton>
#include <QApplication>
#include <QDialog>
#include <QDockWidget>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTimer>
#include <QTreeWidget>

#include "codeeditor.h"
#include "diffview.h"
#include "gitpanel.h"
#include "gitrepo.h"
#include "mainwindow.h"
#include "project.h"

class TestGit : public QObject
{
    Q_OBJECT

    QTemporaryDir home_;

    static void write(const QString &path, const QByteArray &data)
    {
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(data);
    }
    static QByteArray read(const QString &path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
    static QString git(const QString &dir, const QStringList &args)
    {
        QProcess p;
        p.setWorkingDirectory(dir);
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.start("git", args);
        p.waitForFinished(10000);
        return QString::fromUtf8(p.readAll()).trimmed();
    }
    // Waits for a call's answer: its error.
    static QString wait(std::function<void(GitRepo::Done)> call)
    {
        QString out = "no answer";
        bool over = false;
        call([&](const QString &e) {
            out = e;
            over = true;
        });
        return QTest::qWaitFor([&]() { return over; }, 15000) ? out : out;
    }
    static QString list(const GitRepo &g)
    {
        QStringList out;
        for (const GitChange &c : g.state().changes) {
            out << QString(QString("MADC")[c.kind]) + (c.tracked ? " " : "? ") + c.rel;
        }
        return out.join(", ");
    }
    static bool becomes(GitRepo &g, const QString &changes)
    {
        g.refresh();
        return QTest::qWaitFor([&]() { return g.state().isRepo && list(g) == changes; }, 8000);
    }

  private slots:
    void initTestCase()
    {
        if (GitRepo::program().isEmpty()) {
            QSKIP("git is not installed");
        }
        // nothing of the user's: their settings, name and keys stay out of this
        qputenv("HOME", home_.path().toUtf8());
        qputenv("XDG_CONFIG_HOME", (home_.path() + "/cfg").toUtf8());
        qputenv("XDG_DATA_HOME", (home_.path() + "/data").toUtf8());
        QDir().mkpath(home_.path() + "/data"); // the trash
        qputenv("GIT_CONFIG_NOSYSTEM", "1");
        qputenv("GIT_CONFIG_GLOBAL", (home_.path() + "/gitconfig").toUtf8());
        for (const char *k : {"GIT_AUTHOR_NAME", "GIT_AUTHOR_EMAIL", "GIT_COMMITTER_NAME",
                              "GIT_COMMITTER_EMAIL", "EMAIL"}) {
            qunsetenv(k);
        }
        write(home_.path() + "/gitconfig", "[user]\n\tuseConfigOnly = true\n");
    }

    void firstCommit()
    {
        QTemporaryDir tmp;
        const QString d = tmp.path() + "/a.pda";
        write(d + "/main.lua", "one\ntwo\n");
        write(d + "/with space.txt", "x\n");
        write(d + "/build/out.o", "x\n");
        GitRepo g;
        g.setFolder(d);
        QTest::qWait(200);
        QVERIFY(!g.state().isRepo);
        QCOMPARE(wait([&](auto done) { g.init(done); }), QString());
        QVERIFY2(becomes(g, "A? .gitignore, A? main.lua, A? with space.txt"), qPrintable(list(g)));
        QCOMPARE(g.state().branch, QString("main"));
        QVERIFY(g.state().head.isEmpty());

        // who commits isn't known yet
        auto commit = [&](const QStringList &f, const QString &m) {
            return wait([&](auto done) { g.commit(f, m, done); });
        };
        QCOMPARE(commit({"main.lua"}, "First"), GitRepo::kNoIdentity);
        QCOMPARE(
            wait([&](auto done) { g.setIdentity("Test Person", "test@example.com", false, done); }),
            QString());
        QCOMPARE(commit({"main.lua"}, "First\n\n# not a comment"), QString());
        QVERIFY(git(d, {"log", "-1", "--format=%an: %B"})
                    .startsWith("Test Person: First\n\n# not a comment"));
        QVERIFY2(becomes(g, "A? .gitignore, A? with space.txt"), qPrintable(list(g)));

        // changed, removed and new; only what is chosen goes in, though more is staged
        QCOMPARE(commit({".gitignore", "with space.txt"}, "More"), QString());
        write(d + "/main.lua", "one\nTWO\n");
        write(d + "/new.lua", "n\n");
        write(d + "/staged.lua", "s\n");
        git(d, {"add", "staged.lua"});
        QFile::remove(d + "/with space.txt");
        QVERIFY2(becomes(g, "M main.lua, A? new.lua, A staged.lua, D with space.txt"),
                 qPrintable(list(g)));
        QCOMPARE(commit({"with space.txt", "new.lua"}, "Some"), QString());
        QVERIFY2(becomes(g, "M main.lua, A staged.lua"), qPrintable(list(g)));

        bool ok = false;
        QString text;
        g.headText("main.lua", [&](bool o, const QString &t) {
            ok = o;
            text = t;
        });
        QTRY_COMPARE(text, QString("one\ntwo\n"));
        QVERIFY(ok);

        QList<GitCommit> log;
        g.log(10, [&](const QList<GitCommit> &l) { log = l; });
        QTRY_COMPARE(log.size(), 3);
        QCOMPARE(log[0].subject, QString("Some"));
        QCOMPARE(log[2].author, QString("Test Person"));
        QString patch;
        g.show(log[0].hash, [&](const QString &p) { patch = p; });
        QTRY_VERIFY(!patch.isEmpty());
        QVERIFY2(patch.contains("+n") && patch.contains("with space.txt"), qPrintable(patch));
    }

    void putBack()
    {
        QTemporaryDir tmp;
        const QString d = tmp.path();
        git(d, {"init", "-b", "main"});
        git(d, {"config", "user.email", "t@example.com"});
        git(d, {"config", "user.name", "T"});
        write(d + "/a.lua", "one\n");
        write(d + "/-b.lua", "b\n"); // a name that looks like an option
        git(d, {"add", "-A"});
        git(d, {"commit", "-m", "x"});
        write(d + "/a.lua", "changed\n");
        write(d + "/new.lua", "new\n");
        QFile::remove(d + "/-b.lua");
        GitRepo g;
        g.setFolder(d);
        QVERIFY2(becomes(g, "D -b.lua, M a.lua, A? new.lua"), qPrintable(list(g)));
        const QList<GitChange> all = g.state().changes;
        for (const GitChange &c : all) {
            QCOMPARE(wait([&](auto done) { g.discard(c, done); }), QString());
        }
        QVERIFY2(becomes(g, ""), qPrintable(list(g)));
        QCOMPARE(read(d + "/a.lua"), QByteArray("one\n"));
        QCOMPARE(read(d + "/-b.lua"), QByteArray("b\n"));
        QVERIFY(!QFile::exists(d + "/new.lua"));
    }

    // An app in a folder of a bigger repository, two copies of it and a "server".
    void together()
    {
        QTemporaryDir tmp;
        const QString server = tmp.path() + "/server.git", one = tmp.path() + "/one",
                      two = tmp.path() + "/two";
        git(tmp.path(), {"init", "--bare", "-b", "main", server});
        write(home_.path() + "/gitconfig", "[user]\n\tname = T\n\temail = t@example.com\n");
        write(one + "/apps/tally.pda/main.lua", "1\n2\n3\n");
        write(one + "/other.txt", "o\n");
        git(one, {"init", "-b", "main"});
        git(one, {"add", "-A"});
        git(one, {"commit", "-m", "start"});

        GitRepo g;
        g.setFolder(one + "/apps/tally.pda");
        QVERIFY(becomes(g, ""));
        QCOMPARE(g.state().prefix, QString("apps/tally.pda/"));
        QVERIFY(g.state().remotes.isEmpty());
        QVERIFY(!wait([&](auto done) { g.addRemote("ext::sh -c x", done); }).isEmpty());
        QCOMPARE(wait([&](auto done) { g.addRemote(server, done); }), QString());
        QTRY_COMPARE(g.state().remotes, QStringList{"origin"});
        QCOMPARE(wait([&](auto done) { g.push(done); }), QString());
        QTRY_COMPARE(g.state().upstream, QString("origin/main"));

        git(tmp.path(), {"clone", server, two});
        GitRepo h;
        h.setFolder(two + "/apps/tally.pda");
        QVERIFY(becomes(h, ""));

        // only the app's files are this panel's
        write(one + "/other.txt", "changed\n");
        write(one + "/apps/tally.pda/main.lua", "1\n2\n3 from one\n");
        QVERIFY2(becomes(g, "M main.lua"), qPrintable(list(g)));
        QCOMPARE(wait([&](auto done) { g.commit({"main.lua"}, "From one", done); }), QString());
        QVERIFY(git(one, {"status", "--short"}).contains("other.txt"));
        QTRY_COMPARE(g.state().ahead, 1);
        QList<GitCommit> log;
        g.log(10, [&](const QList<GitCommit> &l) { log = l; });
        QTRY_COMPARE(log.size(), 2);
        QVERIFY(!log[0].pushed && log[1].pushed);
        QCOMPARE(wait([&](auto done) { g.push(done); }), QString());

        // two has nothing of its own: it takes the commit as it is
        QCOMPARE(wait([&](auto done) { h.fetch(done); }), QString());
        QCOMPARE(h.state().behind, 1);
        QCOMPARE(wait([&](auto done) { h.mergeUpstream(done); }), QString());
        QCOMPARE(read(two + "/apps/tally.pda/main.lua"), QByteArray("1\n2\n3 from one\n"));

        // both change the same line
        write(one + "/apps/tally.pda/main.lua", "1 one\n2\n3\n");
        QCOMPARE(wait([&](auto done) { g.commit({"main.lua"}, "One again", done); }), QString());
        QCOMPARE(wait([&](auto done) { g.push(done); }), QString());
        write(two + "/apps/tally.pda/main.lua", "1 two\n2\n3\n");
        QCOMPARE(wait([&](auto done) { h.commit({"main.lua"}, "Two", done); }), QString());
        QVERIFY(wait([&](auto done) { h.push(done); }).contains("Pull first"));
        QCOMPARE(wait([&](auto done) { h.fetch(done); }), QString());
        QCOMPARE(h.state().ahead, 1);
        QCOMPARE(h.state().behind, 1);
        QCOMPARE(wait([&](auto done) { h.mergeUpstream(done); }), QString());
        QTRY_VERIFY(h.state().merging);
        QCOMPARE(list(h), QString("C main.lua"));
        QVERIFY(
            GitRepo::hasConflictMarks(QString::fromUtf8(read(two + "/apps/tally.pda/main.lua"))));
        QCOMPARE(wait([&](auto done) { h.abortMerge(done); }), QString()); // back as it was
        QCOMPARE(read(two + "/apps/tally.pda/main.lua"), QByteArray("1 two\n2\n3\n"));
        QTRY_VERIFY(!h.state().merging);
        QCOMPARE(wait([&](auto done) { h.mergeUpstream(done); }), QString());
        QTRY_VERIFY(h.state().merging);
        write(two + "/apps/tally.pda/main.lua", "1 both\n2\n3\n");
        QCOMPARE(wait([&](auto done) { h.commit({"main.lua"}, "Merged", done); }), QString());
        QTRY_VERIFY(!h.state().merging);
        QCOMPARE(git(two, {"rev-list", "--parents", "-n1", "HEAD"}).split(' ').size(),
                 3); // two parents
        QCOMPARE(wait([&](auto done) { h.push(done); }), QString());

        // a commit made elsewhere (a terminal) is noticed
        git(two, {"commit", "--allow-empty", "-m", "elsewhere"});
        QTRY_COMPARE_WITH_TIMEOUT(h.state().ahead, 1, 8000);
    }

    // The marks beside the code.
    void lineMarks()
    {
        CodeEditor ed("/nowhere/a.lua");
        ed.setPlainText("1\n2\n3\n4\n5");
        QVERIFY(ed.lineMarks().isEmpty());
        ed.setCommittedText("1\n2\n3\n4\n5");
        QVERIFY(ed.lineMarks().isEmpty());
        ed.replaceText("1\n2 changed\n3\nnew\n5");
        QTRY_COMPARE(ed.lineMarks(),
                     (QHash<int, int>{{2, CodeEditor::Changed}, {4, CodeEditor::Changed}}));
        ed.replaceText("1\nnew\n2\n3\n5");
        QTRY_COMPARE(ed.lineMarks(),
                     (QHash<int, int>{{2, CodeEditor::Added}, {5, CodeEditor::Removed}}));
        ed.setCommittedText(QString());
        QVERIFY(ed.lineMarks().isEmpty());
    }

    static void shot(QWidget *w, const char *name)
    {
        if (qEnvironmentVariableIsSet("STUDIO_SHOT_DIR")) {
            QTest::qWait(300);
            w->grab().save(qEnvironmentVariable("STUDIO_SHOT_DIR") + "/" + name);
        }
    }
    // Answers the next dialog with `use`.
    static void answer(std::function<void(QDialog *)> use)
    {
        auto *t = new QTimer(qApp);
        t->setInterval(20);
        QObject::connect(t, &QTimer::timeout, t, [t, use]() {
            if (auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                t->stop();
                t->deleteLater();
                use(d);
            }
        });
        t->start();
    }
    static void yes(QDialog *d)
    {
        static_cast<QMessageBox *>(d)->button(QMessageBox::Yes)->click();
    }

    void window()
    {
        QStandardPaths::setTestModeEnabled(true);
        QSettings().clear();
        write(home_.path() + "/gitconfig", "[user]\n\tuseConfigOnly = true\n");
        QTemporaryDir tmp;
        Project p;
        QString err;
        QVERIFY2(Project::create(tmp.path(), "gitty", "Gitty", &p, &err), qPrintable(err));
        MainWindow w;
        w.show();
        QVERIFY(w.openProject(p.dir));
        auto *panel = w.findChild<GitPanel *>();
        auto *repo = w.findChild<GitRepo *>();
        QVERIFY(panel && repo);
        w.findChild<QDockWidget *>("git")->raise();
        shot(&w, "git-none.png");
        for (QPushButton *b : panel->findChildren<QPushButton *>()) {
            if (b->text() == "Start a Repository") {
                b->click();
            }
        }
        QTRY_VERIFY(repo->state().changes.size() >= 3);
        QVERIFY(panel->ticked().contains("main.lua"));

        // the first commit: a message is wanted, then who commits
        panel->commit();
        QVERIFY(panel->said().contains("Write what you changed"));
        panel->message()->setPlainText("The first version");
        answer([](QDialog *d) {
            const auto edits = d->findChildren<QLineEdit *>();
            edits[0]->setText("Test Person");
            edits[1]->setText("test@example.com");
            d->accept();
        });
        panel->commit();
        QTRY_COMPARE_WITH_TIMEOUT(panel->said(), QString("Committed."), 10000);
        QTRY_VERIFY(repo->state().changes.isEmpty());
        QVERIFY(panel->message()->toPlainText().isEmpty());
        QCOMPARE(git(p.dir, {"log", "--format=%an %s"}), QString("Test Person The first version"));

        // a change marks the line at once, and the file once it is saved; committing saves
        CodeEditor *ed = w.openFile("main.lua");
        QVERIFY(QTest::qWaitFor([&]() { return ed->lineMarks().isEmpty(); }));
        const QString was = ed->toPlainText();
        QStringList lines = was.split('\n');
        lines[2] += " -- changed";
        lines.insert(6, "-- new");
        lines.removeAt(10);
        ed->replaceText(lines.join('\n'));
        QTRY_COMPARE(ed->lineMarks().size(), 3);
        write(p.path("util.lua"), "return {}\n");
        panel->commit(); // no message: not yet
        QTRY_COMPARE(repo->state().changes.size(), 0);
        ed->save(&err);
        repo->refresh();
        QTRY_COMPARE(list(*repo), QString("M main.lua, A? util.lua"));
        emit panel->showChange("main.lua");
        auto *tabs = w.findChild<GitDiffPage *>();
        QTRY_VERIFY((tabs = w.findChild<GitDiffPage *>()));
        QCOMPARE(tabs->rel(), QString("main.lua"));
        QVERIFY(tabs->view()->toPlainText().contains("+ -- new"));
        shot(&w, "git-change.png");
        w.openFile("main.lua");
        shot(&w, "git-marks.png");

        // only the ticked one goes in
        panel->files()->topLevelItem(1)->setCheckState(0, Qt::Unchecked);
        QCOMPARE(panel->ticked(), QStringList{"main.lua"});
        panel->message()->setPlainText("Changed a line");
        panel->commit();
        QTRY_COMPARE(list(*repo), QString("A? util.lua"));
        QVERIFY(panel->ticked().isEmpty()); // it stays unticked
        QTRY_VERIFY(ed->lineMarks().isEmpty());

        // discarding: the file and its editor are as the last commit has them
        const QString now = ed->toPlainText();
        ed->replaceText("-- oops\n");
        QVERIFY(ed->save(&err));
        repo->refresh();
        QTRY_COMPARE(repo->state().changes.size(), 2);
        answer(yes);
        panel->discard(repo->state().changes[0]);
        QTRY_COMPARE(ed->toPlainText(), now);

        // a pull that changes an open file, then one with a conflict
        const QString server = tmp.path() + "/server.git", other = tmp.path() + "/other";
        git(tmp.path(), {"init", "--bare", "-b", "main", server});
        answer([&](QDialog *d) {
            d->findChild<QLineEdit *>()->setText(server);
            d->accept();
        });
        panel->push();
        QTRY_COMPARE_WITH_TIMEOUT(panel->said(), QString("Pushed."), 10000);
        git(tmp.path(), {"clone", server, other});
        git(other, {"config", "user.name", "Other"});
        git(other, {"config", "user.email", "o@example.com"});
        write(other + "/main.lua", "-- theirs\n" + now.toUtf8());
        git(other, {"commit", "-am", "Theirs"});
        git(other, {"push"});
        panel->pull();
        QTRY_VERIFY_WITH_TIMEOUT(panel->said().startsWith("Pulled"), 10000);
        QTRY_VERIFY(ed->toPlainText().startsWith("-- theirs\n"));
        write(other + "/main.lua", "-- theirs 2\n" + now.toUtf8());
        git(other, {"commit", "-am", "Theirs 2"});
        git(other, {"push"});
        ed->replaceText("-- mine\n" + now);
        panel->files()->topLevelItem(0)->setCheckState(0, Qt::Unchecked);
        QVERIFY(ed->save(&err));
        repo->refresh();
        QTRY_COMPARE(panel->ticked(), QStringList{"main.lua"});
        panel->message()->setPlainText("Mine");
        panel->commit();
        QTRY_COMPARE(repo->state().ahead, 1);
        answer(yes); // merge them?
        panel->pull();
        QTRY_VERIFY_WITH_TIMEOUT(repo->state().merging, 10000);
        QTRY_VERIFY(ed->toPlainText().contains("<<<<<<< "));
        shot(&w, "git-merge.png");
        panel->commit();
        QVERIFY(panel->said().contains("still has"));
        ed->replaceText("-- both\n" + now);
        panel->commit();
        QTRY_COMPARE_WITH_TIMEOUT(panel->said(), QString("Committed."), 10000);
        QTRY_VERIFY(!repo->state().merging);
        QCOMPARE(git(p.dir, {"log", "-1", "--format=%s"}), QString("Merge origin/main"));

        // the history
        panel->findChild<QTabWidget *>()->setCurrentIndex(1);
        QTRY_COMPARE(panel->history()->count(), 6);
        emit panel->history()->itemActivated(panel->history()->item(5));
        QTRY_VERIFY(
            w.findChild<GitDiffPage *>()->view()->toPlainText().contains("The first version"));
        shot(&w, "git-history.png");
        QSettings().clear();
    }
};

QTEST_MAIN(TestGit)
#include "test_git.moc"
