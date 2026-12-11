// changereview.h — AI programs' changes to the project, shown old against new before they
// are made (docs/ai.md, "Staying in control"): Accept, Decline (with a word to the
// program), Accept All, and Undo for one already made. mcpedit.cpp keeps the changes and
// makes them; this only shows them.
#pragma once

#include <QList>
#include <QString>
#include <QWidget>

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;

struct AiChange {
    enum State { Waiting, Accepted, Declined, Failed, Undone };
    int id = 0;
    QString rel;           // the file, relative to the project
    QString who, why;      // the program, and the reason it gave
    QString before, after; // the file's text
    bool isNew = false;    // the file wasn't there
    State state = Waiting;
    QString note; // what the user said declining it, or why it failed
    int added = 0, removed = 0;
};

class ChangeReview : public QWidget
{
    Q_OBJECT
  public:
    explicit ChangeReview(QWidget *parent = nullptr);

    // All of them, oldest first. The one shown stays, unless it is decided and another
    // waits. select: show this one.
    void setChanges(const QList<AiChange> &changes, int select = 0);
    void setAsk(bool ask); // the "Ask before..." box
    int shown() const      // the change shown (its id), 0 for none
    {
        return shown_;
    }

  signals:
    void decided(int id, bool accept, const QString &comment);
    void acceptAll();
    void undoRequested(int id);
    void askChanged(bool ask);

  private:
    const AiChange *find(int id) const;
    void show(int id);

    QList<AiChange> changes_;
    int shown_ = 0;
    QListWidget *list_;
    QLabel *title_, *why_, *state_;
    QPlainTextEdit *diff_;
    QLineEdit *comment_;
    QPushButton *accept_, *decline_, *all_, *undo_;
    QCheckBox *ask_;
};
