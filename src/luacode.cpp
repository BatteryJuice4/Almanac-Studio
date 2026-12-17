// luacode.cpp — see luacode.h.
#include "luacode.h"

#include <QHash>
#include <QObject>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <functional>

#include "luacheck.h"

// ---- Tokens ----------------------------------------------------------------------------

namespace
{
const QSet<QString> &keywords()
{
    static const QSet<QString> k = {"and",   "break", "do",       "else", "elseif", "end",
                                    "false", "for",   "function", "goto", "if",     "in",
                                    "local", "nil",   "not",      "or",   "repeat", "return",
                                    "then",  "true",  "until",    "while"};
    return k;
}
bool nameStart(QChar c)
{
    return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
bool digit(QChar c)
{
    return c >= '0' && c <= '9';
}
// "[[", "[=[": its level, or -1
int longLevel(const QString &s, int i)
{
    int j = i + 1;
    while (j < s.size() && s[j] == '=') {
        j++;
    }
    return i < s.size() && s[i] == '[' && j < s.size() && s[j] == '[' ? j - i - 1 : -1;
}
int longEnd(const QString &s, int i, int level)
{
    QString close = "]" + QString(level, '=') + "]";
    int e = s.indexOf(close, i);
    return e < 0 ? s.size() : e + close.size();
}
} // namespace

QList<LuaToken> luaTokens(const QString &s)
{
    QList<LuaToken> out;
    int i = 0, line = 1;
    auto at = [&s](int k) { return k < s.size() ? s[k] : QChar(0); };
    if (s.startsWith('#')) { // "#!/usr/bin/lua": Lua skips a first line like that
        while (i < s.size() && s[i] != '\n') {
            i++;
        }
        out.append({LuaToken::Comment, 0, i, 1, s.left(i)});
    }
    while (i < s.size()) {
        QChar c = s[i];
        if (c.isSpace() || c == QChar(0xfeff)) {
            line += c == '\n';
            i++;
            continue;
        }
        int from = i;
        LuaToken::Type type = LuaToken::Symbol;
        if (c == '-' && at(i + 1) == '-') {
            type = LuaToken::Comment;
            int level = longLevel(s, i + 2);
            if (level >= 0) {
                i = longEnd(s, i + 2, level);
            } else {
                while (i < s.size() && s[i] != '\n') {
                    i++;
                }
            }
        } else if (nameStart(c)) {
            while (nameStart(at(i)) || digit(at(i))) {
                i++;
            }
            type = keywords().contains(s.mid(from, i - from)) ? LuaToken::Keyword : LuaToken::Name;
        } else if (digit(c) || (c == '.' && digit(at(i + 1)))) {
            type = LuaToken::Number;
            bool hex = c == '0' && (at(i + 1) == 'x' || at(i + 1) == 'X');
            while (i < s.size()) {
                QChar d = s[i].toLower();
                bool exp = hex ? d == 'p' : d == 'e';
                if (exp && (at(i + 1) == '+' || at(i + 1) == '-')) {
                    i += 2;
                } else if (digit(d) || d == '.' || nameStart(d)) {
                    i++;
                } else {
                    break;
                }
            }
        } else if (c == '"' || c == '\'') {
            type = LuaToken::String;
            i++;
            while (i < s.size() && s[i] != c) {
                i += s[i] == '\\' ? 2 : 1;
            }
            i = qMin(i + 1, int(s.size()));
        } else if (longLevel(s, i) >= 0) {
            type = LuaToken::String;
            i = longEnd(s, i, longLevel(s, i));
        } else {
            static const char *const ops[] = {
                "...", "..", "==", "~=", "<=", ">=", "//", "::", "<<", ">>"};
            i++;
            for (const char *op : ops) {
                if (QStringView(s).mid(from).startsWith(QLatin1String(op))) {
                    i = from + int(qstrlen(op));
                    break;
                }
            }
        }
        QString text = s.mid(from, i - from);
        out.append({type, from, i - from, line, text});
        line += text.count('\n');
    }
    return out;
}

bool validLuaName(const QString &name)
{
    static const QRegularExpression re("^[A-Za-z_][A-Za-z0-9_]*$");
    return re.match(name).hasMatch() && !keywords().contains(name);
}

// ---- Formatting --------------------------------------------------------------------------

namespace
{
bool isOpenBracket(const QString &t)
{
    return t == "(" || t == "[" || t == "{";
}
bool isCloser(const LuaToken &t)
{
    return (t.type == LuaToken::Symbol && (t.text == ")" || t.text == "]" || t.text == "}")) ||
           (t.type == LuaToken::Keyword &&
            (t.text == "end" || t.text == "until" || t.text == "else" || t.text == "elseif"));
}
// After these a "-" or "~" is an operator between two values, not a sign.
bool endsValue(const LuaToken &t)
{
    return t.type == LuaToken::Name || t.type == LuaToken::Number || t.type == LuaToken::String ||
           t.text == ")" || t.text == "]" || t.text == "}" || t.text == "..." || t.text == "end" ||
           t.text == "nil" || t.text == "true" || t.text == "false";
}
const QSet<QString> &binaryOps()
{
    static const QSet<QString> k = {"+", "-",  "*",  "/", "//", "%", "^",  "..", "==", "~=",  "<",
                                    ">", "<=", ">=", "&", "|",  "~", "<<", ">>", "=",  "and", "or"};
    return k;
}

// Which tokens are operators between two values ("=" too); "<const>" isn't one.
QList<bool> findBinary(const QList<LuaToken> &t)
{
    QList<bool> out(t.size(), false);
    int prev = -1;
    for (int i = 0; i < t.size(); i++) {
        if (t[i].type == LuaToken::Comment) {
            continue;
        }
        if ((t[i].type == LuaToken::Symbol || t[i].type == LuaToken::Keyword) &&
            binaryOps().contains(t[i].text) && prev >= 0 && endsValue(t[prev])) {
            out[i] = true;
        }
        prev = i;
    }
    for (int i = 0; i + 2 < t.size(); i++) { // local x <const>
        if (t[i].text == "<" && (t[i + 1].text == "const" || t[i + 1].text == "close") &&
            t[i + 2].text == ">") {
            out[i] = out[i + 2] = false;
        }
    }
    return out;
}

int columnOf(const QString &s, int pos) // tabs as 4
{
    int from = pos > 0 ? s.lastIndexOf('\n', pos - 1) + 1 : 0, col = 0;
    for (int i = from; i < pos; i++) {
        col = s[i] == '\t' ? col / 4 * 4 + 4 : col + 1;
    }
    return col;
}

// The file's own step: the commonest indentation of a line just inside another's. 0: tabs.
int indentStep(const QString &s)
{
    QHash<int, int> seen;
    int before = 0, tabs = 0, spaces = 0;
    bool opened = false;
    for (const QString &l : s.split('\n')) {
        QString t = l.trimmed();
        if (t.isEmpty() || t.startsWith("--")) {
            continue;
        }
        int in = 0;
        while (in < l.size() && l[in] == ' ') {
            in++;
        }
        tabs += l.startsWith('\t');
        spaces += in > 0;
        if (opened && in > before) {
            seen[in - before]++;
        }
        before = in;
        opened = t.endsWith("then") || t.endsWith("do") || t.endsWith("{") || t.endsWith("else") ||
                 (t.contains("function") && t.endsWith(")"));
    }
    if (tabs > spaces) {
        return 0;
    }
    int best = 2, most = 0;
    for (int step : {2, 3, 4, 8}) {
        if (seen.value(step) > most) {
            most = seen.value(step);
            best = step;
        }
    }
    return best;
}

struct Open {
    QString text;       // "then", "{", "function"...
    int lineIndent;     // the new indentation of the line that opened it
    bool hanging;       // a bracket with something after it on its line
    int wasCol, nowCol; // where that something is, before and after
    int shift;          // how far its line moved
};
} // namespace

QString formatLua(const QString &text, QString *error)
{
    QString s = text;
    s.replace("\r\n", "\n");
    QString err = luaSyntaxError(s.toUtf8(), "file");
    if (!err.isEmpty()) {
        *error = err;
        return QString();
    }
    const QList<LuaToken> t = luaTokens(s);
    const QList<bool> binary = findBinary(t);
    const int step = indentStep(s);
    const int unit = step ? step : 4; // tabs are counted as 4 columns here
    QList<Open> stack;
    QList<int> heads; // the indentation of each if/while/for still waiting for then/do
    QString out;
    int prevCode = -1;            // the last token that isn't a comment
    int baseWas = 0, baseNow = 0; // the line the statement started on
    int nowCol = 0, lineIndent = 0, shift = 0;

    for (int i = 0; i < t.size(); i++) {
        const LuaToken &k = t[i];
        const bool code = k.type != LuaToken::Comment;
        const int endLine = i ? t[i - 1].line + int(t[i - 1].text.count('\n')) : 0;
        if (i == 0 || k.line > endLine) { // ---- the first on its line
            if (i) {
                out += '\n';
                if (k.line > endLine + 1) {
                    out += '\n';
                }
            }
            const int was = columnOf(s, k.pos);
            int now;
            int next = i; // a note just before a closer, written level with it, stays so
            while (next < t.size() && t[next].type == LuaToken::Comment) {
                next++;
            }
            const bool level = !code && next < t.size() && isCloser(t[next]) &&
                               t[next].line > t[next - 1].line && columnOf(s, t[next].pos) == was &&
                               !stack.isEmpty();
            if (level) {
                now = stack.last().lineIndent;
            } else if (code && isCloser(k)) { // as the line that opened the outermost one it closes
                int depth = stack.size();
                for (int j = i; j < t.size() && t[j].line == k.line && isCloser(t[j]) && depth > 0;
                     j++) {
                    depth--;
                    if (t[j].text == "else" || t[j].text == "elseif" || t[j].text == "until") {
                        break;
                    }
                }
                now = depth < stack.size() ? stack[depth].lineIndent : 0;
                baseWas = was;
                baseNow = now;
            } else {
                const Open *in = stack.isEmpty() ? nullptr : &stack.last();
                const bool bracket = in && isOpenBracket(in->text);
                bool goesOn = false; // the line before isn't finished
                if (prevCode >= 0 && code) {
                    goesOn = binary[prevCode] || binary[i] || t[prevCode].text == "not" ||
                             (t[prevCode].text == "," && !bracket) || k.text == "." ||
                             k.text == ":" || t[prevCode].text == "in" ||
                             (!heads.isEmpty() && k.text != "then" && k.text != "do");
                }
                if (in && in->hanging) { // lined up after the bracket, or moved with its line
                    now = was == in->wasCol || was <= in->lineIndent - in->shift
                              ? in->nowCol
                              : qMax(0, was + in->shift);
                } else if (goesOn) {
                    now = was > baseWas ? was - baseWas + baseNow : baseNow + unit;
                } else {
                    now = in ? in->lineIndent + unit : 0;
                    if (!heads.isEmpty() && (k.text == "then" || k.text == "do")) {
                        now = heads.last();
                    }
                }
                if (!goesOn) {
                    baseWas = was;
                    baseNow = now;
                }
            }
            lineIndent = now;
            shift = now - was;
            nowCol = now;
            out += step ? QString(now, ' ') : QString(now / 4, '\t') + QString(now % 4, ' ');
        } else { // ---- after another: the space between
            const LuaToken &p = t[i - 1];
            int gap = 0;
            for (int j = p.pos + p.length; j < k.pos; j++) {
                gap += s[j] == '\t' ? 4 : 1;
            }
            const bool tight = k.text == "," || k.text == ";" || k.text == ")" || k.text == "]";
            if (!code) {
                gap = qMax(gap, 1);
            } else if (p.type == LuaToken::Comment) {
                // "--[[ x ]] code": as it is
            } else if (tight) {
                gap = p.text == "," || p.text == ";" ? qMin(gap, 1) : 0;
                if (k.text == "]" && p.type == LuaToken::String && p.text.endsWith(']')) {
                    gap = 1;
                }
            } else if (p.text == "," || p.text == ";") {
                gap = qMax(gap, 1);
            } else if (p.text == "(" || (p.text == "[" && !k.text.startsWith('['))) {
                gap = 0;
            } else if (k.text == "(" && (p.type == LuaToken::Name || p.text == "function")) {
                gap = 0;
            } else if (binary[i] || binary[i - 1]) {
                // words, comparisons, ".." and "=" always have spaces; sums as they are
                // written, the same on both sides
                const int op = binary[i] ? i : i - 1;
                static const QSet<QString> sums{"+", "-", "*", "/", "//", "%",
                                                "^", "&", "|", "~", "<<", ">>"};
                bool spaced = !sums.contains(t[op].text);
                if (!spaced && op > 0 && op + 1 < t.size()) {
                    auto apart = [&](int a) { return t[a].pos + t[a].length < t[a + 1].pos; };
                    spaced = apart(op - 1) || apart(op);
                }
                gap = !spaced ? 0 : binary[i] ? qMax(gap, 1) : qMax(gap, 1);
            }
            out += QString(gap, ' ');
            nowCol += gap;
        }

        // ---- what it opens and closes
        if (code) {
            if (isCloser(k) && !stack.isEmpty()) {
                stack.removeLast();
            }
            if (k.text == "if" || k.text == "elseif" || k.text == "while" || k.text == "for") {
                heads.append(lineIndent);
            }
            const bool word = k.type == LuaToken::Keyword;
            const bool opens =
                (word && (k.text == "function" || k.text == "then" || k.text == "do" ||
                          k.text == "repeat" || k.text == "else")) ||
                (k.type == LuaToken::Symbol && isOpenBracket(k.text));
            if (opens) {
                Open o{k.text, lineIndent, false, 0, 0, shift};
                if ((k.text == "then" || k.text == "do") && !heads.isEmpty()) {
                    o.lineIndent = heads.takeLast();
                }
                if (isOpenBracket(k.text) && i + 1 < t.size() && t[i + 1].line == k.line &&
                    t[i + 1].type != LuaToken::Comment) {
                    o.hanging = true;
                    o.wasCol = columnOf(s, t[i + 1].pos);
                    o.nowCol =
                        nowCol + k.length + (k.text == "{" ? o.wasCol - columnOf(s, k.pos) - 1 : 0);
                }
                stack.append(o);
            }
            prevCode = i;
        }
        QString body = k.text;
        if (!code && !body.contains('\n')) {
            while (body.endsWith(' ') || body.endsWith('\t')) {
                body.chop(1);
            }
        }
        out += body;
        int nl = body.lastIndexOf('\n');
        nowCol = nl < 0 ? nowCol + body.size() : body.size() - nl - 1;
    }
    if (!out.isEmpty()) {
        out += '\n';
    }
    // The same tokens in the same order, or it isn't the same program.
    const QList<LuaToken> after = luaTokens(out);
    bool same = after.size() == t.size();
    for (int i = 0; same && i < t.size(); i++) {
        same = after[i].type == t[i].type &&
               (t[i].type == LuaToken::Comment ? after[i].text.trimmed() == t[i].text.trimmed()
                                               : after[i].text == t[i].text);
    }
    if (!same) {
        *error = QObject::tr("Studio could not lay this file out safely, so it was left as it is.");
        return QString();
    }
    if (s.startsWith(QChar(0xfeff))) {
        out.prepend(QChar(0xfeff));
    }
    return out;
}

// ---- What each name is ---------------------------------------------------------------------

namespace
{
struct NameUse {
    int token; // in the code tokens
    LuaSymbol::Kind kind;
    int decl = -1;          // a local's or label's: the use that declares it (its index)
    QString base;           // a field's: the name before it ("pda" in pda.text), if a plain one
    bool baseLocal = false; // and that name is a local
    bool method = false;    // after ":"
};

// Reads a file's names by Lua's grammar (valid source only), with the scopes of its locals.
class Reader
{
  public:
    explicit Reader(const QString &source)
    {
        for (const LuaToken &k : luaTokens(source)) {
            if (k.type != LuaToken::Comment) {
                t.append(k);
            }
        }
        block();
        // a goto may come before its label: matched by name within the function (names in
        // one function are almost always different; a repeated one counts as the same)
    }
    QList<LuaToken> t;
    QList<NameUse> uses;
    bool ok() const
    {
        return i >= t.size();
    }

