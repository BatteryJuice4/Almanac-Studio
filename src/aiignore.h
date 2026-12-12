// aiignore.h — the files an app's author keeps from AIs (docs/ai.md): .aiignore in the
// project's folder, written like .gitignore. Hidden files and folders are always kept.
#pragma once

#include <QRegularExpression>
#include <QString>
#include <QVector>

class AiIgnore
{
  public:
    static AiIgnore read(const QString &projectDir); // no file: only hidden ones are kept
    static AiIgnore parse(const QString &text);
    // `rel`: a clean path in the project ("art/logo.png"). True: no AI may see it.
    bool hides(const QString &rel) const;

  private:
    struct Rule {
        QRegularExpression re;
        bool folderOnly = false, shows = false; // "name/", "!name"
    };
    QVector<Rule> rules_;
};
