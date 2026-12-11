// projectmanager.cpp — see projectmanager.h.
#include "projectmanager.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QTabBar>
#include <QUrl>
#include <QVBoxLayout>

#include "pbmicon.h"
#include "project.h"
#include "theme.h"

namespace
{
const int kRecentMax = 30;

// A project's launcher icon on a white tile, as the device shows it.
QIcon tile(const QString &dir, const QString &name)
{
    QPixmap pm(48, 48);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0xf2, 0xf2, 0xee));
    p.drawRoundedRect(QRectF(1, 1, 46, 46), 6, 6);
    QFile f(dir + "/icon.pbm");
    PbmIcon icon;
    QString err;
    if (f.open(QIODevice::ReadOnly) && PbmIcon::parse(f.readAll(), &icon, &err)) {
        p.setRenderHint(QPainter::SmoothPixmapTransform, false);
        p.drawImage(QRect(8, 8, 32, 32), icon.toImage());
    } else if (!name.isEmpty()) { // no icon: its first letter
        QFont f = p.font();
        f.setPixelSize(22);
        f.setBold(true);
        p.setFont(f);
        p.setPen(QColor(0x60, 0x60, 0x58));
        p.drawText(QRect(0, 0, 48, 48), Qt::AlignCenter, name.left(1).toUpper());
    }
    p.end();
    return QIcon(pm);
}

QString langName(Project::Lang l)
{
    return l == Project::Lang::C ? QObject::tr("C") : l == Project::Lang::Rust ? QObject::tr("Rust") : QObject::tr("Lua");
}
} // namespace

QStringList ProjectManager::recent()
{
    return QSettings().value("recentProjects").toStringList();
}

void ProjectManager::addRecent(const QString &dir)
{
    QStringList r = recent();
    QString d = QDir::cleanPath(dir);
    r.removeAll(d);
    r.prepend(d);
    while (r.size() > kRecentMax) {
        r.removeLast();
    }
    QSettings().setValue("recentProjects", r);
    QSettings().setValue("recentTimes/" + QString::fromLatin1(d.toUtf8().toHex()), QDateTime::currentDateTime());
}

void ProjectManager::removeRecent(const QString &dir)
{
    QStringList r = recent();
    r.removeAll(QDir::cleanPath(dir));
    QSettings().setValue("recentProjects", r);
}

ProjectManager::ProjectManager(QWidget *parent) : QWidget(parent)
{
    auto *title = new QLabel(QString("<span style='font-size:x-large'><b>%1</b></span>&nbsp;&nbsp;%2")
                                 .arg(tr("Almanac Studio"), tr("Make apps for the Almanac handheld")));
    tabs_ = new QTabBar;
    tabs_->addTab(tr("Your Projects"));
    tabs_->addTab(tr("Examples"));
    tabs_->setExpanding(false);
    find_ = new QLineEdit;
    find_->setPlaceholderText(tr("Filter projects"));
    find_->setClearButtonEnabled(true);
    list_ = new QListWidget;
    list_->setIconSize(QSize(48, 48));
    list_->setSpacing(2);
    list_->setUniformItemSizes(true);
    empty_ = new QLabel;
    empty_->setAlignment(Qt::AlignCenter);
    empty_->setWordWrap(true);
    empty_->setForegroundRole(QPalette::PlaceholderText);

    auto button = [](const QString &t, Theme::Icon i) {
        auto *b = new QPushButton(Theme::icon(i), t);
        b->setMinimumHeight(30);
        b->setMinimumWidth(180);
        b->setStyleSheet("text-align: left; padding-left: 10px;");
        return b;
    };
    auto *newB = button(tr("&New Project..."), Theme::Add);
    auto *browseB = button(tr("&Open Folder..."), Theme::Folder);
    open_ = button(tr("&Edit"), Theme::Script);
    remove_ = button(tr("&Remove from List"), Theme::Stop);
    show_ = button(tr("Show in &Folder"), Theme::Folder);
    connect(newB, &QPushButton::clicked, this, &ProjectManager::newProject);
    connect(browseB, &QPushButton::clicked, this, &ProjectManager::browse);
    auto openChosen = [this]() {
        QString c = chosen();
        if (c.isEmpty()) {
            return;
        }
        if (tabs_->currentIndex() == 1) {
            emit openExample(c);
        } else {
            emit openProject(c);
        }
    };
    connect(open_, &QPushButton::clicked, this, openChosen);
    connect(list_, &QListWidget::itemActivated, this, openChosen);
    connect(remove_, &QPushButton::clicked, this, [this]() {
        removeRecent(chosen());
        fill();
    });
    connect(show_, &QPushButton::clicked, this, [this]() {
        QString c = chosen();
        if (!c.isEmpty()) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(c).path()));
        }
    });
    connect(tabs_, &QTabBar::currentChanged, this, [this]() {
        find_->clear();
        fill();
    });
    connect(find_, &QLineEdit::textChanged, this, &ProjectManager::fill);
    connect(list_, &QListWidget::currentRowChanged, this, &ProjectManager::updateButtons);

    auto *side = new QVBoxLayout;
    side->addWidget(newB);
    side->addWidget(browseB);
    side->addSpacing(16);
    side->addWidget(open_);
    side->addWidget(show_);
    side->addWidget(remove_);
    side->addStretch(1);

    auto *top = new QHBoxLayout;
    top->addWidget(tabs_);
    top->addStretch(1);
    top->addWidget(find_);
    auto *left = new QVBoxLayout;
    left->addLayout(top);
    left->addWidget(list_, 1);
    left->addWidget(empty_, 1);
    auto *body = new QHBoxLayout;
    body->addLayout(left, 1);
    body->addLayout(side);
    auto *main = new QVBoxLayout(this);
    main->setContentsMargins(24, 18, 24, 18);
    main->addWidget(title);
    main->addSpacing(8);
    main->addLayout(body, 1);
    connect(Theme::instance(), &Theme::changed, this, &ProjectManager::refresh);
    fill();
}

