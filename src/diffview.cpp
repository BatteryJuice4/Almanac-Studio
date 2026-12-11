// diffview.cpp — see diffview.h.
#include "diffview.h"

#include <QFontDatabase>
#include <QTextBlock>

#include "textdiff.h"

namespace
{
const QColor kAdded(60, 170, 80, 60), kRemoved(220, 70, 70, 60);

QTextEdit::ExtraSelection mark(const QTextBlock &b, const QColor &color)
{
    QTextEdit::ExtraSelection s;
    s.cursor = QTextCursor(b);
    s.format.setBackground(color);
    s.format.setProperty(QTextFormat::FullWidthSelection, true);
    return s;
}
} // namespace

DiffView::DiffView(QWidget *parent) : QPlainTextEdit(parent)
{
    setReadOnly(true);
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
}

void DiffView::setDiff(const QString &before, const QString &after, bool isNew)
{
    QList<DiffLine> hunks = diffHunks(diffLines(isNew ? QString() : before, after), 4);
    if (isNew && !hunks.isEmpty() && hunks.first().kind == DiffLine::Removed) {
        hunks.removeFirst(); // the empty text's one empty line
    }
    QStringList text;
    for (const DiffLine &d : hunks) {
        int n = d.newLine ? d.newLine : d.oldLine;
        const char *sign = d.kind == DiffLine::Added     ? "+"
                           : d.kind == DiffLine::Removed ? "-"
                                                         : " ";
        text << (n ? QString("%1 %2 %3").arg(n, 5).arg(sign, d.text) : QString("      ..."));
    }
    setPlainText(text.join('\n'));
    QList<QTextEdit::ExtraSelection> marks;
    QTextBlock b = document()->begin();
    for (int i = 0; i < hunks.size() && b.isValid(); i++, b = b.next()) {
        if (hunks[i].kind != DiffLine::Same) {
            marks << mark(b, hunks[i].kind == DiffLine::Added ? kAdded : kRemoved);
        }
    }
    setExtraSelections(marks);
}

void DiffView::setPatch(const QString &patch)
{
    setPlainText(patch);
    QList<QTextEdit::ExtraSelection> marks;
    bool inHunk = false; // above "@@" a "+" is the message's or a file's name
    for (QTextBlock b = document()->begin(); b.isValid(); b = b.next()) {
        const QString t = b.text();
        if (t.startsWith("diff --git ")) {
            inHunk = false;
            marks << mark(b, QColor(128, 128, 128, 60));
        } else if (t.startsWith("@@")) {
            inHunk = true;
        } else if (inHunk && (t.startsWith('+') || t.startsWith('-'))) {
            marks << mark(b, t.startsWith('+') ? kAdded : kRemoved);
        }
    }
    setExtraSelections(marks);
}
