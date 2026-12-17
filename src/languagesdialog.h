// languagesdialog.h — Device ▸ In Every Language...: the app's first screen in each of the
// languages its manifest lists, drawn by the device's own code, with the text that is cut
// short there ("...", or longer than a control holds). The pictures come from Studio's
// `--draw-screen --lang` processes (screencheck.h), so the device in the window goes on.
#pragma once

#include <QDialog>
#include <QList>
#include <QScopedPointer>
#include <QStringList>
#include <QTemporaryDir>

#include "project.h"

class QLabel;
class QListWidget;
class QProcess;
class QPushButton;

// A text the device cut short: one `cut X,Y WIDTH "TEXT"` line of `--draw-screen --lang`.
struct LanguageCut {
    int x = 0, y = 0;
    int width = 0; // -1: longer than a control holds (63 bytes), else the pixels it had
    QString text;
};
// Reads one line; false if it isn't one.
bool parseLanguageCut(const QString &line, LanguageCut *out);
// What to tell about it ("de: “Änderungen speichern” is cut short (100 pixels at 8, 32)").
QString describeLanguageCut(const QString &tag, const LanguageCut &cut);

class LanguagesDialog : public QDialog
{
    Q_OBJECT
  public:
    explicit LanguagesDialog(QWidget *parent = nullptr);
    ~LanguagesDialog() override;
    void setProject(const Project &p);
    void draw(); // again, as the project is saved now
    void setProgram(const QString &program) // Studio itself (tests set it)
    {
        program_ = program;
    }
    bool isDrawing() const
    {
        return proc_ != nullptr;
    }
    // What was found, as listed (tests read it).
    QStringList issues() const;

  signals:
    void done();

  private:
    void build();
    void next();
    void cancel();

    Project project_;
    QString program_;
    QStringList tags_;
    int at_ = 0;
    QScopedPointer<QTemporaryDir> tmp_;
    QProcess *proc_ = nullptr;
    QLabel *what_, *note_;
    QWidget *row_ = nullptr;
    class QHBoxLayout *rowLayout_;
    QList<QLabel *> pictures_, names_;
    QListWidget *issues_;
    QPushButton *again_;
    int found_ = 0;
};
