// codeeditor.h — a plain-text code editor: line numbers, current line, an error mark,
// Lua highlighting for .lua files and completion of the device API (pda.*).
#pragma once

#include <QPlainTextEdit>

class QCompleter;

class CodeEditor : public QPlainTextEdit
{
    Q_OBJECT
  public:
    explicit CodeEditor(const QString &path, QWidget *parent = nullptr);

    QString path() const
    {
        return path_;
    }
    bool load(QString *error);
    bool save(QString *error);
    bool isModified() const
    {
        return document()->isModified();
    }

    void goToLine(int line);
    void markError(int line, const QString &message); // 0 clears
    int errorLine() const
    {
        return errorLine_;
    }

    // The API names offered after "pda." (from the OS's Lua bindings).
    static void setApiNames(const QStringList &names);

    int lineNumberWidth() const;
    void paintLineNumbers(QPaintEvent *e);

  protected:
    void resizeEvent(QResizeEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;

  private:
    void updateSelections();
    QString wordBeforeCursor() const;

    QString path_;
    QWidget *gutter_;
    QCompleter *completer_ = nullptr;
    int errorLine_ = 0;
    QString errorMessage_;
};
