// mainwindow.h — Studio's window: the project's files, editors, the running device and
// its console.
#pragma once

#include <QScopedPointer>
#include <QTemporaryDir>

#include <QImage>
#include <QMainWindow>
#include <QMap>
#include <QCoreApplication>
#include <QPointer>
#include <QProcess>

#include "simdevice.h"

#include "lsp.h"
#include "luacode.h"
#include "project.h"

class CodeEditor;
class FormDesigner;
class QTimer;
class QTreeWidget;
class QListWidget;
class ConsoleView;
class QComboBox;
class QCheckBox;
class QFileSystemModel;
class QLabel;
class QLineEdit;
class QTabWidget;
class QTreeView;
class SimDevice;
class SimView;

class Plugins;

class AppLogPanel;
class MainWindow : public QMainWindow
{
    Q_OBJECT
  public:
    // Finding, for the command line's screenshots: the find bar on the open file and Find in
    // Files, with `text`; the command palette with `typed`.
    void findText(const QString &text);
    void showBuildTools(bool modal = true); // Help > Build Tools (buildtoolsdialog.h)
    void setStudioProgram(const QString &program) // Studio itself, for plugins' tests (tests set it)
    {
        studioProgram_ = program;
    }
    void showScreens(); // Device > On Every Screen (screensdialog.h)
    void showLanguages(); // Device > In Every Language (languagesdialog.h)
    // The device's screen as <project>/screenshots/<id>-<time>.png, also copied; its path
    // (empty if nothing is shown yet). The Device dock's picture button, Device > Screenshot.
    QString saveDeviceScreenshot();
    // AI programs (docs/ai.md): Preferences > AI lets them use Studio's tools over MCP,
    // through `almanac-studio --mcp`. False (and *error) if it can't listen.
    bool setAiAccess(bool on, QString *error = nullptr);
    bool aiAccess() const;
    class McpServer *mcpServer() const
    {
        return mcp_;
    }
    void openPalette(const QString &typed)
    {
        showPalette(typed);
    }
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    bool openProject(const QString &dir);
    QWidget *currentTab() const; // the document shown (an editor, a form...)
    // Copies an example (its folder, or an OS example's folder name such as "tally.pda")
    // into the projects folder the first time, and opens the copy.
    // ask: when it was copied before, open that copy or make a fresh one (else that copy)
    bool openExampleNamed(const QString &dir, bool ask = true);
    // Opens a package file (relative path): forms the designer made open in it, unless
    // asText; returns the text editor, or nullptr for a form or on failure.
    CodeEditor *openFile(const QString &rel, bool asText = false);
    void newProject();
    // The first-app lesson (lesson.h): goes on with the one begun, or makes its project in
    // `parent` (the projects folder).
    bool startLesson(const QString &parent = QString());
    class LessonPanel *lesson() const
    {
        return lesson_;
    }
    void lookForNewVersion(); // once a week, if the user wants that (newversion.h)
    FormDesigner *openForm(const QString &rel); // forms/<name>.form (or an old form's .lua)
    // Opens the app's code at control `index`'s handler, adding it first if it's missing.
    void tellConnected(FormDesigner *d); // whether the app uses the form
    void connectFormTo(FormDesigner *d);
    void goToHandler(FormDesigner *d, int index);
    void newForm();
    void newMap();
    void newSheet();
    class TuneEditor *newTune(bool effect, const QString &name = QString());
    void newScene();
    void runFromScene(const QString &name); // Run, starting at scenes/<name>.lua (scene.lua)
    QStringList sceneNames() const;
    class GameDoc *openGameDoc(const QString &rel);
    bool run(); // save, check (or build a C/Rust app), install, start
    bool reloadKeepingState(); // Run > Reload Keeping State (runjournal.h)
    void setPanel(const QString &name);
    void editIcon();
    void editDetails();
    class ProjectSettings *showSettings();
    void addStringFiles();
    bool checkPackageNow(bool quietIfClean); // false if an error would stop the device
    void installToCard();
    void debugCommand(int simlibDebug);
    void addBreakpoint(const QString &rel, int line);
    // The Guide tab (the SDK guide), on a page or on a call's description.
    class GuideView *showGuide(const QString &page = QString());
    void helpOnCall();
    void showPreferences(); // File > Preferences...: the theme, what shows at start
    // The start screen (closes the project, asking to save first).
    void showManager();
    SimDevice *device() const
    {
        return device_;
    }
    // The workspaces (user, 2026-12-11, like Godot's): what fills the middle, each with
    // its own arrangement of the docks.
    enum Workspace { Design, Script, Device, Guide };
    void setWorkspace(Workspace w);
    Workspace workspace() const
    {
        return ws_;
    }

