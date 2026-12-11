// codeeditor.cpp — the editor Studio shows for each file of a project.
#include "codeeditor.h"

#include <QAbstractItemView>
#include <QCompleter>
#include <QFile>
#include <QFontDatabase>
#include <QPainter>
#include <QScrollBar>
#include <QStringListModel>
#include <QTextBlock>
#include <QMouseEvent>
#include <QRegularExpression>
#include <QToolTip>

#include "codehighlighter.h"
#include "luahighlighter.h"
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

void CodeEditor::setApiNames(const QStringList &names)
{
    g_api = names;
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
        QStringList words = g_api;
        completer_ = new QCompleter(new QStringListModel(words, this), this);
        completer_->setWidget(this);
        completer_->setCaseSensitivity(Qt::CaseSensitive);
        completer_->setCompletionMode(QCompleter::PopupCompletion);
        connect(completer_, qOverload<const QString &>(&QCompleter::activated), this,
                [this](const QString &word) {
                    QTextCursor c = textCursor();
                    int typed = completer_->completionPrefix().size();
                    c.insertText(word.mid(typed));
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
            p.drawText(0, top, gutter_->width() - 6, h, Qt::AlignRight | Qt::AlignVCenter,
                       QString::number(line));
        }
        b = b.next();
        top += h;
    }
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

void CodeEditor::keyPressEvent(QKeyEvent *e)
{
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
    QString word = wordBeforeCursor();
    if (!word.startsWith("pda.") || e->text().isEmpty()) {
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
