// aipanel.h — the AI dock (docs/ai.md): a chat about the open project with whichever AI the
// user's plugins bring. It shows the conversation (aichat.h), what its tools did, the
// changes that wait for the user, and what it used. It names no AI itself.
#pragma once

#include <QImage>
#include <QTextBrowser>
#include <QVector>
#include <QWidget>

#include "aikeep.h"

class AiChat;
class QComboBox;
class QMenu;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;
class QTimer;
class QToolButton;

// The conversation's text. Nothing in it is loaded from a file or an address.
class AiTranscript : public QTextBrowser
{
    Q_OBJECT
  public:
    explicit AiTranscript(AiChat *chat, QWidget *parent = nullptr);
    void showAll();  // again from the start (the theme changed, a new conversation)
    void showLast(); // the entries that are new, and the last one shown if it changed
    void touch()     // it did
    {
        changed_ = true;
    }

  protected:
    QVariant loadResource(int type, const QUrl &name) override;
    void resizeEvent(QResizeEvent *e) override; // stays at the end

  signals:
    void openFile(const QString &path);

  private:
    void put(int i);
    void follow(const QUrl &url);
    AiChat *chat_;
    int shown_ = 0;  // entries in the document
    int lastAt_ = 0; // where the last of them starts
    bool changed_ = false, atEnd_ = true, resizing_ = false;
};

class AiPanel : public QWidget
{
    Q_OBJECT
  public:
    explicit AiPanel(AiChat *chat, QWidget *parent = nullptr);

    // Puts a question in the box for the user to send, or change first.
    void suggest(const QString &text, const QVector<QImage> &pictures = {});
    void setWaiting(int changes); // changes that wait for the user
    void setProject(const QString &dir); // its kept chats; the conversation starts anew
    AiTranscript *transcript() const
    {
        return text_;
    }
    QPlainTextEdit *input() const
    {
        return input_;
    }

  signals:
    void screenWanted(); // the device's screen, for the question: attach()
    void showChanges();
    void acceptAll();
    void findPlugins();
    void showGuide(); // the page about AIs and how to add one
    void openFile(const QString &path); // the one a line of the conversation names

  public slots:
    void attach(const QImage &img);

  protected:
    bool eventFilter(QObject *o, QEvent *e) override;

  private:
    void refresh(); // providers, buttons, what was used
    void send();
    void limits();
    void showAttached();
    void fillChats(); // the Chats menu
    void keep();      // writes the conversation, if this project's are kept

    AiChat *chat_;
    AiKeep keep_;
    bool opening_ = false; // a kept one: nothing to write
    QString kept_;          // the conversation's id among the kept ones
    QStringList asked_;     // questions, for the Up key
    int recall_ = 0;        // how far back it is; 0: the text is the user's own
    QMenu *chatsMenu_;
    QLabel *busy_;
    QTimer *ticks_;
    int seconds_ = 0;
    QStackedWidget *pages_;
    QComboBox *provider_, *model_;
    QToolButton *settings_, *used_, *chats_, *new_, *screen_;
    AiTranscript *text_;
    QWidget *waitBar_;
    QLabel *waitText_, *attached_, *goes_;
    QPlainTextEdit *input_;
    QPushButton *send_, *goOn_;
    QTimer *soon_;
    QVector<QImage> pictures_;
};
