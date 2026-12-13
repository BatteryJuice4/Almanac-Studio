// projectmanager.cpp — see projectmanager.h.
#include "projectmanager.h"

#include <QDateTime>
#include <QButtonGroup>
#include <QCheckBox>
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
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include "newversion.h"
#include "pbmicon.h"
#include "project.h"
#include "theme.h"

namespace
{
const int kRecentMax = 30;
const int kAllButton = 9; // the All button's id: QButtonGroup takes -1 as "choose one"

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
    return l == Project::Lang::C      ? QObject::tr("C")
           : l == Project::Lang::Rust ? QObject::tr("Rust")
                                      : QObject::tr("Lua");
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
    QSettings().setValue("recentTimes/" + QString::fromLatin1(d.toUtf8().toHex()),
                         QDateTime::currentDateTime());
}

void ProjectManager::removeRecent(const QString &dir)
{
    QStringList r = recent();
    r.removeAll(QDir::cleanPath(dir));
    QSettings().setValue("recentProjects", r);
}

ProjectManager::ProjectManager(QWidget *parent) : QWidget(parent)
{
    auto *title =
        new QLabel(QString("<span style='font-size:x-large'><b>%1</b></span>&nbsp;&nbsp;%2")
                       .arg(tr("Almanac Studio"), tr("Make apps for the Almanac handheld")));
    tabs_ = new QTabBar;
    tabs_->addTab(tr("Your Projects"));
    tabs_->addTab(tr("Examples"));
    tabs_->setExpanding(false);
    // All / Lua / C / Rust, for both tabs
    langs_ = new QButtonGroup(this);
    langs_->setExclusive(true);
    auto *langRow = new QHBoxLayout;
    langRow->setSpacing(2);
    const QList<QPair<QString, int>> choices{{tr("All"), -1},
                                             {tr("Lua"), int(Project::Lang::Lua)},
                                             {tr("C"), int(Project::Lang::C)},
                                             {tr("Rust"), int(Project::Lang::Rust)}};
    for (const auto &c : choices) {
        auto *b = new QToolButton;
        b->setText(c.first);
        b->setCheckable(true);
        b->setAutoRaise(true);
        b->setMinimumWidth(44);
        b->setToolTip(c.second < 0 ? tr("Every language") : tr("Only %1 apps").arg(c.first));
        langs_->addButton(b, c.second < 0 ? kAllButton : c.second);
        langRow->addWidget(b);
    }
    {
        int saved = QSettings().value("manager/lang", -1).toInt();
        QAbstractButton *b = saved >= 0 ? langs_->button(saved) : nullptr;
        (b ? b : langs_->button(kAllButton))->setChecked(true);
    }
    find_ = new QLineEdit;
    find_->setPlaceholderText(tr("Filter projects"));
    find_->setClearButtonEnabled(true);
    list_ = new QListWidget;
    list_->setIconSize(QSize(48, 48));
    list_->setSpacing(2);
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
    // the tab last shown (Examples while there are no projects yet)
    tabs_->setCurrentIndex(
        QSettings().value("manager/tab", recent().isEmpty() ? 1 : 0).toInt() == 1 ? 1 : 0);
    connect(tabs_, &QTabBar::currentChanged, this, [this](int i) {
        QSettings().setValue("manager/tab", i);
        find_->clear();
        fill();
    });
    connect(find_, &QLineEdit::textChanged, this, &ProjectManager::fill);
    connect(langs_, &QButtonGroup::idClicked, this, [this]() {
        QSettings().setValue("manager/lang", language());
        fill();
    });
    connect(list_, &QListWidget::currentRowChanged, this, &ProjectManager::updateButtons);

    auto *side = new QVBoxLayout;
    side->addWidget(newB);
    side->addWidget(browseB);
    side->addSpacing(16);
    side->addWidget(open_);
    side->addWidget(show_);
    side->addWidget(remove_);
    side->addSpacing(16);
    auto *learn = button(tr("&Your First App"), Theme::Guide);
    learn->setObjectName("first-app");
    learn->setToolTip(tr("The guide, at the chapter that makes a small app step by step"));
    connect(learn, &QPushButton::clicked, this, [this]() { emit showGuide("tutorial.md"); });
    side->addWidget(learn);
    side->addStretch(1);

    auto *top = new QHBoxLayout;
    top->addWidget(tabs_);
    top->addSpacing(16);
    top->addLayout(langRow);
    top->addStretch(1);
    top->addWidget(find_);
    auto *left = new QVBoxLayout;
    left->addLayout(top);
    left->addWidget(list_, 1);
    left->addWidget(empty_, 1);
    // an example's pictures, from the tests that run it (examplePictures)
    preview_ = new QWidget;
    preview_->setFixedWidth(kPreviewW + 8);
    picture_ = new QLabel;
    picture_->setAlignment(Qt::AlignCenter);
    picture_->setFixedSize(kPreviewW, kPreviewH);
    picture_->setForegroundRole(QPalette::PlaceholderText);
    picture_->setWordWrap(true);
    prev_ = new QToolButton;
    prev_->setArrowType(Qt::LeftArrow);
    prev_->setAutoRaise(true);
    prev_->setToolTip(tr("The picture before"));
    next_ = new QToolButton;
    next_->setArrowType(Qt::RightArrow);
    next_->setAutoRaise(true);
    next_->setToolTip(tr("The next picture"));
    pictureInfo_ = new QLabel;
    pictureInfo_->setAlignment(Qt::AlignCenter);
    previewColor_ = new QCheckBox(tr("Color"));
    previewColor_->setChecked(QSettings().value("manager/previewColor", false).toBool());
    previewColor_->setToolTip(
        tr("The pictures in colour (the device's screen is black and white)"));
    auto *picRow = new QHBoxLayout;
    picRow->addWidget(prev_);
    picRow->addWidget(pictureInfo_, 1);
    picRow->addWidget(next_);
    auto *pv = new QVBoxLayout(preview_);
    pv->setContentsMargins(4, 0, 4, 0);
    pv->addWidget(picture_);
    pv->addLayout(picRow);
    pv->addWidget(previewColor_, 0, Qt::AlignHCenter);
    pv->addStretch(1);
    connect(prev_, &QToolButton::clicked, this, [this]() { showPicture(pic_ - 1); });
    connect(next_, &QToolButton::clicked, this, [this]() { showPicture(pic_ + 1); });
    connect(previewColor_, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue("manager/previewColor", on);
        updatePreview();
    });

    auto *body = new QHBoxLayout;
    body->addLayout(left, 1);
    body->addWidget(preview_);
    body->addLayout(side);
    auto *main = new QVBoxLayout(this);
    main->setContentsMargins(24, 18, 24, 18);
    main->addWidget(title);
    main->addSpacing(8);
    if (!NewVersion::asked()) {
        main->addWidget(askAboutVersions());
    }
    main->addLayout(body, 1);
    connect(Theme::instance(), &Theme::changed, this, &ProjectManager::refresh);
    fill();
}

