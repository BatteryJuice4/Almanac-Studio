// consoleview.h — the device's log while an app runs: print() output, errors (red, and a
// click on one opens the file at the line).
#pragma once

#include <QPlainTextEdit>

class ConsoleView : public QPlainTextEdit
{
    Q_OBJECT
  public:
    explicit ConsoleView(QWidget *parent = nullptr);
    void setAppId(const QString &id)
    {
        appId_ = id;
    }
    void setProjectDir(const QString &dir)
    {
        projectDir_ = dir;
    } // compiler messages' paths
    void setAppOnly(bool on)
    {
        appOnly_ = on;
    } // only the app's own lines and errors
    void addLine(int level, const QString &tag, const QString &message);
    void addNote(const QString &text); // Studio's own messages

  signals:
    void locationClicked(const QString &file, int line);

  protected:
    void mouseReleaseEvent(QMouseEvent *e) override;

  private:
    QString appId_, projectDir_;
    bool appOnly_ = true;
};
