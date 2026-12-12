// pluginsdialog.cpp — see pluginsdialog.h.
#include "pluginsdialog.h"

#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QTabWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include "pluginbrowse.h"
#include "plugins.h"
#include "pluginstore.h"

namespace
{
QString permissionList(const QStringList &permissions)
{
    QString s = "<ul>";
    for (const QString &p : permissions) {
        s += "<li>" + pluginPermissionText(p).toHtmlEscaped() + "</li>";
    }
    return s + "</ul>";
}
} // namespace

PluginsDialog::PluginsDialog(Plugins *plugins, QWidget *parent) : QDialog(parent), plugins_(plugins)
{
    setWindowTitle(tr("Manage Plugins"));
    store_ = new PluginStore(plugins->root(), plugins, this);
    list_ = new QListWidget(this);
    list_->setObjectName("plugins");
    auto *right = new QWidget;
    title_ = new QLabel(right);
    QFont f = title_->font();
    f.setPointSizeF(f.pointSizeF() * 1.3);
    f.setBold(true);
    title_->setFont(f);
    title_->setTextFormat(Qt::PlainText);
    title_->setWordWrap(true);
    text_ = new QLabel;
    text_->setObjectName("details");
    text_->setWordWrap(true);
    text_->setTextFormat(Qt::RichText);
    text_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    text_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *scroll = new QScrollArea(right);
    scroll->setWidget(text_);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->viewport()->setAutoFillBackground(false); // the tab's own shows
    text_->setAutoFillBackground(false);
    onOff_ = new QPushButton(right);
    onOff_->setObjectName("onoff");
    reload_ = new QPushButton(tr("&Reload"), right);
    reload_->setToolTip(tr("Start it again from its files, after changing them"));
    update_ = new QPushButton(right);
    update_->setObjectName("update");
    remove_ = new QPushButton(tr("Re&move"), right);
    remove_->setToolTip(tr("Its folder goes to the trash; its settings are kept"));
    auto *row = new QHBoxLayout;
    row->addWidget(onOff_);
    row->addWidget(reload_);
    row->addWidget(update_);
    row->addStretch();
    row->addWidget(remove_);
    auto *rl = new QVBoxLayout(right);
    rl->addWidget(title_);
    rl->addWidget(scroll, 1);
    rl->addLayout(row);
    auto *split = new QSplitter(this);
    split->addWidget(list_);
    split->addWidget(right);
    split->setStretchFactor(1, 1);
    split->setSizes({230, 470});

    auto *box = new QDialogButtonBox(QDialogButtonBox::Close, this);
    QPushButton *inst = box->addButton(tr("&Install from Folder..."), QDialogButtonBox::ActionRole);
    QPushButton *open = box->addButton(tr("&Open Plugins Folder"), QDialogButtonBox::ActionRole);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *lay = new QVBoxLayout(this);
    browse_ = new PluginBrowse(plugins_, store_, this);
    tabs_ = new QTabWidget(this);
    tabs_->addTab(split, tr("Installed"));
    tabs_->addTab(browse_, tr("Browse"));
    lay->addWidget(tabs_, 1);
    lay->addWidget(box);
    resize(780, 520);
    connect(store_, &PluginStore::changed, this, &PluginsDialog::fill);
    connect(update_, &QPushButton::clicked, this, [this]() {
        if (const PluginInfo *p = current()) {
            const QString id = p->id;
            tabs_->setCurrentWidget(browse_);
            browse_->update(id);
        }
    });
    if (!store_->shops().isEmpty()) {
        QTimer::singleShot(0, store_, &PluginStore::refresh);
    }

    connect(list_, &QListWidget::currentRowChanged, this, &PluginsDialog::showPlugin);
    connect(plugins_, &Plugins::changed, this, &PluginsDialog::fill);
    connect(open, &QPushButton::clicked, this,
            [this]() { QDesktopServices::openUrl(QUrl::fromLocalFile(plugins_->folder())); });
    connect(inst, &QPushButton::clicked, this, [this]() {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("The Plugin's Folder"));
        if (!dir.isEmpty()) {
            installFolder(plugins_, dir, this);
        }
    });
    connect(onOff_, &QPushButton::clicked, this, [this]() {
        if (const PluginInfo *p = current()) {
            const QString id = p->id;
            if (plugins_->isOn(id) && plugins_->toApprove(*p).isEmpty()) {
                plugins_->turnOff(id);
            } else {
                askAndTurnOn(plugins_, id, this);
            }
        }
    });
    connect(reload_, &QPushButton::clicked, this, [this]() {
        if (const PluginInfo *p = current()) {
            plugins_->reload(QString(p->id));
        }
    });
    connect(remove_, &QPushButton::clicked, this, [this]() {
        const PluginInfo *p = current();
        if (!p) {
            return;
        }
        const QString id = p->id;
        if (QMessageBox::question(this, tr("Remove Plugin"),
                                  tr("Move %1 to the trash?").arg(p->name)) == QMessageBox::Yes) {
            const QString err = plugins_->remove(id);
            if (!err.isEmpty()) {
                QMessageBox::warning(this, tr("Remove Plugin"), err);
            }
        }
    });
    fill();
}

