// luacheck.cpp — syntax checks with the device's Lua (os/third_party/lua).
#include "luacheck.h"

#include <QObject>
#include <QRegularExpression>

extern "C" {
#include "lauxlib.h"
#include "lua.h"
}

QString luaSyntaxError(const QByteArray &source, const QString &chunkName)
{
    lua_State *L = luaL_newstate();
    if (!L) {
        return QStringLiteral("out of memory");
    }
    QByteArray name = "@" + chunkName.toUtf8();
    QByteArray src = source;
    if (src.startsWith("\xEF\xBB\xBF")) {
        src.remove(0, 3); // a UTF-8 BOM, which the device skips too
    }
    QString err;
    if (luaL_loadbufferx(L, src.constData(), (size_t)src.size(), name.constData(), "t") != LUA_OK) {
        err = QString::fromUtf8(lua_tostring(L, -1));
    }
    lua_close(L);
    return err;
}

// How many letters have to change, to make `a` of `b` (a swapped pair counts once).
static int distance(const QString &a, const QString &b)
{
    QVector<QVector<int>> d(a.size() + 1, QVector<int>(b.size() + 1));
    for (int i = 0; i <= a.size(); i++) {
        for (int j = 0; j <= b.size(); j++) {
            if (!i || !j) {
                d[i][j] = i + j;
                continue;
            }
            d[i][j] = qMin(qMin(d[i - 1][j], d[i][j - 1]) + 1, d[i - 1][j - 1] + (a[i - 1] != b[j - 1]));
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) {
                d[i][j] = qMin(d[i][j], d[i - 2][j - 2] + 1);
            }
        }
    }
    return d[a.size()][b.size()];
}

QString luaHint(const QString &message, const QStringList &names)
{
    const QString m = message.section('\n', 0, 0);
    static const QRegularExpression nil(
        "attempt to (call|index|perform arithmetic on|concatenate|get length of|compare) (?:a )?(?:nil value|nil with|number with nil)"
        "(?: \\((global|local|field|upvalue|method|constant) '([^']+)'\\))?");
    if (const auto n = nil.match(m); n.hasMatch()) {
        const QString what = n.captured(1), kind = n.captured(2), name = n.captured(3);
        if (name.isEmpty()) {
            return QObject::tr("A value here is nil: nothing was put in it.");
        }
        if (what == "call") {
            int best = name.size() > 3 ? 3 : 2;
            QString mean;
            for (const QString &full : names) {
                const QString last = full.section('.', -1);
                if (const int d = distance(name, last); d < best && kind == "field") {
                    best = d;
                    mean = full;
                }
            }
            return mean.isEmpty()
                       ? QObject::tr("There is no function named %1 here: check its spelling, and that it is "
                                     "written above this line.").arg(name)
                       : QObject::tr("There is no %1. Did you mean %2?").arg(name, mean);
        }
        return QObject::tr("%1 is nil here: nothing was put in it yet, or its name is spelled in another way.")
            .arg(name);
    }
    if (m.contains("<eof> expected") || m.contains("'<eof>' expected")) {
        return QObject::tr("The file's code was over before this: either there is one \"end\" too many above, "
                           "or this comes after the last \"return\" and must go before it.");
    }
    static const QRegularExpression close("'(end|\\)|\\}|\\]|until)' expected(?: \\(to close '([^']+)' at line (\\d+)\\))?");
    if (const auto c = close.match(m); c.hasMatch()) {
        return c.captured(2).isEmpty()
                   ? QObject::tr("A %1 is missing here, or a comma before it.").arg(c.captured(1))
                   : QObject::tr("The \"%1\" on line %2 has no \"%3\" of its own.")
                         .arg(c.captured(2), c.captured(3), c.captured(1));
    }
    if (m.contains("'then' expected near '='") || m.contains("'do' expected near '='") ||
        m.contains("')' expected near '='")) {
        return QObject::tr("To compare two values, write ==.");
    }
    if (m.contains("unfinished string")) {
        return QObject::tr("The text has no closing quote on this line.");
    }
    if (m.contains("syntax error near")) {
        return QObject::tr("This isn't a whole statement: an = or a call's brackets are missing.");
    }
    if (m.contains("unexpected symbol near")) {
        return QObject::tr("Lua can't read on from here: something just before this is missing or misspelled.");
    }
    return QString();
}
