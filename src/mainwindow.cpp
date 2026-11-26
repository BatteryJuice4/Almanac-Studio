// mainwindow.cpp — Almanac Studio's main window.
#include "mainwindow.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QFormLayout>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabWidget>
#include <QToolBar>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>

#include "codeeditor.h"
#include "consoleview.h"
#include "iconeditor.h"
#include "manifestdialog.h"
#include "packagecheck.h"
#include "luacheck.h"
#include "simdevice.h"
#include "simlib.h"
#include "simview.h"

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    QString data = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    device_ = new SimDevice(data + "/device", this);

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
    tabs_->setTabsClosable(true);
    tabs_->setDocumentMode(true);
    connect(tabs_, &QTabWidget::tabCloseRequested, this, [this](int i) {
        auto *ed = qobject_cast<CodeEditor *>(tabs_->widget(i));
        if (ed && ed->isModified()) {
            auto b = QMessageBox::question(
                this, tr("Close"),
                tr("Save the changes to %1?").arg(QFileInfo(ed->path()).fileName()),
                QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
            QString err;
            if (b == QMessageBox::Cancel || (b == QMessageBox::Save && !ed->save(&err))) {
                return;
            }
        }
        tabs_->removeTab(i);
        delete ed;
    });

    console_ = new ConsoleView;
    connect(console_, &ConsoleView::locationClicked, this, [this](const QString &file, int line) {
        if (CodeEditor *ed = openFile(file)) {
            ed->goToLine(line);
        }
    });
    command_ = new QLineEdit;
    command_->setPlaceholderText(
        tr("Simulator command, e.g. settime 2026-12-25T09:00, power battery 3500"));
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

    auto *middle = new QSplitter(Qt::Vertical);
    middle->addWidget(tabs_);
    middle->addWidget(consoleBox);
    middle->setStretchFactor(0, 3);
    middle->setStretchFactor(1, 1);
    middle->setSizes({600, 180});

    // Right: the device and its buttons.
    view_ = new SimView(device_);
    auto *deviceBox = new QWidget;
    auto *dl = new QVBoxLayout(deviceBox);
    dl->setContentsMargins(4, 4, 4, 4);
    dl->addWidget(view_, 1);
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
    dl->addLayout(buttons);
    auto *opts = new QHBoxLayout;
    panel_ = new QComboBox;
    panel_->addItem(tr("4.4\" mono (the device)"), "ls044");
    panel_->addItem(tr("2.7\" color"), "jdi027");
    panel_->addItem(tr("3.2\" large mono"), "ls032");
    panel_->setToolTip(tr("The screen to simulate. Changing it restarts the device."));
    connect(panel_, &QComboBox::activated, this, [this]() {
        view_->setPanelSize(QSize());
        if (device_->isRunning()) {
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

    auto *split = new QSplitter;
    split->addWidget(tree_);
    split->addWidget(middle);
    split->addWidget(deviceBox);
    split->setStretchFactor(0, 0);
    split->setStretchFactor(1, 3);
    split->setStretchFactor(2, 0);
    split->setSizes({170, 640, 520});
    setCentralWidget(split);

    connect(device_, &SimDevice::logLine, this, &MainWindow::onLog);
    connect(device_, &SimDevice::runningChanged, this, [this](bool on) {
        runAct_->setText(on ? tr("Restart") : tr("Run"));
        stopAct_->setEnabled(on);
        state_->setText(on ? tr("Running %1").arg(project_.name) : tr("Not running"));
        view_->update();
    });

    buildMenus();
    resize(1400, 860);
    updateTitle();
    statusBar()->showMessage(tr("Open or make a project to start."));
}

MainWindow::~MainWindow()
{
    device_->stop();
}

void MainWindow::buildMenus()
{
    QMenu *file = menuBar()->addMenu(tr("&File"));
    file->addAction(tr("&New Project..."), QKeySequence::New, this, &MainWindow::newProject);
    file->addAction(tr("&Open Project..."), QKeySequence::Open, this, &MainWindow::chooseProject);
    file->addAction(tr("Open &Example..."), this, &MainWindow::openExample);
    file->addSeparator();
    file->addAction(tr("&Save All"), QKeySequence::Save, this, [this]() { saveAll(); });
    file->addSeparator();
    file->addAction(tr("&Quit"), QKeySequence::Quit, this, &QWidget::close);

    QMenu *proj = menuBar()->addMenu(tr("&Project"));
    proj->addAction(tr("App &Details..."), this, &MainWindow::editDetails);
    proj->addAction(tr("App &Icon..."), this, &MainWindow::editIcon);
    proj->addSeparator();
    proj->addAction(tr("&Check Package"), this, [this]() {
        saveAll();
        checkPackageNow(false);
    });
    proj->addAction(tr("Install to &Card..."), this, &MainWindow::installToCard);

    QMenu *runMenu = menuBar()->addMenu(tr("&Run"));
    runAct_ = runMenu->addAction(tr("Run"), QKeySequence(Qt::Key_F5), this, [this]() { run(); });
    stopAct_ = runMenu->addAction(tr("Stop"), QKeySequence(Qt::SHIFT | Qt::Key_F5), this,
                                  &MainWindow::stopDevice);
    stopAct_->setEnabled(false);
    runMenu->addAction(tr("Check Syntax"), QKeySequence(Qt::CTRL | Qt::Key_B), this, [this]() {
        saveAll();
        if (checkSyntax()) {
            statusBar()->showMessage(tr("No syntax errors."), 4000);
        }
    });

    QMenu *dev = menuBar()->addMenu(tr("&Device"));
    dev->addAction(tr("Set the Clock..."), this, [this]() {
        bool ok;
        QString t = QInputDialog::getText(this, tr("Set the Clock"),
                                          tr("Date and time (YYYY-MM-DDTHH:MM):"),
                                          QLineEdit::Normal, "2026-12-25T09:00", &ok);
        if (ok) {
            runCommand("settime " + t.trimmed());
        }
    });
    QMenu *batt = dev->addMenu(tr("Battery"));
    batt->addAction(tr("Full"), this, [this]() { runCommand("power battery 4150"); });
    batt->addAction(tr("Half"), this, [this]() { runCommand("power battery 3750"); });
    batt->addAction(tr("Low"), this, [this]() { runCommand("power battery 3450"); });
    batt->addAction(tr("Unknown"), this, [this]() { runCommand("power battery -1"); });
    QMenu *src = dev->addMenu(tr("Power Source"));
    src->addAction(tr("Battery"), this, [this]() { runCommand("power source battery"); });
    src->addAction(tr("USB"), this, [this]() { runCommand("power source usb"); });
    src->addAction(tr("Charging Pad"), this, [this]() { runCommand("power source pad"); });
    dev->addSeparator();
    dev->addAction(tr("Erase Device..."), this, [this]() {
        if (QMessageBox::question(this, tr("Erase Device"),
                                  tr("Erase the simulated device's settings, data and apps? "
                                     "Your projects are not touched.")) == QMessageBox::Yes) {
            device_->erase();
            view_->update();
            console_->addNote(tr("The simulated device was erased."));
        }
    });

    QMenu *help = menuBar()->addMenu(tr("&Help"));
    help->addAction(tr("App API Reference"), this, []() {
        QDesktopServices::openUrl(
            QUrl::fromLocalFile(QStringLiteral(ALMANAC_OS_DIR "/sdk/README.md")));
    });
    help->addAction(tr("Guide (Making Apps for Almanac)"), this, [this]() {
        QString built = QStringLiteral(ALMANAC_OS_DIR "/build-docs/index.html");
        if (QFileInfo::exists(built)) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(built));
        } else {
            QMessageBox::information(this, tr("Guide"),
                                     tr("The guide isn't built yet. In the OS folder, run "
                                        "tools/docs.sh (it needs mdBook)."));
        }
    });
    help->addAction(tr("Simulator Commands"), this, []() {
        QDesktopServices::openUrl(
            QUrl::fromLocalFile(QStringLiteral(ALMANAC_OS_DIR "/sim/README.md")));
    });

    auto *tb = addToolBar(tr("Main"));
    tb->setObjectName("main");
    tb->setMovable(false);
    tb->addAction(runAct_);
    tb->addAction(stopAct_);
}

QString MainWindow::projectsFolder() const
{
    QString d =
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/Almanac Projects";
    QDir().mkpath(d);
    return d;
}

void MainWindow::newProject()
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("New Project"));
    auto *name = new QLineEdit(tr("My App"));
    auto *id = new QLineEdit("myapp");
    auto *where = new QLineEdit(projectsFolder());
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
    form->addRow(tr("In folder:"), where);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(bb);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted || !confirmUnsaved()) {
        return;
    }
    Project p;
    QString err;
    if (!Project::create(where->text(), id->text(), name->text(), &p, &err)) {
        QMessageBox::warning(this, tr("New Project"), err);
        return;
    }
    openProject(p.dir);
}