    Plugins *plugins() // the tests drive it
    {
        return plugins_;
    }

  signals:
    void outputLine(int level, const QString &tag, const QString &message); // the app's and builds'
    void buildFinished(bool ok);
    void pluginTestsDone(int failed, const QString &output); // 100: they didn't run

  protected:
    void closeEvent(QCloseEvent *e) override;
    bool eventFilter(QObject *o, QEvent *e) override; // a plugin folder dropped anywhere

  private:
    QString startScene_; // Run from Scene: written into the installed copy at the next start
    friend class PluginWindow; // pluginwindow.h: what plugins reach
    friend class StudioTools; // mcptools.h: AI programs' tools act on the window
    class McpServer *mcp_ = nullptr;
    class StudioTools *mcpTools_ = nullptr;
    class AiChat *aiChat_ = nullptr;   // the AI panel (aichat.h, aipanel.h)
    class AiPanel *aiPanel_ = nullptr;
    QString aiDir_; // the project its conversation is about
    void makeAiPanel();
    void askAi(const QString &text, const QVector<QImage> &pictures = {});
    friend class TestAi;
    class McpListener *mcpListen_ = nullptr;
    class QLabel *aiLabel_ = nullptr;
    class NewVersion *newVersion_ = nullptr;
    class QLabel *versionLabel_ = nullptr; // "Studio 0.8 is out"
    void updateAiLabel();
    void buildMenus();
    void chooseProject();
    void openExample();
    class ProjectManager *manager_;
    bool managerShown_ = false;
    class QToolBar *mainBar_;
    bool saveAll();
    bool checkSyntax(); // false (and the first error shown) if a .lua file fails
    void stopDevice();
    void onLog(int level, const QString &tag, const QString &msg);
    void showError(const QString &file, int line, const QString &message);
    void clearErrors();
    bool confirmUnsaved();
    void updateTitle();
    void runCommand(const QString &line);
    void skipAhead(int minutes);
    QString tabFile(QWidget *tab) const; // a tab's file, relative to the project
    void saveTabs();
    void restoreTabs();
    void pretendWeb();
    void fillCard(); // Device > Fill the Card (fillcard.h)
    void setSpeed(const QString &device); // "" = as fast as this computer
    QString projectsFolder() const;
    void reloadFile(const QString &rel); // an open editor, after a dialog changed the file
    bool anyScreen() const; // the manifest says "screen": "any"
    QPointer<class ScreensDialog> screens_;
    QPointer<class LanguagesDialog> languages_;
    void previewForm(FormDesigner *d);   // shows the form on the device, as it draws it
    void endPreview();
    QWidget *addDocTab(QWidget *w, const QString &rel);
    void showTab(QWidget *tab);
    // The Files dock: its menu, New File/Folder, Rename (F2), Delete (to the trash).
    void filesMenu(const QPoint &at);
    void newFileIn(const QString &folder, bool isDir);
    void renameFile(const QModelIndex &i);
    void deleteFile(const QModelIndex &i);
    QWidget *tabOf(const QString &path) const;
    bool closeTabsOf(const QString &path);
    // The Problems dock: Lua syntax (the editors' text, saved or not), the package check
    // (Lua apps live; native apps at Check Package), the open forms' problems, and the
    // last run's and build's errors.
    bool errorShown_ = false; // the status bar holds one
    struct Issue {
        int level; // 2 warning, 3 error
        QString source, file;
        int line;
        QString message;
    };
    void refreshProblems();
    // Git: the panel, the marks in the Files dock and beside the code, the page of changes
    void makeGit();
    class GitDiffPage *gitPage();
    void showGitChange(const QString &rel, bool front);
    void markCommitted(class CodeEditor *ed);
    void reloadFromDisk();
    class GitRepo *repo_ = nullptr;
    class GitPanel *git_ = nullptr;
    QPointer<class GitDiffPage> gitPage_;
    QString gitHead_; // the commit the open editors are compared with
    // Code help (lsp.h): a language server for a C or Rust project, clangd or rust-analyzer.
    // Format Document and Rename (codeformat.h, luacode.h, renamedialog.h)
    QAction *renameAct_ = nullptr, *formatAct_ = nullptr;
    QString formOfCode(const QString &rel) const;
    bool formatDocument(CodeEditor *ed, bool quiet);
    QList<LuaFile> luaSources() const;
    bool changeSources(const QMap<QString, QString> &texts);
    void renameSymbol(CodeEditor *ed);
    void renameLua(CodeEditor *ed, const QString &rel);
    void renameNative(CodeEditor *ed);
    void renamed(bool ok, const QString &from, const QString &to, int places, int files);
    QString projectPath(const QString &path) const;
    QString sourceText(const QString &rel) const;
    QString foreignEdit(const QList<LspEdit> &edits) const;
    QList<CodePlace> placesOf(const QList<LspEdit> &edits) const;
    void startCodeHelp();
    void stopCodeHelp();
    void attachCodeHelp(class CodeEditor *ed);
    void openLocation(const QString &path, int line, int col); // a definition, any file
    LspClient *lsp_ = nullptr;
    QHash<QString, QList<LspDiagnostic>> lspDiags_; // by file
    bool lspHadCommands_ = false; // clangd started with build/sim's compile_commands.json
    QList<Issue> runIssues_, packageIssues_;
    class QTreeWidget *problems_;
    // The Tests dock (testspanel.h): runs build a native app first; a recording starts the
    // app on a fresh device.
    class TestsPanel *tests_ = nullptr;
    class LessonPanel *lesson_ = nullptr;
    void showLesson();
    void runTests(const QStringList &names, bool updateRefs);
    void showDock(const char *name);
    // Finding (findwidgets.h): the editor's find bar, Find in Files, the command palette.
    class QWidget *editorPage_ = nullptr; // the editor tabs and the find bar
    class FindBar *findBar_ = nullptr;
    class SearchPanel *search_ = nullptr;
    class CommandPalette *palette_ = nullptr;
    CodeEditor *editorFor(const QString &rel) const; // its open editor, or nullptr
    void showPalette(const QString &start);
    QString recordName_; // the test to record once the app starts
    QStringList testsToRun_;
    bool testsUpdate_ = false;
    // The Terminal docks: a shell on this computer and the device's command line.
    void makeTerminals();
    void startPcShell(bool fresh);
    void startDeviceShell();
    class TerminalView *pcTerm_ = nullptr, *devTerm_ = nullptr;
    class PtyShell *pty_ = nullptr;
    bool devShellOn_ = false, devOffNoted_ = false;
    QTimer *problemsTimer_;
    void showWorkspaceFiles();
    void applyDefaultLayout(Workspace w);
    static QString workspaceName(Workspace w);
    static bool inWorkspace(QWidget *tab, Workspace w);
    static constexpr int kLayoutVersion = 12;
    Workspace ws_ = Script;
    bool wsSet_ = false;
    QMap<QString, QByteArray> states_; // workspace -> its docks (saveState)
    QByteArray defaultState_;
    QMap<int, QPointer<QWidget>> lastTab_;
    QMap<QString, class QDockWidget *> docks_;
    QMap<QString, class QStackedWidget *> formStacks_; // controls, scene, inspector
    QList<QAction *> wsActs_;
    class QStackedWidget *center_;
    class QLabel *empty_;
    QWidget *devicePage_, *guidePage_, *deviceBox_;
    class QPushButton *managerBack_; // over the guide, while no project is open
    // Breakpoints: package-relative file -> lines; open editors hold the live ones.
    QMap<QString, QList<int>> collectBreakpoints();
    void sendBreakpoints();
    void saveBreakpoints();
    void onPaused(const DebugStop &stop);
    void onResumed();
    void showFrame(int index);
    void updateDebugActions();
    void setUpPlugins();
    void addPluginDock(QDockWidget *d, const QString &area);
    void tellPlugins(const QString &event, const QString &text = QString()); // soon
    bool pluginsAllow(const QString &event, const QString &text = QString()); // or says why not
    void showPluginCommands(); // in the menus
    // Making a plugin: Run loads it into this Studio (Plugins::tryOut).
    bool runPlugin();
    void pluginFailed(const QString &text); // an error of the one being made
    void installPlugin();
    void runPluginTests(); // in a process of their own, as the app's tests
    void updateRunActions();
    void newFromTemplate(const QString &folder, const QString &from);
    void showPluginControls(FormDesigner *d); // in its palette
    void managePlugins(const QString &id = QString());
    void useDeviceFor(const Project &p); // inside Studio, or on its own for C and Rust
    bool startOnDevice();                // install the project and start it
    void installAt(const QString &root); // the card, after a device build for native apps
    void makePackageFile();              // Project > Make Package File...
    bool packTo(const QString &file, bool quiet = false); // after a device build for native apps
    void publishToStore();               // Project > Publish to Store...
    void previewStorePage();             // Project > Preview Store Page
    void showStorePreview(const QString &pda);
    void uploadPackage(const QString &file); // after a device build for native apps
    void onBuildLine(int level, const QString &text);
    void onBuildDone(bool ok);

