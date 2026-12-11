// textdiff.h — the lines that differ between two texts, for showing a change (an AI
// program's, mcptools.h) before it is accepted.
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

struct DiffLine {
    enum Kind { Same, Removed, Added } kind;
    QString text;
    int oldLine = 0, newLine = 0; // from 1; 0 where the line isn't on that side
};

// Every line of both texts in order, marked. A change spanning very many lines (over about
// 2000 on each side) is shown as all removed, then all added.
QList<DiffLine> diffLines(const QString &before, const QString &after);

// Only the changes, with `context` unchanged lines around each, gaps as one "..." line
// (kind Same, no line numbers). Counts the added and removed lines.
QList<DiffLine> diffHunks(const QList<DiffLine> &all, int context, int *added = nullptr,
                          int *removed = nullptr);

// As text, "+"/"-"/" " before each line ("@@ line N" before each part), for a tool's answer.
QString diffText(const QList<DiffLine> &hunks);
