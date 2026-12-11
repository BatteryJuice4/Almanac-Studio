// search.h — finding text (user, 2026-12-11): the editor's find bar, Find in Files and
// the command palette's matching. No widgets here: the tests use it directly.
#pragma once

#include <QList>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

struct SearchOptions {
    bool caseSensitive = false;
    bool wholeWord = false;
    bool regex = false;
};

struct SearchHit {
    QString rel;    // the file, relative to the project
    int line = 0;   // from 1
    int col = 0;    // from 0, in QChars
    int length = 0; // of the match
    QString text;   // the whole line
};

// The pattern for a query; invalid (and *error says why) for a bad regular expression.
QRegularExpression searchPattern(const QString &query, const SearchOptions &o,
                                 QString *error = nullptr);
// Every match in `text`, at most max (empty matches skipped).
QList<SearchHit> searchText(const QString &rel, const QString &text, const QRegularExpression &re,
                            int max = 5000);
// The project's text files, relative: no build output (build/, target/), no hidden
// folders, nothing over 2 MB or with a NUL byte in its first 8 KB (images, binaries).
QStringList searchableFiles(const QString &dir);
// `text` with every match replaced (regular expressions: \1 and so on are the groups);
// *count how many.
QString replaceAll(const QString &text, const QRegularExpression &re, const QString &with,
                   bool regex, int *count = nullptr);

// How well `needle` matches `hay` for the command palette: its letters in order, case
// ignored; higher is better (a start of a word, letters next to each other, an early
// match); -1 if they're not all there. An empty needle matches everything with 0.
int fuzzyScore(const QString &needle, const QString &hay);
