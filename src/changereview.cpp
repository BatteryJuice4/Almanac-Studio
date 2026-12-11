// changereview.cpp — see changereview.h.
#include "changereview.h"

#include <QCheckBox>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTextBlock>
#include <QVBoxLayout>

#include "textdiff.h"
#include "theme.h"

namespace
{
QString stateText(AiChange::State s)
{
    switch (s) {
    case AiChange::Waiting:
        return ChangeReview::tr("waiting");
    case AiChange::Accepted:
        return ChangeReview::tr("accepted");
    case AiChange::Declined:
        return ChangeReview::tr("declined");
    case AiChange::Undone:
        return ChangeReview::tr("undone");
    default:
        return ChangeReview::tr("failed");
    }
}
} // namespace

ChangeReview::ChangeReview(QWidget *parent) : QWidget(parent)
{
    setObjectName("changeReview");
    list_ = new QListWidget;
    list_->setToolTip(tr("The changes AI programs asked for, newest last."));
    connect(list_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && row < changes_.size()) {
            show(changes_[row].id);
        }
    });

    title_ = new QLabel;
    title_->setTextFormat(Qt::PlainText); // the program's and file's names are its own words
    title_->setWordWrap(true);
    QFont f = title_->font();
    f.setBold(true);
    title_->setFont(f);
    why_ = new QLabel;
    why_->setTextFormat(Qt::PlainText);
    why_->setWordWrap(true);
    diff_ = new QPlainTextEdit;
    diff_->setReadOnly(true);
    diff_->setLineWrapMode(QPlainTextEdit::NoWrap);
    diff_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));

    comment_ = new QLineEdit;
    comment_->setPlaceholderText(tr("Tell the AI why, if you decline (optional)"));
    decline_ = new QPushButton(tr("Decline"));
    decline_->setObjectName("decline");
    accept_ = new QPushButton(tr("Accept"));
    accept_->setObjectName("accept");
    all_ = new QPushButton(tr("Accept All"));
    all_->setObjectName("acceptAll");
    undo_ = new QPushButton(tr("Undo This Change"));
    undo_->setObjectName("undo");
    state_ = new QLabel;
    state_->setTextFormat(Qt::PlainText);
    state_->setWordWrap(true);
    ask_ = new QCheckBox(tr("Ask before AI programs change this project's files"));
    ask_->setToolTip(tr("Off: their changes are made at once, and listed here to undo."));
    ask_->setChecked(true);
    connect(accept_, &QPushButton::clicked, this,
            [this]() { emit decided(shown_, true, QString()); });
    connect(decline_, &QPushButton::clicked, this, [this]() {
        QString said = comment_->text().trimmed();
        comment_->clear();
        emit decided(shown_, false, said);
    });
    connect(all_, &QPushButton::clicked, this, &ChangeReview::acceptAll);
    connect(undo_, &QPushButton::clicked, this, [this]() { emit undoRequested(shown_); });
    connect(ask_, &QCheckBox::toggled, this, &ChangeReview::askChanged);

    auto *row = new QHBoxLayout;
    row->addWidget(state_, 1);
    row->addWidget(comment_, 1);
    row->addWidget(decline_);
    row->addWidget(accept_);
    row->addWidget(all_);
    row->addWidget(undo_);
    auto *right = new QWidget;
    auto *rl = new QVBoxLayout(right);
    rl->addWidget(title_);
    rl->addWidget(why_);
    rl->addWidget(diff_, 1);
    rl->addLayout(row);
    rl->addWidget(ask_);
    auto *split = new QSplitter;
    split->addWidget(list_);
    split->addWidget(right);
    split->setStretchFactor(1, 1);
    split->setSizes({190, 700});
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(split);
    setFocusProxy(diff_); // never a button: a key typed as this opens must decide nothing
    connect(Theme::instance(), &Theme::changed, this, [this]() { show(shown_); });
}

const AiChange *ChangeReview::find(int id) const
{
    for (const AiChange &c : changes_) {
        if (c.id == id) {
            return &c;
        }
    }
    return nullptr;
}

void ChangeReview::setAsk(bool ask)
{
    QSignalBlocker b(ask_);
    ask_->setChecked(ask);
}

