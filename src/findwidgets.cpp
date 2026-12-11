// findwidgets.cpp — see findwidgets.h.
#include "findwidgets.h"

#include <QApplication>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTextBlock>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>

#include "codeeditor.h"
#include "theme.h"

// ---- SearchToggles ----------------------------------------------------------------------

SearchToggles::SearchToggles(QWidget *parent) : QWidget(parent)
{
    auto make = [this](const QString &text, const QString &tip) {
        auto *b = new QToolButton(this);
        b->setText(text);
        b->setToolTip(tip);
        b->setCheckable(true);
        b->setAutoRaise(true);
        b->setMinimumWidth(28);
        connect(b, &QToolButton::toggled, this, &SearchToggles::changed);
        return b;
    };
    case_ = make("Aa", tr("Match case"));
    word_ = make("ab|", tr("Whole words only"));
    regex_ = make(".*", tr("Regular expression (in Replace, \\1 is the first group)"));
    auto *l = new QHBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);
    l->addWidget(case_);
    l->addWidget(word_);
    l->addWidget(regex_);
}

SearchOptions SearchToggles::options() const
{
    return {case_->isChecked(), word_->isChecked(), regex_->isChecked()};
}

void SearchToggles::setOptions(const SearchOptions &o)
{
    case_->setChecked(o.caseSensitive);
    word_->setChecked(o.wholeWord);
    regex_->setChecked(o.regex);
}

namespace
{
QToolButton *tool(QWidget *parent, const QString &text, const QString &tip)
{
    auto *b = new QToolButton(parent);
    b->setText(text);
    b->setToolTip(tip);
    b->setAutoRaise(true);
    return b;
}

void markBad(QLineEdit *e, bool bad)
{
    QPalette p = e->palette();
    p.setColor(QPalette::Text,
               bad ? Theme::errorColor() : QApplication::palette().color(QPalette::Text));
    e->setPalette(p);
}
} // namespace

// ---- FindBar ------------------------------------------------------------------------------

FindBar::FindBar(QWidget *parent) : QWidget(parent)
{
    query_ = new QLineEdit(this);
    query_->setPlaceholderText(tr("Find"));
    query_->setClearButtonEnabled(true);
    replace_ = new QLineEdit(this);
    replace_->setPlaceholderText(tr("Replace with"));
    toggles_ = new SearchToggles(this);
    count_ = new QLabel(this);
    count_->setMinimumWidth(90);
    auto *prev = tool(this, QString::fromUtf8("↑"), tr("The match before (Shift+F3, Shift+Enter)"));
    auto *next = tool(this, QString::fromUtf8("↓"), tr("The next match (F3, Enter)"));
    auto *closeB = tool(this, QString::fromUtf8("✕"), tr("Close (Esc)"));
    auto *one = new QPushButton(tr("Replace"), this);
    auto *all = new QPushButton(tr("Replace All"), this);

    auto *row1 = new QHBoxLayout;
    row1->setSpacing(4);
    row1->addWidget(query_, 1);
    row1->addWidget(toggles_);
    row1->addWidget(count_);
    row1->addWidget(prev);
    row1->addWidget(next);
    row1->addWidget(closeB);
    replaceRow_ = new QWidget(this);
    auto *row2 = new QHBoxLayout(replaceRow_);
    row2->setContentsMargins(0, 0, 0, 0);
    row2->setSpacing(4);
    row2->addWidget(replace_, 1);
    row2->addWidget(one);
    row2->addWidget(all);
    row2->addSpacing(prev->sizeHint().width() * 3 + 8);
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(6, 3, 6, 3);
    lay->setSpacing(3);
    lay->addLayout(row1);
    lay->addWidget(replaceRow_);

    connect(query_, &QLineEdit::textChanged, this, [this]() {
        refresh();
        if (ed_ && pattern(true).isValid()) { // as you type: from where the match starts
            QTextCursor c = ed_->textCursor();
            c.setPosition(c.selectionStart());
            ed_->setTextCursor(c);
            find();
        }
    });
    connect(query_, &QLineEdit::returnPressed, this,
            [this]() { find(QApplication::keyboardModifiers() & Qt::ShiftModifier); });
    connect(replace_, &QLineEdit::returnPressed, this, &FindBar::replaceOne);
    connect(toggles_, &SearchToggles::changed, this, &FindBar::refresh);
    connect(prev, &QToolButton::clicked, this, [this]() { find(true); });
    connect(next, &QToolButton::clicked, this, [this]() { find(false); });
    connect(closeB, &QToolButton::clicked, this, &FindBar::close);
    connect(one, &QPushButton::clicked, this, &FindBar::replaceOne);
    connect(all, &QPushButton::clicked, this, &FindBar::replaceAll);
    hide();
}

