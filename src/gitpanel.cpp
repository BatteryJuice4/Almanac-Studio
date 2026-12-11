// gitpanel.cpp — see gitpanel.h.
#include "gitpanel.h"

#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "diffview.h"
#include "theme.h"

QColor GitPanel::colorOf(GitChange::Kind k)
{
    switch (k) {
    case GitChange::Added:
        return Theme::isDark() ? QColor("#6cc070") : QColor("#237a2b");
    case GitChange::Modified:
        return Theme::isDark() ? QColor("#e0b050") : QColor("#8a5a00");
    default:
        return Theme::errorColor();
    }
}

QString GitPanel::letterOf(const GitChange &c)
{
    switch (c.kind) {
    case GitChange::Added:
        return "A";
    case GitChange::Modified:
        return "M";
    case GitChange::Deleted:
        return "D";
    default:
        return "!";
    }
}

GitPanel::GitPanel(GitRepo *repo, QWidget *parent) : QWidget(parent), repo_(repo)
{
    setObjectName("gitPanel");
    // without a repository
    auto *empty = new QWidget;
    none_ = new QLabel;
    none_->setWordWrap(true);
    start_ = new QPushButton(tr("Start a Repository"));
    start_->setToolTip(tr(
        "Runs \"git init\" in the project's folder. It stays on this computer until you push it."));
    connect(start_, &QPushButton::clicked, this, [this]() {
        repo_->init([this](const QString &e) {
            say(e.isEmpty() ? tr("Started. Write what this first version is, then commit it.") : e,
                !e.isEmpty());
        });
    });
    auto *el = new QVBoxLayout(empty);
    el->addWidget(none_);
    el->addWidget(start_, 0, Qt::AlignLeft);
    el->addStretch(1);

    // with one
    branch_ = new QLabel;
    branch_->setTextFormat(Qt::PlainText);
    QFont f = branch_->font();
    f.setBold(true);
    branch_->setFont(f);
    branch_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred); // a long name is cut
    pull_ = new QPushButton(tr("Pull"));
    pull_->setToolTip(tr("Get the commits others pushed"));
    push_ = new QPushButton(tr("Push"));
    push_->setToolTip(tr("Send your commits to the server"));
    connect(pull_, &QPushButton::clicked, this, &GitPanel::pull);
    connect(push_, &QPushButton::clicked, this, &GitPanel::push);
    auto *top = new QHBoxLayout;
    top->addWidget(pull_, 1);
    top->addWidget(push_, 1);

    merging_ = new QLabel(tr(
        "The pulled commits and yours are being merged. In each file marked \"!\", keep the right "
        "lines and remove the <<<<<<<, ======= and >>>>>>> ones. Then commit."));
    merging_->setWordWrap(true);
    abort_ = new QPushButton(tr("Cancel the Merge"));
    abort_->setToolTip(tr("Back to how it was before the pull"));
    connect(abort_, &QPushButton::clicked, this, [this]() {
        if (QMessageBox::question(
                this, tr("Cancel the Merge"),
                tr("Go back to how the files were before the pull? What you fixed in them since is "
                   "lost.")) != QMessageBox::Yes) {
            return;
        }
        repo_->abortMerge([this](const QString &e) {
            say(e.isEmpty() ? tr("The merge was cancelled.") : e, !e.isEmpty());
            emit filesChanged();
        });
    });

    files_ = new QTreeWidget;
    files_->setObjectName("gitFiles");
    files_->setHeaderHidden(true);
    files_->setRootIsDecorated(false);
    files_->setContextMenuPolicy(Qt::CustomContextMenu);
    files_->setToolTip(
        tr("The files changed since the last commit. The ticked ones go into the next."));
    connect(files_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *it) {
        const QString rel = it->data(0, Qt::UserRole).toString();
        it->checkState(0) == Qt::Checked ? (void)unticked_.remove(rel)
                                         : (void)unticked_.insert(rel);
        commit_->setEnabled(!ticked().isEmpty() || repo_->state().merging);
    });
    auto rowOf = [this](QTreeWidgetItem *it) {
        const int i = files_->indexOfTopLevelItem(it);
        return repo_->state().changes.value(i);
    };
    connect(files_, &QTreeWidget::itemActivated, this,
            [this, rowOf](QTreeWidgetItem *it) { emit showChange(rowOf(it).rel); });
    connect(files_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *it, int) {
        // a click on the tick only ticks
        const int x =
            files_->viewport()->mapFromGlobal(QCursor::pos()).x() - files_->visualItemRect(it).x();
        if (x > files_->style()->pixelMetric(QStyle::PM_IndicatorWidth) + 6) {
            emit showChange(it->data(0, Qt::UserRole).toString());
        }
    });
    connect(files_, &QTreeWidget::customContextMenuRequested, this,
            [this, rowOf](const QPoint &at) {
                QTreeWidgetItem *it = files_->itemAt(at);
                if (!it) {
                    return;
                }
                const GitChange c = rowOf(it);
                QMenu m(this);
                m.addAction(tr("Show the Change"), this, [this, c]() { emit showChange(c.rel); });
                if (c.kind != GitChange::Deleted) {
                    m.addAction(tr("Open the File"), this, [this, c]() { emit openFile(c.rel); });
                }
                m.addSeparator();
                QAction *d = m.addAction(c.kind == GitChange::Deleted ? tr("Bring It Back")
                                                                      : tr("Discard the Change..."),
                                         this, [this, c]() { discard(c); });
                d->setEnabled(!repo_->state().merging);
                m.exec(files_->viewport()->mapToGlobal(at));
            });
    message_ = new QPlainTextEdit;
    message_->setObjectName("gitMessage");
    message_->setPlaceholderText(tr("What did you change?"));
    message_->setTabChangesFocus(true);
    message_->setMaximumHeight(80);
    commit_ = new QPushButton(tr("Commit"));
    commit_->setObjectName("gitCommit");
    commit_->setToolTip(
        tr("Keep the ticked files as they are now, in the project's history on this computer "
           "(Ctrl+Enter in the message)"));
    connect(commit_, &QPushButton::clicked, this, &GitPanel::commit);
    for (int k : {int(Qt::Key_Return), int(Qt::Key_Enter)}) {
        auto *s = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key(k)), message_, nullptr, nullptr,
                                Qt::WidgetShortcut);
        connect(s, &QShortcut::activated, this, &GitPanel::commit);
    }
    auto *changes = new QWidget;
    auto *cl = new QVBoxLayout(changes);
    cl->setContentsMargins(0, 4, 0, 0);
    cl->addWidget(merging_);
    cl->addWidget(abort_, 0, Qt::AlignLeft);
    cl->addWidget(files_, 1);
    cl->addWidget(message_);
    cl->addWidget(commit_);

    history_ = new QListWidget;
    history_->setObjectName("gitHistory");
    history_->setWordWrap(false);
    history_->setSpacing(3);
    history_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff); // long subjects are cut
    history_->setToolTip(
        tr("The project's commits, newest first. The bold ones aren't pushed yet."));
    auto open = [this](QListWidgetItem *it) {
        const QString hash = it->data(Qt::UserRole).toString(),
                      title = it->data(Qt::UserRole + 1).toString();
        repo_->show(hash, [this, title](const QString &patch) { emit showCommit(title, patch); });
    };
    connect(history_, &QListWidget::itemClicked, this, open);
    connect(history_, &QListWidget::itemActivated, this, open);

    tabs_ = new QTabWidget;
    tabs_->setDocumentMode(true);
    tabs_->addTab(changes, tr("Changes"));
    tabs_->addTab(history_, tr("History"));
    connect(tabs_, &QTabWidget::currentChanged, this, &GitPanel::fillHistory);
    said_ = new QLabel;
    said_->setObjectName("gitSaid");
    said_->setTextFormat(Qt::PlainText);
    said_->setWordWrap(true);
    said_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    said_->hide();
    fade_ = new QTimer(this); // "Committed." is old news soon; what went wrong stays
    fade_->setSingleShot(true);
    fade_->setInterval(8000);
    connect(fade_, &QTimer::timeout, this, [this]() { say(QString()); });
    cancel_ = new QPushButton(tr("Stop"));
    cancel_->hide();
    connect(cancel_, &QPushButton::clicked, repo_, &GitRepo::cancel);
    auto *page = new QWidget;
    auto *pl = new QVBoxLayout(page);
    pl->setContentsMargins(0, 0, 0, 0);
    pl->addWidget(branch_);
    pl->addLayout(top);
    pl->addWidget(tabs_, 1);
    auto *foot = new QHBoxLayout;
    foot->addWidget(said_, 1);
    foot->addWidget(cancel_, 0, Qt::AlignTop);
    pl->addLayout(foot);

    stack_ = new QStackedWidget;
    stack_->addWidget(empty);
    stack_->addWidget(page);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(4, 4, 4, 4);
    l->addWidget(stack_);
    connect(repo_, &GitRepo::changed, this, &GitPanel::fill);
    connect(Theme::instance(), &Theme::changed, this, &GitPanel::fill);
    fill();
}

