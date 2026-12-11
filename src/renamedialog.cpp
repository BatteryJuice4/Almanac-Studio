// renamedialog.cpp — see renamedialog.h.
#include "renamedialog.h"

#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSet>
#include <QTreeWidget>
#include <QVBoxLayout>

RenameDialog::RenameDialog(const QString &name, const QString &what, const QList<CodePlace> &places,
                           bool choose,
                           std::function<QString(const QString &, const QList<CodePlace> &)> check,
                           QWidget *parent)
    : QDialog(parent), was_(name), all_(places), check_(std::move(check))
{
    setWindowTitle(tr("Rename"));
    edit_ = new QLineEdit(name);
    edit_->selectAll();
    list_ = new QTreeWidget;
    list_->setHeaderHidden(true);
    list_->setColumnCount(2);
    list_->setRootIsDecorated(true);
    QTreeWidgetItem *file = nullptr;
    for (int i = 0; i < all_.size(); i++) {
        const CodePlace &p = all_[i];
        if (!file || file->text(0) != p.rel) {
            file = new QTreeWidgetItem(list_, {p.rel});
            file->setFirstColumnSpanned(true);
            file->setExpanded(true);
        }
        auto *it = new QTreeWidgetItem(file, {tr("Line %1").arg(p.line), p.lineText.trimmed()});
        it->setData(0, Qt::UserRole, i);
        it->setFont(1, QFontDatabase::systemFont(QFontDatabase::FixedFont));
        if (choose) {
            it->setCheckState(0, p.sure ? Qt::Checked : Qt::Unchecked);
        }
        if (!p.sure) {
            it->setToolTip(
                0, tr("This may be another field of the same name: tick it if it is the same one"));
        }
    }
    list_->resizeColumnToContents(0);
    count_ = new QLabel;
    why_ = new QLabel;
    why_->setWordWrap(true);
    note_ = new QLabel;
    note_->setWordWrap(true);
    note_->hide();
    auto *box = new QDialogButtonBox(QDialogButtonBox::Cancel);
    ok_ = box->addButton(tr("Rename"), QDialogButtonBox::AcceptRole);
    ok_->setDefault(true);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(edit_, &QLineEdit::textChanged, this, &RenameDialog::update);
    connect(list_, &QTreeWidget::itemChanged, this, &RenameDialog::update);

    auto *form = new QFormLayout;
    form->addRow(what + ":", new QLabel(name));
    form->addRow(tr("New name:"), edit_);
    auto *l = new QVBoxLayout(this);
    l->addLayout(form);
    l->addWidget(count_);
    l->addWidget(list_, 1);
    l->addWidget(note_);
    l->addWidget(why_);
    l->addWidget(box);
    resize(560, 420);
    edit_->setFocus();
    update();
}

QString RenameDialog::name() const
{
    return edit_->text().trimmed();
}

QList<CodePlace> RenameDialog::places() const
{
    QList<CodePlace> out;
    for (int f = 0; f < list_->topLevelItemCount(); f++) {
        for (int i = 0; i < list_->topLevelItem(f)->childCount(); i++) {
            const QTreeWidgetItem *it = list_->topLevelItem(f)->child(i);
            if (!it->data(0, Qt::CheckStateRole).isValid() || it->checkState(0) == Qt::Checked) {
                out << all_[it->data(0, Qt::UserRole).toInt()];
            }
        }
    }
    return out;
}

void RenameDialog::setNote(const QString &text)
{
    note_->setText(text);
    note_->setVisible(!text.isEmpty());
}

void RenameDialog::update()
{
    const QList<CodePlace> chosen = places();
    QSet<QString> files;
    for (const CodePlace &p : chosen) {
        files << p.rel;
    }
    count_->setText(
        tr("%1 of %2 places, in %3 files").arg(chosen.size()).arg(all_.size()).arg(files.size()));
    const bool same = name() == was_;
    const QString why = same || chosen.isEmpty() ? QString() : check_(name(), chosen);
    why_->setText(why);
    why_->setVisible(!why.isEmpty());
    ok_->setEnabled(!same && !chosen.isEmpty() && why.isEmpty());
}
