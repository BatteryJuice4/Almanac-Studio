// terminalview.h — a terminal screen drawn from the OS's own VT100/xterm emulator
// (os/firmware/os/vt.c, rule 1: no second implementation, and no GPL terminal library).
// Bytes from a program go in through feed(); keys come out as bytes through input().
// Used by the Terminal docks: a shell on this PC (PtyShell) and the device's command line.
#pragma once

#include <QByteArray>
#include <QWidget>

#include <memory>

struct vt;

class TerminalView : public QWidget
{
    Q_OBJECT
  public:
    explicit TerminalView(QWidget *parent = nullptr);
    ~TerminalView() override;

    void feed(const QByteArray &bytes);
    void reset();      // a clean screen (scrollback kept)
    int cols() const;
    int rows() const;
    // The text showing (rows joined by '\n', trailing spaces cut): for tests and Copy.
    QString screenText() const;
    // A line shown on the screen without going through a program (dimmed notes).
    void note(const QString &text);

  signals:
    void input(const QByteArray &bytes);
    void resized(int cols, int rows);

  protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void keyPressEvent(QKeyEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    bool focusNextPrevChild(bool) override
    {
        return false; // Tab goes to the program
    }

  private:
    void layoutGrid();
    QPoint cellAt(QPoint pos) const;
    QString selectedText() const;
    void copy();
    void paste();
    void sendKey(int vtKey);

    std::unique_ptr<unsigned char[]> mem_;
    struct vt *vt_;
    QFont font_;
    int cw_ = 8, ch_ = 16, ascent_ = 12;
    int back_ = 0; // lines into the scrollback
    QPoint selFrom_{-1, -1}, selTo_{-1, -1};
    bool selecting_ = false;
};
