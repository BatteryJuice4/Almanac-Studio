// codeeditor.cpp — the editor Studio shows for each file of a project.
#include "codeeditor.h"
#include "plugins.h"

#include <QAbstractItemView>
#include <QCompleter>
#include <QFile>
#include <QFontDatabase>
#include <QPainter>
#include <QScrollBar>
#include <QStandardItemModel>
#include <QStringListModel>
#include <QTextBlock>
#include <QTimer>
#include <QMouseEvent>
#include <QRegularExpression>
#include <QToolTip>
#include <QContextMenuEvent>
#include <QHelpEvent>
#include <QMenu>
#include <QScopedPointer>
#include <QCursor>
#include <QPointer>

#include "codehighlighter.h"
#include "luahighlighter.h"
#include "textdiff.h"
#include "theme.h"

namespace
{
QStringList g_api;

// A breakpoint rides on its line's block, so it moves with edits above it. (The block
// state belongs to the highlighter.)
struct BreakMark : QTextBlockUserData {};

class Gutter : public QWidget
{
  public:
    explicit Gutter(CodeEditor *e) : QWidget(e), editor_(e) {}
    QSize sizeHint() const override
    {
        return {editor_->lineNumberWidth(), 0};
    }

  protected:
    void paintEvent(QPaintEvent *e) override
    {
        editor_->paintLineNumbers(e);
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        editor_->gutterClicked(e->position().toPoint().y());
    }

  private:
    CodeEditor *editor_;
};
} // namespace

// Highlighting in the theme's colours (made again when the theme changes).
void CodeEditor::makeHighlighter()
{
    delete highlighter_;
    highlighter_ = nullptr;
    if (path_.endsWith(".c") || path_.endsWith(".h")) {
        highlighter_ = new CodeHighlighter(document(), CodeHighlighter::Lang::C);
    } else if (path_.endsWith(".rs")) {
        highlighter_ = new CodeHighlighter(document(), CodeHighlighter::Lang::Rust);
    } else if (path_.endsWith(".lua")) {
        highlighter_ = new LuaHighlighter(document());
    }
}

static bool g_pluginCode = false;

void CodeEditor::setPluginCode(bool on)
{
    g_pluginCode = on;
}

void CodeEditor::setApiNames(const QStringList &names)
{
    g_api = names;
}

const QStringList &CodeEditor::apiNames()
{
    return g_api;
}

CodeEditor::CodeEditor(const QString &path, QWidget *parent)
    : QPlainTextEdit(parent), path_(path), gutter_(new Gutter(this))
{
    QFont f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    setFont(f);
    setLineWrapMode(NoWrap);
    setTabStopDistance(fontMetrics().horizontalAdvance(' ') * 2);
    if (path.endsWith(".rs")) {
        setTabStopDistance(fontMetrics().horizontalAdvance(' ') * 4);
    }
    makeHighlighter();
    connect(Theme::instance(), &Theme::changed, this, [this]() {
        makeHighlighter();
        updateSelections();
        gutter_->update();
    });
    if (path.endsWith(".lua")) {
        QStringList words = g_pluginCode ? pluginApiNames() : g_api;
        completer_ = new QCompleter(new QStringListModel(words, this), this);
        completer_->setWidget(this);
        completer_->setCaseSensitivity(Qt::CaseSensitive);
        completer_->setCompletionMode(QCompleter::PopupCompletion);
        connect(completer_, qOverload<const QString &>(&QCompleter::activated), this,
                [this](const QString &word) {
                    QTextCursor c = textCursor();
                    int typed = completer_->completionPrefix().size();
                    c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, typed);
                    c.insertText(word);
                    setTextCursor(c);
                });
    }
    connect(this, &QPlainTextEdit::blockCountChanged, this,
            [this]() { setViewportMargins(lineNumberWidth(), 0, 0, 0); });
    connect(this, &QPlainTextEdit::updateRequest, this, [this](const QRect &r, int dy) {
        if (dy) {
            gutter_->scroll(0, dy);
        } else {
            gutter_->update(0, r.y(), gutter_->width(), r.height());
        }
    });
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, &CodeEditor::updateSelections);
    setViewportMargins(lineNumberWidth(), 0, 0, 0);
    updateSelections();
}

