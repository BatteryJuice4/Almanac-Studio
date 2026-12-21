// mainwindow.cpp — Almanac Studio's main window.
#include "mainwindow.h"
#include "applogpanel.h"
#include "places.h"
#include "aichat.h"
#include "aipanel.h"
#include "mcptools.h"
#include "mcpserver.h"
#include "mcplink.h"

#include "examples.h"
#include "fillcard.h"

#include "nativebuild.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QMimeData>
#include <QDropEvent>
#include <QDirIterator>
#include <QActionGroup>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QDialog>
#include <QSpinBox>
#include <QFormLayout>
#include <QAbstractFileIconProvider>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <algorithm>
#include <QStackedWidget>
#include <QToolButton>
#include <QSignalBlocker>
#include <QGroupBox>
#include <QDateTime>
#include <QRegularExpression>
#include <QTextBlock>
#include <QPointer>
#include <QWidgetAction>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QStandardItemModel>
#include <QSplitter>
#include <QStandardPaths>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QStatusBar>
#include <QTabWidget>
#include <QTextCursor>
#include <QTime>
#include <QTimer>
#include <QToolBar>
#include <QTreeView>
#include <QTreeWidget>
#include <QListWidget>
#include <QUrl>
#include <QVBoxLayout>

#include "codeeditor.h"
#include "codeformat.h"
#include "consoleview.h"
#include "form.h"
#include "formcode.h"
#include "lsp.h"
#include "formdesigner.h"
#include "gamedoc.h"
#include "mapeditor.h"
#include "sheeteditor.h"
#include "tuneeditor.h"
#include "gitpanel.h"
#include "gitrepo.h"
#include "guideview.h"
#include "iconeditor.h"
#include "manifestdialog.h"
#include "publishdialog.h"
#include "storeclient.h"
#include "packagecheck.h"
#include "cardpanel.h"
#include "projectmap.h"
#include "studiolang.h"
#include "runjournal.h"
#include "storepreview.h"
#include "pretendweb.h"
#include "perfpanel.h"
#include "plugins.h"
#include "pluginpackage.h"
#include "pluginsdialog.h"
#include "plugintest.h"
#include "pluginwindow.h"
#include "luacheck.h"
#include "manifest.h"
#include "simdevice.h"
#include "ptyshell.h"
#include "terminalview.h"
#include "testspanel.h"
#include "findwidgets.h"
#include "buildtoolsdialog.h"
#include "simlib.h"
#include "simview.h"
#include "history.h"
#include "lesson.h"
#include "starters.h"
#include "newversion.h"
#include "langfiles.h"
#include "theme.h"
#include "projectsettings.h"
#include "renamedialog.h"
#include "screencheck.h"
#include "screensdialog.h"
#include "languagesdialog.h"
#include "projectmanager.h"

namespace
{
// The Files dock's icons: the theme's, by kind of file.
class FileIcons : public QAbstractFileIconProvider
{
  public:
    QIcon icon(IconType t) const override
    {
        return Theme::icon(t == Folder ? Theme::Folder : Theme::File);
    }
    QIcon icon(const QFileInfo &fi) const override
    {
        if (fi.isDir()) {
            return Theme::icon(Theme::Folder);
        }
        QString s = fi.suffix().toLower();
        if (s == "lua") {
            return Theme::icon(fi.dir().dirName() == "forms" ? Theme::FileForm : Theme::FileLua);
        }
        if (s == "c" || s == "h" || s == "rs" || s == "toml" || fi.fileName() == "CMakeLists.txt") {
            return Theme::icon(Theme::FileCode);
        }
        if (s == "json") {
            return Theme::icon(Theme::FileJson);
        }
        if (s == "pbm" || s == "png" || s == "jpg") {
            return Theme::icon(Theme::FileImage);
        }
        if (s == "txt" || s == "md") {
            return Theme::icon(Theme::FileText);
        }
        return Theme::icon(Theme::File);
    }
};

// The Files dock's names, in the colour of what Git says of them, with its letter.
class GitMarks : public QStyledItemDelegate
{
  public:
    GitMarks(QFileSystemModel *files, QObject *parent) : QStyledItemDelegate(parent), files_(files) {}
    void setState(const GitState &s)
    {
        marks_.clear();
        for (const GitChange &c : s.changes) {
            const QString path = QDir::cleanPath(s.top + "/" + s.prefix + c.rel);
            marks_[path] = {GitPanel::letterOf(c), GitPanel::colorOf(c.kind)};
            QString up = QFileInfo(path).path(); // its folders, up to the project's
            while (up.size() > s.top.size() + s.prefix.size() && !marks_.contains(up)) {
                marks_[up] = {QString(), GitPanel::colorOf(GitChange::Modified)};
                up = QFileInfo(up).path();
            }
        }
    }
    void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &i) const override
    {
        const auto m = marks_.constFind(files_->filePath(i));
        if (m == marks_.constEnd()) {
            QStyledItemDelegate::paint(p, o, i);
            return;
        }
        QStyleOptionViewItem opt(o);
        opt.palette.setColor(QPalette::Text, m->second);
        QStyledItemDelegate::paint(p, opt, i);
        p->save();
        p->setPen(o.state & QStyle::State_Selected ? o.palette.highlightedText().color() : m->second);
        p->drawText(o.rect.adjusted(0, 0, -4, 0), Qt::AlignRight | Qt::AlignVCenter, m->first);
        p->restore();
    }

  private:
    QFileSystemModel *files_;
    QHash<QString, QPair<QString, QColor>> marks_; // by path
};

// Tabs hold text editors or form designers.
QString tabPath(QWidget *w)
{
    if (auto *e = qobject_cast<CodeEditor *>(w)) {
        return e->path();
    }
    if (auto *d = qobject_cast<FormDesigner *>(w)) {
        return d->path();
    }
    if (auto *s = qobject_cast<ProjectSettings *>(w)) {
        return s->path();
    }
    if (auto *g = qobject_cast<GameDoc *>(w)) {
        return g->path();
    }
    return QString();
}
bool tabModified(QWidget *w)
{
    auto *e = qobject_cast<CodeEditor *>(w);
    auto *d = qobject_cast<FormDesigner *>(w);
    auto *s = qobject_cast<ProjectSettings *>(w);
    auto *g = qobject_cast<GameDoc *>(w);
    return (e && e->isModified()) || (d && d->isModified()) || (s && s->isModified()) || (g && g->isModified());
}
bool saveTab(QWidget *w, QString *err)
{
    if (auto *e = qobject_cast<CodeEditor *>(w)) {
        return !e->isModified() || e->save(err);
    }
    if (auto *d = qobject_cast<FormDesigner *>(w)) {
        return !d->isModified() || d->save(err);
    }
    if (auto *s = qobject_cast<ProjectSettings *>(w)) {
        return s->save(err);
    }
    if (auto *g = qobject_cast<GameDoc *>(w)) {
        return !g->isModified() || g->save(err);
    }
    return true;
}
} // namespace

// Files the debuggers can stop in.
static bool canBreakIn(const QString &path)
{
    for (const char *e : {".lua", ".c", ".h", ".cpp", ".cc", ".hpp", ".rs"}) {
        if (path.endsWith(QLatin1String(e))) {
            return true;
        }
    }
    return false;
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    QString data = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    device_ = new SimDevice(data + "/device", this);
    journal_ = new RunJournal(device_, this);
    connect(device_, &SimDevice::frameReady, this, [this]() {
        if (journalWaiting_) { // the app's first frame: its input counts from here
            journalWaiting_ = false;
            journal_->started();
            if (reloading_) {
                journal_->replay();
            }
        }
    });
    connect(journal_, &RunJournal::done, this, [this](int n) {
        if (reloading_) {
            reloading_ = false;
            console_->addNote(n == 0   ? tr("Reloaded: the app's data put back (nothing to play again).")
                              : n == 1 ? tr("Reloaded: the app's data put back and 1 input played again.")
                                       : tr("Reloaded: the app's data put back and %1 inputs (taps, moves and "
                                            "buttons) played again.")
                                             .arg(n));
            statusBar()->showMessage(tr("Reloaded where it was."), 4000);
        }
    });

    // Left: the project's files.
    files_ = new QFileSystemModel(this);
    files_->setNameFilterDisables(false);
    tree_ = new QTreeView;
    tree_->setModel(files_);
    for (int c = 1; c < files_->columnCount(); c++) {
        tree_->hideColumn(c);
    }
    tree_->header()->hide();
    tree_->setMinimumWidth(140);
    files_->setIconProvider(new FileIcons);
    files_->setReadOnly(false);
    tree_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tree_, &QTreeView::customContextMenuRequested, this, &MainWindow::filesMenu);
    connect(Theme::instance(), &Theme::changed, tree_->viewport(), qOverload<>(&QWidget::update));
    auto *del = new QAction(tr("Delete"), tree_);
    del->setShortcut(QKeySequence::Delete);
    del->setShortcutContext(Qt::WidgetShortcut);
    connect(del, &QAction::triggered, this, [this]() { deleteFile(tree_->currentIndex()); });
    tree_->addAction(del);
    auto *ren = new QAction(tr("Rename"), tree_);
    ren->setShortcut(QKeySequence(Qt::Key_F2));
    ren->setShortcutContext(Qt::WidgetShortcut);
    connect(ren, &QAction::triggered, this, [this]() { renameFile(tree_->currentIndex()); });
    tree_->addAction(ren);
    connect(tree_, &QTreeView::activated, this, [this](const QModelIndex &i) {
        if (files_->isDir(i)) {
            return;
        }
        QString rel = QDir(project_.dir).relativeFilePath(files_->filePath(i));
        if (rel == "icon.pbm") {
            editIcon();
        } else {
            openFile(rel);
        }
    });

    // Middle: editors, and the console under them.
    tabs_ = new QTabWidget;
    tabs_->setObjectName("documents");
    tabs_->setTabsClosable(true);
    tabs_->setDocumentMode(true);
    connect(tabs_, &QTabWidget::tabCloseRequested, this, [this](int i) {
        QWidget *w = tabs_->widget(i);
        if (tabModified(w)) {
            auto b = QMessageBox::question(
                this, tr("Close"),
                tr("Save the changes to %1?").arg(QFileInfo(tabPath(w)).fileName()),
                QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
            QString err;
            if (b == QMessageBox::Cancel || (b == QMessageBox::Save && !saveTab(w, &err))) {
                return;
            }
        }
        tabs_->removeTab(i);
        delete w;
        if (!lastTab_.value(Design)) {
            for (QStackedWidget *st : formStacks_) {
                st->setCurrentIndex(0);
            }
        }
        showWorkspaceFiles();
    });

    console_ = new ConsoleView;
    connect(console_, &ConsoleView::locationClicked, this, [this](const QString &file, int line) {
        if (CodeEditor *ed = openFile(file, true)) {
            ed->goToLine(line);
        }
    });
    command_ = new QLineEdit;
    command_->setObjectName("simCommand");
    command_->setPlaceholderText(
        tr("Simulator command, e.g. settime 2026-12-25T09:00, power battery 3700"));
    connect(command_, &QLineEdit::returnPressed, this, [this]() {
        runCommand(command_->text());
        command_->clear();
    });
    auto *appOnly = new QCheckBox(tr("App output only"));
    appOnly->setChecked(true);
    connect(appOnly, &QCheckBox::toggled, console_, &ConsoleView::setAppOnly);
    auto *clear = new QPushButton(tr("Clear"));
    connect(clear, &QPushButton::clicked, console_, &QPlainTextEdit::clear);
    auto *consoleBar = new QHBoxLayout;
    consoleBar->addWidget(command_, 1);
    consoleBar->addWidget(appOnly);
    consoleBar->addWidget(clear);
    auto *consoleBox = new QWidget;
    auto *cl = new QVBoxLayout(consoleBox);
    cl->setContentsMargins(0, 0, 0, 0);
    cl->addWidget(console_, 1);
    cl->addLayout(consoleBar);

    // The debugger: where the app stopped (call stack) and that frame's variables.
    stack_ = new QListWidget;
    stack_->setToolTip(tr("Where the app stopped, and the calls that led there."));
    connect(stack_, &QListWidget::currentRowChanged, this, &MainWindow::showFrame);
    vars_ = new QTreeWidget;
    vars_->setHeaderLabels({tr("Variable"), tr("Value")});
    vars_->setRootIsDecorated(false);
    vars_->setColumnWidth(0, 140);
    vars_->setToolTip(tr("Local variables, then (grey) the enclosing functions' or the file's variables."));
    auto *dbg = new QSplitter;
    dbg->addWidget(stack_);
    dbg->addWidget(vars_);
    dbg->setSizes({240, 460});

    // The device and its buttons (a dock, or the Device workspace's middle).
    view_ = new SimView(device_);
    auto *deviceBox = deviceBox_ = new QWidget;
    auto *dl = new QVBoxLayout(deviceBox);
    dl->setContentsMargins(4, 4, 4, 4);
    dl->addWidget(view_, 1);
    history_ = new HistoryPanel(this);
    card_ = new CardPanel(device_->cardRoot(), this);
    map_ = new ProjectMapPanel(this);
    dl->addWidget(history_->bar());
    auto *buttons = new QHBoxLayout;
    struct {
        const char *label;
        int key;
    } keys[] = {{QT_TR_NOOP("Power"), SIMLIB_KEY_POWER},
                {QT_TR_NOOP("Up"), SIMLIB_KEY_UP},
                {QT_TR_NOOP("Down"), SIMLIB_KEY_DOWN}};
    for (auto k : keys) {
        auto *b = new QPushButton(tr(k.label));
        b->setFocusPolicy(Qt::NoFocus);
        int key = k.key;
        connect(b, &QPushButton::pressed, this, [this, key]() { device_->key(key, true); });
        connect(b, &QPushButton::released, this, [this, key]() { device_->key(key, false); });
        buttons->addWidget(b);
    }
    auto *shotB = new QToolButton;
    shotB->setIcon(Theme::icon(Theme::FileImage));
    shotB->setToolTip(tr("Save the device's screen as a picture in the project's screenshots folder (for the "
                         "store, or your guide) and copy it"));
    shotB->setFocusPolicy(Qt::NoFocus);
    shotB->setAutoRaise(true);
    connect(shotB, &QToolButton::clicked, this, [this]() { saveDeviceScreenshot(); });
    buttons->addWidget(shotB);
    dl->addLayout(buttons);
    auto *opts = new QHBoxLayout;
    panel_ = new QComboBox;
    panel_->addItem(tr("4.4\" mono (the device)"), "ls044");
    panel_->addItem(tr("2.7\" color"), "jdi027");
    panel_->addItem(tr("3.2\" large mono"), "ls032");
    panel_->setToolTip(tr("The screen to simulate. Changing it restarts the device."));
    connect(panel_, &QComboBox::activated, this, [this]() {
        view_->setPanelSize(QSize());
        if (previewing_) {
            previewing_ = false; // restart on the new panel
            previewForm(qobject_cast<FormDesigner *>(tabs_->currentWidget()));
        } else if (device_->isRunning()) {
            run();
        }
    });
    color_ = new QCheckBox(tr("Color"));
    color_->setToolTip(tr("Black and white or color, as the user's setting would be."));
    connect(color_, &QCheckBox::toggled, device_, &SimDevice::setColor);
    opts->addWidget(panel_, 1);
    opts->addWidget(color_);
    dl->addLayout(opts);
    state_ = new QLabel(tr("Not running"));
    dl->addWidget(state_);

    // The middle: the open files (Design and Script), a note when there are none, the
    // device (Device workspace) and the guide.
    center_ = new QStackedWidget;
    // the editors, with the find bar under them (findwidgets.h)
    editorPage_ = new QWidget;
    auto *epl = new QVBoxLayout(editorPage_);
    epl->setContentsMargins(0, 0, 0, 0);
    epl->setSpacing(0);
    findBar_ = new FindBar(editorPage_);
    epl->addWidget(tabs_, 1);
    epl->addWidget(findBar_);
    center_->addWidget(editorPage_);
    empty_ = new QLabel;
    empty_->setAlignment(Qt::AlignCenter);
    empty_->setWordWrap(true);
    empty_->setForegroundRole(QPalette::PlaceholderText);
    center_->addWidget(empty_);
    devicePage_ = new QWidget;
    auto *dpl = new QVBoxLayout(devicePage_);
    dpl->setContentsMargins(0, 0, 0, 0);
    center_->addWidget(devicePage_);
    guidePage_ = new QWidget;
    auto *gpl = new QVBoxLayout(guidePage_);
    gpl->setContentsMargins(0, 0, 0, 0);
    managerBack_ = new QPushButton(tr("Back to Projects"));
    managerBack_->setObjectName("manager-back");
    managerBack_->hide();
    gpl->addWidget(managerBack_, 0, Qt::AlignLeft);
    connect(managerBack_, &QPushButton::clicked, this, &MainWindow::showManager);
    center_->addWidget(guidePage_);
    manager_ = new ProjectManager;
    center_->addWidget(manager_);
    connect(manager_, &ProjectManager::openProject, this, [this](const QString &d) { openProject(d); });
    connect(manager_, &ProjectManager::newProject, this, &MainWindow::newProject);
    connect(manager_, &ProjectManager::versionsAnswered, this, &MainWindow::lookForNewVersion);
    connect(manager_, &ProjectManager::firstApp, this, [this]() { startLesson(); });
    connect(manager_, &ProjectManager::showGuide, this, [this](const QString &page) { showGuide(page); });
    connect(manager_, &ProjectManager::browse, this, &MainWindow::chooseProject);
    connect(manager_, &ProjectManager::openExample, this, [this](const QString &d) { openExampleNamed(d); });
    // only the page that shows has a say in how small the window may be
    const auto fit = [this]() {
        for (int i = 0; i < center_->count(); i++) {
            QWidget *page = center_->widget(i);
            const auto p = page == center_->currentWidget() ? QSizePolicy::Preferred : QSizePolicy::Ignored;
            page->setSizePolicy(p, p);
        }
        center_->updateGeometry();
    };
    connect(center_, &QStackedWidget::currentChanged, this, fit);
    fit();
    setCentralWidget(center_);

    // The docks: moved, tabbed together, floated or closed by the user; each workspace
    // keeps its own arrangement.
    setDockOptions(AnimatedDocks | AllowTabbedDocks | AllowNestedDocks);
    setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
    setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);
    auto dock = [this](const QString &name, const QString &title, QWidget *w) {
        auto *d = new QDockWidget(title, this);
        d->setObjectName(name);
        d->setWidget(w);
        d->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable |
                       QDockWidget::DockWidgetFloatable);
        docks_[name] = d;
        return d;
    };
    dock("files", tr("Files"), tree_);
    dock("output", tr("Output"), consoleBox);
    dock("debugger", tr("Debugger"), dbg);
    dock("device", tr("Device"), deviceBox);
    problems_ = new QTreeWidget;
    problems_->setObjectName("problems-list");
    problems_->setHeaderLabels({tr("Problem"), tr("Where"), tr("From")});
    problems_->setRootIsDecorated(false);
    problems_->header()->setStretchLastSection(false);
    problems_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    problems_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    problems_->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    problems_->setToolTip(tr("Click a problem to go to it."));
    connect(problems_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *it) {
        QString rel = it->data(0, Qt::UserRole).toString();
        int line = it->data(0, Qt::UserRole + 1).toInt();
        bool form = it->data(0, Qt::UserRole + 2).toBool();
        if (rel.isEmpty()) {
            return;
        }
        if (rel == "manifest.json" && !form) {
            editDetails();
        } else if (form) {
            openFile(rel);
        } else if (CodeEditor *ed = openFile(rel, true)) {
            if (line > 0) {
                ed->goToLine(line);
            }
        }
    });
    connect(problems_, &QTreeWidget::itemClicked, problems_, &QTreeWidget::itemActivated);
    problems_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(problems_, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QTreeWidgetItem *it = problems_->itemAt(pos);
        if (!it || !it->data(0, Qt::UserRole + 3).isValid()) {
            return;
        }
        const QString text = it->toolTip(0).isEmpty() ? it->text(0) : it->toolTip(0);
        const QString where = it->text(1);
        QMenu m;
        m.addAction(tr("Copy"), this, [text, where]() {
            QApplication::clipboard()->setText(where.isEmpty() ? text : where + ": " + text);
        });
        if (aiChat_->current()) {
            m.addAction(tr("Ask AI..."), this, [this, text, where]() {
                askAi(where.isEmpty() ? tr("What does this problem mean, and how do I fix it?\n\n%1").arg(text)
                                      : tr("What does this problem in %1 mean, and how do I fix it?\n\n%2")
                                            .arg(where, text));
            });
        }
        m.exec(problems_->viewport()->mapToGlobal(pos));
    });
    dock("problems", tr("Problems"), problems_);
    appLog_ = new AppLogPanel(this);
    dock("applog", tr("App Log"), appLog_);
    connect(appLog_, &AppLogPanel::crashReport, this, [this](const QString &report) {
        // A Lua error in Run is shown at its line already; this also tells of crashes in
        // background runs and of native apps' reports.
        console_->addNote(tr("%1 wrote a crash report: see App Log.").arg(project_.name));
        const SourceLocation loc = findLocation(report, project_.id);
        if (loc.line > 0 && !errorShown_) {
            showError(loc.file, loc.line, loc.message);
        }
        docks_["applog"]->show();
        docks_["applog"]->raise();
    });
    makeTerminals();
    search_ = new SearchPanel(this);
    dock("search", tr("Search"), search_);
    search_->setOpenText([this](const QString &rel) {
        if (CodeEditor *ed = editorFor(rel)) {
            return ed->toPlainText();
        }
        return QString();
    });
    search_->setWriter([this](const QString &rel, const QString &text) {
        if (CodeEditor *ed = editorFor(rel)) { // one step for its Undo; saved with the rest
            QTextCursor c(ed->document());
            c.beginEditBlock();
            c.select(QTextCursor::Document);
            c.insertText(text);
            c.endEditBlock();
            return true;
        }
        QFile f(project_.path(rel));
        return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(text.toUtf8()) >= 0;
    });
    connect(search_, &SearchPanel::openHit, this, [this](const QString &rel, int line, int col, int length) {
        if (CodeEditor *ed = openFile(rel, true)) {
            QTextBlock b = ed->document()->findBlockByNumber(line - 1);
            QTextCursor c(ed->document());
            c.setPosition(b.position() + col);
            c.setPosition(b.position() + col + length, QTextCursor::KeepAnchor);
            ed->setTextCursor(c);
            ed->centerCursor();
            ed->setFocus();
        }
    });
    palette_ = new CommandPalette(this);
    palette_->setGoToLine([this](int line) {
        if (auto *ed = qobject_cast<CodeEditor *>(tabs_->currentWidget())) {
            ed->goToLine(line);
            ed->setFocus();
        }
    });
    tests_ = new TestsPanel(device_, this);
    dock("tests", tr("Tests"), tests_);
    lesson_ = new LessonPanel(this);
    dock("lesson", tr("Lesson"), lesson_);
    lesson_->setSource([this]() { return sourceText("main.lua"); });
    connect(lesson_, &LessonPanel::showGuide, this, [this](const QString &page) { showGuide(page); });
    connect(lesson_, &LessonPanel::useCode, this, [this](const QString &lua) {
        if (CodeEditor *ed = openFile("main.lua", true)) {
            ed->replaceText(lua);
        }
    });
    connect(device_, &SimDevice::penSent, lesson_, [this](int what) {
        if (what == SimDevice::PenUp) {
            lesson_->deviceTapped();
        }
    });
    perf_ = new PerfPanel(device_, this);
    dock("perf", tr("Performance"), perf_);
    dock("history", tr("History"), history_);
    dock("card", tr("Card"), card_);
    dock("map", tr("Map"), map_);
    connect(map_, &ProjectMapPanel::openAt, this, [this](const QString &rel, int line) {
        if (CodeEditor *ed = openFile(rel); ed && line > 0) {
            ed->goToLine(line);
        }
    });
    connect(docks_["map"], &QDockWidget::visibilityChanged, map_, [this](bool on) {
        if (on) {
            map_->refresh();
        }
    });
    connect(card_, &CardPanel::note, this, [this](const QString &t) { console_->addNote(t); });
    connect(history_, &HistoryPanel::picked, this, [this]() { showDock("history"); });
    connect(device_, &SimDevice::momentPassed, history_, [this](const DeviceMoment &m) {
        if (m.run == device_->runs()) { // not one left over from the run before
            history_->add(m);
        }
    });
    makeGit();
    dock("git", tr("Git"), git_);
    connect(docks_["tests"], &QDockWidget::visibilityChanged, tests_, [this](bool on) {
        if (on) {
            tests_->refresh();
        }
    });
    connect(tests_, &TestsPanel::runRequested, this, &MainWindow::runTests);
    connect(tests_, &TestsPanel::recordRequested, this, [this](const QString &name) {
        recordName_ = name;
        if (!project_.isNative()) { // a native app's device is erased when its build ends
            device_->erase();
            card_->resetRoot();
        }
        if (!run()) {
            recordName_.clear();
        }
    });
    connect(tests_, &TestsPanel::openScript, this, [this](const QString &rel, int line) {
        if (CodeEditor *ed = openFile(rel, true)) {
            if (line > 0) {
                ed->goToLine(line);
            }
        }
    });
    tests_->setAiThere([this]() { return aiChat_->current() != nullptr; });
    connect(tests_, &TestsPanel::askAi, this, &MainWindow::askAi);
    connect(tests_, &TestsPanel::note, this, [this](const QString &t) { console_->addNote(t); });
    connect(tests_, &TestsPanel::finished, this, [this](int passed, int failed) {
        statusBar()->showMessage(failed ? tr("Tests: %1 passed, %2 failed.").arg(passed).arg(failed)
                                        : tr("Tests: %1 passed.").arg(passed),
                                 6000);
    });
    problemsTimer_ = new QTimer(this);
    problemsTimer_->setSingleShot(true);
    problemsTimer_->setInterval(600);
    connect(problemsTimer_, &QTimer::timeout, this, &MainWindow::refreshProblems);
    connect(files_, &QFileSystemModel::directoryLoaded, problemsTimer_, qOverload<>(&QTimer::start));
    connect(files_, &QFileSystemModel::fileRenamed, problemsTimer_, qOverload<>(&QTimer::start));
    connect(files_, &QFileSystemModel::rowsRemoved, problemsTimer_, qOverload<>(&QTimer::start));
    connect(files_, &QFileSystemModel::rowsInserted, problemsTimer_, qOverload<>(&QTimer::start));
    // The form designer's panels: the current form's, or a note.
    for (auto k : {std::pair{"controls", tr("Controls")}, std::pair{"scene", tr("Scene")},
                   std::pair{"inspector", tr("Inspector")}}) {
        auto *st = new QStackedWidget;
        auto *note = new QLabel(tr("No form is open."));
        note->setAlignment(Qt::AlignCenter);
        note->setForegroundRole(QPalette::PlaceholderText);
        st->addWidget(note);
        formStacks_[k.first] = st;
        dock(k.first, k.second, st);
    }

    build_ = new NativeBuild(this);
    store_ = new StoreClient(this);
    connect(store_, &StoreClient::published, this,
            [this](bool ok, const QString &version, const QString &page, const QString &error) {
                publishDir_.reset();
                if (!ok) {
                    console_->addLine(3, "store", tr("Not published: %1").arg(error));
                    statusBar()->showMessage(tr("Not published: see the console."));
                    QMessageBox::warning(this, tr("Publish to Store"), tr("Not published: %1").arg(error));
                    return;
                }
                console_->addNote(tr("Published %1 %2: %3").arg(project_.name, version, page));
                statusBar()->showMessage(tr("Published."), 6000);
                QMessageBox box(QMessageBox::Information, tr("Publish to Store"),
                                tr("%1 %2 is in the store:<br><a href=\"%3\">%3</a>")
                                    .arg(project_.name.toHtmlEscaped(), version.toHtmlEscaped(),
                                         page.toHtmlEscaped()),
                                QMessageBox::Ok, this);
                box.setTextFormat(Qt::RichText);
                box.setTextInteractionFlags(Qt::TextBrowserInteraction);
                box.exec();
            });
    connect(build_, &NativeBuild::line, this, &MainWindow::onBuildLine);
    connect(build_, &NativeBuild::finished, this, &MainWindow::onBuildDone);
    connect(device_, &SimDevice::logLine, this, &MainWindow::onLog);
    connect(device_, &SimDevice::paused, this, &MainWindow::onPaused);
    connect(device_, &SimDevice::resumed, this, &MainWindow::onResumed);
    connect(device_, &SimDevice::runningChanged, this, [this](bool on) { tellPlugins(on ? "started" : "stopped"); });
    connect(device_, &SimDevice::crashed, this, [this](const QString &why) {
        const QString text = tr("The app stopped the device: %1.").arg(why);
        console_->addLine(3, "device", text);
        statusBar()->showMessage(text);
    });
    connect(device_, &SimDevice::runningChanged, this, [this](bool on) {
        if (!on) {
            onResumed();
        }
        updateDebugActions();
        updateRunActions();
        state_->setText(!on           ? tr("Not running")
                        : previewing_ ? tr("Showing the form preview")
                                      : tr("Running %1").arg(project_.name));
        view_->update();
    });

    previewTimer_ = new QTimer(this);
    previewTimer_->setSingleShot(true);
    previewTimer_->setInterval(250);
    connect(previewTimer_, &QTimer::timeout, this,
            [this]() { previewForm(qobject_cast<FormDesigner *>(tabs_->currentWidget())); });
    connect(tabs_, &QTabWidget::currentChanged, this, [this]() {
        findBar_->setEditor(qobject_cast<CodeEditor *>(tabs_->currentWidget()));
        if (!qobject_cast<CodeEditor *>(tabs_->currentWidget())) {
            findBar_->hide();
        }
        auto *d = qobject_cast<FormDesigner *>(tabs_->currentWidget());
        if (d) {
            tellConnected(d);
            formStacks_["controls"]->setCurrentWidget(d->paletteWidget());
            formStacks_["scene"]->setCurrentWidget(d->sceneWidget());
            formStacks_["inspector"]->setCurrentWidget(d->inspectorWidget());
        } else if (!lastTab_.value(Design) || qobject_cast<GameDoc *>(tabs_->currentWidget())) {
            for (QStackedWidget *st : formStacks_) {
                st->setCurrentIndex(0);
            }
        }
        if (d && !d->canvas()->isLive() && (previewing_ || !device_->isRunning())) {
            previewForm(d);
        }
    });

    speedLabel_ = new QLabel(this);
    statusBar()->addPermanentWidget(speedLabel_);
    aiLabel_ = new QLabel(this);
    aiLabel_->hide();
    statusBar()->addPermanentWidget(aiLabel_);
    versionLabel_ = new QLabel(this);
    versionLabel_->setObjectName("new-version");
    versionLabel_->setOpenExternalLinks(true);
    versionLabel_->hide();
    statusBar()->addPermanentWidget(versionLabel_);
    newVersion_ = new NewVersion(this);
    connect(newVersion_, &NewVersion::found, this, [this](const QString &version, const QUrl &page) {
        versionLabel_->setText(QString("<a href=\"%1\">%2</a>")
                                   .arg(page.toString(QUrl::FullyEncoded).toHtmlEscaped(),
                                        tr("Studio %1 is out").arg(version.toHtmlEscaped())));
        versionLabel_->setToolTip(tr("What's new, and where to get it (you have %1)").arg(QApplication::applicationVersion()));
        versionLabel_->show();
    });
    mcp_ = new McpServer(this);
    mcpTools_ = new StudioTools(this, mcp_);
    connect(mcp_, &McpServer::toolCalled, this, [this](const QString &client, const QString &tool) {
        console_->addNote(tr("AI (%1): %2").arg(client, tool));
    });
    aiChat_ = new AiChat(mcp_, this);
    makeAiPanel();
    dock("ai", tr("AI"), aiPanel_);
    if (QSettings().value("ai/allow", false).toBool()) {
        QString err;
        if (!setAiAccess(true, &err)) {
            console_->addNote(tr("AI programs can't use Studio: %1").arg(err));
        }
    }
    buildMenus();
    if (!device_->speed().isEmpty()) {
        speedLabel_->setText(tr("Device speed: %1").arg(QFileInfo(device_->speed()).fileName()));
    }
    resize(1400, 860);
    defaultState_ = saveState(kLayoutVersion);
    for (const char *w : {"design", "script", "device", "guide"}) {
        QByteArray st = QSettings().value(QString("layout/") + w).toByteArray();
        if (!st.isEmpty()) {
            states_[w] = st;
        }
    }
    setWorkspace(Script);
    restoreGeometry(QSettings().value("window/geometry").toByteArray());
    updateTitle();
    statusBar()->showMessage(tr("Open or make a project to start."));
    setAcceptDrops(true);
    setUpPlugins();
}

