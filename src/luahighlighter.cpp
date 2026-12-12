// luahighlighter.cpp — Lua 5.4 highlighting: keywords, numbers, strings, comments (also
// the long --[[ ]] kind across lines), and the device API.
#include "luahighlighter.h"

#include <QGuiApplication>
#include <QPalette>

namespace
{
enum { NORMAL = 0, IN_COMMENT = 1, IN_STRING = 2 }; // block states for --[[ ]] and [[ ]]
}

LuaHighlighter::LuaHighlighter(QTextDocument *doc) : QSyntaxHighlighter(doc)
{
    bool dark = QGuiApplication::palette().color(QPalette::Base).lightness() < 128;
    QTextCharFormat kw, num, api, builtin;
    kw.setForeground(dark ? QColor("#c792ea") : QColor("#7a1fa2"));
    kw.setFontWeight(QFont::Bold);
    num.setForeground(dark ? QColor("#f78c6c") : QColor("#b5400a"));
    api.setForeground(dark ? QColor("#82aaff") : QColor("#1a5fb4"));
    builtin.setForeground(dark ? QColor("#89ddff") : QColor("#0e6b6b"));
    string_.setForeground(dark ? QColor("#c3e88d") : QColor("#2e7d32"));
    comment_.setForeground(dark ? QColor("#7f8c98") : QColor("#6a737d"));
    comment_.setFontItalic(true);

    const char *keywords[] = {"and",   "break", "do",       "else", "elseif", "end",
                              "false", "for",   "function", "goto", "if",     "in",
                              "local", "nil",   "not",      "or",   "repeat", "return",
                              "then",  "true",  "until",    "while"};
    for (const char *k : keywords) {
        rules_.append({QRegularExpression(QStringLiteral("\\b%1\\b").arg(k)), kw});
    }
    rules_.append(
        {QRegularExpression("\\b(0[xX][0-9a-fA-F]+|\\d+\\.?\\d*([eE][-+]?\\d+)?)\\b"), num});
    rules_.append({QRegularExpression("\\b(pda|app|studio)\\.[A-Za-z_][A-Za-z0-9_]*"), api});
    rules_.append({QRegularExpression("\\b(print|pairs|ipairs|tostring|tonumber|type|require|"
                                      "pcall|error|assert|select|setmetatable|getmetatable|"
                                      "string|table|math|utf8|coroutine|os)\\b"),
                   builtin});
}

void LuaHighlighter::highlightBlock(const QString &text)
{
    for (const Rule &r : rules_) {
        auto it = r.re.globalMatch(text);
        while (it.hasNext()) {
            auto m = it.next();
            setFormat(m.capturedStart(), m.capturedLength(), r.format);
        }
    }
    // Strings and comments, scanned left to right so "--" inside a string is not a
    // comment and quotes inside a comment are not strings.
    setCurrentBlockState(NORMAL);
    int i = 0, n = text.size();
    int state = previousBlockState() < 0 ? NORMAL : previousBlockState();
    if (state != NORMAL) {
        int close = text.indexOf("]]");
        if (close < 0) {
            setFormat(0, n, state == IN_COMMENT ? comment_ : string_);
            setCurrentBlockState(state);
            return;
        }
        setFormat(0, close + 2, state == IN_COMMENT ? comment_ : string_);
        i = close + 2;
    }
    while (i < n) {
        QChar c = text[i];
        if (c == '-' && i + 1 < n && text[i + 1] == '-') {
            if (text.mid(i + 2, 2) == "[[") {
                int close = text.indexOf("]]", i + 4);
                if (close < 0) {
                    setFormat(i, n - i, comment_);
                    setCurrentBlockState(IN_COMMENT);
                    return;
                }
                setFormat(i, close + 2 - i, comment_);
                i = close + 2;
                continue;
            }
            setFormat(i, n - i, comment_);
            return;
        }
        if (c == '"' || c == '\'') {
            int j = i + 1;
            while (j < n && text[j] != c) {
                j += text[j] == '\\' ? 2 : 1;
            }
            setFormat(i, qMin(j + 1, n) - i, string_);
            i = j + 1;
            continue;
        }
        if (c == '[' && i + 1 < n && text[i + 1] == '[') {
            int close = text.indexOf("]]", i + 2);
            if (close < 0) {
                setFormat(i, n - i, string_);
                setCurrentBlockState(IN_STRING);
                return;
            }
            setFormat(i, close + 2 - i, string_);
            i = close + 2;
            continue;
        }
        i++;
    }
}