bool CodeEditor::load(QString *error)
{
    QFile f(path_);
    if (!f.open(QIODevice::ReadOnly)) {
        *error = tr("Cannot open %1.").arg(path_);
        return false;
    }
    setPlainText(QString::fromUtf8(f.readAll()));
    document()->setModified(false);
    return true;
}

bool CodeEditor::save(QString *error)
{
    QFile f(path_);
    QByteArray data = toPlainText().toUtf8();
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(data) != data.size()) {
        *error = tr("Cannot save %1.").arg(path_);
        return false;
    }
    document()->setModified(false);
    emit saved();
    return true;
}

int CodeEditor::lineNumberWidth() const
{
    int digits = QString::number(qMax(1, blockCount())).size();
    return 24 + fontMetrics().horizontalAdvance('9') * qMax(3, digits); // room for a dot
}

QList<int> CodeEditor::breakpoints() const
{
    QList<int> out;
    for (QTextBlock b = document()->begin(); b.isValid(); b = b.next()) {
        if (dynamic_cast<BreakMark *>(b.userData())) {
            out << b.blockNumber() + 1;
        }
    }
    return out;
}

void CodeEditor::setBreakpoints(const QList<int> &lines)
{
    for (QTextBlock b = document()->begin(); b.isValid(); b = b.next()) {
        bool on = lines.contains(b.blockNumber() + 1);
        if (on != (dynamic_cast<BreakMark *>(b.userData()) != nullptr)) {
            b.setUserData(on ? new BreakMark : nullptr);
        }
    }
    gutter_->update();
}

void CodeEditor::gutterClicked(int y)
{
    if (!path_.endsWith(".lua")) {
        return;
    }
    QTextBlock b = cursorForPosition(QPoint(0, y)).block();
    if (!b.isValid()) {
        return;
    }
    bool on = !dynamic_cast<BreakMark *>(b.userData());
    b.setUserData(on ? new BreakMark : nullptr);
    gutter_->update();
    emit breakpointToggled(b.blockNumber() + 1, on);
}

QString CodeEditor::callAtCursor() const
{
    QTextCursor c = textCursor();
    QString line = c.block().text();
    int at = c.positionInBlock();
    static const QRegularExpression call(R"(\b(pda|app)\s*\.\s*([A-Za-z_][A-Za-z0-9_]*))");
    for (auto it = call.globalMatch(line); it.hasNext();) {
        QRegularExpressionMatch m = it.next();
        if (at >= m.capturedStart() && at <= m.capturedEnd()) {
            return m.captured(1) + "." + m.captured(2);
        }
    }
    static const QRegularExpression plugin(R"(\b(studio|test)(\.[a-z_]+)+)");
    for (auto it = plugin.globalMatch(line); g_pluginCode && it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        if (at >= m.capturedStart() && at <= m.capturedEnd()) {
            return m.captured(0);
        }
    }
    return QString();
}

void CodeEditor::markExecution(int line)
{
    execLine_ = line;
    updateSelections();
    gutter_->update();
}

void CodeEditor::resizeEvent(QResizeEvent *e)
{
    QPlainTextEdit::resizeEvent(e);
    QRect cr = contentsRect();
    gutter_->setGeometry(cr.left(), cr.top(), lineNumberWidth(), cr.height());
}

