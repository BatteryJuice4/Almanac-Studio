// pretendweb.h — Device ▸ Pretend Web: web addresses the app asks for, answered from files in
// the project instead of the internet, so it can be tried offline, with an error, or with an
// answer the real service seldom gives.
//
// The list is the project's tests/pretend.txt, written as lines a test script takes as they
// are ("web pretend URL FILE [STATUS] [TYPE]", the simulator's command: os/sim/README.md), so
// they can be copied into a test; the answers are files under tests/pretend/. Like the rest of
// tests/, none of it goes to the device. A line "# pretend: off" keeps the list but stops using it.
#pragma once

#include <QDialog>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

class QCheckBox;
class QLabel;
class QPlainTextEdit;
class QTableWidget;

struct PretendAnswer {
    QString url;  // http(s)://host[:port]/path, '*' at its end matching the rest
    QString file; // relative to tests/ ("pretend/forecast.json"), or "-" for nothing
    int status = 200;
    QString type; // empty: from the file's extension
};

namespace PretendWeb
{
QString listPath(const QString &projectDir);
QList<PretendAnswer> load(const QString &projectDir, bool *on = nullptr);
bool save(const QString &projectDir, const QList<PretendAnswer> &answers, bool on, QString *error);
// The simulator commands for the next start: always "web pretend-clear" (an earlier run's
// answers go), then, when the list is on and has answers, Wi-Fi joined to the simulator's
// network and a "web pretend" for each with its file's whole path.
QStringList commands(const QString &projectDir);
// One line about what is pretended, for the console ("" when nothing is).
QString summary(const QString &projectDir);
// Whether the text is an address the list takes (http:// or https:// and a host).
bool validUrl(const QString &url);
} // namespace PretendWeb

class PretendWebDialog : public QDialog
{
    Q_OBJECT

  public:
    explicit PretendWebDialog(const QString &projectDir, QWidget *parent = nullptr);

    // Adds an answer (as Add... does, without asking): for tests.
    void addAnswer(const QString &url, const QString &body, int status = 200);
    QTableWidget *table() const { return table_; }
    QPlainTextEdit *body() const { return body_; }
    QCheckBox *useBox() const { return use_; }
    bool saveAll(QString *error); // what OK does

  private:
    void add();
    void remove();
    void chooseFile();
    void showBody();
    void keepBody();
    void addRow(const PretendAnswer &a);
    QString freeName(const QString &url, const QString &body) const;

    QString dir_;
    QTableWidget *table_ = nullptr;
    QPlainTextEdit *body_ = nullptr;
    QLabel *bodyNote_ = nullptr;
    QCheckBox *use_ = nullptr;
    QHash<QString, QString> edited_; // file (relative to tests/) -> its new text
    int shown_ = -1;                 // the row whose answer the editor shows
    QString loaded_;                 // what the editor was given for it
};