// The one question of the first start: a row above the projects that waits for an answer.
QWidget *ProjectManager::askAboutVersions()
{
    auto *box = new QFrame;
    box->setObjectName("ask-versions");
    box->setFrameShape(QFrame::StyledPanel);
    auto *text = new QLabel(tr("May Studio look for a newer version once a week? It asks GitHub, and sends nothing "
                               "about you, your computer or your apps."));
    text->setWordWrap(true);
    auto *yes = new QPushButton(tr("Yes, Look"));
    auto *no = new QPushButton(tr("No"));
    auto *row = new QHBoxLayout(box);
    row->addWidget(text, 1);
    row->addWidget(yes);
    row->addWidget(no);
    for (QPushButton *b : {yes, no}) {
        connect(b, &QPushButton::clicked, this, [this, box, on = b == yes]() {
            NewVersion::setWanted(on);
            box->hide();
            emit versionsAnswered();
        });
    }
    return box;
}

void ProjectManager::refresh()
{
    examplesRead_ = false;
    picCache_.clear();
    fill();
}

void ProjectManager::setLanguage(int lang)
{
    if (QAbstractButton *b = langs_->button(lang < 0 ? kAllButton : lang)) {
        b->setChecked(true);
        QSettings().setValue("manager/lang", lang);
        fill();
    }
}