MainWindow::~MainWindow()
{
    stopCodeHelp();
    delete mcpListen_; // it drops its programs, which still updates this window's label
    mcpListen_ = nullptr;
    device_->stop();
    delete plugins_; // while there is a window for their panels to leave
    plugins_ = nullptr;
}

void MainWindow::buildMenus()
{
    QMenu *file = menuBar()->addMenu(tr("&File"));
    file->addAction(tr("&New Project..."), QKeySequence::New, this, &MainWindow::newProject);
    file->addAction(tr("&Open Project..."), QKeySequence::Open, this, &MainWindow::chooseProject);
    file->addAction(tr("Open &Example..."), this, &MainWindow::openExample);
    file->addAction(tr("Project &Manager"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Q), this,
                    &MainWindow::showManager)
        ->setToolTip(tr("Close this project and go back to the list of projects"));
    file->addSeparator();
    file->addAction(tr("&Save All"), QKeySequence::Save, this, [this]() { saveAll(); });
    file->addSeparator();
    file->addAction(tr("&Preferences..."), QKeySequence::Preferences, this, &MainWindow::showPreferences);
    file->addSeparator();
    file->addAction(tr("&Quit"), QKeySequence::Quit, this, &QWidget::close);

    QAction *goFile = new QAction(tr("&Go to File..."), this);
    goFile->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_P));
    goFile->setToolTip(tr("Open a project file by typing part of its name"));
    connect(goFile, &QAction::triggered, this, [this]() { showPalette(QString()); });
    file->insertAction(file->actions().value(4), goFile);

    // Edit: finding (findwidgets.h); the editors' own Undo, Cut... are in their menus
    QMenu *edit = menuBar()->addMenu(tr("&Edit"));
    auto editor = [this]() { return qobject_cast<CodeEditor *>(tabs_->currentWidget()); };
    edit->addAction(tr("&Find..."), QKeySequence(Qt::CTRL | Qt::Key_F), this, [this, editor]() {
        if (editor()) {
            findBar_->setEditor(editor());
            findBar_->open(false);
        }
    });
    edit->addAction(tr("Find &Next"), QKeySequence(Qt::Key_F3), this, [this, editor]() {
        if (editor()) {
            findBar_->setEditor(editor());
            if (findBar_->query()->text().isEmpty()) {
                findBar_->open(false);
            } else {
                findBar_->show();
                findBar_->find(false);
            }
        }
    });
    edit->addAction(tr("Find &Previous"), QKeySequence(Qt::SHIFT | Qt::Key_F3), this, [this, editor]() {
        if (editor() && !findBar_->query()->text().isEmpty()) {
            findBar_->setEditor(editor());
            findBar_->show();
            findBar_->find(true);
        }
    });
    edit->addAction(tr("&Replace..."), QKeySequence(Qt::CTRL | Qt::Key_H), this, [this, editor]() {
        if (editor()) {
            findBar_->setEditor(editor());
            findBar_->open(true);
        }
    });
    edit->addAction(tr("&Go to Line..."), QKeySequence(Qt::CTRL | Qt::Key_G), this, [this, editor]() {
        if (editor()) {
            showPalette(":");
        }
    });
    edit->addSeparator();
    edit->addAction(tr("Find in F&iles..."), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F), this, [this, editor]() {
        showDock("search");
        QString sel = editor() ? editor()->textCursor().selectedText() : QString();
        search_->focusQuery(sel.contains(QChar::ParagraphSeparator) ? QString() : sel);
    });
    edit->addSeparator();
    // F2 only in the documents: in the Files dock it renames the file
    renameAct_ = edit->addAction(tr("Rena&me..."), QKeySequence(Qt::Key_F2), this, [this, editor]() {
        if (editor()) {
            renameSymbol(editor());
        }
    });
    renameAct_->setToolTip(tr("Give the variable, function or field at the cursor another name, everywhere it is"));
    renameAct_->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    tabs_->addAction(renameAct_);
    formatAct_ = edit->addAction(tr("F&ormat Document"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_I), this,
                                 [this, editor]() {
                                     if (editor()) {
                                         formatDocument(editor(), false);
                                     }
                                 });
    formatAct_->setToolTip(tr("Lay the file out evenly: indentation and spaces (Lua, C and Rust)"));

    QMenu *proj = menuBar()->addMenu(tr("&Project"));
    appOnly_ << proj->addAction(tr("New &Form..."), this, &MainWindow::newForm);
    appOnly_ << proj->addAction(tr("New &Map..."), this, &MainWindow::newMap);
    appOnly_ << proj->addAction(tr("New &Sprite Sheet..."), this, &MainWindow::newSheet);
    appOnly_ << proj->addAction(tr("New T&une..."), this, [this]() { newTune(false); });
    appOnly_ << proj->addAction(tr("New Sound &Effect..."), this, [this]() { newTune(true); });
    appOnly_ << proj->addAction(tr("New S&cene..."), this, &MainWindow::newScene);
    appOnly_ << proj->addAction(tr("Form's &Code"), this, [this]() { // the code Studio writes from it
        if (auto *d = qobject_cast<FormDesigner *>(tabs_->currentWidget())) {
            saveAll();
            openFile(formCodeFiles(project_.lang, d->formName()).first(), true);
        }
    });
    proj->addSeparator();
    proj->addAction(Theme::icon(Theme::Settings), tr("Project &Settings"), this, [this]() { showSettings(); });
    appOnly_ << proj->addAction(tr("App &Details"), this, &MainWindow::editDetails);
    appOnly_ << proj->addAction(tr("App &Icon"), this, &MainWindow::editIcon);
    appOnly_ << proj->addAction(tr("Add &String Files"), this, &MainWindow::addStringFiles);
    proj->addSeparator();
    proj->addAction(tr("&Check Package"), this, [this]() {
        saveAll();
        checkPackageNow(false);
        docks_["problems"]->show();
        docks_["problems"]->raise();
    });
    installPluginAct_ = proj->addAction(tr("I&nstall Plugin"), this, &MainWindow::installPlugin);
    installPluginAct_->setToolTip(tr("Copy the plugin into Studio's plugins folder, where it stays on"));
    installPluginAct_->setVisible(false);
    appOnly_ << proj->addAction(tr("Install to &Card..."), this, &MainWindow::installToCard);
    appOnly_ << proj->addAction(tr("Make Package &File..."), this, &MainWindow::makePackageFile);
    riscvAct_ = proj->addAction(tr("Also Build for &RISC-V Devices"));
    riscvAct_->setCheckable(true);
    riscvAct_->setToolTip(tr("Put code for devices with a RISC-V processor in the package too"));
    connect(riscvAct_, &QAction::triggered, this, [this](bool on) {
        project_.setRiscv(on);
        const QString missing = on ? NativeBuild::missingTool(project_, true) : QString();
        if (!missing.isEmpty()) {
            statusBar()->showMessage(missing, 10000);
        }
    });
    proj->addAction(tr("Pre&view Store Page"), this, &MainWindow::previewStorePage)
        ->setToolTip(tr("The app in the simulated device's Store, listed and with its page, as it will be published"));
    proj->addAction(tr("&Publish to Store..."), this, &MainWindow::publishToStore);

    QMenu *runMenu = menuBar()->addMenu(tr("&Run"));
    runAct_ = runMenu->addAction(tr("Run"), QKeySequence(Qt::Key_F5), this, [this]() { run(); });
    stopAct_ = runMenu->addAction(tr("Stop"), QKeySequence(Qt::SHIFT | Qt::Key_F5), this, [this]() {
        if (project_.plugin) {
            plugins_->endTrial();
        }
        stopDevice();
        endPreview();
    });
    stopAct_->setEnabled(false);
    runMenu->addAction(tr("Reload &Keeping State"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F5), this,
                       [this]() { reloadKeepingState(); })
        ->setToolTip(tr("Start the app again with the code as it is now, its data as it was when the run began, "
                        "and this run's taps and buttons played again: back on the same screen"));
    // Scenes (the SDK's scene.lua, the OS's docs/games.md): the project's scenes/*.lua, each a
    // place to start a run.
    QMenu *fromScene = runMenu->addMenu(tr("Run from &Scene"));
    fromScene->setObjectName("runFromScene");
    appOnly_ << fromScene->menuAction();
    connect(fromScene, &QMenu::aboutToShow, this, [this, fromScene]() {
        fromScene->clear();
        const QStringList names = sceneNames();
        for (const QString &n : names) {
            fromScene->addAction(n, this, [this, n]() { runFromScene(n); });
        }
        if (names.isEmpty()) {
            fromScene->addAction(tr("No scenes yet (Project ▸ New Scene...)"))->setEnabled(false);
        }
    });
    runMenu->addSeparator();
    runMenu->addAction(tr("Run &Tests"), QKeySequence(Qt::CTRL | Qt::Key_F5), this, [this]() {
        showDock("tests");
        tests_->refresh();
        runTests(listTests(project_), false);
    });
    appOnly_ << runMenu->addAction(tr("&Record a Test..."), this, [this]() {
        showDock("tests");
        if (tests_->recorder()->isRecording()) {
            tests_->stopRecording();
        } else {
            tests_->askRecord();
        }
    });
    appOnly_ << runMenu->addAction(tr("Check the &Screen (while recording)"), QKeySequence(Qt::CTRL | Qt::Key_K), this, [this]() {
        if (tests_->recorder()->isRecording()) {
            QString n = tests_->recorder()->check();
            statusBar()->showMessage(tr("The test checks the screen here (%1).").arg(n), 3000);
        }
    });
    runMenu->addSeparator();
    runMenu->addAction(tr("Check Syntax"), QKeySequence(Qt::CTRL | Qt::Key_B), this, [this]() {
        saveAll();
        if (checkSyntax()) {
            statusBar()->showMessage(tr("No syntax errors."), 4000);
        }
    });

    QMenu *dbgMenu = menuBar()->addMenu(tr("De&bug"));
    struct {
        const char *text;
        QKeySequence key;
        int cmd;
        const char *tip;
    } acts[] = {
        {QT_TR_NOOP("Continue"), QKeySequence(Qt::Key_F8), SIMLIB_DEBUG_CONTINUE,
         QT_TR_NOOP("Run on to the next breakpoint (F8)")},
        {QT_TR_NOOP("Step Over"), QKeySequence(Qt::Key_F10), SIMLIB_DEBUG_STEP_OVER,
         QT_TR_NOOP("Run this line, then stop (F10)")},
        {QT_TR_NOOP("Step In"), QKeySequence(Qt::Key_F11), SIMLIB_DEBUG_STEP_IN,
         QT_TR_NOOP("Stop at the next line, inside a function this line calls (F11)")},
        {QT_TR_NOOP("Step Out"), QKeySequence(Qt::SHIFT | Qt::Key_F11), SIMLIB_DEBUG_STEP_OUT,
         QT_TR_NOOP("Run until this function returns (Shift+F11)")},
    };
    for (auto a : acts) {
        int cmd = a.cmd;
        QAction *act =
            dbgMenu->addAction(tr(a.text), a.key, this, [this, cmd]() { debugCommand(cmd); });
        act->setToolTip(tr(a.tip));
        debugActs_ << act;
    }
    pauseAct_ = dbgMenu->addAction(tr("Pause"), QKeySequence(Qt::Key_Pause), this,
                                   [this]() { debugCommand(SIMLIB_DEBUG_PAUSE); });
    pauseAct_->setToolTip(tr("Stop at the next line the app runs"));
    dbgMenu->addSeparator();
    dbgMenu->addAction(tr("Toggle Breakpoint"), QKeySequence(Qt::Key_F9), this, [this]() {
        if (auto *ed = qobject_cast<CodeEditor *>(tabs_->currentWidget())) {
            int line = ed->textCursor().blockNumber() + 1;
            QList<int> b = ed->breakpoints();
            if (b.contains(line)) {
                b.removeAll(line);
            } else {
                b.append(line);
            }
            ed->setBreakpoints(b);
            emit ed->breakpointToggled(line, b.contains(line));
        }
    });
    dbgMenu->addAction(tr("Remove All Breakpoints"), this, [this]() {
        breaks_.clear();
        for (int i = 0; i < tabs_->count(); i++) {
            if (auto *ed = qobject_cast<CodeEditor *>(tabs_->widget(i))) {
                ed->setBreakpoints({});
            }
        }
        device_->clearBreakpoints();
        saveBreakpoints();
    });

    QMenu *dev = menuBar()->addMenu(tr("&Device"));
    appOnly_ << dev->addAction(tr("On &Every Screen..."), QKeySequence(Qt::CTRL | Qt::Key_E), this,
                               [this]() { showScreens(); });
    appOnly_.last()->setToolTip(tr("The open form, or the app's first screen, on every screen an Almanac may have"));
    appOnly_ << dev->addAction(tr("In Every &Language..."), this, [this]() { showLanguages(); });
    appOnly_.last()->setToolTip(tr("The app's first screen in each of its languages, with the text that is cut short"));
    dev->addAction(tr("Save a &Screenshot"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S), this,
                   [this]() { saveDeviceScreenshot(); });
    dev->addSeparator();
    dev->addAction(tr("Set the Clock..."), this, [this]() {
        bool ok;
        QString t = QInputDialog::getText(this, tr("Set the Clock"),
                                          tr("Date and time (YYYY-MM-DDTHH:MM):"),
                                          QLineEdit::Normal, "2026-12-25T09:00", &ok);
        if (ok) {
            runCommand("settime " + t.trimmed());
        }
    });
    dev->addAction(tr("Languages..."), this, [this]() {
        // The device's own Language screen (Settings > Language); apps started after it
        // show the new choice.
        runCommand("app language");
    });
    QMenu *batt = dev->addMenu(tr("Battery"));
    batt->addAction(tr("Full"), this, [this]() { runCommand("power battery 4150"); });
    batt->addAction(tr("Half"), this, [this]() { runCommand("power battery 3820"); });
    batt->addAction(tr("Low"), this, [this]() { runCommand("power battery 3700"); });
    batt->addAction(tr("Empty (turns off)"), this, [this]() { runCommand("power battery 3450"); });
    batt->addAction(tr("Unknown"), this, [this]() { runCommand("power battery -1"); });
    QMenu *src = dev->addMenu(tr("Power Source"));
    src->addAction(tr("Battery"), this, [this]() { runCommand("power source battery"); });
    src->addAction(tr("USB"), this, [this]() { runCommand("power source usb"); });
    src->addAction(tr("Charging Pad"), this, [this]() { runCommand("power source pad"); });
    // Where sound plays (os/docs/audio-out.md): the jack needs "Speaker and Headphone Jack"
    // ticked in Parts; the Bluetooth headphones are paired in the device's Settings > Bluetooth.
    QMenu *snd = dev->addMenu(tr("Sound"));
    snd->addAction(tr("Plug In Headphones"), this, [this]() { runCommand("jack in"); });
    snd->addAction(tr("Unplug Headphones"), this, [this]() { runCommand("jack out"); });
    snd->addSeparator();
    snd->addAction(tr("Bluetooth Headphones Nearby"), this, [this]() { runCommand("btaudio near"); });
    snd->addAction(tr("Bluetooth Headphones Away"), this, [this]() { runCommand("btaudio away"); });
    QMenu *keys = snd->addMenu(tr("Press on the Headphones"));
    const QList<QPair<QString, QString>> btnKeys = {
        {"play", tr("Play")}, {"pause", tr("Pause")}, {"next", tr("Next")}, {"prev", tr("Previous")}};
    for (const auto &k : btnKeys) {
        keys->addAction(k.second, this, [this, k]() { runCommand("btaudio key " + k.first); });
    }
    // The game tools (os/docs/games.md, the simulator's "game ..." commands): slow motion, a pause,
    // one frame at a time and the collision boxes pda.move was given, over the device's screen.
    QMenu *game = dev->addMenu(tr("Game"));
    game->setObjectName("gameMenu");
    QMenu *slow = game->addMenu(tr("Speed"));
    auto *gameSpeeds = new QActionGroup(slow);
    const QList<QPair<int, QString>> slowness = {
        {1, tr("Normal")}, {2, tr("Half Speed")}, {4, tr("Quarter Speed")}, {8, tr("Eighth Speed")}};
    for (const auto &sp : slowness) {
        QAction *a = slow->addAction(sp.second, this, [this, n = sp.first]() { runCommand(QString("game slow %1").arg(n)); });
        a->setCheckable(true);
        a->setChecked(sp.first == 1);
        gameSpeeds->addAction(a);
    }
    game->addAction(tr("Pause"), this, [this]() { runCommand("game pause"); });
    game->addAction(tr("Go On"), this, [this]() { runCommand("game run"); });
    game->addAction(tr("One Frame"), this, [this]() { runCommand("game step"); })
        ->setToolTip(tr("While paused: the game moves on by one frame"));
    QAction *boxes = game->addAction(tr("Collision Boxes"));
    boxes->setCheckable(true);
    boxes->setToolTip(tr("Draws the boxes the game gave pda.move over the screen"));
    connect(boxes, &QAction::toggled, this, [this](bool on) { runCommand(on ? "game boxes on" : "game boxes off"); });
    // The pretend heart-rate band that apps' pda.ble_* calls find (revision 50).
    QMenu *band = dev->addMenu(tr("Fitness Band"));
    band->addAction(tr("Heart Rate..."), this, [this]() {
        bool ok;
        int bpm = QInputDialog::getInt(this, tr("Fitness Band"), tr("Beats a minute:"), 72, 30, 220, 1,
                                       &ok);
        if (ok) {
            runCommand(QString("ble heart %1").arg(bpm));
        }
    });
    band->addAction(tr("Battery..."), this, [this]() {
        bool ok;
        int pct = QInputDialog::getInt(this, tr("Fitness Band"), tr("Its battery, in percent:"), 80, 0,
                                       100, 1, &ok);
        if (ok) {
            runCommand(QString("ble battery %1").arg(pct));
        }
    });
    band->addAction(tr("Out of Range"), this, [this]() { runCommand("ble away"); });
    band->addAction(tr("Back in Range"), this, [this]() { runCommand("ble near"); });
    // Glance cards (revision 51) show only when the user turns them on in Settings.
    QAction *glance = dev->addAction(tr("Show Glance Cards"));
    glance->setCheckable(true);
    glance->setToolTip(tr("Turns on the launcher's glance cards, off on a new device (Settings > Glance Cards)"));
    connect(glance, &QAction::toggled, this, [this](bool on) {
        runCommand(QString("setting glance.on %1").arg(on ? 1 : 0));
        runCommand("app launcher");
    });
    // Turning off and time going by: apps' reminders and background runs (revision 44).
    dev->addSeparator();
    QAction *pwr = dev->addAction(tr("Press the Power Button"), this, [this]() { runCommand("key power"); });
    pwr->setToolTip(tr("Turns the device off, or on again"));
    QMenu *skip = dev->addMenu(tr("Skip Ahead"));
    skip->setToolTip(tr("Moves the device's clock on, a few minutes at a time: alarms, reminders and "
                        "background runs happen as they fall due"));
    const QList<QPair<int, QString>> skips = {
        {15, tr("15 Minutes")}, {60, tr("1 Hour")}, {6 * 60, tr("6 Hours")}, {24 * 60, tr("1 Day")}};
    for (const auto &k : skips) {
        skip->addAction(k.second, this, [this, k]() { skipAhead(k.first); });
    }
    // Things handed to the device as another app would (revision 45): an app's "opens" and
    // "receives" without writing a second app.
    QMenu *give = dev->addMenu(tr("Hand to the Device"));
    give->addAction(tr("Open a Link..."), this, [this]() {
        QString first = "https://example.com/";
        Manifest m;
        QString err;
        if (project_.isOpen()) {
            Manifest::load(project_.path("manifest.json"), &m, &err);
        }
        for (const QString &o : m.opens) {
            if (o.endsWith(':')) {
                first = o + "hello";
                break;
            }
        }
        bool ok;
        QString link = QInputDialog::getText(this, tr("Open a Link"),
                                             tr("A link, as an app's pda.open would give it:"),
                                             QLineEdit::Normal, first, &ok);
        if (ok && !link.trimmed().isEmpty()) {
            runCommand("open " + link.trimmed());
        }
    });
    give->addAction(tr("Open a File..."), this, [this]() {
        QString f = QFileDialog::getOpenFileName(this, tr("Open a File on the Device"));
        if (f.isEmpty()) {
            return;
        }
        // Onto the card first, where an app's file would be.
        const QString dir = device_->cardRoot() + "/Studio";
        const QString name = QFileInfo(f).fileName();
        QDir().mkpath(dir);
        QFile::remove(dir + "/" + name);
        if (!QFile::copy(f, dir + "/" + name)) {
            console_->addNote(tr("Could not copy %1 to the device's card.").arg(name));
            return;
        }
        runCommand("open /sd/Studio/" + name);
    });
    give->addAction(tr("Send Text..."), this, [this]() {
        bool ok;
        QString text = QInputDialog::getText(this, tr("Send Text"),
                                             tr("Text, as an app's pda.share would send it:"),
                                             QLineEdit::Normal, tr("Meet at the harbour, 6pm"), &ok);
        if (ok && !text.trimmed().isEmpty()) {
            runCommand("share " + text.trimmed());
        }
    });
    // Parts (os/docs/porting.md): the module that is in, and what the device itself has.
    QMenu *mod = dev->addMenu(tr("&Module"));
    mod->addAction(tr("Take Out"), this, [this]() { runCommand("exp remove"); });
    mod->addSeparator();
    const QList<QPair<QString, QString>> modules = {
        {"gps", tr("GPS")},
        {"camera", tr("Camera")},
        {"audio", tr("Audio")},
        {"mesh", tr("Meshtastic Radio")},
        {"cellular", tr("Cellular")},
        {"env", tr("Environment Sensor")},
        {"thermal", tr("Thermal Camera")},
        {"fingerprint", tr("Fingerprint Reader")},
        {"keyboard", tr("Keyboard")},
        {"maker", tr("Maker")},
    };
    for (const auto &m : modules) {
        mod->addAction(m.second, this, [this, m]() { runCommand("exp insert " + m.first); });
    }
    device_->setParts(QSettings().value("device/builtin").toStringList(),
                      QSettings().value("device/without").toStringList());
    dev->addAction(tr("&Parts..."), this, [this, modules]() {
        QDialog d(this);
        d.setWindowTitle(tr("The Simulated Device's Parts"));
        auto list = [&d](const QList<QPair<QString, QString>> &items, const QStringList &on) {
            auto *l = new QListWidget(&d);
            for (const auto &i : items) {
                auto *w = new QListWidgetItem(i.second, l);
                w->setData(Qt::UserRole, i.first);
                w->setCheckState(on.contains(i.first) ? Qt::Checked : Qt::Unchecked);
            }
            return l;
        };
        auto ticked = [](const QListWidget *l) {
            QStringList out;
            for (int i = 0; i < l->count(); i++) {
                if (l->item(i)->checkState() == Qt::Checked) {
                    out << l->item(i)->data(Qt::UserRole).toString();
                }
            }
            return out;
        };
        auto kinds = modules;
        kinds.removeLast(); // the Maker is only ever a module
        kinds.append({"speaker", tr("Speaker and Headphone Jack")}); // never a module
        auto *has = list(kinds, QSettings().value("device/builtin").toStringList());
        auto *hasNot = list(Manifest::features(), QSettings().value("device/without").toStringList());
        auto *grid = new QGridLayout(&d);
        grid->addWidget(new QLabel(tr("Built into it:")), 0, 0);
        grid->addWidget(new QLabel(tr("It does not have:")), 0, 1);
        grid->addWidget(has, 1, 0);
        grid->addWidget(hasNot, 1, 1);
        auto *note = new QLabel(tr("Try your app on other devices: one may have a GPS of its own, another no "
                                   "NFC. Used from the next run."));
        note->setWordWrap(true);
        grid->addWidget(note, 2, 0, 1, 2);
        auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
        connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
        grid->addWidget(bb, 3, 0, 1, 2);
        if (d.exec() == QDialog::Accepted) {
            QSettings().setValue("device/builtin", ticked(has));
            QSettings().setValue("device/without", ticked(hasNot));
            device_->setParts(ticked(has), ticked(hasNot));
            console_->addNote(tr("The device's parts change with the next run."));
        }
    });
    // Speed: as fast as this computer, or as slow as a device (os/docs/speed.md).
    QMenu *speed = dev->addMenu(tr("Speed"));
    auto *speeds = new QActionGroup(this);
    const QList<QPair<QString, QString>> kinds = {
        {QString(), tr("As Fast as This Computer")},
        {"rev1", tr("Like Almanac Rev 1")},
        {"rev1-300", tr("Like Rev 1 at 300 MHz (To Try)")},
        {"rev0", tr("Like Almanac Rev 0")},
        {"picoplus2w", tr("Like the Pico Plus 2 W Test Board")},
    };
    const QString saved = QSettings().value("device/speed").toString();
    bool found = false;
    for (const auto &k : kinds) {
        QAction *a = speed->addAction(k.second);
        a->setCheckable(true);
        a->setData(k.first);
        speeds->addAction(a);
        if (k.first == saved) {
            a->setChecked(true);
            found = true;
        }
        connect(a, &QAction::triggered, this, [this, k]() { setSpeed(k.first); });
    }
    QAction *other = speed->addAction(tr("Other Device Profile..."));
    other->setCheckable(true);
    speeds->addAction(other);
    connect(other, &QAction::triggered, this, [this]() {
        QString f = QFileDialog::getOpenFileName(this, tr("Device Profile"), QString(),
                                                 tr("Device profiles (*.txt *.device);;All files (*)"));
        if (!f.isEmpty()) {
            setSpeed(f);
        }
    });
    if (!found && !saved.isEmpty()) {
        other->setChecked(true);
    } else if (!found) {
        speeds->actions().first()->setChecked(true);
    }
    speed->addSeparator();
    speed->addAction(tr("How Slow?"), this, [this]() { console_->addNote(device_->speedText()); });
    if (!saved.isEmpty() && !device_->setSpeed(saved)) {
        QSettings().remove("device/speed");
    }
    dev->addSeparator();
    dev->addAction(tr("Pretend &Web..."), this, [this]() { pretendWeb(); })
        ->setToolTip(tr("Web addresses the app asks for, answered from files: offline, errors, rare answers"));
    dev->addAction(tr("&Fill the Card..."), this, [this]() { fillCard(); })
        ->setToolTip(tr("Thousands of made-up contacts, events, memos and to-dos: does the app still work?"));
    dev->addAction(tr("Erase Device..."), this, [this]() {
        if (QMessageBox::question(this, tr("Erase Device"),
                                  tr("Erase the simulated device's settings, data and apps? "
                                     "Your projects are not touched.")) == QMessageBox::Yes) {
            device_->erase();
            card_->resetRoot();
            view_->update();
            console_->addNote(tr("The simulated device was erased."));
        }
    });

    pluginsMenu_ = menuBar()->addMenu(tr("P&lugins"));
    pluginsMenu_->addAction(tr("&Manage Plugins..."), this, [this]() { managePlugins(); });
    pluginsMenu_->addSeparator();

    QMenu *help = menuBar()->addMenu(tr("&Help"));
    help->addAction(tr("Guide (Making Apps for Almanac)"), QKeySequence(Qt::CTRL | Qt::Key_F1),
                    this, [this]() { showGuide(); });
    help->addAction(tr("&First App Lesson"), this, [this]() { startLesson(); })
        ->setToolTip(tr("Makes a small app with you, step by step"));
    help->addAction(tr("Lua API Reference"), this, [this]() { showGuide("reference.md"); });
    help->addAction(tr("&Build Tools..."), this, [this]() { showBuildTools(); })
        ->setToolTip(tr("The tools C and Rust apps need: found, or how to install them"));
    help->addAction(tr("Help on This Call"), QKeySequence::HelpContents, this,
                    &MainWindow::helpOnCall)
        ->setToolTip(
            tr("The guide's description of the pda.* or app.* name under the cursor (F1)"));
    help->addSeparator();
    help->addAction(tr("Simulator Commands"), this, []() {
        QDesktopServices::openUrl(
            QUrl::fromLocalFile(osDir() + "/sim/README.md"));
    });

    // Icons in the theme's colours (drawn again when it changes).
    auto setIcons = [this]() {
        runAct_->setIcon(Theme::icon(Theme::Play));
        stopAct_->setIcon(Theme::icon(Theme::Stop));
        pauseAct_->setIcon(Theme::icon(Theme::Pause));
        const Theme::Icon dbg[] = {Theme::Continue, Theme::StepOver, Theme::StepIn, Theme::StepOut};
        for (int k = 0; k < debugActs_.size() && k < 4; k++) {
            debugActs_[k]->setIcon(Theme::icon(dbg[k]));
        }
        for (QAction *a : wsActs_) {
            a->setIcon(Theme::icon(Theme::Icon(a->data().toInt())));
        }
        const QPair<const char *, Theme::Icon> dockIcons[] = {
            {"files", Theme::Folder}, {"output", Theme::Output}, {"debugger", Theme::Debugger},
            {"device", Theme::Device}, {"scene", Theme::Scene}, {"controls", Theme::Add},
            {"inspector", Theme::Inspector}, {"git", Theme::Git}};
        for (auto di : dockIcons) {
            docks_[di.first]->toggleViewAction()->setIcon(Theme::icon(di.second));
        }
    };
    setIcons();
    connect(Theme::instance(), &Theme::changed, this, setIcons);
    runAct_->setToolTip(tr("Run the app on the simulated device (F5)"));
    stopAct_->setToolTip(tr("Stop the app (Shift+F5)"));

    // View: the workspaces, the docks, Reset Layout (after Project, before Run).
    QMenu *view = new QMenu(tr("&View"), this);
    menuBar()->insertMenu(runMenu->menuAction(), view);
    auto *wsGroup = new QActionGroup(this);
    const struct {
        Workspace w;
        const char *text;
        Theme::Icon icon;
        const char *tip;
    } spaces[] = {
        {Design, QT_TR_NOOP("Design"), Theme::Design, QT_TR_NOOP("Forms: lay out the app's screens (Ctrl+1)")},
        {Script, QT_TR_NOOP("Script"), Theme::Script, QT_TR_NOOP("The app's code (Ctrl+2)")},
        {Device, QT_TR_NOOP("Device"), Theme::Device, QT_TR_NOOP("The simulated device, large (Ctrl+3)")},
        {Guide, QT_TR_NOOP("Guide"), Theme::Guide, QT_TR_NOOP("Making Apps for Almanac (Ctrl+4)")},
    };
    int n = 0;
    for (auto sp : spaces) {
        Workspace w = sp.w;
        QAction *a = view->addAction(tr(sp.text), QKeySequence(Qt::CTRL | Qt::Key(Qt::Key_1 + n++)), this,
                                     [this, w]() { w == Guide ? (void)showGuide() : setWorkspace(w); });
        a->setCheckable(true);
        a->setToolTip(tr(sp.tip));
        a->setData(int(sp.icon));
        wsGroup->addAction(a);
        wsActs_ << a;
    }
    view->addSeparator();
    view->addAction(tr("&Command Palette..."), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P), this,
                    [this]() { showPalette(">"); })
        ->setToolTip(tr("Run any command by typing part of its name"));
    view->addSeparator();
    for (const char *k : {"files", "git", "card", "map", "scene", "controls", "inspector", "output", "problems", "applog",
                          "search", "tests", "terminal", "ai",
                          "deviceshell", "debugger", "perf", "device"}) {
        view->addAction(docks_[k]->toggleViewAction());
    }
    view->addAction(tr("AI C&hanges"), this, [this]() { mcpTools_->showChanges(); })
        ->setToolTip(tr("What AI programs changed or want to change in this project"));
    view->addSeparator();
    view->addAction(tr("&Reset Layout"), this, [this]() {
        states_.remove(workspaceName(ws_));
        applyDefaultLayout(ws_);
    });

    auto *tb = mainBar_ = addToolBar(tr("Main"));
    tb->setObjectName("main");
    tb->setMovable(false);
    tb->setFloatable(false);
    tb->setIconSize(QSize(18, 18));
    tb->toggleViewAction()->setVisible(false);
    auto spacer = [tb]() {
        auto *w = new QWidget(tb);
        w->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        tb->addWidget(w);
    };
    spacer();
    for (QAction *a : wsActs_) {
        auto *b = new QToolButton(tb);
        b->setDefaultAction(a);
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setObjectName("workspace");
        tb->addWidget(b);
    }
    spacer();
    tb->addAction(runAct_);
    tb->addAction(stopAct_);
    tb->addSeparator();
    tb->addAction(pauseAct_);
    for (QAction *a : debugActs_) {
        tb->addAction(a);
    }
    updateDebugActions();
}

