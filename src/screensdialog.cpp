// screensdialog.cpp — see screensdialog.h.
#include "screensdialog.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>

#include "formdesigner.h"
#include "manifest.h"
#include "screencheck.h"
#include "theme.h"

extern "C" {
#include "simlib.h"
}

ScreensDialog::ScreensDialog(QWidget *parent) : QDialog(parent), drawer_(new ScreenDrawer(this))
{
    setWindowTitle(tr("On Every Screen"));
    what_ = new QLabel;
    QFont f = what_->font();
    f.setBold(true);
    what_->setFont(f);
    auto *row = new QWidget;
    auto *rl = new QHBoxLayout(row);
    int width = 60, high = 0;
    for (const ScreenKind &k : screenKinds()) {
        auto *col = new QVBoxLayout;
        auto *name = new QLabel(k.label);
        name->setAlignment(Qt::AlignHCenter);
        auto *pic = new QLabel;
        pic->setFrameShape(QFrame::Box);
        pic->setAlignment(Qt::AlignCenter);
        int w = k.area.width(), h = 0, pitch = 0;
        simlib_panel_size(k.panel.toLatin1().constData(), &w, &h, &pitch);
        pic->setFixedSize(w + 2, h + 2); // the panel and its frame
        high = qMax(high, h);
        auto *err = new QLabel;
        err->setTextFormat(Qt::PlainText);
        err->setWordWrap(true);
        err->setMaximumWidth(k.area.width());
        err->hide();
        col->addWidget(name);
        col->addWidget(pic, 0, Qt::AlignHCenter);
        col->addWidget(err);
        col->addStretch(1);
        rl->addLayout(col);
        pictures_ << pic;
        errors_ << err;
        width += k.area.width() + 14;
    }
    auto *scroll = new QScrollArea;
    scroll->setWidget(row);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    note_ = new QLabel;
    note_->setWordWrap(true);
    issues_ = new QListWidget;
    issues_->setMaximumHeight(110);
    issues_->setWordWrap(true);

    auto *box = new QDialogButtonBox(QDialogButtonBox::Close);
    app_ = box->addButton(tr("The App's First Screen"), QDialogButtonBox::ActionRole);
    app_->setToolTip(
        tr("The app as it is saved (a C or Rust app: as last built), instead of the form"));
    again_ = box->addButton(tr("Draw &Again"), QDialogButtonBox::ActionRole);
    connect(app_, &QPushButton::clicked, this, [this]() { setForm(nullptr); });
    connect(again_, &QPushButton::clicked, this, &ScreensDialog::draw);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::close);

    auto *l = new QVBoxLayout(this);
    l->addWidget(what_);
    l->addWidget(scroll, 1);
    l->addWidget(note_);
    l->addWidget(issues_);
    l->addWidget(box);
    resize(width, high + 290);
    for (QAbstractButton *b : box->buttons()) {
        static_cast<QPushButton *>(b)->setAutoDefault(false); // Enter draws nothing by surprise
    }

    timer_ = new QTimer(this);
    timer_->setSingleShot(true);
    timer_->setInterval(600);
    connect(timer_, &QTimer::timeout, this, &ScreensDialog::draw);
    connect(drawer_, &ScreenDrawer::drawn, this, &ScreensDialog::showPicture);
}

void ScreensDialog::setProject(const Project &p)
{
    project_ = p;
}

void ScreensDialog::setForm(FormDesigner *d)
{
    if (form_) {
        form_->disconnect(timer_);
    }
    form_ = d;
    if (d) {
        connect(d, &FormDesigner::formChanged, timer_, qOverload<>(&QTimer::start));
        connect(d, &QObject::destroyed, timer_, &QTimer::stop); // closed: the pictures stay
    }
    draw();
}

void ScreensDialog::draw()
{
    timer_->stop();
    Manifest m;
    QString err;
    bool any = Manifest::load(project_.path("manifest.json"), &m, &err) && m.anyScreen;
    issues_->clear();
    app_->setVisible(form_ != nullptr);
    if (form_) {
        what_->setText(tr("%1, as it is now").arg("forms/" + form_->formName() + ".form"));
        const QStringList list = form_->form().problems() + screenIssues(form_->form(), any);
        for (const QString &s : list) {
            new QListWidgetItem(Theme::icon(Theme::Warning), s, issues_);
        }
        if (list.isEmpty()) {
            new QListWidgetItem(Theme::icon(Theme::Check), tr("No problems found."), issues_);
        }
    } else {
        what_->setText(tr("%1: its first screen").arg(project_.name));
    }
    issues_->setVisible(form_ != nullptr);
    note_->setText(
        any ? tr("This app uses the whole app area of a bigger screen.")
            : tr("This app keeps to 240 × 240 on a bigger screen. Project Settings can give it "
                 "the whole area (\"screen\": \"any\"); its controls should then follow the "
                 "edges."));
    for (QLabel *e : errors_) {
        e->hide();
    }
    if (form_) {
        drawer_->drawForm(form_->previewForm(), form_->formName(), project_);
    } else {
        drawer_->drawApp(project_);
    }
}

void ScreensDialog::showPicture(int i)
{
    const ScreenPicture &p = drawer_->pictures()[i];
    if (p.image.isNull()) {
        pictures_[i]->setPixmap(QPixmap());
        pictures_[i]->setText(tr("Not drawn"));
    } else {
        pictures_[i]->setPixmap(QPixmap::fromImage(p.image));
    }
    errors_[i]->setText(p.error);
    errors_[i]->setVisible(!p.error.isEmpty());
}