void FindBar::setEditor(CodeEditor *ed)
{
    if (ed_ == ed) {
        return;
    }
    if (ed_) {
        ed_->setSearchHighlight(QRegularExpression());
        disconnect(ed_, nullptr, this, nullptr);
    }
    ed_ = ed;
    if (ed_) {
        connect(ed_, &QObject::destroyed, this, [this]() { ed_ = nullptr; });
        connect(ed_, &QPlainTextEdit::textChanged, this, [this]() {
            if (isVisible()) {
                count_->setText(countText());
            }
        });
    }
    if (isVisible()) {
        refresh();
    }
}

void FindBar::open(bool replace)
{
    replaceRow_->setVisible(replace);
    show();
    if (ed_) {
        QTextCursor c = ed_->textCursor();
        QString sel = c.selectedText();
        if (sel.isEmpty()) {
            c.select(QTextCursor::WordUnderCursor);
            sel = c.selectedText();
        }
        if (!sel.isEmpty() && !sel.contains(QChar::ParagraphSeparator)) {
            query_->setText(toggles_->options().regex ? QRegularExpression::escape(sel) : sel);
        }
    }
    query_->setFocus();
    query_->selectAll();
    refresh();
}

void FindBar::close()
{
    hide();
    if (ed_) {
        ed_->setSearchHighlight(QRegularExpression());
        ed_->setFocus();
    }
}

QRegularExpression FindBar::pattern(bool quiet)
{
    QString err;
    QRegularExpression re = searchPattern(query_->text(), toggles_->options(), &err);
    markBad(query_, !err.isEmpty());
    if (!err.isEmpty() && !quiet) {
        count_->setText(tr("bad pattern"));
    }
    return err.isEmpty() ? re : QRegularExpression();
}

QString FindBar::countText() const
{
    if (!ed_ || query_->text().isEmpty()) {
        return QString();
    }
    QRegularExpression re = searchPattern(query_->text(), toggles_->options());
    if (!re.isValid()) {
        return tr("bad pattern");
    }
    QList<SearchHit> hits = searchText(QString(), ed_->toPlainText(), re, 10000);
    if (hits.isEmpty()) {
        return tr("no matches");
    }
    // which one the cursor's selection is
    QTextCursor c = ed_->textCursor();
    int at = -1;
    for (int i = 0; i < hits.size(); i++) {
        QTextBlock b = ed_->document()->findBlockByNumber(hits[i].line - 1);
        if (b.position() + hits[i].col == c.selectionStart() &&
            hits[i].length == c.selectionEnd() - c.selectionStart()) {
            at = i;
            break;
        }
    }
    return at >= 0 ? tr("%1 of %2").arg(at + 1).arg(hits.size())
                   : (hits.size() == 1 ? tr("1 match") : tr("%1 matches").arg(hits.size()));
}

void FindBar::refresh()
{
    if (!ed_) {
        count_->clear();
        return;
    }
    QRegularExpression re = pattern();
    ed_->setSearchHighlight(re);
    if (re.isValid() || query_->text().isEmpty()) {
        count_->setText(countText());
    }
}

bool FindBar::find(bool backwards)
{
    if (!ed_) {
        return false;
    }
    QRegularExpression re = pattern();
    if (!re.isValid() || query_->text().isEmpty()) {
        return false;
    }
    QTextDocument::FindFlags fl;
    if (backwards) {
        fl |= QTextDocument::FindBackward;
    }
    QTextCursor from = ed_->textCursor();
    QTextCursor c = ed_->document()->find(re, from, fl);
    if (c.isNull()) { // wrap around
        QTextCursor edge(ed_->document());
        edge.movePosition(backwards ? QTextCursor::End : QTextCursor::Start);
        c = ed_->document()->find(re, edge, fl);
    }
    if (c.isNull() || !c.hasSelection()) {
        count_->setText(tr("no matches"));
        return false;
    }
    ed_->setTextCursor(c);
    ed_->centerCursor();
    count_->setText(countText());
    return true;
}