void MainWindow::lookForNewVersion()
{
    newVersion_->lookIfDue();
}

void MainWindow::showPreferences()
{
    QDialog d(this);
    d.setWindowTitle(tr("Preferences"));
    auto *form = new QFormLayout;
    auto *theme = new QComboBox(&d);
    for (Theme::Kind k : {Theme::Dark, Theme::Light, Theme::System}) {
        theme->addItem(Theme::name(k), int(k));
    }
    theme->setCurrentIndex(theme->findData(int(Theme::kind())));
    connect(theme, &QComboBox::currentIndexChanged, &d,
            [theme]() { Theme::apply(Theme::Kind(theme->currentData().toInt())); });
    form->addRow(tr("&Theme:"), theme);
    auto *lang = new QComboBox(&d);
    lang->setObjectName("studio-language");
    lang->addItem(tr("The computer's own"), QString());
    for (const auto &l : StudioLang::languages()) {
        lang->addItem(l.second, l.first);
    }
    lang->setCurrentIndex(qMax(0, lang->findData(StudioLang::chosen())));
    auto *langNote = new QLabel(tr("Used from the next start."), &d);
    langNote->setEnabled(false);
    langNote->hide();
    connect(lang, &QComboBox::currentIndexChanged, &d, [lang, langNote]() {
        StudioLang::setChosen(lang->currentData().toString());
        langNote->show();
    });
    auto *langRow = new QHBoxLayout;
    langRow->addWidget(lang);
    langRow->addWidget(langNote, 1);
    form->addRow(tr("&Language:"), langRow);
    auto *openLast = new QCheckBox(tr("Open the last project instead of the Project Manager"), &d);
    openLast->setChecked(QSettings().value("ui/openLast", false).toBool());
    connect(openLast, &QCheckBox::toggled, &d, [](bool on) { QSettings().setValue("ui/openLast", on); });
    form->addRow(tr("At start:"), openLast);
    auto *tidy = new QCheckBox(tr("Format documents when saving them"), &d);
    tidy->setToolTip(tr("Lua, C and Rust files you changed, as Edit > Format Document does"));
    tidy->setChecked(QSettings().value("editor/formatOnSave", false).toBool());
    connect(tidy, &QCheckBox::toggled, &d, [](bool on) { QSettings().setValue("editor/formatOnSave", on); });
    form->addRow(tr("Editor:"), tidy);

    auto *news = new QCheckBox(tr("Look for a newer Studio once a week"), &d);
    news->setObjectName("look-for-versions");
    news->setToolTip(tr("Asks GitHub; sends nothing about you, your computer or your apps. Nothing is installed "
                        "by itself."));
    news->setChecked(NewVersion::wanted());
    connect(news, &QCheckBox::toggled, &d, [this](bool on) {
        NewVersion::setWanted(on);
        lookForNewVersion();
    });
    auto *nowB = new QPushButton(tr("Look Now"), &d);
    nowB->setAutoDefault(false);
    auto *newsRow = new QHBoxLayout;
    newsRow->addWidget(news, 1);
    newsRow->addWidget(nowB);
    form->addRow(tr("New versions:"), newsRow);
    auto *newsSaid = new QLabel(&d);
    newsSaid->setWordWrap(true);
    newsSaid->setOpenExternalLinks(true);
    newsSaid->hide();
    form->addRow(QString(), newsSaid);
    connect(nowB, &QPushButton::clicked, &d, [this, nowB, newsSaid]() {
        nowB->setEnabled(false);
        newsSaid->setText(tr("Asking GitHub..."));
        newsSaid->show();
        newVersion_->look();
    });
    const auto said = [nowB, newsSaid](const QString &text) {
        nowB->setEnabled(true);
        newsSaid->setText(text);
        newsSaid->show();
    };
    connect(newVersion_, &NewVersion::none, &d, [said]() {
        said(tr("You have the newest version, %1.").arg(QApplication::applicationVersion()));
    });
    connect(newVersion_, &NewVersion::failed, &d, [said](const QString &why) {
        said(tr("Could not look: %1").arg(why.toHtmlEscaped()));
    });
    connect(newVersion_, &NewVersion::found, &d, [this, said]() { said(versionLabel_->text()); });

    // AI programs (docs/ai.md): any program that speaks MCP; none is favoured.
    auto *ai = new QGroupBox(tr("AI"), &d);
    auto *al = new QVBoxLayout(ai);
    auto *allow = new QCheckBox(tr("Let AI programs use Studio"), ai);
    allow->setChecked(aiAccess());
    allow->setToolTip(tr("AI programs that speak MCP (the Model Context Protocol) can then read the open "
                         "project, ask to change it, run the app, look at the device's screen and use it. "
                         "Only from this computer, and only while Studio runs."));
    al->addWidget(allow);
    QString cmd = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    auto *how = new QLabel(tr("In your AI program, add an MCP server (\"stdio\") that runs this command:"), ai);
    how->setWordWrap(true);
    al->addWidget(how);
    auto *row = new QHBoxLayout;
    auto *cmdEdit = new QLineEdit(QString("\"%1\" --mcp").arg(cmd), ai);
    cmdEdit->setReadOnly(true);
    cmdEdit->setCursorPosition(0);
    auto *copy = new QPushButton(tr("Copy"), ai);
    connect(copy, &QPushButton::clicked, ai, [cmdEdit]() { QApplication::clipboard()->setText(cmdEdit->text()); });
    row->addWidget(cmdEdit, 1);
    row->addWidget(copy);
    al->addLayout(row);
    auto *aiState = new QLabel(ai);
    aiState->setWordWrap(true);
    al->addWidget(aiState);
    auto showState = [this, aiState]() {
        QStringList who = mcpListen_ ? mcpListen_->clients() : QStringList();
        aiState->setText(!aiAccess()       ? tr("Off: AI programs can't reach Studio.")
                         : who.isEmpty() ? tr("On. No AI program is connected now.")
                                         : tr("On. Connected: %1.").arg(who.join(", ")));
    };
    showState();
    if (project_.isOpen()) {
        auto *ask = new QCheckBox(tr("Ask before AI programs change the files of %1").arg(project_.name), ai);
        ask->setChecked(mcpTools_->asksFirst());
        ask->setToolTip(tr("Each change is shown, old against new, to accept or decline. Off: changes are made "
                           "at once, and View > AI Changes can undo them. Kept for each project."));
        connect(ask, &QCheckBox::toggled, this, [this](bool on) { mcpTools_->setAsksFirst(on); });
        al->addWidget(ask);
    }
    connect(allow, &QCheckBox::toggled, &d, [this, allow, showState](bool on) {
        QString err;
        if (!setAiAccess(on, &err)) {
            QMessageBox::warning(allow->window(), tr("AI"), err);
            QSignalBlocker b(allow);
            allow->setChecked(false);
        }
        QSettings().setValue("ai/allow", aiAccess());
        showState();
    });
    auto *lay = new QVBoxLayout(&d);
    lay->addLayout(form);
    lay->addWidget(ai);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Close, &d);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    lay->addWidget(bb);
    d.resize(520, d.sizeHint().height());
    Theme::Kind was = Theme::kind();
    d.exec();
    Theme::Kind now = Theme::kind();
    QSettings().setValue("ui/theme", now == Theme::Light ? "light" : now == Theme::System ? "system" : "dark");
    if (now != was) {
        statusBar()->showMessage(tr("Theme: %1.").arg(Theme::name(now)), 4000);
    }
}

// The open tab of a file (or of a file in a folder), or null.
QWidget *MainWindow::tabOf(const QString &path) const
{
    for (int i = 0; i < tabs_->count(); i++) {
        QString p = tabPath(tabs_->widget(i));
        if (!p.isEmpty() && (p == path || p.startsWith(path + "/"))) {
            return tabs_->widget(i);
        }
    }
    return nullptr;
}

// Closes the open tabs of a file or folder; false if one has changes the user keeps.
bool MainWindow::closeTabsOf(const QString &path)
{
    while (QWidget *w = tabOf(path)) {
        if (tabModified(w)) {
            auto b = QMessageBox::question(this, tr("Files"),
                                           tr("Save the changes to %1 first?").arg(QFileInfo(tabPath(w)).fileName()),
                                           QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
            QString err;
            if (b == QMessageBox::Cancel || (b == QMessageBox::Save && !saveTab(w, &err))) {
                return false;
            }
        }
        tabs_->removeTab(tabs_->indexOf(w));
        delete w;
    }
    showWorkspaceFiles();
    return true;
}

void MainWindow::filesMenu(const QPoint &at)
{
    if (!project_.isOpen()) {
        return;
    }
    QModelIndex i = tree_->indexAt(at);
    QString path = i.isValid() ? files_->filePath(i) : project_.dir;
    bool dir = !i.isValid() || files_->isDir(i);
    QString folder = dir ? path : QFileInfo(path).path();
    QString rel = QDir(project_.dir).relativeFilePath(path);
    QMenu m(this);
    if (!dir) {
        m.addAction(tr("Open"), this, [this, rel]() { rel == "icon.pbm" ? editIcon() : (void)openFile(rel); });
        if (rel.startsWith("forms/") && (rel.endsWith(".lua") || rel.endsWith(".form"))) {
            m.addAction(tr("Open as Text"), this, [this, rel]() { openFile(rel, true); });
        }
        m.addSeparator();
    }
    m.addAction(Theme::icon(Theme::FileText), tr("New File..."), this, [this, folder]() { newFileIn(folder, false); });
    if (const auto offers = plugins_->offers("templates/files"); !offers.isEmpty()) {
        QMenu *t = m.addMenu(tr("New from Template"));
        for (const Plugins::Offer &o : offers) {
            t->addAction(tr("%1 (%2)").arg(o.name, o.plugin).replace('&', "&&"), this,
                         [this, folder, o]() { newFromTemplate(folder, o.path); });
        }
    }
    m.addAction(Theme::icon(Theme::Folder), tr("New Folder..."), this, [this, folder]() { newFileIn(folder, true); });
    m.addAction(Theme::icon(Theme::FileForm), tr("New Form..."), this, &MainWindow::newForm);
    m.addAction(tr("New Map..."), this, &MainWindow::newMap);
    m.addAction(tr("New Sprite Sheet..."), this, &MainWindow::newSheet);
    m.addAction(tr("New Tune..."), this, [this]() { newTune(false); });
    m.addAction(tr("New Sound Effect..."), this, [this]() { newTune(true); });
    if (i.isValid()) {
        m.addSeparator();
        m.addAction(tr("Rename..."), QKeySequence(Qt::Key_F2), this, [this, i]() { renameFile(i); });
        m.addAction(tr("Delete"), QKeySequence::Delete, this, [this, i]() { deleteFile(i); });
    }
    m.addSeparator();
    m.addAction(tr("Copy Path"), this, [path]() { QApplication::clipboard()->setText(path); });
    m.addAction(tr("Show in Folder"), this,
                [folder]() { QDesktopServices::openUrl(QUrl::fromLocalFile(folder)); });
    m.exec(tree_->viewport()->mapToGlobal(at));
}

void MainWindow::newFileIn(const QString &folder, bool isDir)
{
    bool ok;
    QString name = QInputDialog::getText(this, isDir ? tr("New Folder") : tr("New File"),
                                         isDir ? tr("Folder name:") : tr("File name (for example util.lua):"),
                                         QLineEdit::Normal, QString(), &ok)
                       .trimmed();
    if (!ok || name.isEmpty()) {
        return;
    }
    if (name.contains('/') || name.contains('\\') || name.startsWith('.')) {
        QMessageBox::warning(this, tr("Files"), tr("A name can't hold / or \\ or start with a dot."));
        return;
    }
    QString path = folder + "/" + name;
    if (QFileInfo::exists(path)) {
        QMessageBox::warning(this, tr("Files"), tr("%1 already exists.").arg(name));
        return;
    }
    if (isDir) {
        QDir().mkpath(path);
        return;
    }
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, tr("Files"), tr("Cannot make %1.").arg(name));
        return;
    }
    f.close();
    openFile(QDir(project_.dir).relativeFilePath(path));
}

void MainWindow::newFromTemplate(const QString &folder, const QString &from)
{
    bool ok;
    const QString name = QInputDialog::getText(this, tr("New from Template"), tr("File name:"), QLineEdit::Normal,
                                               QFileInfo(from).fileName(), &ok)
                             .trimmed();
    if (!ok || name.isEmpty()) {
        return;
    }
    const QString path = folder + "/" + name;
    QFile in(from), out(path);
    if (name.contains('/') || name.contains('\\') || name.startsWith('.')) {
        QMessageBox::warning(this, tr("Files"), tr("A name can't hold / or \\ or start with a dot."));
    } else if (QFileInfo::exists(path)) {
        QMessageBox::warning(this, tr("Files"), tr("%1 already exists.").arg(name));
    } else if (!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly) ||
               out.write(Project::fillTemplate(in.readAll(), project_.id, project_.name)) < 0) {
        QMessageBox::warning(this, tr("Files"), tr("Cannot make %1.").arg(name));
    } else {
        out.close();
        openFile(QDir(project_.dir).relativeFilePath(path));
    }
}

void MainWindow::showPluginControls(FormDesigner *d)
{
    QVector<FormDesigner::Group> groups;
    for (const Plugins::Offer &o : plugins_->offers("controls")) {
        groups << FormDesigner::Group{o.name, o.plugin, o.path};
    }
    d->setGroups(groups);
}

void MainWindow::renameFile(const QModelIndex &i)
{
    if (!i.isValid() || !project_.isOpen()) {
        return;
    }
    QString path = files_->filePath(i), old = QFileInfo(path).fileName();
    bool ok;
    QString name = QInputDialog::getText(this, tr("Rename"), tr("New name for %1:").arg(old),
                                         QLineEdit::Normal, old, &ok)
                       .trimmed();
    if (!ok || name.isEmpty() || name == old) {
        return;
    }
    if (name.contains('/') || name.contains('\\') || name.startsWith('.')) {
        QMessageBox::warning(this, tr("Files"), tr("A name can't hold / or \\ or start with a dot."));
        return;
    }
    QString to = QFileInfo(path).path() + "/" + name;
    if (QFileInfo::exists(to)) {
        QMessageBox::warning(this, tr("Files"), tr("%1 already exists.").arg(name));
        return;
    }
    bool wasOpen = tabOf(path) != nullptr;
    if (!closeTabsOf(path)) {
        return;
    }
    if (!QFile::rename(path, to)) {
        QMessageBox::warning(this, tr("Files"), tr("Cannot rename %1.").arg(old));
        return;
    }
    if (wasOpen && QFileInfo(to).isFile()) {
        openFile(QDir(project_.dir).relativeFilePath(to));
    }
}

void MainWindow::deleteFile(const QModelIndex &i)
{
    if (!i.isValid() || !project_.isOpen()) {
        return;
    }
    QString path = files_->filePath(i), rel = QDir(project_.dir).relativeFilePath(path);
    QString q = tr("Move %1 to the trash?").arg(rel);
    if (rel == "main.lua" || rel == "manifest.json") {
        q += "\n\n" + tr("The app can't run without it.");
    }
    if (QMessageBox::question(this, tr("Delete"), q) != QMessageBox::Yes || !closeTabsOf(path)) {
        return;
    }
    if (!QFile::moveToTrash(path)) {
        QMessageBox::warning(this, tr("Delete"), tr("Cannot move %1 to the trash.").arg(rel));
        return;
    }
    // a form: the code Studio wrote from it goes too (the app's own handlers stay)
    if (rel.startsWith("forms/") && rel.endsWith(".form")) {
        QString name = QFileInfo(rel).completeBaseName();
        for (const QString &f : formCodeFiles(project_.lang, name)) {
            closeTabsOf(project_.path(f));
        }
        removeFormCode(project_, name);
        console_->addNote(tr("Removed the form's code too (%1); your handlers are still in %2.")
                              .arg(formCodeFiles(project_.lang, name).join(", "), handlerFile(project_)));
    }
}

// ---- Git (gitrepo.h, gitpanel.h) -------------------------------------------------------------

void MainWindow::makeGit()
{
    repo_ = new GitRepo(this);
    git_ = new GitPanel(repo_, this);
    auto *marks = new GitMarks(files_, this);
    tree_->setItemDelegate(marks);
    git_->setSaver([this]() { return saveAll(); });
    auto redo = [this, marks]() {
        marks->setState(repo_->state());
        tree_->viewport()->update();
    };
    connect(repo_, &GitRepo::changed, this, [this, redo]() {
        redo();
        const QString at = repo_->state().top + repo_->state().head;
        if (at != gitHead_) { // another commit to compare with
            gitHead_ = at;
            for (int i = 0; i < tabs_->count(); i++) {
                if (auto *ed = qobject_cast<CodeEditor *>(tabs_->widget(i))) {
                    markCommitted(ed);
                }
            }
        }
        if (gitPage_ && !gitPage_->rel().isEmpty()) {
            showGitChange(gitPage_->rel(), false);
        }
    });
    connect(Theme::instance(), &Theme::changed, this, redo);
    connect(files_, &QFileSystemModel::directoryLoaded, repo_, &GitRepo::refreshSoon);
    connect(files_, &QFileSystemModel::rowsInserted, repo_, &GitRepo::refreshSoon);
    connect(files_, &QFileSystemModel::rowsRemoved, repo_, &GitRepo::refreshSoon);
    connect(qApp, &QGuiApplication::applicationStateChanged, repo_, [this](Qt::ApplicationState s) {
        if (s == Qt::ApplicationActive) { // back from another program, which may have changed files
            repo_->refreshSoon();
        }
    });
    connect(git_, &GitPanel::openFile, this, [this](const QString &rel) { openFile(rel); });
    connect(git_, &GitPanel::showChange, this, [this](const QString &rel) { showGitChange(rel, true); });
    connect(git_, &GitPanel::showCommit, this, [this](const QString &title, const QString &patch) {
        GitDiffPage *page = gitPage();
        page->setCommit(title, patch);
        showTab(page);
    });
    connect(git_, &GitPanel::filesChanged, this, &MainWindow::reloadFromDisk);
}

