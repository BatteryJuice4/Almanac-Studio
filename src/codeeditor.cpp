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
#include <QToolTip>

#include "luahighlighter.h"

namespace
{
QStringList g_api;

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

  private:
    CodeEditor *editor_;
};
} // namespace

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
    if (path.endsWith(".lua")) {
        new LuaHighlighter(document());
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
    return 12 + fontMetrics().horizontalAdvance('9') * qMax(3, digits);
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
    if (errorLine_ > 0) {
        QTextEdit::ExtraSelection err;
        err.format.setBackground(QColor(220, 60, 60, 60));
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
