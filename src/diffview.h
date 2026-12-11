// diffview.h — a read-only view of a change: the lines added and removed, with a few lines
// around them, or a whole patch as Git writes it. Used for AI programs' changes
// (changereview.h) and the Git panel's (gitpanel.h).
#pragma once

#include <QPlainTextEdit>

class DiffView : public QPlainTextEdit
{
    Q_OBJECT
  public:
    explicit DiffView(QWidget *parent = nullptr);
    void setDiff(const QString &before, const QString &after, bool isNew = false);
    void setPatch(const QString &patch); // `git show`'s text
};