QString GitPanel::said() const
{
    return said_->text();
}

void GitPanel::say(const QString &text, bool bad)
{
    cancel_->hide();
    said_->setText(text);
    said_->setStyleSheet(bad ? QString("color: %1").arg(Theme::errorColor().name()) : QString());
    said_->setVisible(!text.isEmpty());
    bad || text.isEmpty() ? fade_->stop() : fade_->start();
    fill();
}

void GitPanel::working(const QString &text)
{
    say(text);
    fade_->stop();
    cancel_->show();
    for (QPushButton *b : {pull_, push_, commit_, abort_}) {
        b->setEnabled(false);
    }
}

QStringList GitPanel::ticked() const
{
    QStringList out;
    for (int i = 0; i < files_->topLevelItemCount(); i++) {
        if (files_->topLevelItem(i)->checkState(0) == Qt::Checked) {
            out << files_->topLevelItem(i)->data(0, Qt::UserRole).toString();
        }
    }
    return out;
}

void GitPanel::fill()
{
    const GitState &s = repo_->state();
    stack_->setCurrentIndex(s.isRepo ? 1 : 0);
    if (!s.isRepo) {
        const bool have = !GitRepo::program().isEmpty();
        none_->setText(have ? tr("This project isn't in a Git repository. A repository keeps every "
                                 "version you commit, "
                                 "and can be shared with others.")
                            : tr("Git isn't installed. Install it with your system's packages, or "
                                 "from git-scm.com, "
                                 "and start Studio again."));
        start_->setVisible(have);
        unticked_.clear();
        return;
    }
    branch_->setText(s.branch.isEmpty() ? tr("(no branch)") : tr("Branch: %1").arg(s.branch));
    branch_->setToolTip(s.upstream.isEmpty()
                            ? tr("Branch %1. It isn't pushed anywhere yet.").arg(s.branch)
                            : tr("Branch %1, pushed to %2.").arg(s.branch, s.upstream));
    pull_->setText(s.behind ? tr("Pull (%1)").arg(s.behind) : tr("Pull"));
    push_->setText(s.ahead ? tr("Push (%1)").arg(s.ahead) : tr("Push"));
    const bool idle = !repo_->isBusy();
    pull_->setEnabled(idle && !s.upstream.isEmpty() && !s.merging);
    push_->setEnabled(idle && !s.head.isEmpty() && !s.branch.isEmpty() && !s.merging &&
                      (s.ahead > 0 || s.upstream.isEmpty()));
    merging_->setVisible(s.merging);
    abort_->setVisible(s.merging);
    abort_->setEnabled(idle);

    QSignalBlocker b(files_);
    const QTreeWidgetItem *cur = files_->currentItem();
    const QString was = cur ? cur->data(0, Qt::UserRole).toString() : QString();
    files_->clear();
    QSet<QString> there;
    for (const GitChange &c : s.changes) {
        auto *it = new QTreeWidgetItem(files_, {letterOf(c) + "  " + c.rel});
        it->setData(0, Qt::UserRole, c.rel);
        it->setForeground(0, colorOf(c.kind));
        it->setToolTip(0, c.rel + ": " +
                              (c.kind == GitChange::Added      ? tr("new")
                               : c.kind == GitChange::Modified ? tr("changed")
                               : c.kind == GitChange::Deleted  ? tr("deleted")
                                                               : tr("changed on both sides")));
        if (!s.merging) { // a merge is committed whole
            it->setCheckState(0, unticked_.contains(c.rel) ? Qt::Unchecked : Qt::Checked);
        }
        if (c.rel == was) {
            files_->setCurrentItem(it);
        }
        there << c.rel;
    }
    unticked_.intersect(there);
    if (s.changes.isEmpty()) {
        auto *it = new QTreeWidgetItem(files_, {tr("Nothing changed since the last commit.")});
        it->setFlags(Qt::NoItemFlags);
    }
    tabs_->setTabText(0, s.changes.isEmpty() ? tr("Changes")
                                             : tr("Changes (%1)").arg(s.changes.size()));
    commit_->setText(s.merging ? tr("Commit the Merge") : tr("Commit"));
    commit_->setEnabled(idle && (s.merging || !ticked().isEmpty()));
    fillHistory();
}