const PluginInfo *PluginsDialog::current() const
{
    const int r = list_->currentRow();
    return r >= 0 && r < plugins_->list().size() ? &plugins_->list()[r] : nullptr;
}

void PluginsDialog::select(const QString &id)
{
    for (int i = 0; i < plugins_->list().size(); i++) {
        if (plugins_->list()[i].id == id) {
            list_->setCurrentRow(i);
            return;
        }
    }
}

void PluginsDialog::fill()
{
    const QString was =
        list_->currentItem() ? list_->currentItem()->data(Qt::UserRole).toString() : QString();
    list_->blockSignals(true);
    list_->clear();
    int row = 0;
    for (const PluginInfo &p : plugins_->list()) {
        const QString state = p.trial && plugins_->isRunning(p.id) ? tr("being made, runs until you stop it")
                              : !p.error.isEmpty()                  ? tr("can't run")
                              : store_->updateFor(p.id)           ? tr("update to %1").arg(store_->updateFor(p.id)->newest.version)
                              : plugins_->isRunning(p.id)         ? tr("on")
                              : !plugins_->isOn(p.id)             ? tr("off")
                              : !plugins_->toApprove(p).isEmpty() ? tr("asks for more")
                                                                  : tr("failed to start");
        auto *it = new QListWidgetItem(p.name + "\n" + state, list_);
        it->setData(Qt::UserRole, p.dir);
        if (p.dir == was) {
            row = list_->count() - 1;
        }
    }
    list_->blockSignals(false);
    list_->setCurrentRow(list_->count() ? row : -1);
    showPlugin(list_->currentRow());
}

void PluginsDialog::showPlugin(int)
{
    const PluginInfo *p = current();
    const bool good = p && p->error.isEmpty();
    onOff_->setVisible(p);
    reload_->setVisible(p);
    remove_->setVisible(p);
    const PluginOffer *newer = good && !p->trial ? store_->updateFor(p->id) : nullptr;
    update_->setVisible(newer);
    if (newer) {
        update_->setText(tr("&Update to %1").arg(newer->newest.version));
    }
    onOff_->setEnabled(good);
    reload_->setEnabled(good && plugins_->isOn(p->id));
    remove_->setEnabled(good && !p->trial);
    if (!p) {
        title_->setText(tr("No Plugins Yet"));
        text_->setText(
            tr("<p>Plugins add commands to Almanac Studio. A plugin is a folder: drop it on "
               "Studio's window, choose Install from Folder, or look for one under Browse.</p>"));
        return;
    }
    title_->setText(p->name);
    QString s;
    if (!p->error.isEmpty()) {
        s += "<p><b>" + tr("It can't run.") + "</b> " + p->error.toHtmlEscaped() + "</p>";
    }
    QStringList about;
    if (!p->version.isEmpty()) {
        about << tr("Version %1").arg(p->version);
    }
    if (!p->author.isEmpty()) {
        about << tr("by %1").arg(p->author);
    }
    if (!p->licence.isEmpty()) {
        about << p->licence;
    }
    s += "<p>" + about.join(", ").toHtmlEscaped() + "</p><p>" + p->description.toHtmlEscaped() +
         "</p>";
    if (good) {
        s += p->permissions.isEmpty()
                 ? "<p>" + tr("It asks for nothing beyond its own commands and settings.") + "</p>"
                 : "<p>" + tr("It asks to:") + "</p>" + permissionList(p->permissions);
        if (const PluginHost *h = plugins_->host(p->id); h && !h->commands().isEmpty()) {
            s += "<p>" + tr("Its commands:") + "</p><ul>";
            for (const PluginCommand &c : h->commands()) {
                s += "<li>" + c.title.toHtmlEscaped() + "</li>";
            }
            s += "</ul>";
        }
        if (plugins_->isOn(p->id) && !plugins_->isRunning(p->id)) {
            s += "<p><b>" +
                 (plugins_->toApprove(*p).isEmpty()
                      ? tr("It failed to start: see the Output tab.")
                      : tr("This version asks for more than you agreed to, so it waits.")) +
                 "</b></p>";
        }
    }
    if (!p->trial && !p->id.isEmpty()) {
        const QString from = plugins_->origin(p->id);
        const PluginShop *shop = store_->shop(from);
        s += "<p>" + (from.isEmpty() ? tr("Not from a store: it gets no updates.")
                      : shop         ? tr("From %1.").arg(shop->name.toHtmlEscaped())
                                     : tr("From %1, which is no longer one of your stores: it gets no updates.")
                                           .arg(from.toHtmlEscaped())) +
             "</p>";
    }
    s += "<p>" + QDir::toNativeSeparators(p->dir).toHtmlEscaped() + "</p>";
    text_->setText(s);
    onOff_->setText(good && plugins_->isOn(p->id) && plugins_->toApprove(*p).isEmpty()
                        ? tr("&Turn Off")
                        : tr("&Turn On..."));
}

