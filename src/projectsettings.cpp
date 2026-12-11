// projectsettings.cpp — see projectsettings.h.
#include "projectsettings.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

#include "iconeditor.h"
#include "manifestdialog.h"
#include "theme.h"

namespace
{
// A dialog shown inside the page: no frame, no buttons of its own.
void embed(QDialog *d, QWidget *host)
{
    d->setWindowFlags(Qt::Widget);
    d->setSizeGripEnabled(false);
    if (auto *bb = d->findChild<QDialogButtonBox *>()) {
        bb->hide();
    }
    host->layout()->addWidget(d);
    d->show();
}
} // namespace

ProjectSettings::ProjectSettings(const Project &project, QWidget *parent)
    : QWidget(parent), project_(project)
{
    sections_ = new QListWidget;
    sections_->setFixedWidth(170);
    sections_->setIconSize(QSize(18, 18));
    auto addSection = [this](const QString &t, Theme::Icon i) {
        auto *it = new QListWidgetItem(Theme::icon(i), t, sections_);
        it->setSizeHint(QSize(0, 30));
    };
    addSection(tr("App"), Theme::Settings);
    addSection(tr("Icon"), Theme::FileImage);
    addSection(tr("Languages"), Theme::FileText);

    pages_ = new QStackedWidget;
    auto host = [](QWidget *&h) {
        h = new QWidget;
        auto *l = new QVBoxLayout(h);
        l->setContentsMargins(12, 8, 12, 8);
        auto *sa = new QScrollArea;
        sa->setWidget(h);
        sa->setWidgetResizable(true);
        sa->setFrameShape(QFrame::NoFrame);
        return sa;
    };
    pages_->addWidget(host(appHost_));
    pages_->addWidget(host(iconHost_));

    // Languages: the string files lang/<tag>.txt
    auto *lang = new QWidget;
    auto *ll = new QVBoxLayout(lang);
    ll->setContentsMargins(12, 8, 12, 8);
    auto *about = new QLabel(tr("<b>String files</b><br>The app's texts in each language: "
                                "<tt>lang/&lt;tag&gt;.txt</tt>, one <tt>key = text</tt> a line, "
                                "read by <tt>pda.tr</tt>. The languages themselves are chosen "
                                "under <b>App</b>. Double-click a file to edit it."));
    about->setWordWrap(true);
    langFiles_ = new QListWidget;
    connect(langFiles_, &QListWidget::itemActivated, this,
            [this](QListWidgetItem *it) { emit openFile(it->data(Qt::UserRole).toString()); });
    auto *add = new QPushButton(tr("Add String Files"));
    add->setToolTip(tr("Make the missing files, and add the keys the code uses to the default one."));
    connect(add, &QPushButton::clicked, this, &ProjectSettings::addStringFiles);
    auto *addRow = new QHBoxLayout;
    addRow->addWidget(add);
    addRow->addStretch(1);
    ll->addWidget(about);
    ll->addWidget(langFiles_, 1);
    ll->addLayout(addRow);
    pages_->addWidget(lang);

    connect(sections_, &QListWidget::currentRowChanged, pages_, &QStackedWidget::setCurrentIndex);

    auto *saveB = new QPushButton(tr("&Save"));
    auto *revertB = new QPushButton(tr("&Revert"));
    revertB->setToolTip(tr("Forget the changes: read manifest.json and icon.pbm again."));
    connect(saveB, &QPushButton::clicked, this, [this]() {
        QString err;
        save(&err);
    });
    connect(revertB, &QPushButton::clicked, this, &ProjectSettings::revert);
    auto *title = new QLabel(QString("<span style='font-size:large'><b>%1</b></span>  %2")
                                 .arg(tr("Project Settings"), project_.id.toHtmlEscaped()));
    auto *bar = new QHBoxLayout;
    bar->addWidget(title, 1);
    bar->addWidget(revertB);
    bar->addWidget(saveB);

    auto *body = new QHBoxLayout;
    body->addWidget(sections_);
    body->addWidget(pages_, 1);
    auto *main = new QVBoxLayout(this);
    main->addLayout(bar);
    main->addLayout(body, 1);

    poll_ = new QTimer(this);
    poll_->setInterval(400);
    connect(poll_, &QTimer::timeout, this, &ProjectSettings::check);
    poll_->start();
    build();
    refreshLanguages();
    sections_->setCurrentRow(0);
}

QString ProjectSettings::path() const
{
    return QDir::cleanPath(project_.path("manifest.json"));
}

void ProjectSettings::showSection(Section s)
{
    sections_->setCurrentRow(int(s));
}

void ProjectSettings::build()
{
    delete details_;
    delete icon_;
    details_ = new ManifestDialog(project_.path("manifest.json"), project_.id);
    embed(details_, appHost_);
    icon_ = new IconEditor(project_.path("icon.pbm"));
    embed(icon_, iconHost_);
    manifestBase_ = details_->current().toJson();
    iconBase_ = icon_->canvas()->icon().toPbm();
    modified_ = false;
    emit modificationChanged(false);
}

void ProjectSettings::check()
{
    if (!details_ || !icon_) {
        return;
    }
    bool m = details_->current().toJson() != manifestBase_ || icon_->canvas()->icon().toPbm() != iconBase_;
    if (m != modified_) {
        modified_ = m;
        emit modificationChanged(m);
    }
}

bool ProjectSettings::save(QString *error)
{
    check();
    if (!modified_) {
        return true;
    }
    if (details_->current().toJson() != manifestBase_) {
        details_->setResult(QDialog::Rejected);
        details_->accept(); // writes it, or says why not
        details_->show();
        if (details_->result() != QDialog::Accepted) {
            if (error) {
                *error = tr("manifest.json was not saved.");
            }
            sections_->setCurrentRow(App);
            return false;
        }
        manifestBase_ = details_->current().toJson();
    }
    if (icon_->canvas()->icon().toPbm() != iconBase_) {
        icon_->setResult(QDialog::Rejected);
        icon_->accept();
        icon_->show();
        if (icon_->result() != QDialog::Accepted) {
            if (error) {
                *error = tr("icon.pbm was not saved.");
            }
            sections_->setCurrentRow(Icon);
            return false;
        }
        iconBase_ = icon_->canvas()->icon().toPbm();
    }
    modified_ = false;
    emit modificationChanged(false);
    emit saved();
    return true;
}

void ProjectSettings::revert()
{
    int at = sections_->currentRow();
    build();
    sections_->setCurrentRow(at);
}

void ProjectSettings::refreshLanguages()
{
    langFiles_->clear();
    QDir d(project_.path("lang"));
    for (const QString &f : d.entryList({"*.txt"}, QDir::Files, QDir::Name)) {
        auto *it = new QListWidgetItem(Theme::icon(Theme::FileText), "lang/" + f, langFiles_);
        it->setData(Qt::UserRole, "lang/" + f);
    }
    if (langFiles_->count() == 0) {
        auto *it = new QListWidgetItem(tr("No string files yet."), langFiles_);
        it->setFlags(Qt::NoItemFlags);
    }
}