void ProjectManager::refresh()
{
    fill();
}

void ProjectManager::showExamples(bool on)
{
    tabs_->setCurrentIndex(on ? 1 : 0);
}

QString ProjectManager::chosen() const
{
    QListWidgetItem *it = list_->currentItem();
    return it ? it->data(Qt::UserRole).toString() : QString();
}

void ProjectManager::fill()
{
    const bool examples = tabs_->currentIndex() == 1;
    const QString needle = find_->text().trimmed();
    list_->clear();
    QStringList dirs;
    if (examples) {
        QDirIterator it(QStringLiteral(ALMANAC_OS_DIR "/sdk/examples"), {"*.pda"}, QDir::Dirs);
        while (it.hasNext()) {
            QString d = it.next();
            if (QFileInfo(d).fileName() != "crash.pda") { // a test, not an example
                dirs << d;
            }
        }
        dirs.sort();
    } else {
        dirs = recent();
    }
    for (const QString &d : dirs) {
        Project p;
        QString err;
        bool ok = Project::open(d, &p, &err);
        QString name = ok ? p.name : QFileInfo(d).completeBaseName();
        QString second;
        if (examples) {
            second = tr("%1 · %2").arg(langName(p.lang), QFileInfo(d).fileName());
        } else if (!ok) {
            second = tr("Missing: %1").arg(d);
        } else {
            QDateTime when = QSettings().value("recentTimes/" + QString::fromLatin1(d.toUtf8().toHex())).toDateTime();
            second = when.isValid() ? tr("%1 · %2 · opened %3").arg(langName(p.lang), QDir::toNativeSeparators(d),
                                                                    QLocale().toString(when, QLocale::ShortFormat))
                                    : tr("%1 · %2").arg(langName(p.lang), QDir::toNativeSeparators(d));
        }
        if (!needle.isEmpty() && !name.contains(needle, Qt::CaseInsensitive) && !d.contains(needle, Qt::CaseInsensitive)) {
            continue;
        }
        auto *it = new QListWidgetItem(tile(d, name), name + "\n" + second, list_);
        it->setData(Qt::UserRole, examples ? QFileInfo(d).fileName() : d);
        it->setSizeHint(QSize(0, 58));
        if (!ok) {
            it->setForeground(palette().placeholderText());
        }
    }
    bool none = list_->count() == 0;
    list_->setVisible(!none);
    empty_->setVisible(none);
    empty_->setText(!needle.isEmpty() ? tr("Nothing matches \"%1\".").arg(needle)
                    : examples       ? tr("No examples found.")
                                     : tr("No projects yet.\n\nMake one with New Project, open a folder named "
                                          "<id>.pda with Open Folder, or start from one of the Examples."));
    open_->setText(examples ? tr("&Copy and Edit") : tr("&Edit"));
    remove_->setVisible(!examples);
    show_->setVisible(!examples);
    if (list_->count() > 0) {
        list_->setCurrentRow(0);
    }
    updateButtons();
}

void ProjectManager::updateButtons()
{
    bool any = list_->currentItem() != nullptr;
    open_->setEnabled(any);
    remove_->setEnabled(any);
    show_->setEnabled(any);
}
