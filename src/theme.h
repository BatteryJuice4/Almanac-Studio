// theme.h — Studio's look (user, 2026-12-11: dark like Godot's editor, Light as a choice):
// the Fusion style with our own palettes and a small style sheet, and the toolbar and
// file icons, drawn in code in the theme's colours (no image files).
#pragma once

#include <QColor>
#include <QIcon>
#include <QObject>
#include <QString>

class Theme : public QObject
{
    Q_OBJECT
  public:
    enum Kind { Dark, Light, System };
    enum Icon {
        Play, Stop, Pause, Continue, StepOver, StepIn, StepOut,
        Design, Script, Device, Guide,
        Folder, FileLua, FileForm, FileCode, FileJson, FileImage, FileText, File,
        Settings, Check, Problem, Warning, Info, Output, Debugger, Scene, Inspector, Add,
        Package, Publish, Card, Git
    };
    static Theme *instance();
    // Applies the saved choice (QSettings "ui/theme", Dark by default).
    static void applySaved();
    static void apply(Kind k);
    static Kind kind();
    static bool isDark();
    static QString name(Kind k);
    static QIcon icon(Icon i);
    // Colours for messages: errors, warnings and notes, readable on the theme.
    static QColor errorColor();
    static QColor warningColor();
    static QColor accent();
  signals:
    void changed();

  private:
    Kind kind_ = Dark;
};
