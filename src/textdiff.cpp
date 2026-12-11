// textdiff.cpp — see textdiff.h. A longest common subsequence of lines, after the common
// start and end are taken off (most changes are small).
#include "textdiff.h"

#include <vector>

QList<DiffLine> diffLines(const QString &before, const QString &after)
{
    QStringList a = before.split('\n'), b = after.split('\n');
    int start = 0;
    while (start < a.size() && start < b.size() && a[start] == b[start]) {
        start++;
    }
    int ea = a.size(), eb = b.size();
    while (ea > start && eb > start && a[ea - 1] == b[eb - 1]) {
        ea--;
        eb--;
    }
    QList<DiffLine> out;
    for (int i = 0; i < start; i++) {
        out.append({DiffLine::Same, a[i], i + 1, i + 1});
    }
    int n = ea - start, m = eb - start;
    if (qint64(n) * m > 4000000) { // the table would take over 16 MB
        for (int i = start; i < ea; i++) {
            out.append({DiffLine::Removed, a[i], i + 1, 0});
        }
        for (int j = start; j < eb; j++) {
            out.append({DiffLine::Added, b[j], 0, j + 1});
        }
    } else {
        // lcs[i][j]: the common length of a[start+i..] and b[start+j..]
        std::vector<int> lcs(size_t(n + 1) * (m + 1), 0);
        auto at = [&](int i, int j) -> int & { return lcs[size_t(i) * (m + 1) + j]; };
        for (int i = n - 1; i >= 0; i--) {
            for (int j = m - 1; j >= 0; j--) {
                at(i, j) = a[start + i] == b[start + j] ? at(i + 1, j + 1) + 1
                                                        : qMax(at(i + 1, j), at(i, j + 1));
            }
        }
        int i = 0, j = 0;
        while (i < n || j < m) {
            if (i < n && j < m && a[start + i] == b[start + j]) {
                out.append({DiffLine::Same, a[start + i], start + i + 1, start + j + 1});
                i++;
                j++;
            } else if (j < m && (i == n || at(i, j + 1) >= at(i + 1, j))) {
                out.append({DiffLine::Added, b[start + j], 0, start + j + 1});
                j++;
            } else {
                out.append({DiffLine::Removed, a[start + i], start + i + 1, 0});
                i++;
            }
        }
    }
    int shift = eb - ea;
    for (int i = ea; i < a.size(); i++) {
        out.append({DiffLine::Same, a[i], i + 1, i + 1 + shift});
    }
    return out;
}

QList<DiffLine> diffHunks(const QList<DiffLine> &all, int context, int *added, int *removed)
{
    int add = 0, rem = 0;
    QList<bool> keep(all.size(), false);
    for (int i = 0; i < all.size(); i++) {
        if (all[i].kind == DiffLine::Same) {
            continue;
        }
        (all[i].kind == DiffLine::Added ? add : rem)++;
        for (int k = qMax(0, i - context); k <= qMin(int(all.size()) - 1, i + context); k++) {
            keep[k] = true;
        }
    }
    QList<DiffLine> out;
    bool gap = false;
    for (int i = 0; i < all.size(); i++) {
        if (keep[i]) {
            if (gap && !out.isEmpty()) {
                out.append({DiffLine::Same, QStringLiteral("..."), 0, 0});
            }
            gap = false;
            out.append(all[i]);
        } else {
            gap = true;
        }
    }
    if (added) {
        *added = add;
    }
    if (removed) {
        *removed = rem;
    }
    return out;
}

QString diffText(const QList<DiffLine> &hunks)
{
    QStringList out;
    bool start = true;
    for (const DiffLine &d : hunks) {
        if (d.oldLine == 0 && d.newLine == 0) {
            start = true;
            continue;
        }
        if (start) {
            out << QString("@@ line %1").arg(d.newLine ? d.newLine : d.oldLine);
            start = false;
        }
        out << (d.kind == DiffLine::Added ? "+" : d.kind == DiffLine::Removed ? "-" : " ") + d.text;
    }
    return out.join('\n');
}