int ProjectManager::language() const
{
    int id = langs_->checkedId();
    return id == kAllButton || id < 0 ? -1 : id;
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
    const int lang = language();
    auto matches = [&](const QString &a, const QString &b, const QString &c) {
        return needle.isEmpty() || a.contains(needle, Qt::CaseInsensitive) ||
               b.contains(needle, Qt::CaseInsensitive) || c.contains(needle, Qt::CaseInsensitive);
    };
    list_->clear();
    find_->setPlaceholderText(examples ? tr("Filter examples") : tr("Filter projects"));
    auto header = [this](const QString &text) {
        auto *h = new QListWidgetItem(text, list_);
        h->setFlags(Qt::ItemIsEnabled); // not chosen, not opened
        QFont f = list_->font();
        f.setBold(true);
        h->setFont(f);
        h->setForeground(palette().placeholderText());
        h->setSizeHint(QSize(0, 30));
    };
    int shown = 0;
    if (examples) {
        if (!examplesRead_) {
            examples_ = listExamples();
            examplesRead_ = true;
        }
        const bool haveRust = !rustSdkDir().isEmpty();
        const auto add = [&](const Example *e) {
            QString second = e->about.isEmpty() ? QFileInfo(e->dir).fileName() : e->about;
            auto *it = new QListWidgetItem(tile(e->dir, e->name), e->name + "\n" + second, list_);
            it->setData(Qt::UserRole, e->dir);
            it->setToolTip(QString("<b>%1</b> (%2)<br>%3<br><i>%4</i>")
                               .arg(e->name.toHtmlEscaped(), langName(e->lang), e->about.toHtmlEscaped(),
                                    QDir::toNativeSeparators(e->dir).toHtmlEscaped()));
            it->setSizeHint(QSize(0, 58));
            ++shown;
        };
        // the two small ones first, for someone new
        QStringList first;
        if (needle.isEmpty() && (lang < 0 || lang == int(Project::Lang::Lua))) {
            for (const char *start : {"tally.pda", "hello.pda"}) {
                for (const Example &e : examples_) {
                    if (QFileInfo(e.dir).fileName() == start && e.lang == Project::Lang::Lua && !e.plugin) {
                        if (first.isEmpty()) {
                            header(tr("Start here"));
                        }
                        first << e.dir;
                        add(&e);
                    }
                }
            }
        }
        for (int g = 0; g < 4; g++) { // the languages' apps, then plugins for Studio
            const bool plugins = g == 3;
            const Project::Lang l = plugins ? Project::Lang::Lua : Project::Lang(g);
            if (lang >= 0 && lang != int(l)) {
                continue;
            }
            QList<const Example *> group;
            for (const Example &e : examples_) {
                if (e.lang == l && e.plugin == plugins && !first.contains(e.dir) && matches(e.name, e.about, QFileInfo(e.dir).fileName())) {
                    group << &e;
                }
            }
            if (plugins && !group.isEmpty()) {
                header(tr("Plugins for Studio (%1)").arg(group.size()));
            } else if (lang < 0 &&
                (!group.isEmpty() || (l == Project::Lang::Rust && !haveRust && needle.isEmpty()))) {
                header(l == Project::Lang::Rust && !haveRust
                           ? tr("Rust: install the Almanac Rust SDK to see its examples")
                           : tr("%1 (%2)").arg(langName(l)).arg(group.size()));
            }
            for (const Example *e : group) {
                add(e);
            }
        }
    } else {
        for (const QString &d : recent()) {
            Project p;
            QString err;
            bool ok = Project::open(d, &p, &err);
            if (lang >= 0 && (!ok || int(p.lang) != lang)) {
                continue;
            }
            QString name = ok ? p.name : QFileInfo(d).completeBaseName();
            QString second;
            if (!ok) {
                second = tr("Missing: %1").arg(d);
            } else {
                QDateTime when =
                    QSettings()
                        .value("recentTimes/" + QString::fromLatin1(d.toUtf8().toHex()))
                        .toDateTime();
                second = when.isValid()
                             ? tr("%1 · %2 · opened %3")
                                   .arg(p.plugin ? tr("Plugin") : langName(p.lang), QDir::toNativeSeparators(d),
                                        QLocale().toString(when, QLocale::ShortFormat))
                             : tr("%1 · %2").arg(p.plugin ? tr("Plugin") : langName(p.lang), QDir::toNativeSeparators(d));
            }
            if (!matches(name, d, QString())) {
                continue;
            }
            auto *it = new QListWidgetItem(tile(d, name), name + "\n" + second, list_);
            it->setData(Qt::UserRole, d);
            it->setSizeHint(QSize(0, 58));
            if (!ok) {
                it->setForeground(palette().placeholderText());
            }
            ++shown;
        }
    }
    bool none = shown == 0 && list_->count() == 0;
    list_->setVisible(!none);
    empty_->setVisible(none);
    QString langWord = lang >= 0 ? langName(Project::Lang(lang)) + " " : QString();
    if (!needle.isEmpty()) {
        empty_->setText(tr("Nothing matches \"%1\".").arg(needle));
    } else if (examples && lang == int(Project::Lang::Rust) && rustSdkDir().isEmpty()) {
        empty_->setText(tr(
            "Rust examples come with the Almanac Rust SDK.\n\nInstall Rust (rustup.rs), then run "
            "\"cargo install --path cargo-pda\" in the SDK's folder, and open Studio again."));
    } else if (examples) {
        empty_->setText(tr("No %1examples found.").arg(langWord));
    } else if (lang >= 0) {
        empty_->setText(tr("No %1projects yet.").arg(langWord));
    } else {
        empty_->setText(tr("No projects yet.\n\nMake one with New Project, open a folder named "
                           "<id>.pda with Open Folder, or start from one of the Examples."));
    }
    open_->setText(examples ? tr("&Copy and Edit") : tr("&Edit"));
    remove_->setVisible(!examples);
    show_->setVisible(!examples);
    for (int i = 0; i < list_->count(); ++i) {
        if (list_->item(i)->flags() & Qt::ItemIsSelectable) {
            list_->setCurrentRow(i);
            break;
        }
    }
    updateButtons();
}

