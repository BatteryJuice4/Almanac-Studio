// findwidgets.h — finding things (user, 2026-12-11; search.h does the matching):
//  - FindBar: under the editor, Find (Ctrl+F) and Replace (Ctrl+H) in the open file, F3 /
//    Shift+F3 for the next and the one before, every match highlighted.
//  - SearchPanel: Find in Files (Ctrl+Shift+F), a dock: every match in the project's text
//    files (open files as they are in the editor, saved or not), grouped by file; Replace
//    All in them.
//  - CommandPalette: Ctrl+Shift+P runs any menu command by typing part of its name;
//    Ctrl+P opens a project file the same way; ":" and a number goes to that line.
#pragma once

#include <QDialog>
#include <QWidget>
#include <functional>

#include "search.h"

class CodeEditor;
class QCheckBox;
class QKeyEvent;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QToolButton;
class QTreeWidget;

// The three switches the find bar and the panel share: Aa, whole word, .*
class SearchToggles : public QWidget
{
    Q_OBJECT
  public:
    explicit SearchToggles(QWidget *parent = nullptr);
    SearchOptions options() const;
    void setOptions(const SearchOptions &o);
  signals:
    void changed();

  private:
    QToolButton *case_, *word_, *regex_;
};

class FindBar : public QWidget
{
    Q_OBJECT
  public:
    explicit FindBar(QWidget *parent = nullptr);
    void setEditor(CodeEditor *ed); // the file the bar works on (nullptr: none)
    void open(bool replace);        // shown, with the selected word as the query
    void close();
    bool find(bool backwards = false); // the next match from the cursor (wraps)
    int replaceAll();                  // in one undo step; how many
    void replaceOne();                 // the chosen match, then the next one
    QLineEdit *query()
    {
        return query_;
    }
    QLineEdit *replacement()
    {
        return replace_;
    }
    SearchToggles *toggles()
    {
        return toggles_;
    }
    QString countText() const;

  protected:
    void keyPressEvent(QKeyEvent *e) override;

  private:
    QRegularExpression pattern(bool quiet = false);
    void refresh(); // the highlights and the count

    CodeEditor *ed_ = nullptr;
    QLineEdit *query_, *replace_;
    SearchToggles *toggles_;
    QLabel *count_;
    QWidget *replaceRow_;
};

class SearchPanel : public QWidget
{
    Q_OBJECT
  public:
    explicit SearchPanel(QWidget *parent = nullptr);
    // the project's folder ("" closes), and the text of a file open in an editor (a null
    // QString if it isn't open)
    void setRoot(const QString &dir);
    void setOpenText(std::function<QString(const QString &rel)> f)
    {
        openText_ = std::move(f);
    }
    // writes a replaced file: through its editor if open (one undo step), else to disk
    void setWriter(std::function<bool(const QString &rel, const QString &text)> f)
    {
        writer_ = std::move(f);
    }
    void focusQuery(const QString &text = QString());
    void search();    // now
    int replaceAll(); // in every file found; how many
    QList<SearchHit> hits() const
    {
        return hits_;
    }
    QLineEdit *query()
    {
        return query_;
    }
    QLineEdit *replacement()
    {
        return replace_;
    }
    SearchToggles *toggles()
    {
        return toggles_;
    }
    QTreeWidget *results()
    {
        return results_;
    }

  signals:
    void openHit(const QString &rel, int line, int col, int length);

  private:
    QString root_;
    std::function<QString(const QString &)> openText_;
    std::function<bool(const QString &, const QString &)> writer_;
    QLineEdit *query_, *replace_;
    SearchToggles *toggles_;
    QPushButton *replaceAll_;
    QLabel *status_;
    QTreeWidget *results_;
    QList<SearchHit> hits_;
    class QTimer *timer_;
};

class CommandPalette : public QDialog
{
    Q_OBJECT
  public:
    struct Entry {
        QString text;   // "Run ▸ Run Tests", "src/main.c"
        QString detail; // its shortcut, or the file's folder
        std::function<void()> run;
        bool command = true; // a command (">"), else a file
    };
    explicit CommandPalette(QWidget *parent = nullptr);
    // A ">" first shows the commands, otherwise the files; ":N" goes to line N (goToLine).
    void setEntries(const QList<Entry> &e)
    {
        entries_ = e;
    }
    void setGoToLine(std::function<void(int)> f)
    {
        goToLine_ = std::move(f);
    }
    void popup(const QString &start); // over the parent's top, the filter set to start
    QLineEdit *filter()
    {
        return filter_;
    }
    QListWidget *list()
    {
        return list_;
    }
    bool runChosen(); // what Enter does

  protected:
    bool eventFilter(QObject *o, QEvent *e) override;

  private:
    void fill();
    void fitHeight(); // as tall as its rows (at most 12)

    QList<Entry> entries_;
    QList<int> shown_; // entries_ index per row (-1: go to line)
    std::function<void(int)> goToLine_;
    QLineEdit *filter_;
    QListWidget *list_;
};