void CodeEditor::paintLineNumbers(QPaintEvent *e)
{
    QPainter p(gutter_);
    p.fillRect(e->rect(), palette().alternateBase());
    QTextBlock b = firstVisibleBlock();
    int top = qRound(blockBoundingGeometry(b).translated(contentOffset()).top());
    while (b.isValid() && top <= e->rect().bottom()) {
        int h = qRound(blockBoundingRect(b).height());
        int line = b.blockNumber() + 1;
        if (b.isVisible()) {
            if (dynamic_cast<BreakMark *>(b.userData())) {
                p.setRenderHint(QPainter::Antialiasing);
                p.setPen(Qt::NoPen);
                p.setBrush(Theme::errorColor());
                int d = qMin(h - 4, 10);
                p.drawEllipse(QRect(4, top + (h - d) / 2, d, d));
                p.setRenderHint(QPainter::Antialiasing, false);
            }
            if (line == execLine_) {
                p.setPen(Qt::NoPen);
                p.setBrush(Theme::warningColor());
                QPolygon arrow;
                int cy = top + h / 2;
                arrow << QPoint(6, cy - 5) << QPoint(14, cy) << QPoint(6, cy + 5);
                p.drawPolygon(arrow);
            }
            if (line == errorLine_) {
                p.fillRect(0, top, gutter_->width(), h, QColor(220, 60, 60));
                p.setPen(Qt::white);
            } else {
                p.setPen(palette().placeholderText().color());
            }
            if (int m = marks_.value(line)) {
                const int x = gutter_->width() - 3;
                if (m & (Added | Changed)) {
                    p.fillRect(x, top, 3, h, m & Changed ? Theme::accent() : QColor(70, 165, 80));
                }
                if (m & Removed) { // between this line and the one above
                    p.save();
                    p.setPen(Qt::NoPen);
                    p.setBrush(Theme::errorColor());
                    p.drawPolygon(QPolygon({QPoint(x - 3, top), QPoint(x + 3, top - 4), QPoint(x + 3, top + 4)}));
                    p.restore();
                }
            }
            p.drawText(0, top, gutter_->width() - 6, h, Qt::AlignRight | Qt::AlignVCenter,
                       QString::number(line));
        }
        b = b.next();
        top += h;
    }
}

void CodeEditor::setCommittedText(const QString &text)
{
    if (text == committed_ && text.isNull() == committed_.isNull()) {
        return;
    }
    committed_ = text;
    if (!marksTimer_) {
        marksTimer_ = new QTimer(this);
        marksTimer_->setSingleShot(true);
        marksTimer_->setInterval(250);
        connect(marksTimer_, &QTimer::timeout, this, &CodeEditor::updateMarks);
        connect(this, &QPlainTextEdit::textChanged, marksTimer_, qOverload<>(&QTimer::start));
    }
    updateMarks();
}

void CodeEditor::updateMarks()
{
    marks_.clear();
    if (!committed_.isNull()) {
        QList<int> added; // of the group of changed lines being read
        int removed = 0, last = 0;
        auto close = [&](int next) { // as many as were removed are changed, the rest new
            for (int i = 0; i < added.size(); i++) {
                marks_[added[i]] |= i < removed ? Changed : Added;
            }
            if (removed > added.size()) {
                marks_[qMax(1, next)] |= Removed;
            }
            added.clear();
            removed = 0;
        };
        for (const DiffLine &l : diffLines(committed_, toPlainText())) {
            if (l.kind == DiffLine::Removed) {
                removed++;
                continue;
            }
            last = l.newLine;
            if (l.kind == DiffLine::Added) {
                added << l.newLine;
            } else {
                close(l.newLine);
            }
        }
        close(last);
    }
    gutter_->update();
}

void CodeEditor::goToLine(int line)
{
    QTextBlock b = document()->findBlockByNumber(qMax(0, line - 1));
    QTextCursor c(b);
    setTextCursor(c);
    centerCursor();
    setFocus();
}

void CodeEditor::markError(int line, const QString &message)
{
    errorLine_ = line;
    errorMessage_ = message;
    updateSelections();
    gutter_->update();
    if (line > 0) {
        setToolTip(tr("Line %1: %2").arg(line).arg(message));
    } else {
        setToolTip(QString());
    }
}