void GitPanel::fillHistory()
{
    const GitState &s = repo_->state();
    const QString now = s.top + s.prefix + s.head + s.upstream + QString::number(s.ahead);
    if (tabs_->currentIndex() != 1 || now == historyFor_) {
        return;
    }
    historyFor_ = now;
    repo_->log(300, [this](const QList<GitCommit> &list) {
        history_->clear();
        for (const GitCommit &c : list) {
            auto *it = new QListWidgetItem(
                QString("%1\n%2, %3")
                    .arg(c.subject, QLocale().toString(c.when, QLocale::ShortFormat), c.author),
                history_);
            it->setData(Qt::UserRole, c.hash);
            it->setData(Qt::UserRole + 1, c.shortHash + "  " + c.subject);
            it->setToolTip(c.shortHash + (c.pushed ? QString() : " " + tr("(not pushed yet)")));
            QFont f = it->font();
            f.setBold(!c.pushed);
            it->setFont(f);
        }
        if (list.isEmpty()) {
            (new QListWidgetItem(tr("No commits yet."), history_))->setFlags(Qt::NoItemFlags);
        }
    });
}

// ---- What the buttons do -------------------------------------------------------------------

void GitPanel::commit()
{
    const GitState s = repo_->state();
    const QString msg = message_->toPlainText().trimmed();
    QStringList names = ticked();
    if (repo_->isBusy() || (names.isEmpty() && !s.merging)) {
        return;
    }
    if (msg.isEmpty() && !s.merging) {
        say(tr("Write what you changed first."), true);
        message_->setFocus();
        return;
    }
    if (save_ && !save_()) {
        return;
    }
    if (s.merging) {
        names.clear();
        for (const GitChange &c : s.changes) {
            names << c.rel;
            QFile f(s.top + "/" + s.prefix + c.rel);
            if (c.kind == GitChange::Conflict && f.open(QIODevice::ReadOnly) &&
                GitRepo::hasConflictMarks(QString::fromUtf8(f.readAll()))) {
                say(tr("%1 still has <<<<<<< and >>>>>>> lines in it.").arg(c.rel), true);
                return;
            }
        }
    }
    working(tr("Committing..."));
    repo_->commit(names, msg.isEmpty() ? tr("Merge %1").arg(s.upstream) : msg,
                  [this](const QString &e) {
                      if (e == GitRepo::kNoIdentity) {
                          say(QString());
                          askIdentity();
                          return;
                      }
                      if (e.isEmpty()) {
                          message_->clear();
                      }
                      say(e.isEmpty() ? tr("Committed.") : e, !e.isEmpty());
                  });
}