void MainWindow::chooseProject()
{
    QString d = QFileDialog::getExistingDirectory(
        this, tr("Open Project (a folder named <id>.pda)"), projectsFolder());
    if (!d.isEmpty() && confirmUnsaved()) {
        openProject(d);
    }
}

void MainWindow::openExample()
{
    QStringList names;
    QDirIterator it(QStringLiteral(ALMANAC_OS_DIR "/sdk/examples"), {"*.pda"}, QDir::Dirs);
    while (it.hasNext()) {
        names << QFileInfo(it.next()).fileName();
    }
    names.sort();
    names.removeAll("crash.pda");
    bool ok;
    QString pick =
        QInputDialog::getItem(this, tr("Open Example"),
                              tr("A copy goes into your projects folder:"), names, 0, false, &ok);
    if (!ok || !confirmUnsaved()) {
        return;
    }
    QString target = projectsFolder() + "/" + pick;
    if (!QFileInfo::exists(target)) {
        Project src;
        QString err;
        if (!Project::open(QStringLiteral(ALMANAC_OS_DIR "/sdk/examples/") + pick, &src, &err) ||
            !src.installTo(projectsFolder() + "/.examples-tmp", &err)) {
            QMessageBox::warning(this, tr("Open Example"), err);
            return;
        }
        QDir().rename(projectsFolder() + "/.examples-tmp/PDA/apps/" + pick, target);
        QDir(projectsFolder() + "/.examples-tmp").removeRecursively();
    }
    openProject(target);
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
    while (tabs_->count()) {
        QWidget *w = tabs_->widget(0);
        tabs_->removeTab(0);
        delete w;
    }
    project_ = p;
    files_->setRootPath(p.dir);
    tree_->setRootIndex(files_->index(p.dir));
    console_->clear();
    console_->setAppId(p.id);
    openFile("main.lua");
    QSettings().setValue("lastProject", p.dir);
    updateTitle();
    statusBar()->showMessage(tr("Press F5 to run %1 on the simulated device.").arg(p.name));
    return true;
}

