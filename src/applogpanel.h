// applogpanel.h — the App Log dock: what the running app writes with pda.log (pda_log), live,
// below what it wrote in earlier runs (the card's PDA/logs/<id>.log), and its crash report
// (PDA/logs/<id>.crash.txt, pda.h revision 48) when one is written: after a crash in Run, in a
// background run, or by a native app.
#pragma once

#include <QDateTime>
#include <QFileSystemWatcher>
#include <QPlainTextEdit>
#include <QWidget>

class AppLogPanel : public QWidget {
    Q_OBJECT
public:
    explicit AppLogPanel(QWidget *parent = nullptr);

    // The project whose log this shows, on the device whose card is at cardRoot. Shows the
    // log of earlier runs and the crash report there is now; new reports are announced.
    void setApp(const QString &cardRoot, const QString &id);
    void addLine(const QString &text);   // a pda.log line, as it happens
    void addMarker(const QString &text); // "Run", "Background run" ...
    QString text() const { return view_->toPlainText(); }
    QPlainTextEdit *view() const { return view_; }
    // Looks for a new crash report now (also done when the logs folder changes).
    void checkCrash();

signals:
    void crashReport(const QString &report); // a new <id>.crash.txt

private:
    void watch();
    QString logsDir() const;

    QPlainTextEdit *view_;
    QFileSystemWatcher watcher_;
    QString cardRoot_, id_;
    QDateTime crashSeen_; // the report's time when last shown
};