GitDiffPage *MainWindow::gitPage()
{
    if (!gitPage_) {
        gitPage_ = new GitDiffPage;
        tabs_->addTab(gitPage_, Theme::icon(Theme::Git), tr("Git Changes"));
    }
    return gitPage_;
}

void MainWindow::showGitChange(const QString &rel, bool front)
{
    GitChange c;
    for (const GitChange &k : repo_->state().changes) {
        if (k.rel == rel) {
            c = k;
        }
    }
    if (c.rel.isEmpty()) {
        if (gitPage_ && gitPage_->rel() == rel) {
            gitPage_->setNote(rel, tr("As it is in the last commit."));
        }
        return;
    }
    repo_->headText(rel, [this, c, rel, front](bool had, const QString &before) {
        if (!front && (!gitPage_ || gitPage_->rel() != rel)) {
            return; // another is shown by now
        }
        GitDiffPage *page = gitPage();
        QFile f(project_.path(rel));
        QByteArray now;
        if (f.open(QIODevice::ReadOnly)) {
            now = f.readAll();
        }
        const bool isNew = c.kind == GitChange::Added;
        if (now.left(8000).contains('\0') || (!had && !isNew)) {
            page->setNote(rel, tr("This isn't a text file, so there are no lines to compare."));
        } else {
            page->setFile(rel, isNew, before, c.kind == GitChange::Deleted ? QString() : sourceText(rel));
        }
        if (front) {
            showTab(page);
        }
    });
}

// The marks beside the code: the file as the last commit has it.
void MainWindow::markCommitted(CodeEditor *ed)
{
    const QString rel = QDir(project_.dir).relativeFilePath(ed->path());
    if (repo_->state().head.isEmpty() || rel.startsWith("../") || QDir::isAbsolutePath(rel)) {
        ed->setCommittedText(QString());
        return;
    }
    QPointer<CodeEditor> pe(ed);
    repo_->headText(rel, [pe](bool ok, const QString &text) {
        if (pe) {
            pe->setCommittedText(!ok ? QString() : text.isNull() ? QString("") : text);
        }
    });
}

// After Git changed files: what is open and has no changes of its own is read again, and
// tabs of files that are gone are closed.
void MainWindow::reloadFromDisk()
{
    QString err;
    for (int i = tabs_->count() - 1; i >= 0; i--) {
        QWidget *w = tabs_->widget(i);
        const QString path = tabPath(w);
        if (path.isEmpty() || tabModified(w)) {
            continue;
        }
        auto *s = qobject_cast<ProjectSettings *>(w);
        if (!s && !QFileInfo::exists(path)) {
            tabs_->removeTab(i);
            delete w;
        } else if (auto *ed = qobject_cast<CodeEditor *>(w)) {
            QFile f(path);
            if (f.open(QIODevice::ReadOnly) &&
                QString::fromUtf8(f.readAll()).replace("\r\n", "\n") != ed->toPlainText()) {
                ed->load(&err);
            }
        } else if (auto *d = qobject_cast<FormDesigner *>(w)) {
            d->load(&err);
        } else if (auto *g = qobject_cast<GameDoc *>(w)) {
            g->load(&err);
        } else if (s) {
            s->revert();
        }
    }
    Project now;
    if (Project::open(project_.dir, &now, &err)) {
        project_ = now;
        updateTitle();
    }
    tests_->refresh();
    refreshProblems();
    showWorkspaceFiles();
}

void MainWindow::refreshProblems()
{
    if (docks_["map"]->isVisible()) { // the map is read again when the files are
        map_->refresh();
    }
    repo_->refreshSoon();
    QList<Issue> all;
    if (project_.isOpen()) {
        // Lua: what the editors hold now, else the file
        for (const QString &rel : project_.luaFiles()) {
            QByteArray text;
            auto *ed = qobject_cast<CodeEditor *>(tabOf(project_.path(rel)));
            if (ed && ed->path() == QDir::cleanPath(project_.path(rel))) {
                text = ed->toPlainText().toUtf8();
            } else {
                QFile f(project_.path(rel));
                if (!f.open(QIODevice::ReadOnly)) {
                    continue;
                }
                text = f.readAll();
            }
            QString err = luaSyntaxError(text, project_.id + "/" + rel);
            if (!err.isEmpty()) {
                SourceLocation loc = findLocation(err, project_.id);
                all << Issue{3, tr("Lua"), loc.file.isEmpty() ? rel : loc.file, loc.line,
                             loc.message.isEmpty() ? err : loc.message};
            }
        }
        if (!project_.isNative()) { // a native app's is checked once built
            packageIssues_.clear();
            for (const PackageIssue &i : checkPackage(project_)) {
                packageIssues_ << Issue{i.level == PackageIssue::Error ? 3 : 2, tr("Package"), i.file, 0, i.message};
            }
        }
        for (const Issue &pi : packageIssues_) {
            // the package check reads the Lua too: its copy of a syntax error is left out
            bool dup = false;
            for (const Issue &li : all) {
                dup = dup || (li.source == tr("Lua") && pi.file == li.file && pi.message.endsWith(li.message));
            }
            if (!dup) {
                all << pi;
            }
        }
        for (int i = 0; i < tabs_->count(); i++) {
            if (auto *d = qobject_cast<FormDesigner *>(tabs_->widget(i))) {
                QString rel = QDir(project_.dir).relativeFilePath(d->path());
                for (const QString &p : d->form().problems()) {
                    all << Issue{2, tr("Form"), rel, -1, p};
                }
                for (const QString &p : screenIssues(d->form(), anyScreen())) {
                    all << Issue{2, tr("Screens"), rel, -1, p};
                }
            }
        }
        // the language server's, for the project's files
        for (auto it = lspDiags_.constBegin(); it != lspDiags_.constEnd(); ++it) {
            QString rel = QDir(project_.dir).relativeFilePath(it.key());
            if (rel.startsWith("..")) {
                continue;
            }
            for (const LspDiagnostic &d : it.value()) {
                if (d.severity <= 2) {
                    all << Issue{d.severity == 1 ? 3 : 2, lsp_ ? lsp_->name() : tr("Code"), rel, d.line, d.message};
                }
            }
        }
        all << runIssues_;
        if (pluginWindow_) {
            for (const PluginWindow::Found &f : pluginWindow_->allProblems()) {
                all << Issue{f.problem.error ? 3 : 2, f.plugin, f.problem.file, f.problem.line, f.problem.message};
            }
        }
    }
    std::stable_sort(all.begin(), all.end(), [](const Issue &a, const Issue &b) { return a.level > b.level; });
    problems_->clear();
    int errors = 0;
    for (const Issue &i : all) {
        QString where = i.file.isEmpty() ? QString() : i.line > 0 ? QString("%1:%2").arg(i.file).arg(i.line) : i.file;
        const QString hint = i.source == tr("Lua") || i.source == tr("Run") || i.source == tr("Package")
                                 ? luaHint(i.message, CodeEditor::apiNames())
                                 : QString();
        auto *it = new QTreeWidgetItem(
            problems_, {i.message.section('\n', 0, 0) + (hint.isEmpty() ? hint : "  (" + hint + ")"), where, i.source});
        it->setIcon(0, Theme::icon(i.level >= 3 ? Theme::Problem : Theme::Warning));
        it->setToolTip(0, hint.isEmpty() ? i.message : i.message + "\n\n" + hint);
        it->setData(0, Qt::UserRole, i.file);
        it->setData(0, Qt::UserRole + 1, i.line);
        it->setData(0, Qt::UserRole + 2, i.line < 0);
        it->setData(0, Qt::UserRole + 3, i.level);
        errors += i.level >= 3;
    }
    if (all.isEmpty() && project_.isOpen()) {
        auto *it = new QTreeWidgetItem(problems_, {tr("No problems found.")});
        it->setIcon(0, Theme::icon(Theme::Check));
        it->setForeground(0, palette().placeholderText());
    }
    QDockWidget *d = docks_["problems"];
    d->setWindowTitle(all.isEmpty() ? tr("Problems") : tr("Problems (%1)").arg(all.size()));
    d->toggleViewAction()->setText(tr("Problems"));
    d->toggleViewAction()->setIcon(Theme::icon(errors ? Theme::Problem : all.isEmpty() ? Theme::Check : Theme::Warning));
}

QString MainWindow::workspaceName(Workspace w)
{
    return w == Design ? "design" : w == Device ? "device" : w == Guide ? "guide" : "script";
}

// Each project's open files, in their order, and the file each workspace showed, kept for
// the next time it opens (QSettings "tabs/<folder>").
QString MainWindow::tabFile(QWidget *tab) const
{
    QString path;
    if (auto *ed = qobject_cast<CodeEditor *>(tab)) {
        path = ed->path();
    } else if (auto *fd = qobject_cast<FormDesigner *>(tab)) {
        path = fd->path();
    } else if (auto *g = qobject_cast<GameDoc *>(tab)) {
        path = g->path();
    }
    if (path.isEmpty() || !project_.isOpen()) {
        return QString();
    }
    const QString rel = QDir(project_.dir).relativeFilePath(path);
    return rel.startsWith("..") ? QString() : rel;
}

void MainWindow::saveTabs()
{
    if (!project_.isOpen()) {
        return;
    }
    QStringList files;
    for (int i = 0; i < tabs_->count(); i++) {
        if (const QString rel = tabFile(tabs_->widget(i)); !rel.isEmpty() && !files.contains(rel)) {
            files << rel;
        }
    }
    QSettings set;
    set.beginGroup("tabs/" + QDir::cleanPath(project_.dir));
    set.setValue("files", files);
    if (QWidget *cur = tabs_->currentWidget(); cur && wsSet_ && inWorkspace(cur, ws_)) {
        lastTab_[ws_] = cur;
    }
    for (Workspace w : {Script, Design}) {
        set.setValue(workspaceName(w), tabFile(lastTab_.value(w)));
    }
    set.endGroup();
}

void MainWindow::restoreTabs()
{
    QSettings set;
    set.beginGroup("tabs/" + QDir::cleanPath(project_.dir));
    const QStringList files = set.value("files").toStringList();
    QMap<Workspace, QString> current;
    for (Workspace w : {Script, Design}) {
        current[w] = set.value(workspaceName(w)).toString();
    }
    set.endGroup();
    int opened = 0;
    for (const QString &rel : files) {
        if (QFileInfo::exists(project_.path(rel))) {
            openFile(rel);
            opened++;
        }
    }
    if (opened == 0) {
        openFile(project_.mainFile());
    }
    for (Workspace w : {Script, Design}) {
        lastTab_.remove(w);
        for (int i = 0; i < tabs_->count(); i++) {
            if (!current[w].isEmpty() && tabFile(tabs_->widget(i)) == current[w]) {
                lastTab_[w] = tabs_->widget(i);
            }
        }
    }
    setWorkspace(Script);
    showWorkspaceFiles();
}

bool MainWindow::inWorkspace(QWidget *tab, Workspace w)
{
    bool form = qobject_cast<FormDesigner *>(tab) != nullptr || qobject_cast<GameDoc *>(tab) != nullptr;
    return w == Design ? form : w == Script ? !form : false;
}

// Each workspace's first arrangement (and View > Reset Layout's).
// The Terminal docks (user, 2026-12-11), beside Output and Problems: a shell on this
// computer in the project's folder, and the device's own command line (simlib_shell).
// Each starts the first time its tab shows.
void MainWindow::makeTerminals()
{
    auto bar = [](QLabel *where, const QList<QPushButton *> &buttons) {
        auto *l = new QHBoxLayout;
        l->setContentsMargins(4, 2, 4, 2);
        l->addWidget(where, 1);
        for (QPushButton *b : buttons) {
            l->addWidget(b);
        }
        return l;
    };

    // This computer's shell
    pcTerm_ = new TerminalView;
    pcTerm_->setObjectName("pcTerminal");
    pty_ = new PtyShell(this);
    auto *pcWhere = new QLabel;
    pcWhere->setObjectName("pcTerminalWhere");
    pcWhere->setForegroundRole(QPalette::PlaceholderText);
    auto *here = new QPushButton(tr("New Shell Here"));
    here->setToolTip(tr("A new shell in the project's folder."));
    auto *pcBox = new QWidget;
    auto *pl = new QVBoxLayout(pcBox);
    pl->setContentsMargins(0, 0, 0, 0);
    pl->setSpacing(0);
    pl->addLayout(bar(pcWhere, {here}));
    pl->addWidget(pcTerm_, 1);
    connect(here, &QPushButton::clicked, this, [this]() { startPcShell(true); });
    connect(pty_, &PtyShell::output, pcTerm_, &TerminalView::feed);
    connect(pcTerm_, &TerminalView::input, this, [this](const QByteArray &b) {
        if (pty_->isRunning()) {
            pty_->write(b);
        } else if (b == "\r") {
            startPcShell(false);
        }
    });
    connect(pcTerm_, &TerminalView::resized, pty_, &PtyShell::resize);
    connect(pty_, &PtyShell::finished, this, [this](int) {
        pcTerm_->note(tr("The shell ended. Press Enter for a new one."));
    });
    QDockWidget *pd = new QDockWidget(tr("Terminal"), this);
    pd->setObjectName("terminal");
    pd->setWidget(pcBox);
    pd->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable |
                    QDockWidget::DockWidgetFloatable);
    docks_["terminal"] = pd;
    connect(pd, &QDockWidget::visibilityChanged, this, [this](bool on) {
        if (on && !pty_->isRunning() && pcTerm_->screenText().isEmpty()) {
            startPcShell(false);
        }
    });

    // The device's command line
    devTerm_ = new TerminalView;
    devTerm_->setObjectName("deviceTerminal");
    auto *devWhere = new QLabel(tr("The simulated Almanac's command line (its Terminal app's shell). "
                                   "/ is the device's card."));
    devWhere->setForegroundRole(QPalette::PlaceholderText);
    auto *startDev = new QPushButton(tr("Start Device"));
    startDev->setObjectName("startDevice");
    startDev->setToolTip(tr("Turns the simulated device on at its launcher."));
    auto *devBox = new QWidget;
    auto *dl = new QVBoxLayout(devBox);
    dl->setContentsMargins(0, 0, 0, 0);
    dl->setSpacing(0);
    dl->addLayout(bar(devWhere, {startDev}));
    dl->addWidget(devTerm_, 1);
    connect(startDev, &QPushButton::clicked, this, [this]() {
        if (!device_->isRunning()) {
            useDeviceFor(project_);
            device_->start("launcher", panel_->currentData().toString(), color_->isChecked());
        }
    });
    connect(device_, &SimDevice::runningChanged, startDev, [startDev](bool on) { startDev->setEnabled(!on); });
    connect(device_, &SimDevice::shellOutput, devTerm_, &TerminalView::feed);
    connect(devTerm_, &TerminalView::input, this, [this](const QByteArray &b) {
        if (devShellOn_) {
            device_->shell(b);
        }
    });
    connect(devTerm_, &TerminalView::resized, this, [this](int cols, int) {
        if (devShellOn_) {
            device_->shell(QByteArray(), cols);
        }
    });
    QDockWidget *dd = new QDockWidget(tr("Device Shell"), this);
    dd->setObjectName("deviceshell");
    dd->setWidget(devBox);
    dd->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable |
                    QDockWidget::DockWidgetFloatable);
    docks_["deviceshell"] = dd;
    connect(dd, &QDockWidget::visibilityChanged, this, [this](bool on) {
        if (on) {
            startDeviceShell();
        }
    });
    connect(device_, &SimDevice::runningChanged, this, [this](bool on) {
        if (!on && devShellOn_) {
            devShellOn_ = false;
            devTerm_->note(tr("\nThe device stopped."));
            devOffNoted_ = true;
        } else if (on && docks_["deviceshell"]->isVisible() && !docks_["deviceshell"]->visibleRegion().isEmpty()) {
            startDeviceShell();
        }
    });
}

void MainWindow::startPcShell(bool fresh)
{
    QString dir = project_.isOpen() ? project_.dir : projectsFolder();
    if (fresh || !pty_->isRunning()) {
        if (fresh && pty_->isRunning()) {
            pty_->stop();
            pcTerm_->feed("\r\n");
        }
        QString err;
        if (!pty_->start(dir, pcTerm_->cols(), pcTerm_->rows(), &err)) {
            pcTerm_->note(err);
            return;
        }
    }
    if (auto *where = findChild<QLabel *>("pcTerminalWhere")) {
        where->setText(tr("A shell on this computer, started in %1").arg(QDir::toNativeSeparators(dir)));
    }
}

void MainWindow::startDeviceShell()
{
    if (devShellOn_) {
        return;
    }
    if (!device_->isRunning()) {
        if (!devOffNoted_) {
            devTerm_->note(tr("The device is off. Run your app, or Start Device for its launcher; "
                              "the command line starts with it."));
            devOffNoted_ = true;
        }
        return;
    }
    devShellOn_ = true;
    devOffNoted_ = false;
    devTerm_->reset();
    device_->shell(QByteArray(), devTerm_->cols());
}

void MainWindow::applyDefaultLayout(Workspace w)
{
    restoreState(defaultState_, kLayoutVersion);
    for (QDockWidget *d : docks_) {
        removeDockWidget(d);
        d->setFloating(false);
    }
    auto put = [this](const char *k, Qt::DockWidgetArea area) {
        addDockWidget(area, docks_[k]);
        docks_[k]->show();
    };
    auto hide = [this](const char *k) {
        addDockWidget(Qt::LeftDockWidgetArea, docks_[k]);
        docks_[k]->hide();
    };
    auto withGit = [this, put]() { // tabs beside Files: Git, and the device's card
        put("git", Qt::LeftDockWidgetArea);
        tabifyDockWidget(docks_["files"], docks_["git"]);
        put("card", Qt::LeftDockWidgetArea);
        tabifyDockWidget(docks_["files"], docks_["card"]);
        put("map", Qt::LeftDockWidgetArea);
        tabifyDockWidget(docks_["files"], docks_["map"]);
        docks_["files"]->raise();
    };
    switch (w) {
    case Script:
        for (const char *k : {"controls", "scene", "inspector"}) {
            hide(k);
        }
        put("files", Qt::LeftDockWidgetArea);
        withGit();
        put("device", Qt::RightDockWidgetArea);
        put("output", Qt::BottomDockWidgetArea);
        for (const char *k : {"problems", "applog", "search", "tests", "terminal", "ai", "deviceshell", "debugger", "history", "perf"}) {
            put(k, Qt::BottomDockWidgetArea);
            tabifyDockWidget(docks_["output"], docks_[k]);
        }
        docks_["output"]->raise();
        resizeDocks({docks_["files"], docks_["device"]}, {230, 500}, Qt::Horizontal);
        resizeDocks({docks_["output"]}, {190}, Qt::Vertical);
        break;
    case Design:
        // the canvas is the device's screen: no Device dock. Godot's arrangement: Scene
        // and Files on the left, the Inspector on the right; the palette with the Scene.
        put("scene", Qt::LeftDockWidgetArea);
        put("controls", Qt::LeftDockWidgetArea);
        put("files", Qt::LeftDockWidgetArea);
        splitDockWidget(docks_["scene"], docks_["files"], Qt::Vertical);
        withGit();
        tabifyDockWidget(docks_["scene"], docks_["controls"]);
        docks_["scene"]->raise();
        put("inspector", Qt::RightDockWidgetArea);
        put("output", Qt::BottomDockWidgetArea);
        for (const char *k : {"problems", "terminal", "ai"}) {
            put(k, Qt::BottomDockWidgetArea);
            tabifyDockWidget(docks_["output"], docks_[k]);
        }
        hide("tests");
        hide("search");
        docks_["output"]->raise();
        hide("deviceshell");
        hide("debugger");
        hide("perf");
        hide("device");
        resizeDocks({docks_["scene"], docks_["inspector"]}, {210, 300}, Qt::Horizontal);
        resizeDocks({docks_["scene"], docks_["files"]}, {420, 200}, Qt::Vertical);
        resizeDocks({docks_["output"]}, {130}, Qt::Vertical);
        break;
    case Device:
        for (const char *k : {"controls", "scene", "inspector"}) {
            hide(k);
        }
        put("files", Qt::LeftDockWidgetArea);
        withGit();
        put("output", Qt::RightDockWidgetArea);
        for (const char *k : {"problems", "applog", "search", "tests", "deviceshell", "terminal", "ai", "debugger", "history", "perf"}) {
            put(k, Qt::RightDockWidgetArea);
            tabifyDockWidget(docks_["output"], docks_[k]);
        }
        docks_["output"]->raise();
        hide("device");
        resizeDocks({docks_["files"], docks_["output"]}, {190, 420}, Qt::Horizontal);
        break;
    case Guide:
        for (const char *k : {"controls", "scene", "inspector"}) {
            hide(k);
        }
        hide("files");
        hide("card");
        hide("map");
        hide("problems");
        hide("tests");
        hide("search");
        hide("output");
        hide("terminal");
        hide("ai");
        hide("deviceshell");
        hide("debugger");
        hide("perf");
        hide("device");
        break;
    }
}

void MainWindow::setWorkspace(Workspace w)
{
    if (managerShown_) { // the Project Manager first: a project opens into the workspaces
        if (w == Guide && guide_) { // the guide can be read without one, in its place
            center_->setCurrentWidget(guidePage_);
            managerBack_->show();
        }
        return;
    }
    if (wsSet_ && w == ws_) {
        showWorkspaceFiles();
        return;
    }
    if (wsSet_) {
        states_[workspaceName(ws_)] = saveState(kLayoutVersion);
        if (QWidget *cur = tabs_->currentWidget(); cur && inWorkspace(cur, ws_)) {
            lastTab_[ws_] = cur;
        }
    }
    wsSet_ = true;
    ws_ = w;
    // the device: large in the middle, or in its dock
    if (w == Device) {
        devicePage_->layout()->addWidget(deviceBox_);
    } else if (docks_["device"]->widget() != deviceBox_) {
        docks_["device"]->setWidget(deviceBox_);
    }
    QByteArray st = states_.value(workspaceName(w));
    if (st.isEmpty() || !restoreState(st, kLayoutVersion)) {
        applyDefaultLayout(w);
    }
    if (w == Device) {
        docks_["device"]->hide();
    }
    docks_["device"]->toggleViewAction()->setEnabled(w != Device);
    for (int k = 0; k < wsActs_.size(); k++) {
        wsActs_[k]->setChecked(k == int(w));
    }
    showWorkspaceFiles();
}

// The tabs of this workspace, or a note when it has none.
void MainWindow::showWorkspaceFiles()
{
    if (ws_ == Device) {
        center_->setCurrentWidget(devicePage_);
        return;
    }
    if (ws_ == Guide) {
        center_->setCurrentWidget(guidePage_);
        return;
    }
    QWidget *want = lastTab_.value(ws_);
    QWidget *first = nullptr;
    for (int i = 0; i < tabs_->count(); i++) {
        bool in = inWorkspace(tabs_->widget(i), ws_);
        tabs_->setTabVisible(i, in);
        if (in && !first) {
            first = tabs_->widget(i);
        }
    }
    if (!want || tabs_->indexOf(want) < 0) {
        want = first;
    }
    if (want) {
        tabs_->setCurrentWidget(want);
        center_->setCurrentWidget(editorPage_);
        return;
    }
    empty_->setText(!project_.isOpen()
                        ? tr("Open a project (File ▸ Open Project...) or make one (File ▸ New Project...).")
                    : ws_ == Design
                        ? tr("No form is open.\n\nMake one with Project ▸ New Form..., or open one from forms/ in Files.")
                        : tr("No file is open.\n\nOpen one from Files."));
    center_->setCurrentWidget(empty_);
}

// Shows an open file, in the workspace that edits it.
void MainWindow::showTab(QWidget *tab)
{
    Workspace w = qobject_cast<FormDesigner *>(tab) || qobject_cast<GameDoc *>(tab) ? Design : Script;
    lastTab_[w] = tab;
    setWorkspace(w);
    tabs_->setCurrentWidget(tab);
}

QString MainWindow::projectsFolder() const
{
    QString d =
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/Almanac Projects";
    QDir().mkpath(d);
    return d;
}

bool MainWindow::startLesson(const QString &parent)
{
    const QString begun = LessonPanel::begunIn();
    if (project_.isOpen() && QDir::cleanPath(project_.dir) == begun) {
        setWorkspace(Script);
        showLesson();
        return true;
    }
    if (!confirmUnsaved()) {
        return false;
    }
    if (!begun.isEmpty()) {
        return openProject(begun);
    }
    Project p;
    QString err;
    if (!LessonPanel::create(parent.isEmpty() ? projectsFolder() : parent, &p, &err)) {
        QMessageBox::warning(this, tr("First App Lesson"), err);
        return false;
    }
    return openProject(p.dir);
}

// Beside Files, wide enough to read, with the code and the device in view.
void MainWindow::showLesson()
{
    QDockWidget *d = docks_["lesson"];
    addDockWidget(Qt::LeftDockWidgetArea, d);
    docks_["files"]->show();
    tabifyDockWidget(docks_["files"], d);
    d->show();
    d->raise();
    QTimer::singleShot(0, this, [this]() { // once it has its place
        resizeDocks({docks_["lesson"], docks_["device"]}, {430, 290}, Qt::Horizontal);
    });
}

