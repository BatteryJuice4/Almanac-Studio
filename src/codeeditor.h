// codeeditor.h — a plain-text code editor: line numbers, current line, an error mark,
// Lua highlighting for .lua files and completion of the device API (pda.*).
#pragma once

#include <functional>

#include "lsp.h"

#include <QHash>
#include <QPlainTextEdit>
#include <QRegularExpression>

class QCompleter;

// Code help from a language server (lsp.h) for C and Rust files: the window sets these
// for an editor whose project has one running.
struct CodeHelp {
    std::function<void(int line, int col, std::function<void(const QList<LspCompletion> &)>)> complete;
    std::function<void(int line, int col)> definition; // F12, Ctrl+click
    std::function<void(int line, int col, std::function<void(const QString &)>)> hover;
};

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

    // The text made `to` in one Undo step, changing only the lines that differ: the cursor
    // and the breakpoints stay where they are.
    void replaceText(const QString &to);
    // The window's actions for the right-click menu, after the usual ones.
    void setMenuActions(const QList<QAction *> &actions)
    {
        menuActions_ = actions;
    }

    // The file as the last commit has it: the lines that differ are marked beside their
    // numbers, as they are typed. A null text: no marks (not in Git, or a new file).
    void setCommittedText(const QString &text);
    enum LineMark { Added = 1, Changed = 2, Removed = 4 }; // Removed: lines gone above it
    QHash<int, int> lineMarks() const // by line, from 1
    {
        return marks_;
    }

    void goToLine(int line);
    void markError(int line, const QString &message); // 0 clears
    // Breakpoints (Lua files): a click in the line numbers toggles one. They move with
    // the text as it is edited.
    QList<int> breakpoints() const;
    void setBreakpoints(const QList<int> &lines);
    void markExecution(int line); // where the app is stopped; 0 clears
    // "pda.button" or "app.control" at the text cursor (for F1), or empty.
    QString callAtCursor() const;
    int errorLine() const
    {
        return errorLine_;
    }

    void setCodeHelp(const CodeHelp &help);
    bool hasCodeHelp() const
    {
        return bool(help_.complete);
    }
    // The server's errors and warnings: wavy lines, their text as a tooltip.
    void setDiagnostics(const QList<LspDiagnostic> &list);
    // The find bar's matches, drawn behind the text (an empty pattern clears them).
    void setSearchHighlight(const QRegularExpression &re);
    QList<LspDiagnostic> diagnostics() const
    {
        return diags_;
    }
    void requestCompletion(); // Ctrl+Space; also while typing

    // The API names offered after "pda." (from the OS's Lua bindings).
    static void setApiNames(const QStringList &names);
    static const QStringList &apiNames();
    // A plugin's code: studio.* and test.* instead of pda.*.
    static void setPluginCode(bool on);

    int lineNumberWidth() const;
    void paintLineNumbers(QPaintEvent *e);
    void gutterClicked(int y);

  signals:
    void breakpointToggled(int line, bool on);
    void saved();

  protected:
    void resizeEvent(QResizeEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    bool viewportEvent(QEvent *e) override;

  private:
    void makeHighlighter();
    class QSyntaxHighlighter *highlighter_ = nullptr;
    void updateSelections();
    QString wordBeforeCursor() const;
    QString identBeforeCursor() const; // letters, digits and _ (C and Rust)
    QTextCursor rangeCursor(int line, int col, int endLine, int endCol) const;
    QList<QAction *> menuActions_;
    void updateMarks();
    QString committed_;
    QHash<int, int> marks_;
    class QTimer *marksTimer_ = nullptr;
    CodeHelp help_;
    QList<LspDiagnostic> diags_;
    QRegularExpression search_;
    class QStandardItemModel *items_ = nullptr; // the server's completions

    QString path_;
    QWidget *gutter_;
    QCompleter *completer_ = nullptr;
    int errorLine_ = 0;
    int execLine_ = 0;
    QString errorMessage_;
};
