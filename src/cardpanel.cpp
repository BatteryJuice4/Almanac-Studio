// cardpanel.cpp — see cardpanel.h.
#include "cardpanel.h"

#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QHBoxLayout>
#include <QToolBar>
#include <QAction>
#include <QHeaderView>
#include <QImageReader>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QStringDecoder>
#include <QToolButton>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>

namespace
{
// Copies a file or a folder's whole tree into `to` (a folder), keeping its name.
bool copyInto(const QString &from, const QString &to, QString *error)
{
    const QFileInfo fi(from);
    const QString dest = to + "/" + fi.fileName();
    if (fi.isDir()) {
        if (!QDir().mkpath(dest)) {
            *error = QObject::tr("Cannot make %1.").arg(dest);
            return false;
        }
        for (const QFileInfo &c : QDir(from).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot)) {
            if (!copyInto(c.absoluteFilePath(), dest, error)) {
                return false;
            }
        }
        return true;
    }
    QFile::remove(dest);
    if (!QFile::copy(from, dest)) {
        *error = QObject::tr("Cannot copy %1.").arg(fi.fileName());
        return false;
    }
    return true;
}
} // namespace

CardPanel::CardPanel(const QString &cardRoot, QWidget *parent) : QWidget(parent), root_(cardRoot)
{
    setObjectName("cardPanel");
    QDir().mkpath(pdaDir());
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(2, 2, 2, 2);
    // A tool bar rather than a row of buttons: when the dock is narrow (or the
    // labels are long in another language) the rest go behind its » button,
    // so the panel never makes the window wider than the screen.
    auto *bar = new QToolBar;
    bar->setObjectName("cardBar");
    bar->setToolButtonStyle(Qt::ToolButtonTextOnly);
    auto button = [&](const QString &text, const QString &tip, void (CardPanel::*fn)()) {
        QAction *a = bar->addAction(text);
        a->setToolTip(tip);
        connect(a, &QAction::triggered, this, fn);
        return a;
    };
    button(tr("App's Folder"), tr("The open project's own data on the card: PDA/appdata/<id>/"), &CardPanel::goToApp);
    button(tr("Add..."), tr("Copy files from the computer into the chosen folder (or drop them on a folder)"),
           &CardPanel::askAdd);
    button(tr("New Folder"), tr("Make a folder in the chosen one"), &CardPanel::askNewFolder);
    button(tr("Delete"), tr("Delete the chosen file or folder from the card"), &CardPanel::askRemove);
    button(tr("Show"), tr("Show the card's folder in the computer's file manager"), &CardPanel::reveal);
    v->addWidget(bar);

    model_ = new QFileSystemModel(this);
    model_->setReadOnly(false); // drops copy files in
    model_->setFilter(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
    model_->setRootPath(pdaDir());
    view_ = new QTreeView;
    view_->setObjectName("cardTree");
    view_->setModel(model_);
    view_->setRootIndex(model_->index(pdaDir()));
    view_->setColumnHidden(2, true); // kind
    view_->setColumnHidden(3, true); // date: the dock is narrow, and the name matters most
    view_->header()->setStretchLastSection(false);
    view_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    view_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    view_->setSortingEnabled(true);
    view_->sortByColumn(0, Qt::AscendingOrder);
    view_->setDragDropMode(QAbstractItemView::DropOnly);
    view_->setDefaultDropAction(Qt::CopyAction);
    view_->setAcceptDrops(true);
    connect(view_, &QTreeView::activated, this, [this](const QModelIndex &i) {
        if (!model_->isDir(i)) {
            openPath(model_->filePath(i));
        }
    });
    v->addWidget(view_, 1);
    where_ = new QLabel(tr("The simulated device's card (PDA/): what apps write shows here as it happens."));
    where_->setWordWrap(true);
    where_->setEnabled(false);
    v->addWidget(where_);
}

QString CardPanel::pdaDir() const
{
    return root_ + "/PDA";
}

QString CardPanel::appFolder() const
{
    return app_.isEmpty() ? QString() : pdaDir() + "/appdata/" + app_;
}

void CardPanel::setApp(const QString &id)
{
    app_ = id;
}

void CardPanel::resetRoot()
{
    QDir().mkpath(pdaDir());
    model_->setRootPath(QString());
    model_->setRootPath(pdaDir());
    view_->setRootIndex(model_->index(pdaDir()));
}

QString CardPanel::chosenPath() const
{
    const QModelIndex i = view_->currentIndex();
    return i.isValid() ? model_->filePath(i) : QString();
}

QString CardPanel::chosenFolder() const
{
    const QString p = chosenPath();
    if (p.isEmpty()) {
        return pdaDir();
    }
    return QFileInfo(p).isDir() ? p : QFileInfo(p).path();
}

void CardPanel::showPath(const QString &path)
{
    const QModelIndex i = model_->index(path);
    if (!i.isValid()) {
        return;
    }
    for (QModelIndex p = i.parent(); p.isValid(); p = p.parent()) {
        view_->expand(p);
    }
    view_->expand(i);
    view_->setCurrentIndex(i);
    view_->scrollTo(i);
}

void CardPanel::goToApp()
{
    if (app_.isEmpty()) {
        emit note(tr("Open a project first: its data is in PDA/appdata/<id>/."));
        return;
    }
    if (!QFileInfo(appFolder()).isDir()) {
        QDir().mkpath(appFolder()); // where the app's pda.save and files go
    }
    showPath(appFolder());
}

bool CardPanel::addFiles(const QStringList &files, const QString &folder, QString *error)
{
    QString err;
    for (const QString &f : files) {
        if (!copyInto(f, folder, &err)) {
            if (error) {
                *error = err;
            }
            return false;
        }
    }
    return true;
}

void CardPanel::askAdd()
{
    const QString folder = chosenFolder();
    const QStringList files = QFileDialog::getOpenFileNames(this, tr("Add to %1").arg(QDir(root_).relativeFilePath(folder)));
    if (files.isEmpty()) {
        return;
    }
    QString err;
    if (!addFiles(files, folder, &err)) {
        QMessageBox::warning(this, tr("Add to the Card"), err);
        return;
    }
    const QString to = QDir(root_).relativeFilePath(folder);
    emit note(files.size() == 1 ? tr("Copied %1 to the card's %2.").arg(QFileInfo(files.first()).fileName(), to)
                                : tr("Copied %1 files to the card's %2.").arg(files.size()).arg(to));
}

void CardPanel::askNewFolder()
{
    const QString folder = chosenFolder();
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("New Folder"), tr("Name:"), QLineEdit::Normal, QString(), &ok)
                             .trimmed();
    if (!ok || name.isEmpty()) {
        return;
    }
    if (name.contains('/') || name.contains('\\') || name.startsWith('.')) {
        QMessageBox::warning(this, tr("New Folder"), tr("A folder's name has no slashes and doesn't start with a dot."));
        return;
    }
    QDir().mkpath(folder + "/" + name);
    showPath(folder + "/" + name);
}