void MainWindow::newProject()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("New Project"));
    auto *name = new QLineEdit(tr("My App"));
    auto *id = new QLineEdit("myapp");
    auto *where = new QLineEdit(projectsFolder());
    auto *lang = new QComboBox;
    lang->addItem(tr("Lua (the simplest)"), int(Project::Lang::Lua));
    lang->addItem(tr("C (native)"), int(Project::Lang::C));
    lang->addItem(tr("Rust (native)"), int(Project::Lang::Rust));
    lang->addItem(tr("A plugin for Almanac Studio"), -1);
    lang->setToolTip(tr("Lua apps run as they are. C and Rust apps are compiled: Studio builds "
                        "them when you run them (the guide's \"Native apps\" chapter)."));
    if (cargoPdaPath().isEmpty()) {
        auto *model = qobject_cast<QStandardItemModel *>(lang->model());
        if (QStandardItem *item = model ? model->item(2) : nullptr) {
            item->setEnabled(false);
            item->setToolTip(tr("Needs the Almanac Rust SDK (cargo-pda)."));
        }
    }
    if (const auto offers = plugins_->offers("templates/projects"); !offers.isEmpty()) {
        lang->insertSeparator(lang->count());
        for (const Plugins::Offer &o : offers) {
            lang->addItem(tr("%1 (template from %2)").arg(o.name, o.plugin), o.path);
        }
    }
    lang->setObjectName("language");
    id->setToolTip(tr("1 to 24 characters of a-z, 0-9, - and _. It names the app's folder "
                      "and its data on the device, so pick it once."));
    connect(name, &QLineEdit::textEdited, id, [id](const QString &t) {
        QString s;
        for (QChar c : t.toLower()) {
            if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
                s += c;
            }
        }
        id->setText(s.left(24));
    });
    auto *form = new QFormLayout(&dlg);
    form->addRow(tr("Name:"), name);
    form->addRow(tr("Id:"), id);
    auto *whereRow = new QHBoxLayout;
    auto *browse = new QPushButton(tr("Browse..."));
    browse->setAutoDefault(false);
    whereRow->addWidget(where, 1);
    whereRow->addWidget(browse);
    connect(browse, &QPushButton::clicked, &dlg, [&dlg, where]() {
        const QString d = QFileDialog::getExistingDirectory(&dlg, tr("Folder for the Project"), where->text());
        if (!d.isEmpty()) {
            where->setText(QDir::toNativeSeparators(d));
        }
    });
    form->addRow(tr("In folder:"), whereRow);
    form->addRow(tr("Made in:"), lang);
    // What it starts from (starters.h), with a picture of the one chosen. Plugins and
    // templates bring their own files.
    auto *start = new QListWidget;
    start->setObjectName("starter");
    for (const Starter &s : starters()) {
        auto *it = new QListWidgetItem(s.name, start);
        it->setData(Qt::UserRole, s.id);
        it->setToolTip(s.about);
    }
    start->setCurrentRow(0);
    start->setMinimumHeight(start->sizeHintForRow(0) * start->count() + 2 * start->frameWidth());
    auto *about = new QLabel;
    about->setWordWrap(true);
    about->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    auto *picture = new QLabel;
    picture->setObjectName("starter-picture");
    picture->setFixedSize(242, 242);
    picture->setFrameShape(QFrame::Box);
    picture->setAccessibleName(tr("What it looks like"));
    auto *startBox = new QWidget;
    startBox->setMinimumHeight(picture->height());
    auto *startRow = new QHBoxLayout(startBox);
    startRow->setContentsMargins(0, 0, 0, 0);
    auto *startText = new QVBoxLayout;
    startText->addWidget(start);
    startText->addWidget(about, 1);
    startRow->addLayout(startText, 1);
    startRow->addWidget(picture);
    form->addRow(tr("Start from:"), startBox);
    const auto showStarter = [=]() {
        const Starter &s = starters().at(qMax(0, start->currentRow()));
        about->setText(s.about);
        picture->setPixmap(QPixmap(s.picture));
    };
    connect(start, &QListWidget::currentRowChanged, &dlg, showStarter);
    showStarter();
    auto *said = new QLabel; // where it goes, or what is wrong
    said->setObjectName("new-said");
    said->setMinimumHeight(2 * said->fontMetrics().lineSpacing()); // a long folder takes two lines
    said->setWordWrap(true);
    said->setTextFormat(Qt::PlainText);
    form->addRow(said);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(tr("Create"));
    form->addRow(bb);
    dlg.setMinimumWidth(560);
    name->selectAll();
    const auto look = [=]() {
        const bool files = lang->currentData().typeId() == QMetaType::QString;
        const bool plugin = !files && lang->currentData().toInt() < 0;
        startBox->setEnabled(!files && !plugin);
        const QString folder = where->text().trimmed() + "/" + id->text() + (plugin ? "" : ".pda");
        QString bad;
        if (name->text().trimmed().isEmpty()) {
            bad = tr("It needs a name.");
        } else if (plugin ? !PluginInfo::validId(id->text()) : !Project::validId(id->text())) {
            bad = plugin ? tr("The id: 1 to 40 characters of a-z, 0-9, - and _, starting with a letter.")
                         : tr("The id: 1 to 24 characters of a-z, 0-9, - and _.");
        } else if (where->text().trimmed().isEmpty()) {
            bad = tr("Choose a folder for it.");
        } else if (QFileInfo::exists(folder)) {
            bad = tr("%1 is there already: choose another id or folder.").arg(QDir::toNativeSeparators(folder));
        }
        if (bad.isEmpty() && !files && !plugin) {
            const Starter &st = starters().at(qMax(0, start->currentRow()));
            if (!st.madeIn(Project::Lang(lang->currentData().toInt()))) {
                bad = tr("This starter is made in Lua and Rust: choose one of them.");
            }
        }
        said->setText(bad.isEmpty() ? tr("Makes %1").arg(QDir::toNativeSeparators(folder)) : bad);
        QPalette pal = said->palette();
        pal.setColor(QPalette::WindowText, bad.isEmpty() ? palette().color(QPalette::PlaceholderText)
                                                         : Theme::warningColor());
        said->setPalette(pal);
        bb->button(QDialogButtonBox::Ok)->setEnabled(bad.isEmpty());
    };
    for (QLineEdit *e : {name, id, where}) {
        connect(e, &QLineEdit::textChanged, &dlg, look);
    }
    connect(lang, &QComboBox::currentIndexChanged, &dlg, look);
    connect(start, &QListWidget::currentRowChanged, &dlg, look);
    look();
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted || !confirmUnsaved()) {
        return;
    }
    Project p;
    QString err;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const QVariant from = lang->currentData(); // a language, or a template's folder
    const bool made = from.typeId() == QMetaType::QString
                          ? Project::createFrom(from.toString(), where->text(), id->text(), name->text(), &p, &err)
                      : from.toInt() < 0
                          ? Project::createPlugin(where->text(), id->text(), name->text(), &p, &err)
                          : createFromStarter(start->currentItem()->data(Qt::UserRole).toString(), where->text(),
                                              id->text(), name->text(), &p, &err, Project::Lang(from.toInt()));
    QApplication::restoreOverrideCursor();
    if (!made) {
        QMessageBox::warning(this, tr("New Project"), err);
        return;
    }
    openProject(p.dir);
    if (QFileInfo::exists(p.path("forms/main.form"))) {
        openForm("forms/main.form"); // a starter's form: it is what there is to change
    }
}

void MainWindow::chooseProject()
{
    QString d = QFileDialog::getExistingDirectory(
        this, tr("Open Project (an app's <id>.pda folder, or a plugin's)"), projectsFolder());
    if (!d.isEmpty() && confirmUnsaved()) {
        openProject(d);
    }
}

void MainWindow::openExample()
{
    const QList<Example> all = listExamples();
    QStringList names;
    for (const Example &e : all) {
        QString lang = e.lang == Project::Lang::C ? tr("C") : e.lang == Project::Lang::Rust ? tr("Rust") : tr("Lua");
        names << tr("%1 (%2)").arg(e.name, lang);
    }
    if (names.isEmpty()) {
        QMessageBox::information(this, tr("Open Example"), tr("No examples found."));
        return;
    }
    bool ok;
    QString pick = QInputDialog::getItem(
        this, tr("Open Example"),
        rustSdkDir().isEmpty() ? tr("A copy goes into your projects folder (Rust examples need the Almanac Rust SDK):")
                               : tr("A copy goes into your projects folder:"),
        names, 0, false, &ok);
    if (ok) {
        openExampleNamed(all.at(names.indexOf(pick)).dir);
    }
}

// A copy of an example (examples.h) in the projects folder (made once), opened.
bool MainWindow::openExampleNamed(const QString &dir, bool ask)
{
    if (!confirmUnsaved()) {
        return false;
    }
    Example e;
    QString target, err;
    // A bare folder name is one of the OS's examples ("tally.pda").
    QString from = QDir::isAbsolutePath(dir) ? dir : osDir() + "/sdk/examples/" + dir;
    if (!exampleAt(from, &e)) {
        QMessageBox::warning(this, tr("Open Example"), tr("%1 is not an example.").arg(from));
        return false;
    }
    bool fresh = false;
    if (ask && exampleCopied(e, projectsFolder())) { // Copy Again
        QMessageBox box(QMessageBox::Question, tr("Open Example"),
                        tr("You copied %1 before. Open your copy (with your changes), or make a fresh copy "
                           "of the example beside it?")
                            .arg(e.name),
                        QMessageBox::Cancel, this);
        QPushButton *mine = box.addButton(tr("Open My Copy"), QMessageBox::AcceptRole);
        QPushButton *again = box.addButton(tr("Copy Again"), QMessageBox::ActionRole);
        box.setDefaultButton(mine);
        box.exec();
        if (box.clickedButton() != mine && box.clickedButton() != again) {
            return false;
        }
        fresh = box.clickedButton() == again;
    }
    if (!copyExample(e, projectsFolder(), &target, &err, fresh)) {
        QMessageBox::warning(this, tr("Open Example"), err);
        return false;
    }
    if (fresh) {
        statusBar()->showMessage(tr("A fresh copy: %1").arg(QDir::toNativeSeparators(target)), 6000);
    }
    return openProject(target);
}

bool MainWindow::openProject(const QString &dir)
{
    Project p;
    QString err;
    if (!Project::open(dir, &p, &err)) {
        QMessageBox::warning(this, tr("Open Project"), err);
        return false;
    }
    stopDevice();
    endPreview();
    build_->cancel();
    afterBuild_ = AfterBuild::Nothing;
    saveTabs(); // the project being left: its tabs come back when it opens again
    while (tabs_->count()) {
        QWidget *w = tabs_->widget(0);
        tabs_->removeTab(0);
        delete w;
    }
    project_ = p;
    card_->setApp(p.id);
    map_->setProject(p);
    repo_->setFolder(p.dir);
    if (languages_) {
        languages_->close();
    }
    if (screens_) {
        screens_->close();
    }
    CodeEditor::setPluginCode(p.plugin);
    for (QAction *a : std::as_const(appOnly_)) {
        a->setEnabled(!p.plugin);
    }
    installPluginAct_->setVisible(p.plugin);
    riscvAct_->setVisible(p.isNative());
    riscvAct_->setChecked(p.riscv);
    updateRunActions();
    tests_->setProject(p);
    search_->setRoot(p.dir);
    recordName_.clear();
    startCodeHelp();
    breaks_.clear();
    for (const QString &b : QSettings().value("breakpoints/" + p.dir).toStringList()) {
        QString file = b.section(':', 0, 0);
        int line = b.section(':', 1, 1).toInt();
        if (line > 0) {
            breaks_[file].append(line);
        }
    }
    files_->setRootPath(p.dir);
    tree_->setRootIndex(files_->index(p.dir));
    console_->clear();
    console_->setAppId(p.id);
    console_->setProjectDir(p.dir);
    if (managerShown_) { // back from the Project Manager: the docks as they were
        managerShown_ = false;
        managerBack_->hide();
        // away from the start page first: while it shows, the docks would make the window taller
        center_->setCurrentWidget(empty_);
        mainBar_->show();
        wsSet_ = false;
    }
    setWorkspace(Script);
    ProjectManager::addRecent(p.dir);
    restoreTabs();
    runIssues_.clear();
    packageIssues_.clear();
    if (pluginWindow_) {
        pluginWindow_->clearProblems();
    }
    if (aiDir_ != p.dir) { // one project's files stay out of a conversation about another
        aiDir_ = p.dir;
        aiPanel_->setProject(p.dir);
    }
    refreshProblems();
    lesson_->setProject(p);
    if (lesson_->isOn()) {
        showLesson();
    } else {
        docks_["lesson"]->hide();
    }
    tellPlugins("project", p.id);
    QSettings().setValue("lastProject", p.dir);
    updateTitle();
    statusBar()->showMessage(p.plugin ? tr("Press F5 to run %1 in this Studio.").arg(p.name)
                                      : tr("Press F5 to run %1 on the simulated device.").arg(p.name));
    return true;
}

QWidget *MainWindow::addDocTab(QWidget *w, const QString &rel)
{
    if (auto *ed = qobject_cast<CodeEditor *>(w)) {
        ed->setMenuActions({renameAct_, formatAct_});
        markCommitted(ed);
    }
    tabs_->addTab(w, rel);
    showTab(w);
    return w;
}

CodeEditor *MainWindow::openFile(const QString &rel, bool asText)
{
    if (!project_.isOpen()) {
        return nullptr;
    }
    QString path = QDir::cleanPath(project_.path(rel));
    if (!asText && rel.startsWith("forms/") && rel.endsWith(".form")) {
        openForm(rel);
        return nullptr;
    }
    if (!asText && (rel.endsWith(".tmj", Qt::CaseInsensitive) || rel.endsWith(".tsj", Qt::CaseInsensitive) ||
                    rel.endsWith(".mml", Qt::CaseInsensitive))) {
        openGameDoc(rel);
        return nullptr;
    }
    if (!asText && rel.startsWith("forms/") && rel.endsWith(".lua")) {
        QFile f(path);
        if (f.open(QIODevice::ReadOnly) && Form::isGenerated(f.read(1024))) {
            openForm(rel.left(rel.size() - 4) + ".form"); // its design file (made on saving)
            return nullptr;
        }
    }
    for (int i = 0; i < tabs_->count(); i++) {
        auto *ed = qobject_cast<CodeEditor *>(tabs_->widget(i));
        if (ed && ed->path() == path) {
            showTab(ed);
            return ed;
        }
    }
    QString suffix = QFileInfo(path).suffix().toLower();
    if (!QStringList{"lua", "json", "txt", "md", "pbm", "csv", "c", "h", "rs", "toml", "form", "tmj", "tsj", "mml"}.contains(
            suffix)) {
        statusBar()->showMessage(tr("Studio edits text files only."), 4000);
        return nullptr;
    }
    auto *ed = new CodeEditor(path);
    QString err;
    if (!ed->load(&err)) {
        delete ed;
        QMessageBox::warning(this, tr("Open"), err);
        return nullptr;
    }
    connect(ed, &QPlainTextEdit::textChanged, problemsTimer_, qOverload<>(&QTimer::start));
    addDocTab(ed, rel);
    attachCodeHelp(ed);
    connect(ed, &CodeEditor::saved, this, [this, rel]() { tellPlugins("saved", rel); });
    tellPlugins("opened", rel);
    if (canBreakIn(rel)) {
        ed->setBreakpoints(breaks_.value(rel));
        if (path == execPath_ && !frames_.isEmpty()) {
            ed->markExecution(frames_.value(qMax(0, stack_->currentRow())).line);
        }
        connect(ed, &CodeEditor::breakpointToggled, this, [this, ed, rel](int line, bool on) {
            breaks_[rel] = ed->breakpoints();
            device_->setBreakpoint(project_.id + "/" + rel, line, on);
            saveBreakpoints();
        });
    }
    connect(ed->document(), &QTextDocument::modificationChanged, this, [this, ed, rel](bool m) {
        int at = tabs_->indexOf(ed);
        if (at >= 0) {
            tabs_->setTabText(at, m ? rel + " *" : rel);
        }
    });
    return ed;
}

FormDesigner *MainWindow::openForm(const QString &rel)
{
    QString path = QDir::cleanPath(project_.path(rel));
    for (int i = 0; i < tabs_->count(); i++) {
        auto *d = qobject_cast<FormDesigner *>(tabs_->widget(i));
        if (d && d->path() == path) {
            showTab(d);
            return d;
        }
    }
    auto *d = new FormDesigner(path, device_);
    d->setProject(project_);
    QString err;
    if (!d->load(&err)) {
        delete d;
        QMessageBox::warning(this, tr("Open Form"), tr("%1\nIt opens as text instead.").arg(err));
        openFile(rel, true);
        return nullptr;
    }
    // its palette, Scene tree and fields go in the window's docks
    d->setDocked(true);
    formStacks_["controls"]->addWidget(d->paletteWidget());
    formStacks_["scene"]->addWidget(d->sceneWidget());
    formStacks_["inspector"]->addWidget(d->inspectorWidget());
    QString label = tr("%1 (form)").arg(rel);
    connect(d, &FormDesigner::modificationChanged, this, [this, d, label](bool m) {
        int at = tabs_->indexOf(d);
        if (at >= 0) {
            tabs_->setTabText(at, m ? label + " *" : label);
        }
        if (m) {
            return;
        }
        // saved: what it changed besides, and the code it wrote shown again where open
        for (const QString &n : d->lastNotes()) {
            console_->addNote(n);
        }
        for (const QString &f : formCodeFiles(project_.lang, d->formName())) {
            auto *ed = qobject_cast<CodeEditor *>(tabOf(project_.path(f)));
            QString err;
            if (ed && !ed->isModified()) {
                ed->load(&err);
            }
        }
    });
    d->setAiThere([this]() { return aiChat_->current() != nullptr; });
    connect(d, &FormDesigner::askAi, this, [this, rel]() {
        askAi(tr("Look at %1 on every screen, and lay it out so that it looks right on the large "
                 "one too.")
                  .arg(rel));
    });
    connect(d, &FormDesigner::handlerRequested, this, [this, d](int i) { goToHandler(d, i); });
    connect(d, &FormDesigner::connectRequested, this, [this, d]() { connectFormTo(d); });
    tellConnected(d);
    connect(d, &FormDesigner::formChanged, previewTimer_, qOverload<>(&QTimer::start));
    connect(d, &FormDesigner::formChanged, problemsTimer_, qOverload<>(&QTimer::start));
    connect(d, &FormDesigner::saved, this, [this, rel]() { tellPlugins("saved", rel); });
    showPluginControls(d);
    addDocTab(d, label);
    tellPlugins("opened", rel);
    previewForm(d);
    return d;
}

// The game editors (the OS's docs/games.md): Tiled maps here, sprite sheets in the sprite editor.
GameDoc *MainWindow::openGameDoc(const QString &rel)
{
    QString path = QDir::cleanPath(project_.path(rel));
    for (int i = 0; i < tabs_->count(); i++) {
        auto *g = qobject_cast<GameDoc *>(tabs_->widget(i));
        if (g && g->path() == path) {
            showTab(g);
            return g;
        }
    }
    GameDoc *g = nullptr;
    if (rel.endsWith(".tsj", Qt::CaseInsensitive)) {
        g = new SheetEditor(path);
    } else if (rel.endsWith(".mml", Qt::CaseInsensitive)) {
        g = new TuneEditor(path, project_.lang == Project::Lang::C      ? mml::Lang::C
                                 : project_.lang == Project::Lang::Rust ? mml::Lang::Rust
                                                                        : mml::Lang::Lua);
    } else {
        g = new MapEditor(path);
    }
    QString err;
    if (!g->load(&err)) {
        delete g;
        QMessageBox::warning(this, tr("Open"), tr("%1\nIt opens as text instead.").arg(err));
        openFile(rel, true);
        return nullptr;
    }
    connect(g, &GameDoc::modifiedChanged, this, [this, g, rel](bool m) {
        int at = tabs_->indexOf(g);
        if (at >= 0) {
            tabs_->setTabText(at, m ? rel + " *" : rel);
        }
    });
    connect(g, &GameDoc::saved, this, [this, rel]() { tellPlugins("saved", rel); });
    addDocTab(g, rel);
    tellPlugins("opened", rel);
    return g;
}

void MainWindow::newMap()
{
    if (!project_.isOpen()) {
        return;
    }
    QDialog d(this);
    d.setWindowTitle(tr("New Map"));
    auto *f = new QFormLayout(&d);
    auto *name = new QLineEdit(QStringLiteral("level1"), &d); // a file name
    auto mk = [&d](int v, int hi) {
        auto *s = new QSpinBox(&d);
        s->setRange(1, hi);
        s->setValue(v);
        return s;
    };
    QSpinBox *cols = mk(40, 4096), *rows = mk(15, 4096), *tw = mk(16, 512), *th = mk(16, 512);
    auto *sz = new QHBoxLayout;
    sz->addWidget(cols);
    sz->addWidget(new QLabel(tr("×")));
    sz->addWidget(rows);
    auto *ts = new QHBoxLayout;
    ts->addWidget(tw);
    ts->addWidget(new QLabel(tr("×")));
    ts->addWidget(th);
    f->addRow(tr("Name (the file is <name>.tmj):"), name);
    f->addRow(tr("Tiles across and down:"), sz);
    f->addRow(tr("Tile size in pixels:"), ts);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &d);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    f->addRow(bb);
    if (d.exec() != QDialog::Accepted) {
        return;
    }
    QString n = name->text().trimmed();
    if (n.isEmpty() || n.contains('/') || n.contains('\\')) {
        QMessageBox::warning(this, tr("New Map"), tr("Give the map a name."));
        return;
    }
    QString rel = n.endsWith(".tmj") ? n : n + ".tmj";
    if (QFileInfo::exists(project_.path(rel))) {
        QMessageBox::warning(this, tr("New Map"), tr("%1 exists already.").arg(rel));
        return;
    }
    QString err;
    if (!MapEditor::create(project_.path(rel), cols->value(), rows->value(), tw->value(), th->value(), &err)) {
        QMessageBox::warning(this, tr("New Map"), err);
        return;
    }
    openGameDoc(rel);
    console_->addNote(tr("New map %1: add a tileset on its left, then paint. The app loads it with "
                         "pda.load_map(\"pkg:%1\").").arg(rel));
}

void MainWindow::newSheet()
{
    if (!project_.isOpen()) {
        return;
    }
    QDialog d(this);
    d.setWindowTitle(tr("New Sprite Sheet"));
    auto *f = new QFormLayout(&d);
    auto *name = new QLineEdit(QStringLiteral("hero"), &d); // a file name
    auto mk = [&d](int v, int hi) {
        auto *s = new QSpinBox(&d);
        s->setRange(1, hi);
        s->setValue(v);
        return s;
    };
    QSpinBox *fw = mk(16, 512), *fh = mk(16, 512), *cols = mk(8, 256), *rows = mk(2, 256);
    auto *fs = new QHBoxLayout;
    fs->addWidget(fw);
    fs->addWidget(new QLabel(tr("×")));
    fs->addWidget(fh);
    auto *cr = new QHBoxLayout;
    cr->addWidget(cols);
    cr->addWidget(new QLabel(tr("×")));
    cr->addWidget(rows);
    f->addRow(tr("Name (<name>.tsj and .png):"), name);
    f->addRow(tr("Frame size in pixels:"), fs);
    f->addRow(tr("Frames across and down:"), cr);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &d);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    f->addRow(bb);
    if (d.exec() != QDialog::Accepted) {
        return;
    }
    QString n = name->text().trimmed();
    if (n.endsWith(".tsj")) {
        n.chop(4);
    }
    if (n.isEmpty() || n.contains('/') || n.contains('\\')) {
        QMessageBox::warning(this, tr("New Sprite Sheet"), tr("Give the sheet a name."));
        return;
    }
    QString rel = n + ".tsj";
    if (QFileInfo::exists(project_.path(rel)) || QFileInfo::exists(project_.path(n + ".png"))) {
        QMessageBox::warning(this, tr("New Sprite Sheet"), tr("%1 exists already.").arg(rel));
        return;
    }
    QString err;
    if (!SheetEditor::create(project_.path(rel), fw->value(), fh->value(), cols->value(), rows->value(), &err)) {
        QMessageBox::warning(this, tr("New Sprite Sheet"), err);
        return;
    }
    openGameDoc(rel);
    console_->addNote(tr("New sprite sheet %1: the app loads it with pda.load_sheet(\"pkg:%1\").").arg(rel));
}

// A tune (or a sound effect: a tune with one short voice) in sounds/, opened in the tune editor.
TuneEditor *MainWindow::newTune(bool effect, const QString &given)
{
    if (!project_.isOpen()) {
        return nullptr;
    }
    QString n = given;
    if (n.isEmpty()) {
        bool ok = false;
        n = QInputDialog::getText(this, effect ? tr("New Sound Effect") : tr("New Tune"),
                                  tr("Name (the file is sounds/<name>.mml):"), QLineEdit::Normal,
                                  effect ? QStringLiteral("coin") : QStringLiteral("theme"), &ok)
                .trimmed();
        if (!ok) {
            return nullptr;
        }
    }
    if (n.endsWith(".mml")) {
        n.chop(4);
    }
    if (n.isEmpty() || n.contains('/') || n.contains('\\') || n.contains('.')) {
        QMessageBox::warning(this, tr("New Tune"), tr("Give it a name (letters, digits, - and _)."));
        return nullptr;
    }
    QString rel = "sounds/" + n + ".mml";
    if (QFileInfo::exists(project_.path(rel))) {
        QMessageBox::warning(this, tr("New Tune"), tr("%1 exists already.").arg(rel));
        return nullptr;
    }
    QString text = effect ? "; " + n + ": a sound effect for voice 1 (docs/games.md \"Tunes\").\n@1\n" +
                                mml::sfxNotes(mml::preset(0)) + "\n"
                          : TuneEditor::starter();
    QString err;
    if (!TuneEditor::create(project_.path(rel), text, &err)) {
        QMessageBox::warning(this, tr("New Tune"), err);
        return nullptr;
    }
    auto *ed = qobject_cast<TuneEditor *>(openGameDoc(rel));
    if (!ed) {
        return nullptr;
    }
    QString use = project_.lang == Project::Lang::Lua ? QStringLiteral("require(\"sounds.%1\").play()").arg(n)
                  : project_.lang == Project::Lang::C ? QStringLiteral("#include \"../sounds/%1.h\" and %1_play(false)").arg(n)
                                                      : QStringLiteral("include!(\"../sounds/%1.rs\") and play(false)").arg(n);
    console_->addNote(tr("New tune %1: saving it writes the code beside it; the app plays it with %2.").arg(rel, use));
    if (effect && given.isEmpty()) {
        ed->makeEffect();
    }
    return ed;
}

QStringList MainWindow::sceneNames() const
{
    QStringList out;
    if (project_.isOpen() && project_.lang == Project::Lang::Lua) {
        for (const QFileInfo &f : QDir(project_.path("scenes")).entryInfoList({"*.lua"}, QDir::Files, QDir::Name)) {
            out << f.completeBaseName();
        }
    }
    return out;
}

void MainWindow::runFromScene(const QString &name)
{
    startScene_ = name;
    if (!run()) {
        startScene_.clear();
    }
}

void MainWindow::newScene()
{
    if (!project_.isOpen()) {
        return;
    }
    if (project_.lang != Project::Lang::Lua) {
        QMessageBox::information(this, tr("New Scene"),
                                 tr("Scenes as files are for Lua apps. A Rust game keeps its scenes in an enum, "
                                    "as the game starters do."));
        return;
    }
    bool ok;
    const QString n = QInputDialog::getText(this, tr("New Scene"), tr("Name (scenes/<name>.lua):"),
                                            QLineEdit::Normal, QStringLiteral("level"), &ok).trimmed();
    static const QRegularExpression valid("^[a-z][a-z0-9_]{0,31}$");
    if (!ok || n.isEmpty()) {
        return;
    }
    if (!valid.match(n).hasMatch()) {
        QMessageBox::warning(this, tr("New Scene"), tr("A scene's name: a-z, 0-9 and _, starting with a letter."));
        return;
    }
    const QString rel = "scenes/" + n + ".lua";
    if (QFileInfo::exists(project_.path(rel))) {
        QMessageBox::warning(this, tr("New Scene"), tr("%1 exists already.").arg(rel));
        return;
    }
    QDir().mkpath(project_.path("scenes"));
    QFile out(project_.path(rel));
    const QString body = QString(
        "-- The scene %1 (scene.lua): scene.go(\"%1\") starts it.\n"
        "local scene = require(\"scene\")\n"
        "local %1 = {}\n\n"
        "function %1.enter(...) -- what scene.go was given after the name\n"
        "  pda.frames(30)\n"
        "end\n\n"
        "function %1.leave(to) -- before the scene `to` starts\n"
        "end\n\n"
        "function %1.draw()\n"
        "  pda.clear(pda.WHITE)\n"
        "  pda.text(10, 10, \"%1\", \"large\", pda.BLACK)\n"
        "end\n\n"
        "function %1.frame(dt, n) -- dt: ms since the last frame\n"
        "  local pad = pda.pad()\n"
        "end\n\n"
        "return %1\n").arg(n);
    if (!out.open(QIODevice::WriteOnly) || out.write(body.toUtf8()) < 0) {
        QMessageBox::warning(this, tr("New Scene"), tr("Cannot write %1.").arg(rel));
        return;
    }
    out.close();
    if (!QFileInfo::exists(project_.path("scene.lua"))) { // the SDK's module, beside main.lua
        QFile::copy(osDir() + "/sdk/lua/scene.lua", project_.path("scene.lua"));
        QFile::setPermissions(project_.path("scene.lua"),
                              QFile::permissions(project_.path("scene.lua")) | QFile::WriteOwner);
        console_->addNote(tr("scene.lua copied into the project: main.lua ends with "
                             "return require(\"scene\").app{first = \"%1\"}").arg(n));
    }
    openFile(rel);
}