void FindBar::replaceOne()
{
    if (!ed_) {
        return;
    }
    QRegularExpression re = pattern();
    if (!re.isValid() || query_->text().isEmpty()) {
        return;
    }
    QTextCursor c = ed_->textCursor();
    QString sel = c.selectedText();
    auto m = re.match(sel);
    if (c.hasSelection() && m.hasMatch() && m.capturedStart() == 0 &&
        m.capturedLength() == sel.size()) {
        c.insertText(::replaceAll(sel, re, replace_->text(), toggles_->options().regex));
        ed_->setTextCursor(c);
    }
    find();
}

int FindBar::replaceAll()
{
    if (!ed_) {
        return 0;
    }
    QRegularExpression re = pattern();
    if (!re.isValid() || query_->text().isEmpty()) {
        return 0;
    }
    int n = 0;
    QString text =
        ::replaceAll(ed_->toPlainText(), re, replace_->text(), toggles_->options().regex, &n);
    if (n > 0) {
        QTextCursor c(ed_->document()); // one step for Undo
        c.beginEditBlock();
        c.select(QTextCursor::Document);
        c.insertText(text);
        c.endEditBlock();
    }
    count_->setText(n == 1 ? tr("1 replaced") : tr("%1 replaced").arg(n));
    ed_->setSearchHighlight(re);
    return n;
}

void FindBar::keyPressEvent(QKeyEvent *e)
{
    if (e->key() == Qt::Key_Escape) {
        close();
        return;
    }
    QWidget::keyPressEvent(e);
}

// ---- SearchPanel ----------------------------------------------------------------------------

SearchPanel::SearchPanel(QWidget *parent) : QWidget(parent)
{
    query_ = new QLineEdit(this);
    query_->setPlaceholderText(tr("Find in the project's files"));
    query_->setClearButtonEnabled(true);
    replace_ = new QLineEdit(this);
    replace_->setPlaceholderText(tr("Replace with"));
    toggles_ = new SearchToggles(this);
    replaceAll_ = new QPushButton(tr("Replace All"), this);
    replaceAll_->setToolTip(
        tr("Replace every match below, in every file (open files can be undone in "
           "their editors)"));
    status_ = new QLabel(this);
    results_ = new QTreeWidget(this);
    results_->setHeaderHidden(true);
    results_->setUniformRowHeights(true);
    results_->setToolTip(tr("Click a match to go to it."));
    timer_ = new QTimer(this);
    timer_->setSingleShot(true);
    timer_->setInterval(250);

    auto *row1 = new QHBoxLayout;
    row1->setSpacing(4);
    row1->addWidget(query_, 1);
    row1->addWidget(toggles_);
    auto *row2 = new QHBoxLayout;
    row2->setSpacing(4);
    row2->addWidget(replace_, 1);
    row2->addWidget(replaceAll_);
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(4, 4, 4, 2);
    lay->setSpacing(3);
    lay->addLayout(row1);
    lay->addLayout(row2);
    lay->addWidget(status_);
    lay->addWidget(results_, 1);

    connect(query_, &QLineEdit::textChanged, timer_, qOverload<>(&QTimer::start));
    connect(query_, &QLineEdit::returnPressed, this, &SearchPanel::search);
    connect(toggles_, &SearchToggles::changed, this, &SearchPanel::search);
    connect(timer_, &QTimer::timeout, this, &SearchPanel::search);
    connect(replaceAll_, &QPushButton::clicked, this, &SearchPanel::replaceAll);
    auto go = [this](QTreeWidgetItem *it) {
        int i = it->data(0, Qt::UserRole).toInt();
        if (it->parent() && i >= 0 && i < hits_.size()) {
            const SearchHit &h = hits_[i];
            emit openHit(h.rel, h.line, h.col, h.length);
        }
    };
    connect(results_, &QTreeWidget::itemClicked, this, go);
    connect(results_, &QTreeWidget::itemActivated, this, go);
    replaceAll_->setEnabled(false);
}