void CodeEditor::setSearchHighlight(const QRegularExpression &re)
{
    search_ = re;
    updateSelections();
}

void CodeEditor::updateSelections()
{
    QList<QTextEdit::ExtraSelection> sel;
    QTextEdit::ExtraSelection cur;
    cur.format.setBackground(palette().alternateBase());
    cur.format.setProperty(QTextFormat::FullWidthSelection, true);
    cur.cursor = textCursor();
    cur.cursor.clearSelection();
    sel.append(cur);
    if (execLine_ > 0) {
        QTextEdit::ExtraSelection ex;
        QColor exc = Theme::warningColor();
        exc.setAlpha(Theme::isDark() ? 70 : 110);
        ex.format.setBackground(exc);
        ex.format.setProperty(QTextFormat::FullWidthSelection, true);
        ex.cursor = QTextCursor(document()->findBlockByNumber(execLine_ - 1));
        sel.append(ex);
    }
    for (const LspDiagnostic &d : diags_) {
        if (d.severity > 2) {
            continue; // information and hints: not drawn
        }
        QTextEdit::ExtraSelection w;
        w.cursor = rangeCursor(d.line, d.col, d.endLine, d.endCol);
        if (w.cursor.isNull()) {
            continue;
        }
        w.format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
        w.format.setUnderlineColor(d.severity == 1 ? Theme::errorColor() : Theme::warningColor());
        sel.append(w);
    }
    if (search_.isValid() && !search_.pattern().isEmpty()) {
        QColor hc = Theme::accent();
        hc.setAlpha(Theme::isDark() ? 90 : 70);
        const QString text = toPlainText();
        auto it = search_.globalMatch(text);
        for (int n = 0; it.hasNext() && n < 3000; n++) {
            auto m = it.next();
            if (m.capturedLength() == 0) {
                continue;
            }
            QTextEdit::ExtraSelection f;
            f.format.setBackground(hc);
            f.cursor = QTextCursor(document());
            f.cursor.setPosition(int(m.capturedStart()));
            f.cursor.setPosition(int(m.capturedEnd()), QTextCursor::KeepAnchor);
            sel.append(f);
        }
    }
    if (errorLine_ > 0) {
        QTextEdit::ExtraSelection err;
        QColor erc = Theme::errorColor();
        erc.setAlpha(60);
        err.format.setBackground(erc);
        err.format.setProperty(QTextFormat::FullWidthSelection, true);
        err.cursor = QTextCursor(document()->findBlockByNumber(errorLine_ - 1));
        sel.append(err);
    }
    setExtraSelections(sel);
}

QString CodeEditor::wordBeforeCursor() const
{
    QTextCursor c = textCursor();
    QString line = c.block().text().left(c.positionInBlock());
    int i = line.size();
    while (i > 0 && (line[i - 1].isLetterOrNumber() || line[i - 1] == '_' || line[i - 1] == '.')) {
        i--;
    }
    return line.mid(i);
}

void CodeEditor::setCodeHelp(const CodeHelp &help)
{
    help_ = help;
    if (!help_.complete || completer_) {
        return;
    }
    items_ = new QStandardItemModel(this);
    completer_ = new QCompleter(items_, this);
    completer_->setWidget(this);
    completer_->setCompletionRole(Qt::UserRole); // what is typed; the popup shows the label
    completer_->setCaseSensitivity(Qt::CaseInsensitive);
    completer_->setCompletionMode(QCompleter::PopupCompletion);
    completer_->setMaxVisibleItems(12);
    connect(completer_, qOverload<const QModelIndex &>(&QCompleter::activated), this,
            [this](const QModelIndex &i) {
                QTextCursor c = textCursor();
                c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, completer_->completionPrefix().size());
                c.insertText(i.data(Qt::UserRole).toString());
                setTextCursor(c);
            });
}