// Git puts a name and an e-mail address in every commit.
void GitPanel::askIdentity()
{
    QDialog d(this);
    d.setWindowTitle(tr("Who Commits?"));
    auto *text = new QLabel(
        tr("Git writes a name and an e-mail address into every commit. Anyone you share the "
           "repository with can read them."));
    text->setWordWrap(true);
    auto *name = new QLineEdit, *mail = new QLineEdit;
    auto *all = new QCheckBox(tr("Use them for all my repositories"));
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->button(QDialogButtonBox::Ok)->setText(tr("Commit"));
    box->button(QDialogButtonBox::Ok)->setEnabled(false);
    auto check = [=]() {
        box->button(QDialogButtonBox::Ok)
            ->setEnabled(!name->text().trimmed().isEmpty() && mail->text().contains('@'));
    };
    connect(name, &QLineEdit::textChanged, &d, check);
    connect(mail, &QLineEdit::textChanged, &d, check);
    connect(box, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    auto *form = new QFormLayout(&d);
    form->addRow(text);
    form->addRow(tr("Name:"), name);
    form->addRow(tr("E-mail:"), mail);
    form->addRow(all);
    form->addRow(box);
    if (d.exec() != QDialog::Accepted) {
        say(tr("Not committed: Git needs a name and an e-mail address."), true);
        return;
    }
    repo_->setIdentity(name->text().trimmed(), mail->text().trimmed(), all->isChecked(),
                       [this](const QString &e) {
                           if (e.isEmpty()) {
                               commit();
                           } else {
                               say(e, true);
                           }
                       });
}

void GitPanel::discard(const GitChange &c)
{
    if (c.kind != GitChange::Deleted &&
        QMessageBox::question(
            this, tr("Discard the Change"),
            c.tracked && c.kind != GitChange::Added
                ? tr("Put %1 back as it was in the last commit? The version there now goes to the "
                     "trash.")
                      .arg(c.rel)
                : tr("%1 is new and in no commit. Move it to the trash?").arg(c.rel)) !=
            QMessageBox::Yes) {
        return;
    }
    repo_->discard(c, [this, c](const QString &e) {
        say(e.isEmpty() ? tr("%1 is as it was.").arg(c.rel) : e, !e.isEmpty());
        emit filesChanged();
    });
}

void GitPanel::push()
{
    if (repo_->isBusy()) {
        return;
    }
    auto go = [this]() {
        working(tr("Pushing..."));
        repo_->push(
            [this](const QString &e) { say(e.isEmpty() ? tr("Pushed.") : e, !e.isEmpty()); });
    };
    if (!repo_->state().remotes.isEmpty()) {
        go();
        return;
    }
    bool ok = false;
    const QString url =
        QInputDialog::getText(this, tr("Push"),
                              tr("Where to? Make an empty repository on your Git server (GitHub, "
                                 "GitLab, Codeberg, your\n"
                                 "own...) and paste its address. Who can see it is set there."),
                              QLineEdit::Normal, QString(), &ok)
            .trimmed();
    if (ok && !url.isEmpty()) {
        repo_->addRemote(url, [this, go](const QString &e) { e.isEmpty() ? go() : say(e, true); });
    }
}

void GitPanel::pull()
{
    if (repo_->isBusy() || (save_ && !save_())) {
        return;
    }
    working(tr("Asking the server..."));
    repo_->fetch([this](const QString &e) {
        if (!e.isEmpty()) {
            say(e, true);
        } else if (repo_->state().behind == 0) {
            say(tr("Nothing new on the server."));
        } else if (repo_->state().ahead == 0 ||
                   QMessageBox::question(
                       this, tr("Pull"),
                       tr("Both sides have new commits: %1 on the server, and %2 here that aren't "
                          "pushed. Merge "
                          "them?\n\nWhere both changed the same lines, you choose.")
                           .arg(repo_->state().behind)
                           .arg(repo_->state().ahead)) == QMessageBox::Yes) {
            merge();
        } else {
            say(tr("Not pulled."));
        }
    });
}

void GitPanel::merge()
{
    const int n = repo_->state().behind;
    working(tr("Pulling..."));
    repo_->mergeUpstream([this, n](const QString &e) {
        QString why = e;
        if (e.contains("would be overwritten")) {
            why = tr("Files you changed and didn't commit were changed on the server too. Commit "
                     "or discard them, then "
                     "pull again.") +
                  "\n" + e;
        }
        say(e.isEmpty() ? (n == 1 ? tr("Pulled 1 commit.") : tr("Pulled %1 commits.").arg(n)) : why,
            !e.isEmpty());
        emit filesChanged();
    });
}

// ---- The page ------------------------------------------------------------------------------

GitDiffPage::GitDiffPage(QWidget *parent) : QWidget(parent), title_(new QLabel), view_(new DiffView)
{
    title_->setTextFormat(Qt::PlainText);
    QFont f = title_->font();
    f.setBold(true);
    title_->setFont(f);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 6, 0, 0);
    l->addWidget(title_);
    l->addWidget(view_, 1);
    setFocusProxy(view_);
}

void GitDiffPage::setFile(const QString &rel, bool isNew, const QString &before,
                          const QString &after)
{
    rel_ = rel;
    title_->setText(isNew ? tr("%1: new file").arg(rel) : tr("%1: since the last commit").arg(rel));
    view_->setDiff(before, after, isNew);
}

void GitDiffPage::setNote(const QString &rel, const QString &note)
{
    rel_ = rel;
    title_->setText(rel);
    view_->setPatch(note);
}

void GitDiffPage::setCommit(const QString &title, const QString &patch)
{
    rel_.clear();
    title_->setText(title);
    view_->setPatch(patch);
}
