// codehighlighter.cpp — C and Rust highlighting (the Lua highlighter's colors).
#include "codehighlighter.h"

#include <QGuiApplication>
#include <QPalette>

namespace
{
enum { NORMAL = 0, IN_COMMENT = 1 }; // block states for /* */
}

CodeHighlighter::CodeHighlighter(QTextDocument *doc, Lang lang) : QSyntaxHighlighter(doc)
{
    bool dark = QGuiApplication::palette().color(QPalette::Base).lightness() < 128;
    QTextCharFormat kw, num, api, type, pre;
    kw.setForeground(dark ? QColor("#c792ea") : QColor("#7a1fa2"));
    kw.setFontWeight(QFont::Bold);
    num.setForeground(dark ? QColor("#f78c6c") : QColor("#b5400a"));
    api.setForeground(dark ? QColor("#82aaff") : QColor("#1a5fb4"));
    type.setForeground(dark ? QColor("#89ddff") : QColor("#0e6b6b"));
    pre.setForeground(dark ? QColor("#ffcb6b") : QColor("#8a6d00"));
    string_.setForeground(dark ? QColor("#c3e88d") : QColor("#2e7d32"));
    comment_.setForeground(dark ? QColor("#7f8c98") : QColor("#6a737d"));
    comment_.setFontItalic(true);

    QString words;
    if (lang == Lang::C) {
        words = "auto|break|case|const|continue|default|do|else|enum|extern|for|goto|if|"
                "inline|register|restrict|return|sizeof|static|struct|switch|typedef|union|"
                "volatile|while|true|false|NULL";
        rules_.append({QRegularExpression("\\b(void|char|short|int|long|float|double|signed|"
                                          "unsigned|bool|size_t|u?int(8|16|32|64)_t|"
                                          "pda_[a-z_]+_t)\\b"),
                       type});
        rules_.append({QRegularExpression("^\\s*#\\s*[a-z]+"), pre});
        rules_.append({QRegularExpression("\\b(pda_[a-z_]+|PDA_[A-Z0-9_]+)\\b"), api});
    } else {
        words = "as|break|const|continue|crate|else|enum|extern|false|fn|for|if|impl|in|let|"
                "loop|match|mod|move|mut|pub|ref|return|self|Self|static|struct|super|trait|"
                "true|type|unsafe|use|where|while|dyn";
        rules_.append({QRegularExpression("\\b(u8|u16|u32|u64|usize|i8|i16|i32|i64|isize|"
                                          "f32|f64|bool|char|str|String|Vec|Option|Result|"
                                          "Box|Some|None|Ok|Err)\\b"),
                       type});
        rules_.append({QRegularExpression("#!?\\[[^\\]]*\\]|\\b[a-z_]+!"), pre});
        rules_.append({QRegularExpression("\\bpda(::[A-Za-z_][A-Za-z0-9_]*)*"), api});
    }
    rules_.prepend({QRegularExpression("\\b(" + words + ")\\b"), kw});
    rules_.append({QRegularExpression("\\b(0[xX][0-9a-fA-F_]+|\\d[\\d_]*\\.?\\d*([eE][-+]?\\d+)?)"
                                      "([uUlLfi]\\w*)?\\b"),
                   num});
}

void CodeHighlighter::highlightBlock(const QString &text)
{
    for (const Rule &r : rules_) {
        auto it = r.re.globalMatch(text);
        while (it.hasNext()) {
            auto m = it.next();
            setFormat(m.capturedStart(), m.capturedLength(), r.format);
        }
    }
    setCurrentBlockState(NORMAL);
    int i = 0, n = text.size();
    if (previousBlockState() == IN_COMMENT) {
        int close = text.indexOf("*/");
        if (close < 0) {
            setFormat(0, n, comment_);
            setCurrentBlockState(IN_COMMENT);
            return;
        }
        setFormat(0, close + 2, comment_);
        i = close + 2;
    }
    while (i < n) {
        QChar c = text[i];
        if (c == '/' && i + 1 < n && text[i + 1] == '/') {
            setFormat(i, n - i, comment_);
            return;
        }
        if (c == '/' && i + 1 < n && text[i + 1] == '*') {
            int close = text.indexOf("*/", i + 2);
            if (close < 0) {
                setFormat(i, n - i, comment_);
                setCurrentBlockState(IN_COMMENT);
                return;
            }
            setFormat(i, close + 2 - i, comment_);
            i = close + 2;
            continue;
        }
        // Strings; a Rust lifetime ('a) is not a character literal.
        bool charLit = c == '\'' && i + 2 < n && (text[i + 2] == '\'' || text[i + 1] == '\\');
        if (c == '"' || charLit) {
            int j = i + 1;
            while (j < n && text[j] != c) {
                j += text[j] == '\\' ? 2 : 1;
            }
            setFormat(i, qMin(j + 1, n) - i, string_);
            i = j + 1;
            continue;
        }
        i++;
    }
}