QString CodeEditor::identBeforeCursor() const
{
    QTextCursor c = textCursor();
    QString line = c.block().text().left(c.positionInBlock());
    int i = line.size();
    while (i > 0 && (line[i - 1].isLetterOrNumber() || line[i - 1] == '_')) {
        i--;
    }
    return line.mid(i);
}

void CodeEditor::requestCompletion()
{
    if (!help_.complete) {
        return;
    }
    QTextCursor c = textCursor();
    const int line = c.blockNumber() + 1, at = c.position();
    const int col = c.positionInBlock() - int(identBeforeCursor().size()); // the word's start
    QPointer<CodeEditor> self(this);
    help_.complete(line, c.positionInBlock(), [self, line, at, col](const QList<LspCompletion> &list) {
        if (!self) {
            return;
        }
        QTextCursor now = self->textCursor();
        // still typing the same word?
        if (now.blockNumber() + 1 != line || now.position() < at ||
            now.positionInBlock() - int(self->identBeforeCursor().size()) != col) {
            return;
        }
        self->items_->clear();
        for (const LspCompletion &x : list) {
            auto *it = new QStandardItem(x.detail.isEmpty() ? x.label : x.label + "  — " + x.detail);
            it->setData(x.insert, Qt::UserRole);
            it->setToolTip(x.detail);
            self->items_->appendRow(it);
        }
        QString word = self->identBeforeCursor();
        self->completer_->setCompletionPrefix(word);
        if (self->completer_->completionCount() == 0 ||
            (self->completer_->completionCount() == 1 && self->completer_->currentCompletion() == word)) {
            self->completer_->popup()->hide();
            return;
        }
        QRect r = self->cursorRect();
        r.moveLeft(r.left() - self->fontMetrics().horizontalAdvance(word));
        r.setWidth(qMin(560, self->completer_->popup()->sizeHintForColumn(0) +
                                 self->completer_->popup()->verticalScrollBar()->sizeHint().width() + 8));
        self->completer_->complete(r);
        self->completer_->popup()->setCurrentIndex(self->completer_->completionModel()->index(0, 0));
    });
}

void CodeEditor::mouseReleaseEvent(QMouseEvent *e)
{
    QPlainTextEdit::mouseReleaseEvent(e);
    if (help_.definition && e->button() == Qt::LeftButton && (e->modifiers() & Qt::ControlModifier)) {
        QTextCursor c = cursorForPosition(e->position().toPoint());
        help_.definition(c.blockNumber() + 1, c.positionInBlock());
    }
}

bool CodeEditor::viewportEvent(QEvent *e)
{
    if (e->type() != QEvent::ToolTip || (!help_.hover && diags_.isEmpty())) {
        return QPlainTextEdit::viewportEvent(e);
    }
    auto *he = static_cast<QHelpEvent *>(e);
    QTextCursor c = cursorForPosition(he->pos());
    const int line = c.blockNumber() + 1, col = c.positionInBlock();
    QStringList said;
    for (const LspDiagnostic &d : diags_) {
        bool after = line > d.line || (line == d.line && col >= d.col);
        bool before = line < d.endLine || (line == d.endLine && col <= qMax(d.endCol, d.col + 1));
        if (after && before) {
            said << d.message;
        }
    }
    const QPoint global = he->globalPos();
    if (!said.isEmpty()) {
        QToolTip::showText(global, said.join("\n\n"), viewport());
        return true;
    }
    QString text = c.block().text();
    if (col >= text.size() || !(text[col].isLetterOrNumber() || text[col] == '_')) {
        QToolTip::hideText();
        return true;
    }
    if (help_.hover) {
        QPointer<CodeEditor> self(this);
        help_.hover(line, col, [self, global](const QString &tip) {
            // shown if the mouse is still about there
            if (self && !tip.isEmpty() && (QCursor::pos() - global).manhattanLength() < 12) {
                QToolTip::showText(global, tip.left(1500), self->viewport());
            }
        });
    }
    return true;
}

