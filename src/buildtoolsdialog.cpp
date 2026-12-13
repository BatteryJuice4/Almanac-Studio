// buildtoolsdialog.cpp — see buildtoolsdialog.h.
#include "buildtoolsdialog.h"

#include <QApplication>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>

#include "buildtools.h"
#include "theme.h"

BuildToolsDialog::BuildToolsDialog(QWidget *parent)
    : QDialog(parent), check_(new BuildToolsCheck(this))
{
    setWindowTitle(tr("Build Tools"));
    auto *intro =
        new QLabel(tr("Lua apps need nothing more. C and Rust apps are built with these tools, "
                      "which Studio finds on your PATH (and in ~/.cargo/bin for Rust). Optional "
                      "ones add speed or code help."),
                   this);
    intro->setWordWrap(true);
    rows_ = new QWidget;
    grid_ = new QGridLayout(rows_);
    grid_->setHorizontalSpacing(10);
    grid_->setVerticalSpacing(8);
    grid_->setColumnStretch(1, 1);
    auto *scroll = new QScrollArea(this);
    scroll->setWidget(rows_);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    summary_ = new QLabel(this);
    auto *box = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton *again = box->addButton(tr("Check &Again"), QDialogButtonBox::ActionRole);
    again->setToolTip(tr("After installing something"));
    connect(again, &QPushButton::clicked, check_, &BuildToolsCheck::start);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *lay = new QVBoxLayout(this);
    lay->addWidget(intro);
    lay->addWidget(scroll, 1);
    lay->addWidget(summary_);
    lay->addWidget(box);
    connect(check_, &BuildToolsCheck::checked, this, &BuildToolsDialog::showRows);
    connect(check_, &BuildToolsCheck::done, this, &BuildToolsDialog::showRows);
    resize(760, 600);
    check_->start();
    showRows();
}

void BuildToolsDialog::showRows()
{
    while (QLayoutItem *it = grid_->takeAt(0)) {
        delete it->widget();
        delete it;
    }
    const QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    int row = 0;
    for (const BuildTool &t : check_->tools()) {
        const bool good = t.checked && t.found && t.problem.isEmpty();
        auto *icon = new QLabel;
        icon->setPixmap((!t.checked              ? Theme::icon(Theme::Continue)
                         : good                  ? Theme::icon(Theme::Check)
                         : t.optional || t.found ? Theme::icon(Theme::Warning)
                                                 : Theme::icon(Theme::Problem))
                            .pixmap(16, 16));
        icon->setAlignment(Qt::AlignTop | Qt::AlignHCenter);
        QString head = QString("<b>%1</b>%2 &mdash; %3")
                           .arg(t.name.toHtmlEscaped(), t.optional ? tr(" (optional)") : QString(),
                                t.purpose.toHtmlEscaped());
        QString state;
        if (!t.checked) {
            state = tr("checking...");
        } else if (good) {
            state = t.version.toHtmlEscaped() +
                    (t.program.isEmpty() || t.key == "cargo-pda" || t.key.startsWith("target")
                         ? QString()
                         : QString(" &nbsp;<span style='opacity:0.7'>%1</span>")
                               .arg(t.program.toHtmlEscaped()));
        } else {
            state = QString("<span style='color:%1'>%2</span>")
                        .arg((t.optional || t.found ? Theme::warningColor() : Theme::errorColor())
                                 .name(),
                             (t.problem.isEmpty() ? tr("not found") : t.problem).toHtmlEscaped());
        }
        auto *text = new QLabel(head + "<br>" + state);
        text->setWordWrap(true);
        text->setTextInteractionFlags(Qt::TextSelectableByMouse);
        grid_->addWidget(icon, row, 0);
        grid_->addWidget(text, row, 1, 1, 2);
        row++;
        if (t.checked && !good && !t.note.isEmpty()) {
            auto *note = new QLabel(t.note);
            note->setWordWrap(true);
            grid_->addWidget(note, row, 1, 1, 2);
            row++;
        }
        if (t.checked && !good && !t.install.isEmpty()) { // how to get it
            auto *how = new QLabel(t.install);
            how->setFont(mono);
            how->setWordWrap(true);
            how->setTextInteractionFlags(Qt::TextSelectableByMouse);
            how->setStyleSheet(
                "padding: 3px 6px; border-radius: 3px; background: palette(alternate-base);");
            auto *copy = new QToolButton;
            copy->setText(tr("Copy"));
            copy->setToolTip(
                tr("Copy the command, to paste in a terminal (the Terminal tab is one)"));
            const QString cmd = t.install;
            connect(copy, &QToolButton::clicked, this,
                    [cmd]() { QApplication::clipboard()->setText(cmd); });
            grid_->addWidget(how, row, 1);
            grid_->addWidget(copy, row, 2, Qt::AlignTop);
            row++;
        }
    }
    grid_->setRowStretch(row, 1);
    if (check_->isRunning()) {
        summary_->setText(tr("Checking..."));
    } else {
        int n = check_->missing();
        summary_->setText(n == 0   ? tr("Everything C and Rust apps need is here.")
                          : n == 1 ? tr("1 tool is missing.")
                                   : tr("%1 tools are missing.").arg(n));
    }
}