void ProjectManager::updateButtons()
{
    bool any = list_->currentItem() != nullptr;
    open_->setEnabled(any);
    remove_->setEnabled(any);
    show_->setEnabled(any);
    updatePreview();
}

void ProjectManager::updatePreview()
{
    const bool examples = tabs_->currentIndex() == 1;
    preview_->setVisible(examples && !list_->isHidden());
    pics_.clear();
    QString dir = examples ? chosen() : QString();
    if (!dir.isEmpty()) {
        QString key = dir + (previewColor_->isChecked() ? "|c" : "|m");
        if (!picCache_.contains(key)) {
            Example e;
            picCache_[key] =
                exampleAt(dir, &e) ? examplePictures(e, previewColor_->isChecked()) : QStringList();
        }
        pics_ = picCache_[key];
    }
    showPicture(0);
}

void ProjectManager::showPicture(int i)
{
    if (pics_.isEmpty()) {
        pic_ = 0;
        picture_->setPixmap(QPixmap());
        picture_->setText(chosen().isEmpty() ? QString() : tr("No pictures of this example yet."));
        pictureInfo_->clear();
        prev_->setEnabled(false);
        next_->setEnabled(false);
        return;
    }
    pic_ = qBound(0, i, int(pics_.size()) - 1);
    QImage img(pics_[pic_]);
    if (img.width() > kPreviewW || img.height() > kPreviewH) {
        img = img.scaled(kPreviewW, kPreviewH, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    } else if (img.width() * 3 / 2 <= kPreviewW && img.height() * 3 / 2 <= kPreviewH) {
        img = img.scaled(img.size() * 3 / 2, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    picture_->setPixmap(QPixmap::fromImage(img));
    picture_->setToolTip(QFileInfo(pics_[pic_]).completeBaseName());
    pictureInfo_->setText(tr("%1 of %2").arg(pic_ + 1).arg(pics_.size()));
    prev_->setEnabled(pic_ > 0);
    next_->setEnabled(pic_ + 1 < pics_.size());
}