QTextCursor CodeEditor::rangeCursor(int line, int col, int endLine, int endCol) const
{
    QTextBlock b = document()->findBlockByNumber(qMax(0, line - 1));
    QTextBlock eb = document()->findBlockByNumber(qMax(0, endLine - 1));
    if (!b.isValid()) {
        return QTextCursor();
    }
    if (!eb.isValid()) {
        eb = b;
    }
    int from = b.position() + qMin(col, qMax(0, b.length() - 1));
    int to = eb.position() + qMin(endCol, qMax(0, eb.length() - 1));
    if (to <= from) { // a point: the word there, else a character
        QTextCursor w(document());
        w.setPosition(from);
        w.select(QTextCursor::WordUnderCursor);
        if (w.hasSelection()) {
            return w;
        }
        to = qMin(from + 1, b.position() + b.length() - 1);
        if (to <= from && from > b.position()) {
            from--;
        }
    }
    QTextCursor c(document());
    c.setPosition(from);
    c.setPosition(to, QTextCursor::KeepAnchor);
    return c;
}

void CodeEditor::setDiagnostics(const QList<LspDiagnostic> &list)
{
    diags_ = list;
    updateSelections();
}

void CodeEditor::contextMenuEvent(QContextMenuEvent *e)
{
    QTextCursor c = textCursor();
    if (!c.hasSelection()) { // the menu is about the name that was clicked
        setTextCursor(cursorForPosition(viewport()->mapFrom(this, e->pos())));
    }
    QScopedPointer<QMenu> m(createStandardContextMenu());
    if (!menuActions_.isEmpty()) {
        m->addSeparator();
        m->addActions(menuActions_);
    }
    m->exec(e->globalPos());
}

void CodeEditor::replaceText(const QString &to)
{
    struct Part { // lines [at, at + gone) become `lines`
        int at, gone;
        QStringList lines;
    };
    QList<Part> parts;
    int old = 0;
    bool open = false;
    for (const DiffLine &l : diffLines(toPlainText(), to)) {
        if (l.kind == DiffLine::Same) {
            open = false;
            old++;
            continue;
        }
        if (!open) {
            parts.append(Part{old, 0, {}});
            open = true;
        }
        if (l.kind == DiffLine::Removed) {
            parts.last().gone++;
            old++;
        } else {
            parts.last().lines << l.text;
        }
    }
    QTextCursor c(document());
    c.beginEditBlock();
    for (int k = parts.size() - 1; k >= 0; k--) { // from the end: the line numbers hold
        const Part &p = parts[k];
        const int both = qMin(p.gone, int(p.lines.size()));
        for (int i = p.gone - 1; i >= both; i--) {
            QTextBlock b = document()->findBlockByNumber(p.at + i);
            c.setPosition(b.position());
            if (b.next().isValid()) {
                c.setPosition(b.next().position(), QTextCursor::KeepAnchor);
            } else {
                c.setPosition(qMax(0, b.position() - 1));
                c.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
            }
            c.removeSelectedText();
        }
        if (p.lines.size() > both) {
            const QString more = p.lines.mid(both).join('\n');
            QTextBlock b = document()->findBlockByNumber(p.at + both);
            if (b.isValid()) {
                c.setPosition(b.position());
                c.insertText(more + "\n");
            } else {
                c.movePosition(QTextCursor::End);
                c.insertText("\n" + more);
            }
        }
        for (int i = both - 1; i >= 0; i--) { // within its line, only what differs
            QTextBlock b = document()->findBlockByNumber(p.at + i);
            const QString from = b.text(), want = p.lines[i];
            int s = 0, x = from.size(), y = want.size();
            while (s < x && s < y && from[s] == want[s]) {
                s++;
            }
            while (x > s && y > s && from[x - 1] == want[y - 1]) {
                x--;
                y--;
            }
            c.setPosition(b.position() + s);
            c.setPosition(b.position() + x, QTextCursor::KeepAnchor);
            c.insertText(want.mid(s, y - s));
        }
    }
    if (toPlainText() != to) { // never leave it half right
        c.select(QTextCursor::Document);
        c.insertText(to);
    }
    c.endEditBlock();
}

