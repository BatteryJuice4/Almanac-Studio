// consoleview.cpp — the log pane.
#include "consoleview.h"
#include "theme.h"

#include <QFontDatabase>
#include <QMouseEvent>
#include <QScrollBar>
#include <QTextBlock>

#include "project.h"

ConsoleView::ConsoleView(QWidget *parent) : QPlainTextEdit(parent)
{
    setReadOnly(true);
    setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    setMaximumBlockCount(5000);
    setLineWrapMode(WidgetWidth);
}

void ConsoleView::addLine(int level, const QString &tag, const QString &message)
{
    bool mine =
        tag == "lua" && (message.startsWith(appId_ + ":") || message.startsWith(appId_ + " "));
    if (appOnly_ && !mine && level < 3 && tag != "build") { // a build's output always shows
        return;                                             // the OS's own chatter
    }
    QString text = message;
    if (mine && message.startsWith(appId_ + ": ")) {
        text = message.mid(appId_.size() + 2); // print() output, as the app wrote it
    } else if (tag != "build") {
        text = tag + ": " + message;
    }
    QTextCharFormat fmt;
    if (level >= 3) {
        fmt.setForeground(Theme::errorColor());
    } else if (level == 2) {
        fmt.setForeground(Theme::warningColor());
    } else if (!mine) {
        fmt.setForeground(palette().placeholderText());
    }
    bool atEnd = verticalScrollBar()->value() == verticalScrollBar()->maximum();
    QTextCursor c(document());
    c.movePosition(QTextCursor::End);
    if (!document()->isEmpty()) {
        c.insertBlock();
    }
    c.insertText(text, fmt);
    if (atEnd) {
        verticalScrollBar()->setValue(verticalScrollBar()->maximum());
    }
}

void ConsoleView::addNote(const QString &text)
{
    QTextCharFormat fmt;
    fmt.setFontItalic(true);
    fmt.setForeground(palette().placeholderText());
    QTextCursor c(document());
    c.movePosition(QTextCursor::End);
    if (!document()->isEmpty()) {
        c.insertBlock();
    }
    c.insertText(text, fmt);
    verticalScrollBar()->setValue(verticalScrollBar()->maximum());
}

void ConsoleView::mouseReleaseEvent(QMouseEvent *e)
{
    QPlainTextEdit::mouseReleaseEvent(e);
    QString line = cursorForPosition(e->position().toPoint()).block().text();
    SourceLocation loc = findLocation(line, appId_);
    if (loc.line == 0 && !projectDir_.isEmpty()) {
        loc = findBuildLocation(line, projectDir_);
        if (loc.line == 0) {
            loc = findPluginLocation(line, projectDir_);
        }
    }
    if (loc.line > 0) {
        emit locationClicked(loc.file, loc.line);
    }
}