void ChangeReview::setChanges(const QList<AiChange> &changes, int select)
{
    changes_ = changes;
    const AiChange *now = find(select ? select : shown_);
    int want = now ? now->id : 0;
    if (!select && (!now || now->state != AiChange::Waiting)) {
        for (const AiChange &c : changes_) { // one that waits comes first
            if (c.state == AiChange::Waiting) {
                want = c.id;
                break;
            }
        }
    }
    if (!want && !changes_.isEmpty()) {
        want = changes_.last().id;
    }
    QSignalBlocker b(list_);
    list_->clear();
    for (const AiChange &c : changes_) {
        auto *it = new QListWidgetItem(QString("%1\n%2").arg(c.rel, stateText(c.state)), list_);
        it->setIcon(Theme::icon(c.state == AiChange::Accepted  ? Theme::Check
                                : c.state == AiChange::Failed  ? Theme::Problem
                                : c.state == AiChange::Waiting ? Theme::Warning
                                                               : Theme::Info));
    }
    show(want);
}

void ChangeReview::show(int id)
{
    const AiChange *c = find(id);
    shown_ = c ? id : 0;
    int waiting = 0;
    for (int i = 0; i < changes_.size(); i++) {
        waiting += changes_[i].state == AiChange::Waiting;
        if (changes_[i].id == id) {
            QSignalBlocker b(list_);
            list_->setCurrentRow(i);
        }
    }
    bool open = c && c->state == AiChange::Waiting;
    accept_->setVisible(open);
    decline_->setVisible(open);
    comment_->setVisible(open);
    all_->setVisible(open && waiting > 1);
    all_->setText(tr("Accept All (%1)").arg(waiting));
    undo_->setVisible(c && c->state == AiChange::Accepted);
    state_->setVisible(c && !open);
    diff_->clear();
    diff_->setExtraSelections({});
    if (!c) {
        title_->setText(tr("AI programs have changed nothing yet."));
        why_->clear();
        return;
    }
    QString size = c->isNew ? QString("(+%1)").arg(c->added)
                            : QString("(+%1 −%2)").arg(c->added).arg(c->removed);
    title_->setText((open
                         ? c->isNew ? tr("%1 wants to add %2  %3") : tr("%1 wants to change %2  %3")
                     : c->isNew ? tr("%1: new file %2  %3")
                                : tr("%1: %2  %3"))
                        .arg(c->who, c->rel, size)); // one arg(): a name may hold a "%1"
    why_->setText(c->why);
    why_->setVisible(!c->why.isEmpty());
    QString st = stateText(c->state);
    st[0] = st[0].toUpper();
    state_->setText(c->note.isEmpty() ? st + "." : st + ": " + c->note);

    QList<DiffLine> hunks =
        diffHunks(c->isNew ? diffLines(QString(), c->after) : diffLines(c->before, c->after), 4);
    if (c->isNew && !hunks.isEmpty() && hunks.first().kind == DiffLine::Removed) {
        hunks.removeFirst(); // the empty text's one empty line
    }
    QStringList text;
    for (const DiffLine &d : hunks) {
        int n = d.newLine ? d.newLine : d.oldLine;
        const char *mark = d.kind == DiffLine::Added     ? "+"
                           : d.kind == DiffLine::Removed ? "-"
                                                         : " ";
        text << (n ? QString("%1 %2 %3").arg(n, 5).arg(mark, d.text) : QString("      ..."));
    }
    diff_->setPlainText(text.join('\n'));
    QColor add(60, 170, 80, 60), rem(220, 70, 70, 60);
    QList<QTextEdit::ExtraSelection> marks;
    QTextBlock b = diff_->document()->begin();
    for (int i = 0; i < hunks.size() && b.isValid(); i++, b = b.next()) {
        if (hunks[i].kind == DiffLine::Same) {
            continue;
        }
        QTextEdit::ExtraSelection s;
        s.cursor = QTextCursor(b);
        s.format.setBackground(hunks[i].kind == DiffLine::Added ? add : rem);
        s.format.setProperty(QTextFormat::FullWidthSelection, true);
        marks << s;
    }
    diff_->setExtraSelections(marks);
}