void MainWindow::newForm()
{
    if (!project_.isOpen()) {
        return;
    }
    QString name =
        QFileInfo::exists(project_.path("forms/main.form")) || QFileInfo::exists(project_.path("forms/main.lua"))
            ? QString()
            : QStringLiteral("main");
    bool ok;
    name = QInputDialog::getText(this, tr("New Form"),
                                 tr("Name (a-z, 0-9 and _; the file is forms/<name>.form):"),
                                 QLineEdit::Normal, name, &ok)
               .trimmed();
    if (!ok) {
        return;
    }
    QString rel = "forms/" + name + ".form";
    if (!Form::validFormName(name)) {
        QMessageBox::warning(this, tr("New Form"), tr("Use a-z, 0-9 and _ for the name."));
        return;
    }
    if (QFileInfo::exists(project_.path(rel)) || QFileInfo::exists(project_.path("forms/" + name + ".lua"))) {
        QMessageBox::warning(this, tr("New Form"), tr("A form named %1 already exists.").arg(name));
        return;
    }
    Form f;
    f.title = project_.name;
    QString err;
    QStringList notes;
    if (!saveForm(project_, name, f, &err, &notes)) {
        QMessageBox::warning(this, tr("New Form"), err);
        return;
    }
    openForm(rel);
    console_->addNote(tr("New form %1, its code in %2.").arg(rel, formCodeFiles(project_.lang, name).join(", ")));
    for (const QString &n : notes) {
        console_->addNote(n);
    }
    console_->addNote(wiringHint(project_.lang, name));
}

void MainWindow::startCodeHelp()
{
    stopCodeHelp();
    if (!project_.isNative()) {
        return;
    }
    const bool c = project_.lang == Project::Lang::C;
    const QString name = c ? "clangd" : "rust-analyzer";
    QString tool = findNativeTool(name);
    if (tool.isEmpty()) {
        console_->addNote(c ? tr("Code help (completion, errors as you type) needs clangd: install it with your "
                                 "system's packages (clang).")
                            : tr("Code help (completion, errors as you type) needs rust-analyzer: "
                                 "rustup component add rust-analyzer"));
        return;
    }
    QStringList args;
    QJsonObject init;
    if (c) {
        QString cdb = project_.path("build/sim");
        lspHadCommands_ = QFileInfo::exists(cdb + "/compile_commands.json");
        args << "--compile-commands-dir=" + cdb << "--background-index=false" << "--header-insertion=never"
             << "--pch-storage=memory" << "--log=error";
        // before the first build: the SDK's headers, as pda_app.cmake gives them
        init["fallbackFlags"] = QJsonArray{"-std=c11", "-Wall", "-I" + osDir() + "/sdk/include",
                                           "-I" + project_.path("src")};
    }
    lsp_ = new LspClient(this);
    connect(lsp_, &LspClient::diagnostics, this, [this](const QString &path, const QList<LspDiagnostic> &list) {
        QString p = QDir::cleanPath(path);
        lspDiags_[p] = list;
        if (auto *ed = qobject_cast<CodeEditor *>(tabOf(p))) {
            ed->setDiagnostics(list);
        }
        problemsTimer_->start();
    });
    connect(lsp_, &LspClient::stopped, this, [this](const QString &why) {
        console_->addNote(tr("Code help stopped: %1").arg(why));
    });
    if (!lsp_->start(tool, args, project_.dir, init)) {
        return;
    }
    for (int i = 0; i < tabs_->count(); i++) {
        if (auto *ed = qobject_cast<CodeEditor *>(tabs_->widget(i))) {
            attachCodeHelp(ed);
        }
    }
}

void MainWindow::stopCodeHelp()
{
    if (!lsp_) {
        return;
    }
    LspClient *l = lsp_;
    lsp_ = nullptr;
    l->disconnect(this);
    l->stop();
    delete l;
    lspDiags_.clear();
    if (tabs_) {
        for (int i = 0; i < tabs_->count(); i++) {
            if (auto *ed = qobject_cast<CodeEditor *>(tabs_->widget(i))) {
                ed->setDiagnostics({});
            }
        }
    }
}

void MainWindow::attachCodeHelp(CodeEditor *ed)
{
    const QString lang = LspClient::languageFor(ed->path());
    if (!lsp_ || lang.isEmpty()) {
        return;
    }
    const QString path = ed->path();
    lsp_->open(path, lang, ed->toPlainText());
    ed->setDiagnostics(lspDiags_.value(path));
    if (ed->property("codeHelp").toBool()) {
        return; // hooked up already (for an earlier server): the hooks use lsp_ as it is now
    }
    ed->setProperty("codeHelp", true);
    QPointer<CodeEditor> pe(ed);
    CodeHelp h;
    h.complete = [this, pe](int line, int col, std::function<void(const QList<LspCompletion> &)> done) {
        if (lsp_ && pe) {
            lsp_->change(pe->path(), pe->toPlainText());
            lsp_->complete(pe->path(), line, col, done);
        }
    };
    h.definition = [this, pe](int line, int col) {
        if (!lsp_ || !pe) {
            return;
        }
        lsp_->change(pe->path(), pe->toPlainText());
        lsp_->definition(pe->path(), line, col, [this](const QList<LspLocation> &l) {
            if (l.isEmpty()) {
                statusBar()->showMessage(tr("No definition found there."), 3000);
            } else {
                openLocation(l[0].path, l[0].line, l[0].col);
            }
        });
    };
    h.hover = [this, pe](int line, int col, std::function<void(const QString &)> done) {
        if (lsp_ && pe) {
            lsp_->hover(pe->path(), line, col, done);
        }
    };
    ed->setCodeHelp(h);
    auto *later = new QTimer(ed); // what is typed reaches the server a moment later
    later->setSingleShot(true);
    later->setInterval(300);
    connect(ed, &QPlainTextEdit::textChanged, later, qOverload<>(&QTimer::start));
    connect(later, &QTimer::timeout, this, [this, pe]() {
        if (lsp_ && pe) {
            lsp_->change(pe->path(), pe->toPlainText());
        }
    });
    connect(ed->document(), &QTextDocument::modificationChanged, this, [this, pe](bool m) {
        if (!m && lsp_ && pe) {
            lsp_->save(pe->path());
        }
    });
    connect(ed, &QObject::destroyed, this, [this, path]() {
        if (lsp_) {
            lsp_->close(path);
        }
    });
}

void MainWindow::openLocation(const QString &path, int line, int col)
{
    const QString clean = QDir::cleanPath(path);
    CodeEditor *ed = nullptr;
    if (project_.isOpen() && clean.startsWith(QDir::cleanPath(project_.dir) + "/")) {
        ed = openFile(QDir(project_.dir).relativeFilePath(clean), true);
    } else if ((ed = qobject_cast<CodeEditor *>(tabOf(clean)))) {
        showTab(ed);
    } else { // the SDK's headers, the Rust crates: shown, not edited
        ed = new CodeEditor(clean);
        QString err;
        if (!ed->load(&err)) {
            delete ed;
            statusBar()->showMessage(err, 4000);
            return;
        }
        ed->setReadOnly(true);
        addDocTab(ed, tr("%1 (read only)").arg(QFileInfo(clean).fileName()));
        tabs_->setTabToolTip(tabs_->indexOf(ed), clean);
        attachCodeHelp(ed);
    }
    if (!ed) {
        return;
    }
    ed->goToLine(line);
    QTextCursor c = ed->textCursor();
    c.movePosition(QTextCursor::Right, QTextCursor::MoveAnchor, col);
    ed->setTextCursor(c);
    ed->setFocus();
}

QWidget *MainWindow::currentTab() const
{
    return tabs_->currentWidget();
}

void MainWindow::tellConnected(FormDesigner *d)
{
    const QString path = project_.path(handlerFile(project_));
    QString text;
    if (auto *ed = qobject_cast<CodeEditor *>(tabOf(path))) {
        text = ed->toPlainText();
    } else if (QFile f(path); f.open(QIODevice::ReadOnly)) {
        text = QString::fromUtf8(f.readAll());
    }
    d->setConnected(text.contains("forms." + d->formName()));
}

void MainWindow::connectFormTo(FormDesigner *d)
{
    QString err;
    if (d->isModified() && !d->save(&err)) {
        QMessageBox::warning(this, tr("Use This Form"), err);
        return;
    }
    CodeEditor *ed = openFile("main.lua");
    QString text = ed ? ed->toPlainText() : QString();
    if (!ed || !connectForm(d->formName(), &text, &err)) {
        if (ed) {
            console_->addNote(wiringHint(project_.lang, d->formName()));
        }
        QMessageBox::warning(this, tr("Use This Form"),
                             ed ? err + "\n\n" + tr("The lines to add are in the Output tab.")
                                : tr("Cannot open %1.").arg("main.lua"));
        return;
    }
    if (text != ed->toPlainText()) { // one undo step in the editor
        QTextCursor all(ed->document());
        all.select(QTextCursor::Document);
        all.insertText(text);
        const int at = int(text.left(text.indexOf(".create(")).count('\n')) + 1;
        ed->goToLine(at);
        console_->addNote(tr("main.lua uses the form %1 now. Controls that app.start made itself are still "
                             "there: take out what the form replaces.")
                              .arg(d->formName()));
    }
    d->setConnected(true);
}

void MainWindow::goToHandler(FormDesigner *d, int index)
{
    if (!project_.isOpen() || index < 0 || index >= d->form().controls.size()) {
        return;
    }
    QString err;
    if (d->isModified() && !d->save(&err)) { // the code must have the handler's name
        QMessageBox::warning(this, tr("Go to Code"), err);
        return;
    }
    const FormControl c = d->form().controls[index];
    const QString rel = handlerFile(project_);
    CodeEditor *ed = openFile(rel);
    if (!ed) {
        QMessageBox::warning(this, tr("Go to Code"), tr("Cannot open %1.").arg(rel));
        return;
    }
    QString text = ed->toPlainText();
    int line = 0;
    if (!addHandler(project_.lang, d->formName(), c, &text, &line, &err)) {
        QMessageBox::warning(this, tr("Go to Code"), err);
        return;
    }
    if (text != ed->toPlainText()) { // one undo step in the editor
        QTextCursor all(ed->document());
        all.select(QTextCursor::Document);
        all.insertText(text);
        console_->addNote(tr("Added %1 to %2: write what %3 does there.")
                              .arg(project_.lang == Project::Lang::C ? cHandler(c.handlerName()) : c.handlerName(), rel,
                                   c.name));
        // not made and connected yet? say how
        QString form = d->formName();
        bool wired = project_.lang == Project::Lang::C      ? text.contains(form + "_form_create")
                     : project_.lang == Project::Lang::Rust ? text.contains("forms::" + form + "::create")
                                                            : text.contains("forms." + form);
        if (!wired) {
            console_->addNote(wiringHint(project_.lang, form));
        }
    }
    ed->goToLine(line);
    QTextCursor at = ed->textCursor();
    at.movePosition(QTextCursor::EndOfLine);
    ed->setTextCursor(at);
    ed->setFocus();
}

void MainWindow::previewForm(FormDesigner *d)
{
    if (!d || !project_.isOpen()) {
        return;
    }
    bool any = anyScreen();
    QString dir = device_->cardRoot() + "/PDA/apps/" + kPreviewId + ".pda";
    if (!writeFormPreview(dir, d->previewForm(), d->formName(), project_, any)) {
        statusBar()->showMessage(tr("Cannot write the preview onto the simulated card."));
        return;
    }
    for (int i = 0; i < tabs_->count(); i++) {
        if (auto *o = qobject_cast<FormDesigner *>(tabs_->widget(i))) {
            o->canvas()->setLive(o == d);
        }
    }
    if (device_->isRunning() && previewing_ && previewAny_ == any) {
        device_->command(QString("app ") + kPreviewId); // restarts it: the form is read again
    } else {
        // The package list is read when the device starts: start it on the preview.
        previewing_ = true;
        previewAny_ = any;
        device_->setNativeApp();
        device_->start(kPreviewId, panel_->currentData().toString(), color_->isChecked());
    }
}

void MainWindow::endPreview()
{
    previewing_ = false;
    for (int i = 0; i < tabs_->count(); i++) {
        if (auto *o = qobject_cast<FormDesigner *>(tabs_->widget(i))) {
            o->canvas()->setLive(false);
        }
    }
}

bool MainWindow::saveAll()
{
    for (int i = 0; i < tabs_->count(); i++) {
        QString err;
        if (auto *ed = qobject_cast<CodeEditor *>(tabs_->widget(i));
            ed && ed->isModified() && !ed->isReadOnly() && QSettings().value("editor/formatOnSave", false).toBool()) {
            formatDocument(ed, true);
        }
        if (!saveTab(tabs_->widget(i), &err)) {
            QMessageBox::warning(this, tr("Save"), err);
            return false;
        }
    }
    return true;
}

// The form a file is written from ("forms/main.form"), or empty.
QString MainWindow::formOfCode(const QString &rel) const
{
    for (const QString &f : QDir(project_.path("forms")).entryList({"*.form"}, QDir::Files)) {
        if (formCodeFiles(project_.lang, QFileInfo(f).completeBaseName()).contains(rel)) {
            return "forms/" + f;
        }
    }
    return QString();
}

bool MainWindow::formatDocument(CodeEditor *ed, bool quiet)
{
    const QString rel = QDir(project_.dir).relativeFilePath(ed->path());
    const QString form = formOfCode(rel);
    QString out, err;
    if (ed->isReadOnly() || !form.isEmpty()) {
        err = form.isEmpty() ? tr("This file is not the app's.")
                             : tr("Studio writes %1 from %2, in its own layout.").arg(rel, form);
    } else if (!canFormat(ed->path())) {
        err = tr("Studio can format Lua, C and Rust files.");
    } else if (formatSource(ed->path(), ed->toPlainText(), &out, &err)) {
        const bool changed = out != ed->toPlainText();
        if (changed) {
            ed->replaceText(out);
        }
        if (!quiet) {
            statusBar()->showMessage(changed ? tr("Formatted.") : tr("It was laid out like that already."), 4000);
        }
        return true;
    }
    if (!quiet) {
        statusBar()->showMessage(tr("Not formatted: %1").arg(err.section('\n', 0, 0)), 8000);
    }
    return false;
}

// ---- Rename --------------------------------------------------------------------------------

// The app's source files as they are now, saved or not, without the code written from forms.
QList<LuaFile> MainWindow::luaSources() const
{
    QList<LuaFile> out;
    for (const QString &rel : project_.luaFiles()) {
        if (!formOfCode(rel).isEmpty()) {
            continue;
        }
        if (CodeEditor *ed = editorFor(rel)) {
            out << LuaFile{rel, ed->toPlainText()};
            continue;
        }
        QFile f(project_.path(rel));
        if (f.open(QIODevice::ReadOnly)) {
            const QByteArray data = f.readAll();
            if (!Form::isGenerated(data.left(1024))) {
                out << LuaFile{rel, QString::fromUtf8(data).replace("\r\n", "\n")};
            }
        }
    }
    return out;
}

// Changes files in their editors, opening those that aren't: each is one step for its Undo,
// and nothing is written until the user saves.
bool MainWindow::changeSources(const QMap<QString, QString> &texts)
{
    QWidget *shown = tabs_->currentWidget();
    bool ok = true;
    for (auto it = texts.begin(); it != texts.end(); ++it) {
        CodeEditor *ed = editorFor(it.key());
        if (!ed) {
            ed = openFile(it.key(), true);
        }
        if (ed) {
            ed->replaceText(it.value());
        }
        ok = ok && ed;
    }
    if (shown) {
        showTab(shown);
    }
    return ok;
}

void MainWindow::renameSymbol(CodeEditor *ed)
{
    const QString rel = QDir(project_.dir).relativeFilePath(ed->path());
    const QString form = formOfCode(rel);
    auto no = [this](const QString &why) { statusBar()->showMessage(why, 8000); };
    if (!form.isEmpty()) {
        no(tr("Studio writes %1 from %2: change the names in the form.").arg(rel, form));
    } else if (ed->isReadOnly()) {
        no(tr("This file is not the app's."));
    } else if (rel.endsWith(".lua")) {
        renameLua(ed, rel);
    } else if (!LspClient::languageFor(ed->path()).isEmpty()) {
        renameNative(ed);
    } else {
        no(tr("Studio can rename names in Lua, C and Rust files."));
    }
}

void MainWindow::renameLua(CodeEditor *ed, const QString &rel)
{
    const QList<LuaFile> files = luaSources();
    int at = -1;
    for (int i = 0; i < files.size(); i++) {
        at = files[i].rel == rel ? i : at;
    }
    if (at < 0) {
        return;
    }
    LuaSymbol sym;
    QStringList skipped;
    QString err;
    const QList<CodePlace> places = luaPlaces(files, at, ed->textCursor().position(), &sym, &skipped, &err);
    if (!places.isEmpty() && sym.kind == LuaSymbol::Field) { // a form's controls and handlers
        for (const QString &f : QDir(project_.path("forms")).entryList({"*.form"}, QDir::Files)) {
            QFile file(project_.path("forms/" + f));
            Form form;
            QString bad;
            if (!file.open(QIODevice::ReadOnly) || !Form::fromJson(file.readAll(), &form, &bad)) {
                continue;
            }
            for (const FormControl &c : form.controls) {
                if (c.name == sym.name || c.handlerName() == sym.name) {
                    err = tr("%1 belongs to %2 in forms/%3: change it in the form designer.").arg(sym.name, c.name, f);
                }
            }
        }
    }
    if (!err.isEmpty() || places.isEmpty()) {
        statusBar()->showMessage(err, 8000);
        return;
    }
    const QString what = sym.kind == LuaSymbol::Local    ? tr("Local")
                         : sym.kind == LuaSymbol::Global ? tr("Global")
                         : sym.kind == LuaSymbol::Label  ? tr("Label")
                                                         : tr("Field");
    RenameDialog d(
        sym.name, what, places, sym.kind == LuaSymbol::Field,
        [&files, &sym](const QString &name, const QList<CodePlace> &chosen) {
            return luaRenameProblem(files, sym, chosen, name);
        },
        this);
    QStringList notes;
    if (!skipped.isEmpty()) {
        notes << tr("Not looked at, because of syntax errors: %1.").arg(skipped.join(", "));
    }
    if (sym.kind == LuaSymbol::Field) {
        notes << tr("Unticked places may be other fields of the same name.");
    }
    d.setNote(notes.join(' '));
    if (d.exec() != QDialog::Accepted) {
        return;
    }
    QMap<QString, QString> changed;
    const QList<CodePlace> chosen = d.places();
    for (const LuaFile &f : files) {
        const QString now = renamePlaces(f.rel, f.text, chosen, d.name());
        if (now != f.text) {
            changed[f.rel] = now;
        }
    }
    renamed(changeSources(changed), sym.name, d.name(), chosen.size(), changed.size());
}

void MainWindow::renamed(bool ok, const QString &from, const QString &to, int places, int files)
{
    statusBar()->showMessage(ok ? tr("%1 is now %2: %3 places in %4 files, not saved yet. Ctrl+Z undoes a file's.")
                                      .arg(from, to)
                                      .arg(places)
                                      .arg(files)
                                : tr("Some files could not be changed."),
                             8000);
}

// C and Rust: the language server finds the places. clangd knows only the files it was
// shown, so the app's other sources are shown to it first, and it gets time to read them.
void MainWindow::renameNative(CodeEditor *ed)
{
    if (!lsp_ || !lsp_->isReady()) {
        statusBar()->showMessage(lsp_ ? tr("Code help is still starting: try again in a moment.")
                                      : tr("Renaming needs code help, which isn't running: see Help > Build Tools."),
                                 8000);
        return;
    }
    QTextCursor c = ed->textCursor();
    c.movePosition(QTextCursor::StartOfWord);
    c.movePosition(QTextCursor::EndOfWord, QTextCursor::KeepAnchor);
    const QString word = c.selectedText();
    if (!validLuaName(word) && !QRegularExpression("^[A-Za-z_][A-Za-z0-9_]*$").match(word).hasMatch()) {
        statusBar()->showMessage(tr("Put the cursor on a name: a variable, a function or a field."), 8000);
        return;
    }
    const int line = ed->textCursor().blockNumber() + 1, col = c.selectionStart() - c.block().position();
    const QString path = ed->path();
    QStringList shown; // only for this
    if (project_.lang == Project::Lang::C) {
        QDirIterator it(project_.path("src"), {"*.c", "*.h"}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString f = QDir::cleanPath(it.next());
            QFile file(f);
            if (!lsp_->isOpen(f) && file.open(QIODevice::ReadOnly)) {
                lspDiags_.remove(f);
                lsp_->open(f, "c", QString::fromUtf8(file.readAll()));
                shown << f;
            }
        }
    }
    for (int i = 0; i < tabs_->count(); i++) { // what is typed, now
        if (auto *e = qobject_cast<CodeEditor *>(tabs_->widget(i)); e && lsp_->isOpen(e->path())) {
            lsp_->change(e->path(), e->toPlainText());
        }
    }
    renameAct_->setEnabled(false); // one at a time
    statusBar()->showMessage(tr("Looking for %1...").arg(word));
    QPointer<LspClient> server(lsp_);
    auto over = [this, server, shown](const QString &why) {
        renameAct_->setEnabled(true);
        statusBar()->showMessage(why, 8000);
        for (const QString &f : shown) {
            if (server && !tabOf(f)) {
                server->close(f);
            }
        }
    };
    QPointer<CodeEditor> pe(ed);
    auto ask = [this, server, pe, path, line, col, word, over]() {
        if (!server || !pe) {
            over(QString());
            return;
        }
        // where it is declared: the SDK's names aren't the app's to change
        server->definition(path, line, col, [=, this](const QList<LspLocation> &where) {
            const QString root = QFileInfo(project_.dir).canonicalFilePath() + "/";
            if (!where.isEmpty() && !QFileInfo(where[0].path).canonicalFilePath().startsWith(root)) {
                over(tr("%1 is declared in %2, which is not the app's.").arg(word, QFileInfo(where[0].path).fileName()));
                return;
            }
            // asked first with a name nothing has, for the list of places
            server->rename(path, line, col, word + "_0", [=, this](const QList<LspEdit> &first, const QString &no) {
                const QString bad = first.isEmpty() ? (no.isEmpty() ? tr("%1 can't be renamed.").arg(word) : no)
                                                    : foreignEdit(first);
                if (!bad.isEmpty() || !server || !pe) {
                    over(bad);
                    return;
                }
                RenameDialog d(
                    word, tr("Name"), placesOf(first), false,
                    [](const QString &name, const QList<CodePlace> &) {
                        static const QRegularExpression re("^[A-Za-z_][A-Za-z0-9_]*$");
                        return re.match(name).hasMatch() ? QString()
                                                         : tr("A name uses letters, digits and _, and doesn't start "
                                                              "with a digit.");
                    },
                    this);
                if (d.exec() != QDialog::Accepted || !server || !pe) {
                    over(QString());
                    return;
                }
                const QString name = d.name();
                server->rename(path, line, col, name, [=, this](const QList<LspEdit> &edits, const QString &no) {
                    const QString bad = edits.isEmpty() ? (no.isEmpty() ? tr("%1 can't be renamed.").arg(word) : no)
                                                        : foreignEdit(edits);
                    over(bad);
                    if (!bad.isEmpty()) {
                        return;
                    }
                    QMap<QString, QString> changed;
                    for (const LspEdit &e : edits) {
                        const QString rel = projectPath(e.path);
                        if (!changed.contains(rel)) {
                            changed[rel] = applyLspEdits(sourceText(rel), e.path, edits);
                        }
                    }
                    renamed(changeSources(changed), word, name, edits.size(), changed.size());
                });
            });
        });
    };
    if (shown.isEmpty()) {
        ask();
        return;
    }
    auto *wait = new QTimer(this); // until the server has read them (it says so with diagnostics)
    wait->setInterval(100);
    connect(wait, &QTimer::timeout, this, [this, wait, shown, ask, tries = 0]() mutable {
        bool all = true;
        for (const QString &f : shown) {
            all = all && lspDiags_.contains(f);
        }
        if (all || ++tries > 100) {
            wait->stop();
            wait->deleteLater();
            ask();
        }
    });
    wait->start();
}

// A server's path (links resolved, perhaps) as the project's own, or empty if outside it.
QString MainWindow::projectPath(const QString &path) const
{
    const QString rel =
        QDir(QFileInfo(project_.dir).canonicalFilePath()).relativeFilePath(QFileInfo(path).canonicalFilePath());
    return rel.startsWith("../") || QDir::isAbsolutePath(rel) ? QString() : rel;
}

QString MainWindow::sourceText(const QString &rel) const
{
    if (CodeEditor *ed = editorFor(rel)) {
        return ed->toPlainText();
    }
    QFile f(project_.path(rel));
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).replace("\r\n", "\n") : QString();
}

// Why these edits can't be made: one is in a file that isn't the app's to change.
QString MainWindow::foreignEdit(const QList<LspEdit> &edits) const
{
    for (const LspEdit &e : edits) {
        const QString rel = projectPath(e.path), form = formOfCode(rel);
        if (rel.isEmpty()) {
            return tr("It is used in %1 too, which is not the app's.").arg(QFileInfo(e.path).fileName());
        }
        if (!form.isEmpty()) {
            return tr("It comes from %1: change it in the form designer.").arg(form);
        }
    }
    return QString();
}

QList<CodePlace> MainWindow::placesOf(const QList<LspEdit> &edits) const
{
    QList<CodePlace> out;
    for (const LspEdit &e : edits) {
        CodePlace p;
        p.rel = projectPath(e.path);
        p.line = e.line;
        p.col = e.col;
        p.length = e.endCol - e.col;
        p.lineText = sourceText(p.rel).section('\n', e.line - 1, e.line - 1);
        out << p;
    }
    std::sort(out.begin(), out.end(), [](const CodePlace &a, const CodePlace &b) {
        return a.rel != b.rel ? a.rel < b.rel : a.line != b.line ? a.line < b.line : a.col < b.col;
    });
    return out;
}

bool MainWindow::checkSyntax()
{
    clearErrors();
    for (const QString &rel : project_.luaFiles()) {
        QFile f(project_.path(rel));
        if (!f.open(QIODevice::ReadOnly)) {
            continue;
        }
        QString err = luaSyntaxError(f.readAll(), project_.id + "/" + rel);
        if (!err.isEmpty()) {
            SourceLocation loc = findLocation(err, project_.id);
            console_->addLine(3, "lua", project_.id + " (syntax): " + err);
            showError(loc.file.isEmpty() ? rel : loc.file, loc.line,
                      loc.message.isEmpty() ? err : loc.message);
            return false;
        }
    }
    return true;
}

bool MainWindow::run()
{
    if (!project_.isOpen()) {
        statusBar()->showMessage(tr("Open or make a project first."), 4000);
        return false;
    }
    if (project_.plugin) {
        return runPlugin();
    }
    if (!saveAll() || !pluginsAllow("before_run")) {
        return false;
    }
    runIssues_.clear(); // the last run's and build's errors
    problemsTimer_->start();
    if (project_.isNative()) {
        // Build first (its output goes to the console); the device starts when it's done.
        if (!saveAll()) {
            return false;
        }
        clearErrors();
        stopDevice();
        endPreview();
        afterBuild_ = AfterBuild::Run;
        if (!build_->start(project_, false)) {
            afterBuild_ = AfterBuild::Nothing;
            return false;
        }
        statusBar()->showMessage(tr("Building..."));
        return true;
    }
    if (!saveAll() || !checkSyntax() || !checkPackageNow(true)) {
        return false;
    }
    stopDevice();
    endPreview();
    return startOnDevice();
}

bool MainWindow::aiAccess() const
{
    return mcpListen_ && mcpListen_->isListening();
}

bool MainWindow::setAiAccess(bool on, QString *error)
{
    QString err;
    if (on && !aiAccess()) {
        if (!mcpListen_) {
            mcpListen_ = new McpListener(mcp_, this);
            connect(mcpListen_, &McpListener::clientsChanged, this, &MainWindow::updateAiLabel);
        }
        if (!mcpListen_->start(&err)) {
            if (error) {
                *error = err;
            }
            updateAiLabel();
            return false;
        }
    } else if (!on && mcpListen_) {
        mcpListen_->stop();
    }
    updateAiLabel();
    return true;
}