void CodeEditor::keyPressEvent(QKeyEvent *e)
{
    if (help_.complete) {
        if (e->key() == Qt::Key_Space && (e->modifiers() & Qt::ControlModifier)) {
            requestCompletion();
            return;
        }
        if (e->key() == Qt::Key_F12 && help_.definition) {
            QTextCursor c = textCursor();
            help_.definition(c.blockNumber() + 1, c.positionInBlock());
            return;
        }
    }
    if (completer_ && completer_->popup()->isVisible()) {
        switch (e->key()) {
        case Qt::Key_Enter:
        case Qt::Key_Return:
        case Qt::Key_Tab:
        case Qt::Key_Escape:
            e->ignore(); // the completer takes these
            return;
        default:
            break;
        }
    }
    if (e->key() == Qt::Key_Tab && !e->modifiers()) {
        insertPlainText("  "); // two spaces, the examples' style
        return;
    }
    if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && !e->modifiers()) {
        // Keep the indentation of the line above.
        QString line = textCursor().block().text();
        int n = 0;
        while (n < line.size() && line[n] == ' ') {
            n++;
        }
        QPlainTextEdit::keyPressEvent(e);
        insertPlainText(QString(n, ' '));
        return;
    }
    QPlainTextEdit::keyPressEvent(e);
    if (!completer_) {
        return;
    }
    if (help_.complete) { // C and Rust: the language server's completions
        QString t = e->text();
        QString word = identBeforeCursor();
        if (t.isEmpty() || e->key() == Qt::Key_Backspace) {
            if (completer_->popup()->isVisible() && !word.isEmpty() && e->key() == Qt::Key_Backspace) {
                completer_->setCompletionPrefix(word);
                completer_->popup()->setCurrentIndex(completer_->completionModel()->index(0, 0));
            } else if (e->key() != Qt::Key_Shift && e->key() != Qt::Key_Control) {
                completer_->popup()->hide();
            }
            return;
        }
        QString before = textCursor().block().text().left(textCursor().positionInBlock());
        bool member = before.endsWith('.') || before.endsWith("->") || before.endsWith("::");
        bool ident = t.size() == 1 && (t[0].isLetterOrNumber() || t[0] == '_');
        if (member) {
            requestCompletion();
        } else if (ident && completer_->popup()->isVisible()) {
            completer_->setCompletionPrefix(word);
            if (completer_->completionCount() == 0) {
                completer_->popup()->hide();
            } else { // Enter takes the first match
                completer_->popup()->setCurrentIndex(completer_->completionModel()->index(0, 0));
            }
        } else if (ident && word.size() >= 3 && !word[0].isDigit()) {
            requestCompletion();
        } else if (!ident) {
            completer_->popup()->hide();
        }
        return;
    }
    QString word = wordBeforeCursor();
    const bool known =
        g_pluginCode ? word.startsWith("studio.") || word.startsWith("test.") : word.startsWith("pda.");
    if (!known || e->text().isEmpty()) {
        completer_->popup()->hide();
        return;
    }
    completer_->setCompletionPrefix(word);
    if (completer_->completionCount() == 0 ||
        (completer_->completionCount() == 1 && completer_->currentCompletion() == word)) {
        completer_->popup()->hide();
        return;
    }
    QRect r = cursorRect();
    r.setWidth(completer_->popup()->sizeHintForColumn(0) +
               completer_->popup()->verticalScrollBar()->sizeHint().width());
    completer_->complete(r);
}