void SearchPanel::setRoot(const QString &dir)
{
    root_ = dir;
    hits_.clear();
    results_->clear();
    status_->clear();
    replaceAll_->setEnabled(false);
}

void SearchPanel::focusQuery(const QString &text)
{
    if (!text.isEmpty()) {
        query_->setText(text);
    }
    query_->setFocus();
    query_->selectAll();
    search();
}

void SearchPanel::search()
{
    timer_->stop();
    hits_.clear();
    results_->clear();
    replaceAll_->setEnabled(false);
    if (root_.isEmpty() || query_->text().isEmpty()) {
        status_->setText(root_.isEmpty() ? tr("Open a project to search it.") : QString());
        markBad(query_, false);
        return;
    }
    QString err;
    QRegularExpression re = searchPattern(query_->text(), toggles_->options(), &err);
    markBad(query_, !err.isEmpty());
    if (!err.isEmpty()) {
        status_->setText(tr("Not a regular expression: %1").arg(err));
        return;
    }
    const int kMax = 2000;
    int files = 0;
    QFont bold = results_->font();
    bold.setBold(true);
    for (const QString &rel : searchableFiles(root_)) {
        QString text = openText_ ? openText_(rel) : QString();
        if (text.isNull()) {
            QFile f(root_ + "/" + rel);
            if (!f.open(QIODevice::ReadOnly)) {
                continue;
            }
            text = QString::fromUtf8(f.readAll());
        }
        QList<SearchHit> hits = searchText(rel, text, re, kMax - int(hits_.size()));
        if (hits.isEmpty()) {
            continue;
        }
        files++;
        auto *fileItem =
            new QTreeWidgetItem(results_, {QString("%1  (%2)").arg(rel).arg(hits.size())});
        fileItem->setFont(0, bold);
        fileItem->setData(0, Qt::UserRole, -1);
        fileItem->setIcon(0, Theme::icon(Theme::FileText));
        for (const SearchHit &h : hits) {
            QString line = h.text;
            int col = h.col;
            int cut = qMax(0, col - 40); // long lines: around the match
            QString shown =
                (cut > 0 ? QString::fromUtf8("…") : QString()) + line.mid(cut, 160).trimmed();
            auto *it = new QTreeWidgetItem(fileItem, {QString("%1:  %2").arg(h.line).arg(shown)});
            it->setData(0, Qt::UserRole, int(hits_.size()));
            it->setToolTip(0, line.trimmed());
            hits_ << h;
        }
        fileItem->setExpanded(true);
        if (hits_.size() >= kMax) {
            break;
        }
    }
    if (hits_.isEmpty()) {
        status_->setText(tr("No matches."));
    } else {
        QString n = hits_.size() == 1 ? tr("1 match") : tr("%1 matches").arg(hits_.size());
        status_->setText(
            files == 1 ? tr("%1 in 1 file").arg(n)
                       : tr("%1 in %2 files").arg(n).arg(files) +
                             (hits_.size() >= kMax ? tr(" (the first %1)").arg(kMax) : QString()));
    }
    replaceAll_->setEnabled(!hits_.isEmpty() && writer_);
}

int SearchPanel::replaceAll()
{
    if (hits_.isEmpty() || !writer_) {
        return 0;
    }
    QRegularExpression re = searchPattern(query_->text(), toggles_->options());
    QStringList files;
    for (const SearchHit &h : hits_) {
        if (!files.contains(h.rel)) {
            files << h.rel;
        }
    }
    int total = 0;
    for (const QString &rel : files) {
        QString text = openText_ ? openText_(rel) : QString();
        if (text.isNull()) {
            QFile f(root_ + "/" + rel);
            if (!f.open(QIODevice::ReadOnly)) {
                continue;
            }
            text = QString::fromUtf8(f.readAll());
        }
        int n = 0;
        QString out = ::replaceAll(text, re, replace_->text(), toggles_->options().regex, &n);
        if (n > 0 && writer_(rel, out)) {
            total += n;
        }
    }
    search();
    status_->setText(tr("Replaced %1 in %2 files.").arg(total).arg(files.size()));
    return total;
}

