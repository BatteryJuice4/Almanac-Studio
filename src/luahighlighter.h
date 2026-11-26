// luahighlighter.h — Lua syntax colors, with the app API (pda.*, app.*) marked too.
#pragma once

#include <QRegularExpression>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>

class LuaHighlighter : public QSyntaxHighlighter
{
    Q_OBJECT
  public:
    explicit LuaHighlighter(QTextDocument *doc);

  protected:
    void highlightBlock(const QString &text) override;

  private:
    struct Rule {
        QRegularExpression re;
        QTextCharFormat format;
    };
    QList<Rule> rules_;
    QTextCharFormat string_, comment_;
};