CodeEditor *MainWindow::openFile(const QString &rel)
{
    if (!project_.isOpen()) {
        return nullptr;
    }
    QString path = QDir::cleanPath(project_.path(rel));
    for (int i = 0; i < tabs_->count(); i++) {
        auto *ed = qobject_cast<CodeEditor *>(tabs_->widget(i));
        if (ed && ed->path() == path) {
            tabs_->setCurrentIndex(i);
            return ed;
        }
    }
    QString suffix = QFileInfo(path).suffix().toLower();
    if (!QStringList{"lua", "json", "txt", "md", "pbm", "csv"}.contains(suffix)) {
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
    int i = tabs_->addTab(ed, rel);
    connect(ed->document(), &QTextDocument::modificationChanged, this, [this, ed, rel](bool m) {
        int at = tabs_->indexOf(ed);
        if (at >= 0) {
            tabs_->setTabText(at, m ? rel + " *" : rel);
        }
    });
    tabs_->setCurrentIndex(i);
    return ed;
}

bool MainWindow::saveAll()
{
    for (int i = 0; i < tabs_->count(); i++) {
        auto *ed = qobject_cast<CodeEditor *>(tabs_->widget(i));
        QString err;
        if (ed && ed->isModified() && !ed->save(&err)) {
            QMessageBox::warning(this, tr("Save"), err);
            return false;
        }
    }
    return true;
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
    if (!saveAll() || !checkSyntax() || !checkPackageNow(true)) {
        return false;
    }
    stopDevice();
    QString err;
    if (!project_.installTo(device_->cardRoot(), &err)) {
        QMessageBox::warning(this, tr("Run"), err);
        return false;
    }
    console_->addNote(
        tr("Running %1 on the %2 panel...").arg(project_.name, panel_->currentText()));
    device_->start(project_.id, panel_->currentData().toString(), color_->isChecked());
    view_->setFocus();
    statusBar()->showMessage(tr("Running. Click the device to use it: the mouse is the stylus, "
                                "and arrows, H (Home) and Tab (Menu) are its buttons."));
    return true;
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
    if (!project_.isOpen()) {
        return;
    }
    IconEditor dlg(project_.path("icon.pbm"), this);
    if (dlg.exec() == QDialog::Accepted) {
        reloadFile("icon.pbm");
        statusBar()->showMessage(
            tr("Icon saved. Run the app and press Home to see it in the launcher."), 6000);
    }
}

void MainWindow::editDetails()
{
    if (!project_.isOpen()) {
        return;
    }
    // Unsaved edits to manifest.json in the editor would be overwritten: save them first.
    if (!saveAll()) {
        return;
    }
    ManifestDialog dlg(project_.path("manifest.json"), project_.id, this);
    if (dlg.loadedOk() && dlg.exec() == QDialog::Accepted) {
        reloadFile("manifest.json");
        Project p;
        QString err;
        if (Project::open(project_.dir, &p, &err)) {
            project_ = p;
        }
        updateTitle();
    }
}

bool MainWindow::checkPackageNow(bool quietIfClean)
{
    if (!project_.isOpen()) {
        return false;
    }
    QVector<PackageIssue> issues = checkPackage(project_);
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
    if (!project_.isOpen() || !saveAll() || !checkSyntax() || !checkPackageNow(true)) {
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
    QString err;
    if (!project_.installTo(root, &err)) {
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

void MainWindow::stopDevice()
{
    if (!device_->isRunning()) {
        return;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    device_->stop();
    QApplication::restoreOverrideCursor();
    console_->addNote(tr("Stopped."));
}

void MainWindow::onLog(int level, const QString &tag, const QString &msg)
{
    console_->addLine(level, tag, msg);
    if (tag == "lua" && msg.startsWith(project_.id + " stopped: ")) {
        SourceLocation loc = findLocation(msg, project_.id);
        QString first = msg.section('\n', 0, 0).mid(project_.id.size() + 10);
        if (loc.line > 0) {
            showError(loc.file, loc.line, loc.message);
        } else {
            statusBar()->showMessage(tr("%1 stopped: %2").arg(project_.name, first));
        }
    }
}

void MainWindow::showError(const QString &file, int line, const QString &message)
{
    if (CodeEditor *ed = openFile(file)) {
        ed->markError(line, message);
        if (line > 0) {
            ed->goToLine(line);
        }
    }
    statusBar()->showMessage(tr("%1, line %2: %3").arg(file).arg(line).arg(message));
}

void MainWindow::clearErrors()
{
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
        auto *ed = qobject_cast<CodeEditor *>(tabs_->widget(i));
        any = any || (ed && ed->isModified());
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
    e->accept();
}