QString PluginsDialog::question(const PluginInfo &p, const QStringList &wants)
{
    QString s = "<p><b>" + tr("Turn on %1?").arg(p.name.toHtmlEscaped()) + "</b></p>";
    s += wants.isEmpty()
             ? "<p>" + tr("It asks for nothing beyond its own commands and settings.") + "</p>"
             : "<p>" + tr("It asks to:") + "</p>" + permissionList(wants);
    return s + "<p>" + tr("Only turn on plugins from people you trust.") + "</p>";
}

bool PluginsDialog::askAndTurnOn(Plugins *plugins, const QString &id, QWidget *parent)
{
    const PluginInfo *p = plugins->find(id);
    if (!p) {
        return false;
    }
    const PluginInfo asked = *p; // it may change while the question is open
    QMessageBox q(QMessageBox::Question, tr("Turn On Plugin"), question(asked, asked.permissions),
                  QMessageBox::Cancel, parent);
    q.setTextFormat(Qt::RichText);
    QPushButton *yes = q.addButton(tr("Turn On"), QMessageBox::AcceptRole);
    q.setDefaultButton(QMessageBox::Cancel);
    q.exec();
    const PluginInfo *now = plugins->find(id);
    if (q.clickedButton() != yes || !now || now->permissions != asked.permissions) {
        if (plugins->isNew(id)) {
            plugins->turnOff(id); // asked and answered: not announced as new again
        }
        return false;
    }
    plugins->turnOn(id);
    return true;
}

bool PluginsDialog::askAndTry(Plugins *plugins, const QString &dir, QWidget *parent)
{
    const PluginInfo p = PluginInfo::read(dir);
    const QStringList had = plugins->triedWith(p.dir);
    QStringList wants;
    for (const QString &perm : p.permissions) {
        if (!had.contains(perm)) {
            wants << perm;
        }
    }
    if (!wants.isEmpty()) {
        QMessageBox q(QMessageBox::Question, tr("Run Plugin"),
                      "<p><b>" + tr("Run %1 in this Studio?").arg(p.name.toHtmlEscaped()) + "</b></p><p>" +
                          tr("It asks to:") + "</p>" + permissionList(p.permissions) + "<p>" +
                          tr("It runs until you stop it, and again after each change. Studio asks once for this "
                             "folder, and again if the plugin asks for more.") +
                          "</p>",
                      QMessageBox::Cancel, parent);
        q.setTextFormat(Qt::RichText);
        QPushButton *yes = q.addButton(tr("Run"), QMessageBox::AcceptRole);
        q.setDefaultButton(QMessageBox::Cancel);
        q.exec();
        if (q.clickedButton() != yes) {
            return false;
        }
    }
    plugins->tryOut(dir, p.permissions);
    return plugins->isRunning(p.id);
}

bool PluginsDialog::installFolder(Plugins *plugins, const QString &dir, QWidget *parent, const QString &from)
{
    const PluginInfo p = PluginInfo::read(dir);
    const PluginInfo *old = p.id.isEmpty() ? nullptr : plugins->find(p.id);
    const bool update = old && !from.isEmpty() && plugins->origin(p.id) == from;
    if (old && !update && p.error.isEmpty() && QDir(old->dir) != QDir(dir) &&
        QMessageBox::question(parent, tr("Install Plugin"),
                              tr("%1 %2 is installed. Replace it with version %3?")
                                  .arg(old->name, old->version, p.version)) != QMessageBox::Yes) {
        return false;
    }
    QString id;
    const QString err = plugins->install(dir, &id, from);
    if (!err.isEmpty()) {
        QMessageBox::warning(parent, tr("Install Plugin"),
                             tr("%1 can't be installed.").arg(p.name) + "\n\n" + err);
        return false;
    }
    const PluginInfo *now = plugins->find(id);
    // an update of one the user turned off stays off
    if (now && !(update && !plugins->isOn(id)) && (!plugins->isOn(id) || !plugins->toApprove(*now).isEmpty())) {
        askAndTurnOn(plugins, id, parent);
    }
    return true;
}
