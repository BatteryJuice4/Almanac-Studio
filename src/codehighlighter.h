// codehighlighter.h — C and Rust syntax colors for native apps: keywords, numbers,
// strings, // and /* */ comments, and the app API (pda_* in C, pda:: in Rust).
#pragma once

#include <QRegularExpression>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>

class CodeHighlighter : public QSyntaxHighlighter
{
    Q_OBJECT
  public:
    enum class Lang { C, Rust };
    CodeHighlighter(QTextDocument *doc, Lang lang);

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
