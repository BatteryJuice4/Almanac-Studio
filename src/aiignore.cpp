// aiignore.cpp — see aiignore.h.
#include "aiignore.h"

#include <QFile>

namespace
{
// One .gitignore pattern as a regular expression for a whole relative path.
QRegularExpression patternFor(QString p)
{
    const bool anchored = p.contains('/');
    if (p.startsWith('/')) {
        p.remove(0, 1);
    }
    QString re = anchored ? "^" : "^(?:.*/)?";
    for (int i = 0; i < p.size(); i++) {
        const QChar c = p[i];
        if (c == '*' && p.mid(i, 3) == "**/") {
            re += "(?:.*/)?";
            i += 2;
        } else if (c == '*' && p.mid(i, 2) == "**") {
            re += ".*";
            i++;
        } else if (c == '*') {
            re += "[^/]*";
        } else if (c == '?') {
            re += "[^/]";
        } else if (const int end = int(p.indexOf(']', i + 2)); c == '[' && end > 0) {
            QString set = p.mid(i + 1, end - i - 1);
            const bool no = set.startsWith('!') || set.startsWith('^');
            set = set.mid(no ? 1 : 0).replace('\\', "\\\\").replace('[', "\\[").replace('^', "\\^");
            re += (no ? "[^/" : "[") + set + "]";
            i = end;
        } else if (c == '\\' && i + 1 < p.size()) {
            re += QRegularExpression::escape(p.mid(++i, 1));
        } else {
            re += QRegularExpression::escape(QString(c));
        }
    }
    // Letters' case never lets a file through: some disks don't tell Key.txt from key.txt.
    return QRegularExpression(re + "$", QRegularExpression::CaseInsensitiveOption |
                                            QRegularExpression::DotMatchesEverythingOption);
}
} // namespace

AiIgnore AiIgnore::read(const QString &projectDir)
{
    QFile f(projectDir + "/.aiignore");
    return f.open(QIODevice::ReadOnly) ? parse(QString::fromUtf8(f.read(256 << 10))) : AiIgnore();
}

AiIgnore AiIgnore::parse(const QString &text)
{
    AiIgnore out;
    for (QString l : text.split('\n')) {
        while (l.endsWith('\r') || ((l.endsWith(' ') || l.endsWith('\t')) && !l.endsWith("\\ "))) {
            l.chop(1);
        }
        if (l.isEmpty() || l.startsWith('#')) {
            continue;
        }
        Rule r;
        r.shows = l.startsWith('!');
        if (r.shows) {
            l.remove(0, 1);
        }
        r.folderOnly = l.endsWith('/');
        if (r.folderOnly) {
            l.chop(1);
        }
        r.re = patternFor(l);
        if (r.re.isValid() && !l.isEmpty()) {
            out.rules_ << r;
        }
    }
    return out;
}

bool AiIgnore::hides(const QString &rel) const
{
    // Each folder on the way, then the file: what is in a hidden folder stays hidden.
    const QStringList parts = rel.split('/', Qt::SkipEmptyParts);
    QString path;
    for (int i = 0; i < parts.size(); i++) {
        path += (i ? "/" : "") + parts[i];
        if (parts[i].startsWith('.') && parts[i] != ".") {
            return true;
        }
        bool hidden = false;
        for (const Rule &r : rules_) {
            if ((!r.folderOnly || i + 1 < parts.size()) && r.re.match(path).hasMatch()) {
                hidden = !r.shows;
            }
        }
        if (hidden) {
            return true;
        }
    }
    return false;
}