bool CardPanel::removePath(const QString &path)
{
    if (path.isEmpty() || !path.startsWith(pdaDir() + "/")) { // never PDA/ itself or above it
        return false;
    }
    return QFileInfo(path).isDir() ? QDir(path).removeRecursively() : QFile::remove(path);
}

void CardPanel::askRemove()
{
    const QString p = chosenPath();
    if (p.isEmpty()) {
        return;
    }
    const QString rel = QDir(root_).relativeFilePath(p);
    if (QMessageBox::question(this, tr("Delete"),
                              QFileInfo(p).isDir() ? tr("Delete the folder %1 and everything in it from the card?").arg(rel)
                                                   : tr("Delete %1 from the card?").arg(rel)) != QMessageBox::Yes) {
        return;
    }
    if (!removePath(p)) {
        QMessageBox::warning(this, tr("Delete"), tr("%1 could not be deleted.").arg(rel));
    }
}

void CardPanel::reveal()
{
    QDesktopServices::openUrl(QUrl::fromLocalFile(chosenFolder()));
}

void CardPanel::openPath(const QString &path)
{
    if (!CardFileDialog::shownHere(path)) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
        return;
    }
    CardFileDialog d(path, this);
    d.exec();
}

// ---- CardFileDialog ---------------------------------------------------------------------

bool CardFileDialog::shownHere(const QString &path)
{
    const QFileInfo fi(path);
    if (!fi.isFile()) {
        return false;
    }
    if (!QImageReader::imageFormat(path).isEmpty()) {
        return true;
    }
    if (fi.size() > 1024 * 1024) {
        return false;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray b = f.readAll();
    if (b.contains('\0')) {
        return false;
    }
    QStringDecoder utf8(QStringDecoder::Utf8);
    (void)QString(utf8(b));
    return !utf8.hasError();
}

CardFileDialog::CardFileDialog(const QString &path, QWidget *parent) : QDialog(parent), path_(path)
{
    setWindowTitle(QFileInfo(path).fileName());
    resize(640, 520);
    auto *v = new QVBoxLayout(this);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    if (!QImageReader::imageFormat(path).isEmpty()) {
        auto *pic = new QLabel;
        QImage img(path);
        if (img.width() <= 400) {
            img = img.scaled(img.size() * 2, Qt::KeepAspectRatio, Qt::FastTransformation);
        }
        pic->setPixmap(QPixmap::fromImage(img));
        pic->setAlignment(Qt::AlignCenter);
        auto *scroll = new QScrollArea;
        scroll->setWidget(pic);
        scroll->setWidgetResizable(true);
        v->addWidget(scroll, 1);
        v->addWidget(new QLabel(tr("%1 × %2 pixels").arg(QImage(path).width()).arg(QImage(path).height())));
    } else {
        text_ = new QPlainTextEdit;
        text_->setObjectName("cardText");
        QFont mono("monospace");
        mono.setStyleHint(QFont::Monospace);
        text_->setFont(mono);
        text_->setLineWrapMode(QPlainTextEdit::NoWrap);
        QFile f(path);
        if (f.open(QIODevice::ReadOnly)) {
            text_->setPlainText(QString::fromUtf8(f.readAll()));
        }
        text_->document()->setModified(false);
        v->addWidget(text_, 1);
        QPushButton *saveB = buttons->addButton(tr("Save"), QDialogButtonBox::AcceptRole);
        saveB->setToolTip(tr("Write the changes to the card (the app sees them the next time it reads the file)"));
        connect(saveB, &QPushButton::clicked, this, [this]() {
            QString err;
            if (save(&err)) {
                accept();
            } else {
                QMessageBox::warning(this, windowTitle(), err);
            }
        });
    }
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(buttons);
}

bool CardFileDialog::save(QString *error)
{
    if (!text_) {
        return true;
    }
    QSaveFile f(path_);
    if (!f.open(QIODevice::WriteOnly) || f.write(text_->toPlainText().toUtf8()) < 0 || !f.commit()) {
        *error = tr("%1 could not be saved: %2").arg(QFileInfo(path_).fileName(), f.errorString());
        return false;
    }
    text_->document()->setModified(false);
    return true;
}
