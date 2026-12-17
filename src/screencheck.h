// screencheck.h — a form, or the app's first screen, on every screen an Almanac may have
// (docs/plugins.md, round 3): drawn by the device's own code on each panel, in mono and in
// color where the panel has it, and what won't look right there (text that is cut, controls
// that don't follow a bigger screen).
//
// The pictures come from other Studio processes with no window (`almanac-studio
// --draw-screen`), so the device in the window goes on undisturbed.
#pragma once

#include <QImage>
#include <QObject>
#include <QScopedPointer>
#include <QSize>
#include <QStringList>
#include <QTemporaryDir>

#include "form.h"
#include "project.h"

class QProcess;

struct ScreenKind {
    QString panel; // simlib's name
    bool color;
    QString label; // "4.4\" mono (the device)"
    QSize area;    // the app area of an app with "screen": "any"
};
const QList<ScreenKind> &screenKinds();

// What won't look right on some screen. anyScreen: the app's manifest says "screen": "any"
// (otherwise it keeps to 240 x 240 everywhere, and only cut text is told).
QStringList screenIssues(const Form &form, bool anyScreen);

// Studio's preview app, which shows a form as the app would: a package at `dir`, whose
// folder must be kPreviewId.pda. Pictures come from the project ("pkg:" names).
extern const char *const kPreviewId;
bool writeFormPreview(const QString &dir, const Form &form, const QString &formName,
                      const Project &p, bool anyScreen);

// The command line's side: runs the package at `dir` on a fresh device in `work` and saves
// its first screen as `out`. 0, or 1 (the app failed) or 100 (it couldn't start), with
// the reason on stderr.
// With lang, the app is shown in that language and each text cut short is printed on stdout
// as `cut X,Y WIDTH "TEXT"` (WIDTH -1: too long for its control).
int drawScreenCommand(const QString &dir, const QString &panel, bool color, const QString &out,
                      const QString &work, const QString &lang = QString());

struct ScreenPicture {
    QImage image;  // null if it couldn't be drawn
    QString error; // why, or how the app failed
};

// Draws one thing on all of screenKinds(), one after another.
class ScreenDrawer : public QObject
{
    Q_OBJECT
  public:
    explicit ScreenDrawer(QObject *parent = nullptr);
    ~ScreenDrawer() override;
    // Each cancels one already going.
    void drawForm(const Form &form, const QString &formName, const Project &p);
    void drawApp(const Project &p); // as it is saved (a native app: as last built)
    void cancel();
    bool isRunning() const
    {
        return proc_ != nullptr;
    }
    void setProgram(const QString &program) // Studio itself (tests set it)
    {
        program_ = program;
    }
    const QList<ScreenPicture> &pictures() const // as many as were drawn so far
    {
        return pictures_;
    }

  signals:
    void drawn(int kind); // pictures()[kind], of screenKinds()[kind]
    void done();

  private:
    void next();
    QString program_, package_;
    QScopedPointer<QTemporaryDir> tmp_;
    QProcess *proc_ = nullptr;
    QList<ScreenPicture> pictures_;
};