void MainWindow::updateAiLabel()
{
    if (!aiAccess()) {
        aiLabel_->hide();
        return;
    }
    QStringList who = mcpListen_->clients();
    who.removeDuplicates();
    aiLabel_->setText(who.isEmpty() ? tr("AI: ready") : tr("AI: %1").arg(who.join(", ")));
    aiLabel_->setToolTip(who.isEmpty() ? tr("AI programs may use Studio's tools (Preferences > AI); none is "
                                            "connected now.")
                                       : tr("Connected through MCP: %1").arg(who.join(", ")));
    aiLabel_->show();
}

QString MainWindow::saveDeviceScreenshot()
{
    QImage img = device_->frame();
    if (img.isNull()) {
        statusBar()->showMessage(tr("Nothing on the device's screen yet: Run first."), 4000);
        return QString();
    }
    QString dir = project_.isOpen() ? project_.path("screenshots") : projectsFolder() + "/screenshots";
    QDir().mkpath(dir);
    QString base = (project_.isOpen() ? project_.id : QStringLiteral("device")) + "-" +
                   QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss");
    QString path = dir + "/" + base + ".png";
    for (int n = 2; QFileInfo::exists(path); n++) {
        path = dir + QString("/%1-%2.png").arg(base).arg(n);
    }
    if (!img.save(path)) {
        QMessageBox::warning(this, tr("Screenshot"), tr("Cannot write %1.").arg(path));
        return QString();
    }
    QApplication::clipboard()->setImage(img);
    QString shown = project_.isOpen() ? QDir(project_.dir).relativeFilePath(path) : QDir::toNativeSeparators(path);
    console_->addNote(tr("Screenshot saved as %1 and copied.").arg(shown));
    statusBar()->showMessage(tr("Screenshot saved as %1 and copied.").arg(shown), 5000);
    return path;
}

bool MainWindow::anyScreen() const
{
    Manifest m;
    QString err;
    return project_.isOpen() && Manifest::load(project_.path("manifest.json"), &m, &err) && m.anyScreen;
}

// The current form (or the app, when none is shown) on every screen; the window stays open
// beside the designer and draws again as the form changes.
void MainWindow::showScreens()
{
    if (!project_.isOpen()) {
        return;
    }
    if (!screens_) {
        screens_ = new ScreensDialog(this);
        screens_->setAttribute(Qt::WA_DeleteOnClose);
    }
    screens_->setProject(project_);
    screens_->setForm(qobject_cast<FormDesigner *>(tabs_->currentWidget()));
    screens_->show();
    screens_->raise();
}

// The app's first screen in each of its languages, and what is cut short there; saved first.
void MainWindow::showLanguages()
{
    if (!project_.isOpen()) {
        return;
    }
    saveAll();
    if (!languages_) {
        languages_ = new LanguagesDialog(this);
        languages_->setAttribute(Qt::WA_DeleteOnClose);
    }
    languages_->setProject(project_);
    languages_->show();
    languages_->raise();
    languages_->draw();
}

void MainWindow::showBuildTools(bool modal)
{
    auto *d = new BuildToolsDialog(this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    if (modal) {
        d->exec();
    } else {
        d->show();
    }
}

void MainWindow::findText(const QString &text)
{
    if (auto *ed = qobject_cast<CodeEditor *>(tabs_->currentWidget())) {
        findBar_->setEditor(ed);
        findBar_->open(false);
        findBar_->query()->setText(text);
    }
    showDock("search");
    search_->focusQuery(text);
}

CodeEditor *MainWindow::editorFor(const QString &rel) const
{
    if (!project_.isOpen()) {
        return nullptr;
    }
    QString path = QDir::cleanPath(project_.path(rel));
    for (int i = 0; i < tabs_->count(); i++) {
        auto *ed = qobject_cast<CodeEditor *>(tabs_->widget(i));
        if (ed && ed->path() == path) {
            return ed;
        }
    }
    return nullptr;
}

// Every menu command ("Run ▸ Run Tests"), and the project's files.
// ---- Plugins (plugins.h) -------------------------------------------------------------------

void MainWindow::makeAiPanel()
{
    aiPanel_ = new AiPanel(aiChat_, this);
    connect(aiPanel_, &AiPanel::screenWanted, this, [this]() {
        if (device_->isRunning() && !device_->frame().isNull()) {
            aiPanel_->attach(device_->frame());
        } else {
            statusBar()->showMessage(tr("The device is not running: press F5 first."), 5000);
        }
    });
    connect(aiPanel_, &AiPanel::showChanges, this, [this]() { mcpTools_->showChanges(); });
    connect(aiPanel_, &AiPanel::acceptAll, mcpTools_, &StudioTools::acceptAll);
    connect(aiPanel_, &AiPanel::findPlugins, this, [this]() { managePlugins(); });
    connect(aiPanel_, &AiPanel::openFile, this, [this](const QString &rel) {
        const QString abs = QDir::cleanPath(project_.dir + "/" + rel);
        if (abs.startsWith(project_.dir + "/") && QFileInfo(abs).isFile()) {
            openFile(QDir(project_.dir).relativeFilePath(abs));
        }
    });
    connect(aiPanel_, &AiPanel::showGuide, this, [this]() { showGuide("ai-providers.md"); });
    connect(mcpTools_, &StudioTools::changesChanged, aiPanel_, [this]() { aiPanel_->setWaiting(mcpTools_->waiting()); });
}

// A question about something in Studio, in the AI panel's box: the user sends it.
void MainWindow::askAi(const QString &text, const QVector<QImage> &pictures)
{
    showDock("ai");
    aiPanel_->suggest(text, pictures);
}

void MainWindow::setUpPlugins()
{
    plugins_ = new Plugins(QString(), this);
    pluginWindow_ = new PluginWindow(this);
    plugins_->setWorld(pluginWindow_);
    connect(plugins_, &Plugins::log, this, [this](const QString &name, int level, const QString &text) {
        console_->addLine(level, name, text);
        if (level >= 3 && project_.plugin && project_.dir == plugins_->trialDir() && name == project_.name) {
            pluginFailed(text);
        }
    });
    connect(plugins_, &Plugins::trying, this, [this]() {
        if (project_.plugin) {
            runIssues_.clear();
            clearErrors();
            problemsTimer_->start();
        }
    });
    connect(plugins_, &Plugins::tried, this, [this](bool ran) {
        if (ran && !startingPlugin_) {
            console_->addNote(tr("The plugin changed: it was loaded again."));
        }
    });
    connect(plugins_, &Plugins::changed, this, &MainWindow::updateRunActions);
    connect(plugins_, &Plugins::notify, this, [this](const QString &name, const QString &text) {
        statusBar()->showMessage(name + ": " + text, 10000);
        console_->addLine(1, name, text);
    });
    connect(plugins_, &Plugins::changed, this, [this]() {
        showPluginCommands();
        for (const PluginInfo &p : plugins_->list()) {
            const bool waits = p.error.isEmpty() && plugins_->isOn(p.id) && !plugins_->toApprove(p).isEmpty();
            const QString key = p.id + '\n' + p.version;
            if ((waits || (p.error.isEmpty() && plugins_->isNew(p.id))) && !pluginsSeen_.contains(key)) {
                pluginsSeen_ << key;
                if (p.trial) {
                    if (waits) {
                        console_->addNote(tr("%1 asks for more now: press Run to agree.").arg(p.name));
                    }
                    continue;
                }
                console_->addNote(waits ? tr("The plugin %1 asks for more than before: see Plugins > Manage Plugins.")
                                              .arg(p.name)
                                        : tr("A new plugin, %1: turn it on in Plugins > Manage Plugins.").arg(p.name));
            }
        }
    });
    qApp->installEventFilter(this);
    plugins_->refresh();
}

// ---- Making a plugin (docs/plugins.md) ----------------------------------------------------

void MainWindow::updateRunActions()
{
    const bool device = device_->isRunning();
    const bool plugin = project_.plugin && plugins_ && plugins_->trialDir() == project_.dir;
    runAct_->setText(device || plugin ? tr("Restart") : tr("Run"));
    runAct_->setToolTip(project_.plugin ? tr("Run the plugin in this Studio (F5)")
                                        : tr("Run the app on the simulated device (F5)"));
    stopAct_->setEnabled(device || plugin);
    stopAct_->setToolTip(project_.plugin ? tr("Stop the plugin (Shift+F5)") : tr("Stop the app (Shift+F5)"));
}

bool MainWindow::runPlugin()
{
    if (!saveAll() || !checkSyntax() || !checkPackageNow(true)) {
        return false;
    }
    startingPlugin_ = true;
    const bool runs = PluginsDialog::askAndTry(plugins_, project_.dir, this);
    startingPlugin_ = false;
    if (runs) {
        const QString text = tr("%1 runs in this Studio, and loads again when you save. Open an app to try it there.")
                                 .arg(project_.name);
        console_->addNote(text);
        statusBar()->showMessage(text, 10000);
    }
    return runs;
}

void MainWindow::pluginFailed(const QString &text)
{
    const SourceLocation loc = findPluginLocation(text, project_.dir);
    runIssues_ << Issue{3, tr("Run"), loc.file, loc.line, loc.line > 0 ? loc.message : text.section('\n', 0, 0)};
    problemsTimer_->start();
    if (loc.line == 0) {
        statusBar()->showMessage(tr("%1: %2").arg(project_.name, text.section('\n', 0, 0)));
    } else if (startingPlugin_) {
        showError(loc.file, loc.line, loc.message);
    } else { // the user may be typing: marked, and the cursor stays
        if (auto *ed = qobject_cast<CodeEditor *>(tabOf(project_.path(loc.file)))) {
            ed->markError(loc.line, loc.message);
        }
        statusBar()->showMessage(tr("%1, line %2: %3").arg(loc.file).arg(loc.line).arg(loc.message));
    }
}

void MainWindow::installPlugin()
{
    if (!project_.plugin || !saveAll() || !checkSyntax() || !checkPackageNow(true)) {
        return;
    }
    plugins_->endTrial();
    if (PluginsDialog::installFolder(plugins_, project_.dir, this)) {
        console_->addNote(tr("%1 is installed (Plugins > Manage Plugins).").arg(project_.name));
    }
}

void MainWindow::runPluginTests()
{
    if (!saveAll() || !checkSyntax()) {
        emit pluginTestsDone(100, tr("A file can't be saved or has a syntax error."));
        return;
    }
    if (listPluginTests(project_.dir).isEmpty()) {
        statusBar()->showMessage(tr("No tests yet: they are Lua files in the plugin's tests folder."), 5000);
        emit pluginTestsDone(100, tr("The plugin has no tests (tests/*.lua)."));
        return;
    }
    if (pluginTests_) {
        pluginTests_->disconnect(this);
        pluginTests_->kill();
        pluginTests_->deleteLater();
    }
    showDock("output");
    console_->addNote(tr("Running the plugin's tests..."));
    auto *p = new QProcess(this);
    pluginTests_ = p;
    p->setProcessChannelMode(QProcess::MergedChannels);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus how) {
        const int failed = how == QProcess::NormalExit ? code : 100;
        const QString out = QString::fromUtf8(p->readAll()).trimmed();
        for (const QString &line : out.split('\n')) {
            console_->addLine(failed && !line.startsWith("passed") ? 3 : 1, "test", line);
        }
        statusBar()->showMessage(failed ? tr("The plugin's tests failed: see the Output tab.")
                                        : tr("The plugin's tests passed."),
                                 6000);
        p->deleteLater();
        emit pluginTestsDone(failed, out);
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) {
            console_->addLine(3, "test", p->errorString());
            p->deleteLater();
            emit pluginTestsDone(100, p->errorString());
        }
    });
    p->start(studioProgram_, {"--run-plugin-tests", project_.dir});
}

void MainWindow::addPluginDock(QDockWidget *d, const QString &area)
{
    if (area == "left" || area == "right") {
        addDockWidget(area == "left" ? Qt::LeftDockWidgetArea : Qt::RightDockWidgetArea, d);
        QDockWidget *files = docks_["files"];
        if (area == "left" && dockWidgetArea(files) == Qt::LeftDockWidgetArea) {
            tabifyDockWidget(files, d);
        }
        d->show();
        if (area == "right") { // room for it under the device
            resizeDocks({d}, {height() * 2 / 5}, Qt::Vertical);
        }
        return;
    }
    QDockWidget *front = nullptr; // what the user looks at stays in front
    for (QDockWidget *o : docks_) {
        if (o->isVisible() && !o->visibleRegion().isEmpty() && dockWidgetArea(o) == Qt::BottomDockWidgetArea) {
            front = o;
        }
    }
    addDockWidget(Qt::BottomDockWidgetArea, d);
    if (dockWidgetArea(docks_["output"]) == Qt::BottomDockWidgetArea) {
        tabifyDockWidget(docks_["output"], d);
    }
    d->show();
    if (front) {
        front->raise();
    }
}

void MainWindow::tellPlugins(const QString &event, const QString &text)
{
    QTimer::singleShot(0, this, [this, event, text]() {
        if (plugins_) {
            plugins_->event(event, text);
        }
    });
}

bool MainWindow::pluginsAllow(const QString &event, const QString &text)
{
    QString why;
    if (!plugins_ || plugins_->event(event, text, &why)) {
        return true;
    }
    console_->addLine(3, "plugin", why);
    statusBar()->showMessage(tr("Stopped by a plugin. %1").arg(why), 10000);
    return false;
}

void MainWindow::managePlugins(const QString &id)
{
    PluginsDialog d(plugins_, this);
    if (!id.isEmpty()) {
        d.select(id);
    }
    d.exec();
}

// Each plugin's commands: in the menu it names, or in its own under Plugins. The command
// palette finds them there.
void MainWindow::showPluginCommands()
{
    for (int i = 0; i < tabs_->count(); i++) {
        if (auto *d = qobject_cast<FormDesigner *>(tabs_->widget(i))) {
            showPluginControls(d);
        }
    }
    for (QObject *o : std::as_const(pluginItems_)) {
        if (auto *a = qobject_cast<QAction *>(o)) {
            a->setVisible(false); // gone from the menus now, deleted when no longer in use
            a->setShortcut(QKeySequence());
        } else if (auto *m = qobject_cast<QMenu *>(o)) {
            m->menuAction()->setVisible(false);
        }
        o->deleteLater();
    }
    pluginItems_.clear();
    QList<QKeySequence> used;
    for (const QAction *a : findChildren<QAction *>()) {
        used << a->shortcuts();
    }
    const auto plain = [](QString t) { return t.remove(QRegularExpression("&(?!&)")); };
    for (const PluginInfo &p : plugins_->list()) {
        PluginHost *h = p.error.isEmpty() ? plugins_->host(p.id) : nullptr;
        if (!h) {
            continue;
        }
        QMenu *own = nullptr;
        const auto ownMenu = [this, &own, &p]() {
            if (!own) {
                own = new QMenu(QString(p.name).replace('&', "&&"), pluginsMenu_);
                pluginsMenu_->addMenu(own);
                pluginItems_ << own;
            }
            return own;
        };
        if (p.trial) { // also when an app is open by now
            QAction *end = ownMenu()->addAction(tr("Stop This Plugin"));
            connect(end, &QAction::triggered, plugins_, &Plugins::endTrial, Qt::QueuedConnection);
            ownMenu()->addSeparator();
        }
        for (QDockWidget *d : pluginWindow_->docks(h)) {
            ownMenu()->addAction(d->toggleViewAction());
        }
        for (const PluginCommand &c : h->commands()) {
            QMenu *menu = nullptr;
            for (QAction *top : menuBar()->actions()) {
                if (top->menu() && !c.menu.isEmpty() && plain(top->text()) == c.menu && top->menu() != pluginsMenu_) {
                    menu = top->menu();
                }
            }
            if (!menu) {
                menu = ownMenu();
            }
            auto *a = new QAction(QString(c.title).replace('&', "&&"), menu);
            menu->addAction(a);
            const QKeySequence key(c.key);
            if (!key.isEmpty() && !used.contains(key)) { // Studio's own keys stay
                a->setShortcut(key);
                used << key;
            }
            connect(a, &QAction::triggered, h, [h, id = c.id]() { h->runCommand(id); });
            pluginItems_ << a;
        }
    }
}

bool MainWindow::eventFilter(QObject *o, QEvent *e)
{
    if (e->type() == QEvent::DragEnter || e->type() == QEvent::DragMove || e->type() == QEvent::Drop) {
        auto *w = qobject_cast<QWidget *>(o);
        auto *d = static_cast<QDropEvent *>(e);
        const QList<QUrl> urls = w && w->window() == this ? d->mimeData()->urls() : QList<QUrl>();
        if (urls.size() == 1 && urls[0].isLocalFile() && QFile::exists(urls[0].toLocalFile() + "/plugin.json")) {
            d->acceptProposedAction();
            if (e->type() == QEvent::Drop) {
                // not from inside the drop: the file manager waits for its end
                const QString dir = urls[0].toLocalFile();
                QTimer::singleShot(0, this, [this, dir]() { PluginsDialog::installFolder(plugins_, dir, this); });
            }
            return true;
        }
    }
    return QMainWindow::eventFilter(o, e);
}

void MainWindow::showPalette(const QString &start)
{
    QList<CommandPalette::Entry> entries;
    std::function<void(QMenu *, const QString &)> walk = [&](QMenu *m, const QString &path) {
        for (QAction *a : m->actions()) {
            if (a->isSeparator() || !a->isVisible()) {
                continue;
            }
            QString text = a->text();
            text.remove(QRegularExpression("&(?!&)"));
            QString here = path.isEmpty() ? text : path + QString::fromUtf8(" \u25b8 ") + text;
            if (a->menu()) {
                walk(a->menu(), here);
            } else if (a->isEnabled() && !text.isEmpty()) {
                QPointer<QAction> act(a);
                entries << CommandPalette::Entry{here, a->shortcut().toString(QKeySequence::NativeText),
                                                 [act]() {
                                                     if (act) {
                                                         act->trigger();
                                                     }
                                                 },
                                                 true};
            }
        }
    };
    for (QAction *top : menuBar()->actions()) {
        if (top->menu() && top->isVisible()) {
            QString t = top->text();
            walk(top->menu(), t.remove(QRegularExpression("&(?!&)")));
        }
    }
    if (project_.isOpen()) {
        for (const QString &rel : searchableFiles(project_.dir)) {
            entries << CommandPalette::Entry{rel, QString(), [this, rel]() { openFile(rel); }, false};
        }
    }
    palette_->setEntries(entries);
    palette_->popup(start);
}

void MainWindow::showDock(const char *name)
{
    if (QDockWidget *d = docks_.value(name)) {
        d->show();
        d->raise();
    }
}

void MainWindow::runTests(const QStringList &names, bool updateRefs)
{
    if (project_.plugin) {
        runPluginTests();
        return;
    }
    if (!project_.isOpen() || names.isEmpty()) {
        if (project_.isOpen()) {
            statusBar()->showMessage(tr("No tests yet: Record one in the Tests panel."), 5000);
        }
        return;
    }
    if (!saveAll()) {
        return;
    }
    if (project_.isNative()) { // the runs use the app built for this PC
        if (build_->isRunning()) {
            statusBar()->showMessage(tr("A build is running: try again when it ends."), 4000);
            return;
        }
        testsToRun_ = names;
        testsUpdate_ = updateRefs;
        afterBuild_ = AfterBuild::Tests;
        if (!build_->start(project_, false)) {
            afterBuild_ = AfterBuild::Nothing;
        }
        return;
    }
    if (!checkSyntax()) {
        return;
    }
    tests_->runTests(names, updateRefs, panel_->currentData().toString());
}

bool MainWindow::reloadKeepingState()
{
    if (project_.dir.isEmpty() || project_.plugin || !journal_->canReload(project_.id) || !device_->isRunning()) {
        return run(); // nothing to go back to: an ordinary Run
    }
    reloading_ = true;
    const bool ok = run(); // a C or Rust app is built first; startOnDevice puts the data back
    if (!ok) {
        reloading_ = false;
    }
    return ok;
}

bool MainWindow::startOnDevice()
{
    QString err;
    if (!project_.installTo(device_->cardRoot(), &err)) {
        QMessageBox::warning(this, tr("Run"), err);
        return false;
    }
    if (!startScene_.isEmpty()) { // Run from Scene: into the installed copy only (scene.lua reads it)
        QFile f(device_->cardRoot() + "/PDA/apps/" + project_.id + ".pda/scene_start.lua");
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(QString("return \"%1\"\n").arg(startScene_).toUtf8());
        }
        console_->addNote(tr("Starting at the scene %1.").arg(startScene_));
        startScene_.clear();
    }
    console_->addNote(
        tr("Running %1 on the %2 panel...").arg(project_.name, panel_->currentText()));
    sendBreakpoints();
    useDeviceFor(project_);
    device_->stop(); // its files are copied (or put back) while it is off
    if (reloading_) {
        if (!journal_->restore(&err)) {
            reloading_ = false;
            console_->addNote(err);
        }
    } else {
        journal_->begin(device_->dataDir(), project_.id);
    }
    journalWaiting_ = true;
    device_->setStartCommands(PretendWeb::commands(project_.dir));
    if (const QString p = PretendWeb::summary(project_.dir); !p.isEmpty()) {
        console_->addNote(p);
    }
    if (project_.isNative() && !device_->canDebugNative() && !breaks_.isEmpty() && !gdbNoted_) {
        gdbNoted_ = true;
        console_->addNote(tr("Breakpoints in C and Rust apps need gdb: see Help > Build Tools."));
    }
    appLog_->setApp(device_->cardRoot(), project_.id);
    appLog_->addMarker(tr("Run, %1").arg(QTime::currentTime().toString("HH:mm:ss")));
    device_->start(project_.id, panel_->currentData().toString(), color_->isChecked());
    perf_->begin(project_);
    history_->begin(project_.id, project_.isNative());
    lesson_->appStarted();
    view_->setFocus();
    if (!recordName_.isEmpty()) { // Tests > Record: from the app's first screen
        tests_->beginRecording(recordName_, panel_->currentData().toString(), color_->isChecked());
        recordName_.clear();
        showDock("device");
        statusBar()->showMessage(tr("Recording a test: use the app; Ctrl+K checks the screen; Stop Recording "
                                    "in the Tests panel ends it."));
        return true;
    }
    statusBar()->showMessage(tr("Running. Click the device to use it: the mouse is the stylus, "
                                "and arrows, H (Home) and Tab (Menu) are its buttons."));
    return true;
}

void MainWindow::pretendWeb()
{
    if (!project_.isOpen()) {
        QMessageBox::information(this, tr("Pretend Web"), tr("Open a project first: its answers are kept in it."));
        return;
    }
    PretendWebDialog d(project_.dir, this);
    if (d.exec() == QDialog::Accepted && device_->isRunning()) {
        run(); // the next start takes them
    }
}

void MainWindow::fillCard()
{
    const CardFill n;
    const bool there = cardHasRecords(device_->cardRoot());
    QString ask = tr("Put %1 contacts, %2 events, %3 memos and %4 to-dos on the simulated device's card? "
                     "They are made up, and always the same.")
                      .arg(n.contacts)
                      .arg(n.events)
                      .arg(n.memos)
                      .arg(n.todos);
    if (there) {
        ask += "\n\n" + tr("The contacts, events and to-dos on it now are replaced; its memos stay.");
    }
    if (QMessageBox::question(this, tr("Fill the Card"), ask) != QMessageBox::Yes) {
        return;
    }
    const bool on = device_->isRunning();
    device_->stop(); // its apps save and close the files
    QString err;
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = ::fillCard(device_->cardRoot(), n, &err);
    QGuiApplication::restoreOverrideCursor();
    if (!ok) {
        QMessageBox::warning(this, tr("Fill the Card"), err);
        return;
    }
    console_->addNote(tr("The card is full: %1 contacts, %2 events, %3 memos, %4 to-dos. Erase Device empties it.")
                          .arg(n.contacts)
                          .arg(n.events)
                          .arg(n.memos)
                          .arg(n.todos));
    if (on && project_.isOpen()) {
        run();
    }
}

void MainWindow::onBuildLine(int level, const QString &text)
{
    emit outputLine(level, "build", text);
    console_->addLine(level, "build", text);
    if (level >= 3 && !text.trimmed().startsWith("-->")) {
        buildError_ = text.trimmed();
    }
    SourceLocation loc = findBuildLocation(text, project_.dir);
    if (loc.line > 0 && !buildShown_ && (level >= 3 || text.trimmed().startsWith("-->"))) {
        if (loc.message.isEmpty()) {
            loc.message = buildError_;
        }
        if (text.contains("warning") || loc.message.startsWith("warning")) {
            return; // warnings stay in the console
        }
        buildShown_ = true;
        runIssues_ << Issue{3, tr("Build"), loc.file, loc.line, loc.message};
        problemsTimer_->start();
        showError(loc.file, loc.line, loc.message);
    }
}

void MainWindow::onBuildDone(bool ok)
{
    AfterBuild next = afterBuild_;
    afterBuild_ = AfterBuild::Nothing;
    emit buildFinished(ok);
    tellPlugins("after_build", ok ? "ok" : "failed");
    buildShown_ = false;
    buildError_.clear();
    // clangd started before the first build had no compile_commands.json: it has one now
    if (lsp_ && project_.lang == Project::Lang::C && !lspHadCommands_ &&
        QFileInfo::exists(project_.path("build/sim/compile_commands.json"))) {
        startCodeHelp();
    }
    if (!ok) {
        console_->addLine(3, "build", tr("The build failed."));
        statusBar()->showMessage(tr("The build failed: see the console."));
        recordName_.clear();
        return;
    }
    if (next == AfterBuild::Run && !recordName_.isEmpty()) {
        device_->erase(); // a recording starts on a fresh device
        card_->resetRoot();
    }
    if (next == AfterBuild::Run) {
        if (checkPackageNow(true)) {
            startOnDevice();
        }
    } else if (next == AfterBuild::Install) {
        installAt(buildCard_);
    } else if (next == AfterBuild::Pack) {
        packTo(buildCard_);
    } else if (next == AfterBuild::Publish) {
        uploadPackage(buildCard_);
    } else if (next == AfterBuild::Preview) {
        showStorePreview(buildCard_);
    } else if (next == AfterBuild::Tests) {
        tests_->runTests(testsToRun_, testsUpdate_, panel_->currentData().toString());
    } else {
        statusBar()->showMessage(tr("Built."), 4000);
    }
}

void MainWindow::setSpeed(const QString &device)
{
    if (!device_->setSpeed(device)) {
        QMessageBox::warning(this, tr("Speed"), tr("%1 is not a device profile.").arg(device));
        return;
    }
    QSettings().setValue("device/speed", device);
    speedLabel_->setText(device.isEmpty() ? QString() : tr("Device speed: %1").arg(QFileInfo(device).fileName()));
    console_->addNote(device.isEmpty() ? tr("Running as fast as this computer.")
                                       : tr("Running at the device's speed: %1. Its PSRAM size applies from the next run.")
                                             .arg(device_->speedText()));
}

void MainWindow::setPanel(const QString &name)
{
    int i = panel_->findData(name);
    if (i >= 0) {
        panel_->setCurrentIndex(i);
    }
}

void MainWindow::reloadFile(const QString &rel)
{
    QString path = QDir::cleanPath(project_.path(rel));
    for (int i = 0; i < tabs_->count(); i++) {
        auto *ed = qobject_cast<CodeEditor *>(tabs_->widget(i));
        QString err;
        if (ed && ed->path() == path) {
            ed->load(&err);
        }
    }
}

void MainWindow::editIcon()
{
    if (ProjectSettings *s = showSettings()) {
        s->showSection(ProjectSettings::Icon);
    }
}