    Project project_;
    AppLogPanel *appLog_ = nullptr;
    QTimer *skipTimer_ = nullptr;
    int skipLeft_ = 0, skipDone_ = 0, skipStep_ = 1; // minutes (Device > Skip Ahead)
    class NativeBuild *build_;
    enum class AfterBuild { Nothing, Run, Install, Pack, Publish, Tests, Preview } afterBuild_ = AfterBuild::Nothing;
    QString buildCard_;           // the card for AfterBuild::Install, the file for Pack/Publish
    class StoreClient *store_;
    QString publishStore_, publishToken_, publishNotes_, publishChanges_;
    QScopedPointer<class QTemporaryDir> publishDir_; // the package file being published
    QScopedPointer<class QTemporaryDir> previewDir_; // the Store page preview's package and source
    QString buildError_;          // the last compiler error line (rustc puts the place after it)
    bool buildShown_ = false;     // the build's first error is already in an editor
    bool checkForDevice_ = false; // checkPackageNow: the device's files (app.bin)
    SimDevice *device_;
    class CardPanel *card_ = nullptr; // the Card dock
    class ProjectMapPanel *map_ = nullptr; // the Map dock
    class RunJournal *journal_ = nullptr; // Reload Keeping State
    bool reloading_ = false, journalWaiting_ = false;
    SimView *view_;
    QTabWidget *tabs_;
    QTreeView *tree_;
    QFileSystemModel *files_;
    ConsoleView *console_;
    QLineEdit *command_;
    QComboBox *panel_;
    QCheckBox *color_;
    QLabel *state_;
    QLabel *speedLabel_ = nullptr;
    class PerfPanel *perf_ = nullptr;
    class HistoryPanel *history_ = nullptr;
    bool gdbNoted_ = false;
    Plugins *plugins_ = nullptr;
    class PluginWindow *pluginWindow_ = nullptr;
    QMenu *pluginsMenu_ = nullptr;
    QList<QObject *> pluginItems_; // their actions and menus
    QStringList pluginsSeen_;      // new ones spoken of
    QAction *runAct_, *stopAct_;
    QAction *installPluginAct_ = nullptr;
    QAction *riscvAct_ = nullptr; // Also Build for RISC-V Devices (C and Rust apps)
    QList<QAction *> appOnly_; // not for a plugin's project
    bool startingPlugin_ = false;
    QPointer<QProcess> pluginTests_;
    QString studioProgram_ = QCoreApplication::applicationFilePath();
    QTimer *previewTimer_;
    bool previewing_ = false, previewAny_ = false;
    QMap<QString, QList<int>> breaks_;
    QListWidget *stack_;
    QTreeWidget *vars_;
    QList<QAction *> debugActs_; // continue, over, in, out
    QAction *pauseAct_;
    QVector<DebugFrame> frames_;
    QString execPath_;
    QPointer<class GuideView> guide_;
};