// ---- CommandPalette ---------------------------------------------------------------------------

CommandPalette::CommandPalette(QWidget *parent)
    : QDialog(parent, Qt::Popup | Qt::FramelessWindowHint)
{
    filter_ = new QLineEdit(this);
    filter_->setPlaceholderText(
        tr("Type a file's name; > for commands; : and a number for a line"));
    list_ = new QListWidget(this);
    list_->setUniformItemSizes(true);
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(6, 6, 6, 6);
    lay->setSpacing(4);
    lay->addWidget(filter_);
    lay->addWidget(list_);
    connect(filter_, &QLineEdit::textChanged, this, &CommandPalette::fill);
    connect(filter_, &QLineEdit::returnPressed, this, &CommandPalette::runChosen);
    connect(list_, &QListWidget::itemActivated, this, &CommandPalette::runChosen);
    filter_->installEventFilter(this);
    setFixedWidth(560);
}

void CommandPalette::popup(const QString &start)
{
    if (QWidget *p = parentWidget()) {
        QPoint top = p->mapToGlobal(QPoint((p->width() - width()) / 2, 60));
        move(top);
    }
    filter_->setText(start);
    fill();
    show();
    raise();
    activateWindow();
    filter_->setFocus();
    filter_->setCursorPosition(int(filter_->text().size()));
}

void CommandPalette::fill()
{
    list_->clear();
    shown_.clear();
    QString f = filter_->text();
    if (f.startsWith(':')) { // a line
        bool ok = false;
        int line = f.mid(1).trimmed().toInt(&ok);
        if (ok && line > 0) {
            auto *it = new QListWidgetItem(tr("Go to line %1").arg(line), list_);
            Q_UNUSED(it);
            shown_ << -1;
        }
        list_->setCurrentRow(0);
        fitHeight();
        return;
    }
    const bool commands = f.startsWith('>');
    const QString needle = commands ? f.mid(1).trimmed() : f.trimmed();
    QList<QPair<int, int>> scored; // score, index
    for (int i = 0; i < entries_.size(); i++) {
        if (entries_[i].command != commands) {
            continue;
        }
        int s = fuzzyScore(needle, entries_[i].text);
        if (s >= 0) {
            scored << qMakePair(s, i);
        }
    }
    std::stable_sort(scored.begin(), scored.end(),
                     [](const auto &a, const auto &b) { return a.first > b.first; });
    for (const auto &s : scored) {
        const Entry &e = entries_[s.second];
        auto *it =
            new QListWidgetItem(e.detail.isEmpty() ? e.text : e.text + "    " + e.detail, list_);
        it->setToolTip(e.detail);
        shown_ << s.second;
        if (list_->count() >= 200) {
            break;
        }
    }
    list_->setCurrentRow(0);
    fitHeight();
}

void CommandPalette::fitHeight()
{
    int rows = qBound(1, list_->count(), 12);
    int rowH = list_->count() ? list_->sizeHintForRow(0) : list_->fontMetrics().height() + 4;
    list_->setFixedHeight(rows * rowH + 2 * list_->frameWidth() + 4);
    adjustSize();
}

bool CommandPalette::runChosen()
{
    int row = list_->currentRow();
    if (row < 0 || row >= shown_.size()) {
        return false;
    }
    int i = shown_[row];
    hide();
    if (i < 0) {
        if (goToLine_) {
            goToLine_(filter_->text().mid(1).trimmed().toInt());
        }
        return true;
    }
    std::function<void()> run = entries_[i].run; // the entries may be replaced by it
    if (run) {
        run();
    }
    return true;
}

bool CommandPalette::eventFilter(QObject *o, QEvent *e)
{
    if (o == filter_ && e->type() == QEvent::KeyPress) {
        auto *k = static_cast<QKeyEvent *>(e);
        int row = list_->currentRow(), n = list_->count();
        if (k->key() == Qt::Key_Down && n) {
            list_->setCurrentRow((row + 1) % n);
            return true;
        }
        if (k->key() == Qt::Key_Up && n) {
            list_->setCurrentRow((row - 1 + n) % n);
            return true;
        }
        if (k->key() == Qt::Key_Escape) {
            hide();
            return true;
        }
    }
    return QDialog::eventFilter(o, e);
}
