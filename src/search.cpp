// search.cpp — see search.h.
#include "search.h"

#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

QRegularExpression searchPattern(const QString &query, const SearchOptions &o, QString *error)
{
    QString p = o.regex ? query : QRegularExpression::escape(query);
    if (o.wholeWord) {
        p = "\\b(?:" + p + ")\\b";
    }
    QRegularExpression re(p, o.caseSensitive ? QRegularExpression::NoPatternOption
                                             : QRegularExpression::CaseInsensitiveOption);
    re.setPatternOptions(re.patternOptions() | QRegularExpression::UseUnicodePropertiesOption);
    if (query.isEmpty()) {
        if (error) {
            *error = QString();
        }
        return QRegularExpression();
    }
    if (!re.isValid() && error) {
        *error = re.errorString();
    }
    return re;
}

QList<SearchHit> searchText(const QString &rel, const QString &text, const QRegularExpression &re,
                            int max)
{
    QList<SearchHit> out;
    if (!re.isValid() || re.pattern().isEmpty()) {
        return out;
    }
    int line = 1, lineStart = 0, scanned = 0;
    auto it = re.globalMatch(text);
    while (it.hasNext() && out.size() < max) {
        auto m = it.next();
        if (m.capturedLength() == 0) {
            continue;
        }
        int at = int(m.capturedStart());
        for (; scanned < at; scanned++) { // the line it is on
            if (text[scanned] == '\n') {
                line++;
                lineStart = scanned + 1;
            }
        }
        int end = int(text.indexOf('\n', lineStart));
        SearchHit h;
        h.rel = rel;
        h.line = line;
        h.col = at - lineStart;
        h.length = int(m.capturedLength());
        h.text = text.mid(lineStart, (end < 0 ? text.size() : end) - lineStart);
        if (h.text.endsWith('\r')) {
            h.text.chop(1);
        }
        out << h;
    }
    return out;
}

QStringList searchableFiles(const QString &dir)
{
    QStringList out;
    const QString root = QFileInfo(dir).absoluteFilePath();
    QDirIterator it(root, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QString path = it.next();
        QString rel = path.mid(root.size() + 1);
        const QStringList parts = rel.split('/');
        bool skip = parts.first() == "build" || parts.first() == "target";
        for (int i = 0; i + 1 < parts.size() && !skip; i++) {
            skip = parts[i].startsWith('.');
        }
        if (skip || it.fileInfo().size() > 2 * 1024 * 1024) {
            continue;
        }
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly) || f.peek(8192).contains('\0')) {
            continue;
        }
        out << rel;
    }
    out.sort();
    return out;
}

QString replaceAll(const QString &text, const QRegularExpression &re, const QString &with,
                   bool regex, int *count)
{
    int n = 0;
    QString out;
    int last = 0;
    auto it = re.globalMatch(text);
    while (it.hasNext()) {
        auto m = it.next();
        if (m.capturedLength() == 0) {
            continue;
        }
        out += QStringView(text).mid(last, m.capturedStart() - last);
        if (regex) { // \0-\9 are the groups, \\ a backslash
            for (int i = 0; i < with.size(); i++) {
                if (with[i] == '\\' && i + 1 < with.size()) {
                    QChar c = with[++i];
                    if (c.isDigit()) {
                        out += m.captured(c.digitValue());
                    } else if (c == 'n') {
                        out += '\n';
                    } else if (c == 't') {
                        out += '\t';
                    } else {
                        out += c;
                    }
                } else {
                    out += with[i];
                }
            }
        } else {
            out += with;
        }
        last = int(m.capturedEnd());
        n++;
    }
    out += QStringView(text).mid(last);
    if (count) {
        *count = n;
    }
    return out;
}

int fuzzyScore(const QString &needle, const QString &hay)
{
    if (needle.isEmpty()) {
        return 0;
    }
    int score = 0, h = 0, run = 0, first = -1;
    for (const QChar n : needle) {
        if (n.isSpace()) {
            continue;
        }
        QChar want = n.toLower();
        bool found = false;
        for (; h < hay.size(); h++) {
            if (hay[h].toLower() == want) {
                found = true;
                break;
            }
            run = 0;
        }
        if (!found) {
            return -1;
        }
        if (first < 0) {
            first = h;
        }
        bool wordStart =
            h == 0 || !hay[h - 1].isLetterOrNumber() || (hay[h].isUpper() && hay[h - 1].isLower());
        score += 1 + (wordStart ? 8 : 0) + run * 4;
        run++;
        h++;
    }
    return score * 4 - qMin(first, 40) - hay.size() / 8;
}