  private:
    int i = 0, depth_ = 0;
    QList<QHash<QString, int>> scopes{{}};
    QList<QHash<QString, int>> labels{{}};

    QString text() const
    {
        return i < t.size() ? t[i].text : QString();
    }
    bool is(const char *what) const
    {
        return i < t.size() && t[i].type != LuaToken::String && t[i].text == QLatin1String(what);
    }
    bool take(const char *what)
    {
        if (is(what)) {
            i++;
            return true;
        }
        return false;
    }
    bool isName() const
    {
        return i < t.size() && t[i].type == LuaToken::Name;
    }
    int use(LuaSymbol::Kind kind, int decl = -1, const QString &base = QString(),
            bool local = false, bool method = false)
    {
        uses.append({i, kind, decl, base, local, method});
        i++;
        return uses.size() - 1;
    }
    void declare(int u)
    {
        uses[u].decl = u;
        scopes.last()[t[uses[u].token].text] = u;
    }
    void variable()
    {
        for (int s = scopes.size() - 1; s >= 0; s--) {
            auto it = scopes[s].constFind(t[i].text);
            if (it != scopes[s].constEnd()) {
                use(LuaSymbol::Local, it.value());
                return;
            }
        }
        use(LuaSymbol::Global);
    }
    void label()
    {
        QString n = text();
        int u = use(LuaSymbol::Label);
        if (!labels.last().contains(n)) {
            labels.last()[n] = u;
        }
        uses[u].decl = labels.last()[n];
    }
    void block(bool keepScope = false)
    {
        scopes.append(QHash<QString, int>());
        while (i < t.size() && !is("end") && !is("else") && !is("elseif") && !is("until")) {
            int was = i;
            statement();
            if (i == was) {
                i = t.size() + 1; // not the grammar: give up (ok() is false)
            }
        }
        if (!keepScope) {
            scopes.removeLast();
        }
    }
    void body(bool method)
    {
        scopes.append(QHash<QString, int>());
        labels.append(QHash<QString, int>());
        if (method) {
            scopes.last()["self"] = -2; // made by ":"
        }
        take("(");
        while (i < t.size() && !is(")")) {
            if (isName()) {
                declare(use(LuaSymbol::Local));
            } else {
                i++; // , ...
            }
        }
        take(")");
        block();
        take("end");
        labels.removeLast();
        scopes.removeLast();
    }
    void expressions()
    {
        do {
            expression();
        } while (take(","));
    }
    void expression()
    {
        if (++depth_ > 400) {
            i = t.size() + 1;
        }
        for (;;) {
            while (take("not") || take("-") || take("#") || take("~")) {
            }
            if (is("function")) {
                i++;
                body(false);
            } else if (is("{")) {
                table();
            } else if (isName() || is("(")) {
                suffixed();
            } else {
                i++; // a number, string, nil, true, false, ...
            }
            if (i >= t.size() || t[i].type == LuaToken::String || !binaryOps().contains(text()) ||
                is("=")) {
                break;
            }
            i++;
        }
        depth_--;
    }
    void table()
    {
        take("{");
        while (i < t.size() && !is("}")) {
            if (take("[")) {
                expression();
                take("]");
                take("=");
                expression();
            } else if (isName() && i + 1 < t.size() && t[i + 1].text == "=" &&
                       t[i + 1].type == LuaToken::Symbol) {
                use(LuaSymbol::Field);
                take("=");
                expression();
            } else {
                expression();
            }
            if (!take(",")) {
                take(";");
            }
        }
        take("}");
    }
    void suffixed()
    {
        QString base;
        bool local = false;
        if (take("(")) {
            expression();
            take(")");
        } else {
            base = text();
            variable();
            local = uses.last().kind == LuaSymbol::Local;
        }
        for (;;) {
            if (is(".") || is(":")) {
                bool method = is(":");
                i++;
                if (!isName()) {
                    i = t.size() + 1;
                    return;
                }
                use(LuaSymbol::Field, -1, base, local, method);
                base = QString();
            } else if (take("[")) {
                expression();
                take("]");
                base = QString();
            } else if (is("(")) {
                i++;
                if (!is(")")) {
                    expressions();
                }
                take(")");
                base = QString();
            } else if (is("{")) {
                table();
                base = QString();
            } else if (i < t.size() && t[i].type == LuaToken::String) {
                i++;
                base = QString();
            } else {
                return;
            }
        }
    }
    void statement()
    {
        if (take(";") || take("break")) {
            return;
        }
        if (take("if")) {
            expression();
            take("then");
            block();
            while (take("elseif")) {
                expression();
                take("then");
                block();
            }
            if (take("else")) {
                block();
            }
            take("end");
        } else if (take("while")) {
            expression();
            take("do");
            block();
            take("end");
        } else if (take("do")) {
            block();
            take("end");
        } else if (take("for")) {
            QList<int> names;
            while (isName()) {
                names << use(LuaSymbol::Local);
                take(",");
            }
            i++; // = or in
            expressions();
            take("do");
            scopes.append(QHash<QString, int>());
            for (int u : names) {
                declare(u);
            }
            block();
            scopes.removeLast();
            take("end");
        } else if (take("repeat")) {
            block(true); // until's condition sees the block's locals
            take("until");
            expression();
            scopes.removeLast();
        } else if (take("function")) {
            QString base = text();
            variable();
            const bool local = uses.last().kind == LuaSymbol::Local;
            bool method = false;
            while (is(".") || is(":")) {
                method = is(":");
                i++;
                use(LuaSymbol::Field, -1, base, local, method);
                base = QString();
            }
            body(method);
        } else if (is("local") && i + 1 < t.size() && t[i + 1].text == "function") {
            i += 2;
            declare(use(LuaSymbol::Local)); // it sees itself
            body(false);
        } else if (take("local")) {
            QList<int> names;
            while (isName()) {
                names << use(LuaSymbol::Local);
                if (take("<")) { // <const>, <close>
                    i++;
                    take(">");
                }
                take(",");
            }
            if (take("=")) {
                expressions();
            }
            for (int u : names) { // after the values: local x = x
                declare(u);
            }
        } else if (take("return")) {
            if (i < t.size() && !is("end") && !is("else") && !is("elseif") && !is("until") &&
                !is(";")) {
                expressions();
            }
            take(";");
        } else if (take("goto")) {
            label();
        } else if (take("::")) {
            label();
            take("::");
        } else {
            suffixed();
            while (take(",")) {
                suffixed();
            }
            if (take("=")) {
                expressions();
            }
        }
    }
};

CodePlace placeOf(const LuaFile &f, const LuaToken &k)
{
    CodePlace p;
    p.rel = f.rel;
    p.line = k.line;
    int from = k.pos > 0 ? f.text.lastIndexOf('\n', k.pos - 1) + 1 : 0;
    p.col = k.pos - from;
    p.length = k.length;
    int to = f.text.indexOf('\n', from);
    p.lineText = f.text.mid(from, (to < 0 ? f.text.size() : to) - from);
    return p;
}

const QSet<QString> &luaGlobals()
{
    static const QSet<QString> k = {
        "pda",      "_G",        "_VERSION",     "_ENV",   "assert",       "collectgarbage",
        "dofile",   "error",     "getmetatable", "ipairs", "load",         "loadfile",
        "next",     "pairs",     "pcall",        "print",  "rawequal",     "rawget",
        "rawlen",   "rawset",    "require",      "select", "setmetatable", "tonumber",
        "tostring", "type",      "xpcall",       "string", "table",        "math",
        "utf8",     "coroutine", "os",           "io",     "debug",        "package"};
    return k;
}
// Methods every string has ("s:format(...)"): a ":" with one is most likely that.
const QSet<QString> &stringMethods()
{
    static const QSet<QString> k = {"byte", "char",    "dump",  "find",   "format", "gmatch",
                                    "gsub", "len",     "lower", "match",  "pack",   "packsize",
                                    "rep",  "reverse", "sub",   "unpack", "upper"};
    return k;
}
// What the OS calls in an app's table (os/sdk/README.md).
const QSet<QString> &callbacks()
{
    static const QSet<QString> k = {"start",     "stop",  "draw",    "pen_down", "pen_move",
                                    "pen_up",    "key",   "key_up",  "char",     "menu",
                                    "control",   "timer", "sort",    "cell",     "row_menu",
                                    "row_moved", "net",   "fetched", "module",
                                    "feature",   "mic",   "reminder", "played", "ble"};
    return k;
}
} // namespace

QList<CodePlace> luaPlaces(const QList<LuaFile> &files, int at, int pos, LuaSymbol *symbol,
                           QStringList *skipped, QString *error)
{
    QString bad = luaSyntaxError(files[at].text.toUtf8(), files[at].rel);
    if (!bad.isEmpty()) {
        *error = QObject::tr("The file has a syntax error: %1").arg(bad);
        return {};
    }
    const Reader here(files[at].text);
    const NameUse *chosen = nullptr;
    for (const NameUse &u : here.uses) {
        const LuaToken &k = here.t[u.token];
        if (pos >= k.pos && pos <= k.pos + k.length) {
            chosen = &u;
        }
    }
    if (!chosen || !here.ok()) {
        *error = QObject::tr("Put the cursor on a name: a variable, a function or a field.");
        return {};
    }
    const QString name = here.t[chosen->token].text;
    symbol->kind = chosen->kind;
    symbol->name = name;
    QList<CodePlace> out;

    if (chosen->kind == LuaSymbol::Local || chosen->kind == LuaSymbol::Label) {
        if (chosen->decl == -2) {
            *error =
                QObject::tr("\"self\" is Lua's own name for what a \":\" function was called on.");
            return {};
        }
        for (const NameUse &u : here.uses) {
            if (u.kind == chosen->kind && u.decl == chosen->decl) {
                out << placeOf(files[at], here.t[u.token]);
            }
        }
        return out;
    }
    if (chosen->kind == LuaSymbol::Global && luaGlobals().contains(name)) {
        *error = QObject::tr("%1 is the device's, not the app's.").arg(name);
        return {};
    }
    const bool field = chosen->kind == LuaSymbol::Field;
    auto device = [](const NameUse &u) { return !u.baseLocal && luaGlobals().contains(u.base); };
    if (field && device(*chosen)) {
        *error = QObject::tr("%1.%2 is the device's, not the app's.").arg(chosen->base, name);
        return {};
    }
    // the app's table: the one the file returns
    const int last = here.t.size() - 1;
    if (field && last > 0 && here.t[last - 1].text == "return" &&
        chosen->base == here.t[last].text && callbacks().contains(name)) {
        *error = QObject::tr("The device calls %1.%2 by this name.").arg(chosen->base, name);
        return {};
    }
    for (int f = 0; f < files.size(); f++) {
        if (f != at && !luaSyntaxError(files[f].text.toUtf8(), files[f].rel).isEmpty()) {
            *skipped << files[f].rel;
            continue;
        }
        const Reader r(files[f].text);
        for (const NameUse &u : r.uses) {
            if (u.kind != chosen->kind || r.t[u.token].text != name) {
                continue;
            }
            if (field && device(u)) {
                continue; // pda.text isn't our t.text
            }
            CodePlace p = placeOf(files[f], r.t[u.token]);
            // a field: taken for the same one when it is on a variable of the same name
            p.sure = !field || (f == at && u.token == chosen->token) ||
                     (!chosen->base.isEmpty() && u.base == chosen->base);
            if (field && u.method && stringMethods().contains(name)) {
                p.sure = false;
            }
            out << p;
        }
    }
    return out;
}

QString renamePlaces(const QString &rel, const QString &text, const QList<CodePlace> &places,
                     const QString &name)
{
    QList<CodePlace> mine;
    for (const CodePlace &p : places) {
        if (p.rel == rel) {
            mine << p;
        }
    }
    std::sort(mine.begin(), mine.end(), [](const CodePlace &a, const CodePlace &b) {
        return a.line != b.line ? a.line > b.line : a.col > b.col; // the last first
    });
    QList<int> starts{0};
    for (int i = text.indexOf('\n'); i >= 0; i = text.indexOf('\n', i + 1)) {
        starts << i + 1;
    }
    QString out = text;
    for (const CodePlace &p : mine) {
        if (p.line >= 1 && p.line <= starts.size()) {
            out.replace(starts[p.line - 1] + p.col, p.length, name);
        }
    }
    return out;
}

QString luaRenameProblem(const QList<LuaFile> &files, const LuaSymbol &symbol,
                         const QList<CodePlace> &places, const QString &name)
{
    if (!validLuaName(name)) {
        return QObject::
            tr("\"%1\" can't be a name: use letters, digits and _, not starting with a digit, and "
               "none of Lua's own words.")
                .arg(name);
    }
    if (symbol.kind == LuaSymbol::Global && luaGlobals().contains(name)) {
        return QObject::tr("%1 is the device's own name.").arg(name);
    }
    for (const LuaFile &f : files) {
        bool touched = false;
        for (const CodePlace &p : places) {
            touched = touched || p.rel == f.rel;
        }
        if (!luaSyntaxError(f.text.toUtf8(), f.rel).isEmpty()) {
            continue;
        }
        const Reader a(f.text);
        if (symbol.kind == LuaSymbol::Field) { // "item.size" when item has a size already
            QSet<QString> tables;
            for (const NameUse &u : a.uses) {
                const CodePlace here = placeOf(f, a.t[u.token]);
                for (const CodePlace &p : places) {
                    if (p.rel == f.rel && p.line == here.line && p.col == here.col &&
                        !u.base.isEmpty()) {
                        tables << u.base;
                    }
                }
            }
            for (const NameUse &u : a.uses) {
                if (u.kind == LuaSymbol::Field && a.t[u.token].text == name &&
                    tables.contains(u.base)) {
                    return QObject::tr("There is a %1.%2 already (%3, line %4).")
                        .arg(u.base, name, f.rel)
                        .arg(a.t[u.token].line);
                }
            }
        }
        if (symbol.kind == LuaSymbol::Global) {
            for (const NameUse &u : a.uses) {
                if (u.kind == LuaSymbol::Global && a.t[u.token].text == name) {
                    return QObject::tr("There is a global %1 already (%2, line %3).")
                        .arg(name, f.rel)
                        .arg(a.t[u.token].line);
                }
            }
        }
        if (!touched) {
            continue;
        }
        // Read again with the new name: every name must still mean what it did.
        const Reader b(renamePlaces(f.rel, f.text, places, name));
        for (int i = 0; i < a.uses.size(); i++) {
            if (i >= b.uses.size() || a.uses[i].kind != b.uses[i].kind ||
                a.uses[i].decl != b.uses[i].decl) {
                return QObject::
                    tr("There is another %1 here already (%2, line %3): the code would change its "
                       "meaning.")
                        .arg(name, f.rel)
                        .arg(a.t[a.uses[i].token].line);
            }
        }
    }
    return QString();
}