// Project Settings: one page (a tab in the Script workspace) for the app's details, icon
// and string files.
ProjectSettings *MainWindow::showSettings()
{
    if (!project_.isOpen()) {
        return nullptr;
    }
    if (project_.plugin) { // its settings are one small file
        openFile("plugin.json", true);
        return nullptr;
    }
    for (int i = 0; i < tabs_->count(); i++) {
        if (auto *s = qobject_cast<ProjectSettings *>(tabs_->widget(i))) {
            showTab(s);
            return s;
        }
    }
    // Unsaved edits to manifest.json in an editor would be lost: save them first.
    if (!saveAll()) {
        return nullptr;
    }
    auto *s = new ProjectSettings(project_);
    const QString label = tr("Project Settings");
    connect(s, &ProjectSettings::modificationChanged, this, [this, s, label](bool m) {
        int at = tabs_->indexOf(s);
        if (at >= 0) {
            tabs_->setTabText(at, m ? label + " *" : label);
        }
    });
    connect(s, &ProjectSettings::saved, this, [this]() {
        reloadFile("manifest.json");
        reloadFile("icon.pbm");
        Project p;
        QString err;
        if (Project::open(project_.dir, &p, &err)) {
            project_ = p;
        }
        updateTitle();
        problemsTimer_->start();
        statusBar()->showMessage(tr("Project settings saved."), 4000);
    });
    connect(s, &ProjectSettings::openFile, this, [this](const QString &rel) { openFile(rel, true); });
    connect(s, &ProjectSettings::addStringFiles, this, &MainWindow::addStringFiles);
    tabs_->addTab(s, Theme::icon(Theme::Settings), label);
    showTab(s);
    return s;
}

void MainWindow::editDetails()
{
    if (!project_.isOpen()) {
        return;
    }
    if (ProjectSettings *s = showSettings()) {
        s->showSection(ProjectSettings::App);
    }
}

void MainWindow::addStringFiles()
{
    if (!project_.isOpen() || !saveAll()) {
        return;
    }
    Manifest m;
    QString err;
    if (!Manifest::load(project_.path("manifest.json"), &m, &err)) {
        QMessageBox::warning(this, tr("Add String Files"), err);
        return;
    }
    QStringList made = langfiles::addFiles(project_, m, &err);
    for (const QString &rel : made) {
        reloadFile(rel);
    }
    for (int i = 0; i < tabs_->count(); i++) {
        if (auto *s = qobject_cast<ProjectSettings *>(tabs_->widget(i))) {
            s->refreshLanguages();
        }
    }
    if (!err.isEmpty()) {
        QMessageBox::warning(this, tr("Add String Files"), err);
    } else if (made.isEmpty()) {
        statusBar()->showMessage(tr("Every language has its string file, and the default one "
                                    "has every key the code uses."),
                                 6000);
    } else {
        statusBar()->showMessage(tr("Wrote %1.").arg(made.join(", ")), 6000);
        openFile(made.first());
    }
}

bool MainWindow::checkPackageNow(bool quietIfClean)
{
    if (!project_.isOpen()) {
        return false;
    }
    // A native app is checked after its build: for the device when installing to a card.
    QVector<PackageIssue> issues = checkPackage(project_, checkForDevice_);
    packageIssues_.clear();
    for (const PackageIssue &i : issues) {
        packageIssues_ << Issue{i.level == PackageIssue::Error ? 3 : 2, tr("Package"), i.file, 0, i.message};
    }
    refreshProblems();
    bool errors = false;
    for (const PackageIssue &i : issues) {
        errors = errors || i.level == PackageIssue::Error;
        QString where = i.file.isEmpty() ? QString() : i.file + ": ";
        console_->addLine(i.level == PackageIssue::Error ? 3 : 2, "package", where + i.message);
    }
    if (errors) {
        statusBar()->showMessage(tr("The package has errors (see the console): the device "
                                    "would not run it."));
    } else if (!quietIfClean) {
        statusBar()->showMessage(issues.isEmpty()
                                     ? tr("The package is ready for the device.")
                                     : tr("The package works; see the console for hints."),
                                 6000);
    }
    return !errors;
}

void MainWindow::installToCard()
{
    if (!project_.isOpen() || !saveAll() || !checkSyntax()) {
        return;
    }
    if (!project_.isNative() && !checkPackageNow(true)) {
        return;
    }
    QString dir = QFileDialog::getExistingDirectory(
        this, tr("The Almanac's card (USB Sync on the device, or a card reader)"),
        QSettings().value("lastCard", QDir::homePath()).toString());
    if (dir.isEmpty()) {
        return;
    }
    // Accept the card itself, its PDA folder, or PDA/apps.
    QDir d(dir);
    QString root = dir;
    if (d.dirName() == "apps" && QFileInfo(d.absolutePath() + "/..").fileName() == "PDA") {
        root = QDir::cleanPath(dir + "/../..");
    } else if (d.dirName() == "PDA") {
        root = QDir::cleanPath(dir + "/..");
    } else if (!QFileInfo(dir + "/PDA").isDir() &&
               QMessageBox::question(this, tr("Install to Card"),
                                     tr("%1 has no PDA folder, so it may not be an Almanac's "
                                        "card. Install there anyway?")
                                         .arg(dir)) != QMessageBox::Yes) {
        return;
    }
    if (project_.isNative()) {
        // The device runs app.bin: build it first.
        buildCard_ = root;
        afterBuild_ = AfterBuild::Install;
        if (!build_->start(project_, true)) {
            afterBuild_ = AfterBuild::Nothing;
            QMessageBox::warning(this, tr("Install to Card"),
                                 NativeBuild::missingTool(project_, true));
        }
        return;
    }
    installAt(root);
}

void MainWindow::makePackageFile()
{
    if (project_.dir.isEmpty()) {
        statusBar()->showMessage(tr("Open or make a project first."), 4000);
        return;
    }
    saveAll();
    QString start = QSettings().value("lastPackageDir", QFileInfo(project_.dir).absolutePath()).toString();
    QString file = QFileDialog::getSaveFileName(this, tr("Make Package File"),
                                                start + "/" + project_.packageFileName(),
                                                tr("App packages (*.pda)"));
    if (file.isEmpty()) {
        return;
    }
    if (!file.endsWith(".pda")) {
        file += ".pda";
    }
    QSettings().setValue("lastPackageDir", QFileInfo(file).absolutePath());
    if (project_.isNative()) {
        buildCard_ = file;
        afterBuild_ = AfterBuild::Pack;
        if (!build_->start(project_, true)) {
            afterBuild_ = AfterBuild::Nothing;
            QMessageBox::warning(this, tr("Make Package File"), NativeBuild::missingTool(project_, true));
        }
        return;
    }
    packTo(file);
}

bool MainWindow::packTo(const QString &file, bool quiet)
{
    checkForDevice_ = true;
    bool clean = checkPackageNow(true);
    checkForDevice_ = false;
    if (!clean) {
        return false;
    }
    QString err;
    if (!project_.writePackageFile(file, &err)) {
        QMessageBox::warning(this, tr("Make Package File"), err);
        return false;
    }
    if (!quiet) {
        console_->addNote(tr("Wrote %1 (%2 KB). Copy it to a card's PDA/apps/ folder, or publish it.")
                              .arg(file)
                              .arg((QFileInfo(file).size() + 1023) / 1024));
    }
    return true;
}

void MainWindow::publishToStore()
{
    if (project_.dir.isEmpty()) {
        statusBar()->showMessage(tr("Open or make a project first."), 4000);
        return;
    }
    if (store_->busy()) {
        statusBar()->showMessage(tr("Still publishing the last one."), 4000);
        return;
    }
    saveAll();
    const PluginInfo plugin = project_.plugin ? PluginInfo::read(project_.dir) : PluginInfo();
    if (project_.plugin && (!checkSyntax() || !checkPackageNow(true))) {
        return;
    }
    if (project_.plugin && plugin.description.trimmed().isEmpty()) {
        openFile("plugin.json");
        QMessageBox::information(this, tr("Publish to Store"),
                                 tr("Write what the plugin does in plugin.json's \"description\" first: the store shows it."));
        return;
    }
    QString file = project_.plugin ? plugin.id + "." + plugin.version + ".zip" : project_.packageFileName();
    QString version = file.mid(project_.id.size() + 1);
    version.chop(4);
    PublishDialog d(project_, version, this);
    if (d.exec() != QDialog::Accepted) {
        return;
    }
    publishStore_ = d.store();
    publishToken_ = d.token();
    publishNotes_ = d.notes();
    publishChanges_ = d.changes();
    publishDir_.reset(new QTemporaryDir);
    QString out = publishDir_->path() + "/" + file;
    if (project_.isNative()) {
        buildCard_ = out;
        afterBuild_ = AfterBuild::Publish;
        if (!build_->start(project_, true)) {
            afterBuild_ = AfterBuild::Nothing;
            QMessageBox::warning(this, tr("Publish to Store"), NativeBuild::missingTool(project_, true));
        }
        return;
    }
    uploadPackage(out);
}

void MainWindow::previewStorePage()
{
    if (project_.dir.isEmpty()) {
        statusBar()->showMessage(tr("Open or make a project first."), 4000);
        return;
    }
    if (project_.plugin) {
        statusBar()->showMessage(tr("A plugin's page is in Studio's Browse tab, not the device's Store."), 6000);
        return;
    }
    saveAll();
    previewDir_.reset(new QTemporaryDir);
    const QString out = previewDir_->path() + "/" + project_.packageFileName();
    if (project_.isNative()) {
        buildCard_ = out;
        afterBuild_ = AfterBuild::Preview;
        if (!build_->start(project_, true)) {
            afterBuild_ = AfterBuild::Nothing;
            QMessageBox::warning(this, tr("Preview Store Page"), NativeBuild::missingTool(project_, true));
        }
        return;
    }
    showStorePreview(out);
}

void MainWindow::showStorePreview(const QString &pda)
{
    if (!previewDir_ || !packTo(pda, true)) {
        return;
    }
    StorePreview::Source s;
    QString err;
    const QString dir = previewDir_->path() + "/source";
    if (!StorePreview::make(project_, pda, &s, &err) || !StorePreview::write(s, project_, pda, dir, &err)) {
        QMessageBox::warning(this, tr("Preview Store Page"), err);
        return;
    }
    device_->stop(); // its files are written while it is off
    if (!StorePreview::addToDevice(s, device_->dataDir(), &err)) {
        QMessageBox::warning(this, tr("Preview Store Page"), err);
        return;
    }
    QString where = dir;
    where.replace('%', "%25").replace(' ', "%20");
    device_->setStartCommands({"web pretend-clear", "wifi join HomeNet secret123",
                               "web serve-dir www.test /studio-preview " + where});
    const QString version = s.entry.value("version").toString();
    console_->addNote(tr("The simulated device's Store lists %1 as it will be published, from the source \"%2\": tap it "
                         "for its page. Its summary (the first paragraph) and description come from %3, what's new "
                         "from %4.")
                          .arg(project_.name, StorePreview::sourceName(),
                               QFileInfo(storeNotesPath(project_)).fileName(),
                               QFileInfo(storeChangesPath(project_, version)).fileName()));
    if (s.entry.value("summary").toString().isEmpty()) {
        console_->addNote(tr("It has no summary yet: Publish to Store... writes the notes, or put them in %1 beside "
                             "the project.")
                              .arg(QFileInfo(storeNotesPath(project_)).fileName()));
    }
    device_->start("store", panel_->currentData().toString(), color_->isChecked());
    view_->setFocus();
    showDock("device");
}

void MainWindow::uploadPackage(const QString &file)
{
    if (project_.plugin) {
        QString err;
        if (!checkPackageNow(true)) {
            return;
        }
        const QByteArray zip = packPlugin(project_.dir, &err);
        QFile f(file);
        if (zip.isEmpty() || !f.open(QIODevice::WriteOnly) || f.write(zip) != zip.size()) {
            QMessageBox::warning(this, tr("Publish to Store"), err.isEmpty() ? tr("Cannot write %1.").arg(file) : err);
            return;
        }
    } else if (!packTo(file, true)) {
        return;
    }
    console_->addNote(tr("Publishing %1 to %2...").arg(QFileInfo(file).fileName(), publishStore_));
    statusBar()->showMessage(tr("Publishing..."));
    store_->publish(publishStore_, publishToken_, file, project_.id, publishNotes_, publishChanges_);
}

void MainWindow::installAt(const QString &root)
{
    checkForDevice_ = true;
    bool clean = checkPackageNow(true);
    checkForDevice_ = false;
    if (!clean) {
        return;
    }
    if (!pluginsAllow("before_install", root)) {
        return;
    }
    QString err;
    if (!project_.installTo(root, &err, true)) {
        QMessageBox::warning(this, tr("Install to Card"), err);
        return;
    }
    QSettings().setValue("lastCard", root);
    console_->addNote(tr("Installed in %1/PDA/apps/%2.pda.").arg(root, project_.id));
    QMessageBox::information(this, tr("Install to Card"),
                             tr("%1 is on the card. Eject it (or end USB Sync on the device) and "
                                "it appears in the launcher; its saved data is kept.")
                                 .arg(project_.name));
}

QMap<QString, QList<int>> MainWindow::collectBreakpoints()
{
    for (int i = 0; i < tabs_->count(); i++) {
        if (auto *ed = qobject_cast<CodeEditor *>(tabs_->widget(i))) {
            if (canBreakIn(ed->path())) {
                breaks_[QDir(project_.dir).relativeFilePath(ed->path())] = ed->breakpoints();
            }
        }
    }
    return breaks_;
}

void MainWindow::sendBreakpoints()
{
    device_->clearBreakpoints();
    QMap<QString, QList<int>> all = collectBreakpoints();
    for (auto it = all.begin(); it != all.end(); ++it) {
        for (int line : it.value()) {
            device_->setBreakpoint(project_.id + "/" + it.key(), line, true);
        }
    }
    saveBreakpoints();
}

void MainWindow::saveBreakpoints()
{
    if (!project_.isOpen()) {
        return;
    }
    QStringList out;
    for (auto it = breaks_.begin(); it != breaks_.end(); ++it) {
        for (int line : it.value()) {
            out << QString("%1:%2").arg(it.key()).arg(line);
        }
    }
    QSettings().setValue("breakpoints/" + project_.dir, out);
}

GuideView *MainWindow::showGuide(const QString &page)
{
    if (!guide_) {
        guide_ = new GuideView(osDir());
        guidePage_->layout()->addWidget(guide_);
    }
    setWorkspace(Guide);
    if (!page.isEmpty()) {
        guide_->showPage(page);
    }
    return guide_;
}

void MainWindow::helpOnCall()
{
    auto *ed = qobject_cast<CodeEditor *>(tabs_->currentWidget());
    QString call = ed ? ed->callAtCursor() : QString();
    if (call.isEmpty()) {
        showGuide(ed ? "reference.md" : QString());
        if (ed) {
            statusBar()->showMessage(tr("Put the cursor on a pda.* or app.* name for help on it."),
                                     5000);
        }
        return;
    }
    GuideView *g = showGuide();
    if (!g->showApi(call)) {
        g->showPage("reference.md");
        statusBar()->showMessage(tr("%1 isn't in the guide.").arg(call), 5000);
    } else {
        statusBar()->showMessage(tr("%1 in \"%2\"").arg(call, g->guide().title(g->page())), 5000);
    }
}

void MainWindow::addBreakpoint(const QString &rel, int line)
{
    collectBreakpoints();
    if (!breaks_[rel].contains(line)) {
        breaks_[rel].append(line);
    }
    for (int i = 0; i < tabs_->count(); i++) {
        auto *ed = qobject_cast<CodeEditor *>(tabs_->widget(i));
        if (ed && ed->path() == QDir::cleanPath(project_.path(rel))) {
            ed->setBreakpoints(breaks_[rel]);
        }
    }
    saveBreakpoints();
}

void MainWindow::debugCommand(int cmd)
{
    if (!device_->isRunning() || previewing_) {
        return;
    }
    if (cmd == SIMLIB_DEBUG_PAUSE) {
        statusBar()->showMessage(
            tr("Pausing at the next line the app runs (tap the device if it's waiting)..."));
    }
    device_->debug(cmd);
}

void MainWindow::onPaused(const DebugStop &stop)
{
    frames_ = stop.frames;
    stack_->clear();
    for (const DebugFrame &f : frames_) {
        QString file = f.file.section('/', 1);
        stack_->addItem(QString("%1   %2:%3").arg(f.function, file).arg(f.line));
    }
    docks_["debugger"]->show();
    docks_["debugger"]->raise();
    if (!frames_.isEmpty()) {
        stack_->setCurrentRow(0); // shows its variables and the line
        const DebugFrame &f = frames_[0];
        QString why = stop.reason == "breakpoint" ? tr("at a breakpoint")
                      : stop.reason == "pause"    ? tr("paused")
                      : stop.reason == "crash"    ? tr("by a crash (%1)").arg(stop.detail)
                                                  : tr("after a step");
        statusBar()->showMessage(
            (stop.reason == "crash" ? tr("Stopped %1: %2, line %3. F8 ends it.")
                                    : tr("Stopped %1: %2, line %3. F8 continues, F10 steps over, F11 steps in."))
                .arg(why, f.file.section('/', 1))
                .arg(f.line));
    }
    if (stop.reason == "crash") {
        console_->addLine(3, "device",
                          frames_.isEmpty() ? tr("The app crashed: %1.").arg(stop.detail)
                                            : tr("The app crashed: %1, in %2 at %3:%4.")
                                                  .arg(stop.detail, frames_[0].function, frames_[0].file.section('/', 1))
                                                  .arg(frames_[0].line));
    }
    state_->setText(stop.reason == "crash" ? tr("The app crashed") : tr("Stopped in the debugger"));
    view_->update();
    updateDebugActions();
    raise();
}

void MainWindow::onResumed()
{
    frames_.clear();
    stack_->clear();
    vars_->clear();
    for (int i = 0; i < tabs_->count(); i++) {
        if (auto *ed = qobject_cast<CodeEditor *>(tabs_->widget(i))) {
            ed->markExecution(0);
        }
    }
    execPath_.clear();
    if (device_->isRunning() && !previewing_) {
        state_->setText(tr("Running %1").arg(project_.name));
    }
    updateDebugActions();
}

void MainWindow::showFrame(int index)
{
    vars_->clear();
    if (index < 0 || index >= frames_.size()) {
        return;
    }
    const DebugFrame &f = frames_[index];
    for (const DebugVar &v : f.vars) {
        auto *item = new QTreeWidgetItem(vars_, {v.name, v.value});
        item->setToolTip(1, v.value);
        if (v.upvalue) {
            item->setForeground(0, palette().placeholderText());
            item->setForeground(1, palette().placeholderText());
        }
    }
    // Show the line: only the app's own files.
    for (int i = 0; i < tabs_->count(); i++) {
        if (auto *ed = qobject_cast<CodeEditor *>(tabs_->widget(i))) {
            ed->markExecution(0);
        }
    }
    QString rel = f.file.section('/', 1);
    if (f.file.section('/', 0, 0) == project_.id && f.line > 0) {
        if (CodeEditor *ed = openFile(rel, true)) {
            execPath_ = ed->path();
            ed->markExecution(f.line);
            ed->goToLine(f.line);
        }
    }
}

void MainWindow::useDeviceFor(const Project &p)
{
    if (p.isNative()) {
        device_->setNativeApp(p.dir, p.id, p.lang == Project::Lang::Rust);
    } else {
        device_->setNativeApp();
    }
}

void MainWindow::updateDebugActions()
{
    bool running = device_->isRunning() && !previewing_ && (!device_->isSeparate() || device_->canDebugNative());
    bool paused = running && device_->isPaused();
    for (QAction *a : debugActs_) {
        a->setEnabled(paused);
    }
    pauseAct_->setEnabled(running && !paused);
}

void MainWindow::stopDevice()
{
    if (build_ && build_->isRunning() && afterBuild_ == AfterBuild::Run) {
        afterBuild_ = AfterBuild::Nothing;
        build_->cancel();
        console_->addNote(tr("Build stopped."));
    }
    if (!device_->isRunning()) {
        return;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    device_->stop();
    QApplication::restoreOverrideCursor();
    console_->addNote(tr("Stopped."));
}

// Device > Skip Ahead: the clock moves on a step at a time (the simulator's `skip`), so each
// alarm, reminder and background run on the way happens once, as on a device left alone.
void MainWindow::skipAhead(int minutes)
{
    if (!device_->isRunning()) {
        console_->addNote(tr("Start the device first (Run)."));
        return;
    }
    if (!skipTimer_) {
        skipTimer_ = new QTimer(this);
        skipTimer_->setInterval(400); // time for what falls due to run
        connect(skipTimer_, &QTimer::timeout, this, [this]() {
            if (skipLeft_ <= 0 || !device_->isRunning()) {
                skipTimer_->stop();
                if (skipDone_ > 0) {
                    console_->addNote(tr("The clock moved on %1 minutes.").arg(skipDone_));
                }
                skipDone_ = 0;
                return;
            }
            const int step = qMin(skipStep_, skipLeft_);
            device_->command(QString("skip %1m").arg(step));
            skipLeft_ -= step;
            skipDone_ += step;
            statusBar()->showMessage(tr("Skipping ahead: %1 minutes to go").arg(skipLeft_), 1000);
        });
    }
    // Short steps for short skips; a day goes in 15-minute steps (the shortest background
    // interval), about 40 seconds.
    skipStep_ = minutes <= 60 ? 5 : 15;
    skipLeft_ += minutes;
    if (!skipTimer_->isActive()) {
        skipTimer_->start();
    }
}

void MainWindow::onLog(int level, const QString &tag, const QString &msg)
{
    emit outputLine(level, tag, msg);
    if (tag == "lua" && msg.startsWith(QString(kPreviewId) + ": area ")) {
        QStringList p = msg.split(' ');
        QSize area(p.value(2).toInt(), p.value(3).toInt());
        for (int i = 0; i < tabs_->count(); i++) {
            if (auto *d = qobject_cast<FormDesigner *>(tabs_->widget(i))) {
                d->setArea(area);
            }
        }
        return;
    }
    if (tag == "lua" && msg.startsWith(QString(kPreviewId) + " stopped: ")) {
        console_->addLine(3, "form", msg.mid(QString(kPreviewId).size() + 10).section('\n', 0, 0));
        return;
    }
    console_->addLine(level, tag, msg);
    if (!project_.id.isEmpty()) {
        if (tag == "app" && msg.startsWith(project_.id + ": ")) { // a card app's name is its id
            appLog_->addLine(msg.mid(project_.id.size() + 2));       // pda.log
        } else if (tag == "os" && msg == QString("background run: '%1'").arg(project_.id)) {
            appLog_->addMarker(tr("Background run, %1").arg(QTime::currentTime().toString("HH:mm:ss")));
            console_->addNote(tr("%1 ran in the background.").arg(project_.name));
        } else if ((tag == "lua" && msg.startsWith(project_.id + " stopped: ")) ||
                   (tag == "os" && msg.startsWith("background run of '"))) {
            appLog_->checkCrash(); // the report may be written now
        }
    }
    if (tag == "command" && level >= 3) { // a simulator command that failed (the console's, Pretend Web's...)
        statusBar()->showMessage(tr("Simulator command: %1").arg(msg), 6000);
        if (msg.startsWith("unknown or malformed command")) {
            console_->addNote(tr("Help ▸ Simulator Commands lists the commands and what they take."));
        }
    }
    if (tag == "lua" && level >= 3) {
        if (const QString hint = luaHint(msg, CodeEditor::apiNames()); !hint.isEmpty()) {
            console_->addNote(hint);
        }
    }
    if (tag == "lua" && msg.startsWith(project_.id + " stopped: ")) {
        SourceLocation loc = findLocation(msg, project_.id);
        QString first = msg.section('\n', 0, 0).mid(project_.id.size() + 10);
        runIssues_ << Issue{3, tr("Run"), loc.file, loc.line, loc.line > 0 ? loc.message : first};
        history_->stopped(first);
        problemsTimer_->start();
        if (loc.line > 0) {
            showError(loc.file, loc.line, loc.message);
        } else {
            statusBar()->showMessage(tr("%1 stopped: %2").arg(project_.name, first));
        }
    }
}

void MainWindow::showError(const QString &file, int line, const QString &message)
{
    const QString hint = luaHint(message, CodeEditor::apiNames());
    errorShown_ = true;
    lesson_->appFailed();
    if (CodeEditor *ed = openFile(file, true)) {
        ed->markError(line, hint.isEmpty() ? message : message + "\n" + hint);
        if (line > 0) {
            ed->goToLine(line);
        }
    }
    statusBar()->showMessage(tr("%1, line %2: %3").arg(file).arg(line).arg(hint.isEmpty() ? message : hint));
}

void MainWindow::clearErrors()
{
    if (std::exchange(errorShown_, false)) {
        statusBar()->clearMessage();
    }
    for (int i = 0; i < tabs_->count(); i++) {
        if (auto *ed = qobject_cast<CodeEditor *>(tabs_->widget(i))) {
            ed->markError(0, QString());
        }
    }
}

void MainWindow::runCommand(const QString &line)
{
    if (line.trimmed().isEmpty()) {
        return;
    }
    if (!device_->isRunning()) {
        statusBar()->showMessage(tr("The device isn't running."), 4000);
        return;
    }
    console_->addNote("> " + line.trimmed());
    device_->command(line.trimmed());
}

bool MainWindow::confirmUnsaved()
{
    bool any = false;
    for (int i = 0; i < tabs_->count(); i++) {
        any = any || tabModified(tabs_->widget(i));
    }
    if (!any) {
        return true;
    }
    auto b = QMessageBox::question(this, tr("Unsaved Changes"), tr("Save the changes first?"),
                                   QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (b == QMessageBox::Cancel) {
        return false;
    }
    return b == QMessageBox::Discard || saveAll();
}

void MainWindow::showManager()
{
    if (managerShown_) { // perhaps reading the guide
        managerBack_->hide();
        center_->setCurrentWidget(manager_);
        return;
    }
    if (project_.isOpen()) {
        if (!confirmUnsaved()) {
            return;
        }
        stopDevice();
        endPreview();
        build_->cancel();
        afterBuild_ = AfterBuild::Nothing;
        while (tabs_->count()) {
            QWidget *w = tabs_->widget(0);
            tabs_->removeTab(0);
            delete w;
        }
        if (guide_) {
            delete guide_;
        }
        project_ = Project();
        updateRunActions();
        repo_->setFolder(QString());
        if (screens_) {
            screens_->close();
        }
        tests_->setProject(project_);
        search_->setRoot(QString());
        console_->clear();
        files_->setRootPath(QString());
        tree_->setRootIndex(QModelIndex());
        refreshProblems();
    }
    if (wsSet_) {
        states_[workspaceName(ws_)] = saveState(kLayoutVersion);
    }
    managerShown_ = true;
    for (QDockWidget *d : docks_) {
        d->hide();
    }
    mainBar_->hide();
    manager_->refresh();
    center_->setCurrentWidget(manager_);
    updateTitle();
    statusBar()->showMessage(tr("Choose a project, or make a new one."));
}

void MainWindow::updateTitle()
{
    setWindowTitle(project_.isOpen() ? tr("%1 — Almanac Studio").arg(project_.name)
                                     : tr("Almanac Studio"));
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    if (!confirmUnsaved()) {
        e->ignore();
        return;
    }
    device_->stop();
    saveTabs();
    if (!managerShown_) {
        states_[workspaceName(ws_)] = saveState(kLayoutVersion);
    }
    for (auto it = states_.begin(); it != states_.end(); ++it) {
        QSettings().setValue("layout/" + it.key(), it.value());
    }
    QSettings().setValue("window/geometry", saveGeometry());
    e->accept();
}
