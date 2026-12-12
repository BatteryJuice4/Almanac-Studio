// pluginbrowse.cpp — see pluginbrowse.h.
#include "pluginbrowse.h"

#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSplitter>
#include <QTextBrowser>
#include <QTextDocument>
#include <QUrl>
#include <QVBoxLayout>

#include "plugins.h"
#include "pluginsdialog.h"

extern "C" {
#include "os/store.h"
}

namespace
{
// A plugin's page is its author's text: it shows nothing from this computer or the web, and
// only web and mail links open.
class PageView : public QTextBrowser
{
  public:
    explicit PageView(QWidget *parent) : QTextBrowser(parent)
    {
        setOpenLinks(false);
        connect(this, &QTextBrowser::anchorClicked, this, [](const QUrl &u) {
            if (u.scheme() == "https" || u.scheme() == "http" || u.scheme() == "mailto") {
                QDesktopServices::openUrl(u);
            }
        });
    }
    QVariant loadResource(int, const QUrl &) override
    {
        return QByteArray(); // (not "nothing": the document would look for it itself)
    }
};

QString markdownHtml(const QString &text)
{
    QTextDocument d;
    d.setMarkdown(text, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub) |
                            QTextDocument::MarkdownNoHTML);
    return d.toHtml();
}

QString bodyOf(const QString &html) // toHtml()'s own page, without its head
{
    const qsizetype a = html.indexOf("<body"), b = html.indexOf('>', a), c = html.lastIndexOf("</body>");
    return a < 0 || c < b ? QString() : html.mid(b + 1, c - b - 1);
}
} // namespace

PluginBrowse::PluginBrowse(Plugins *plugins, PluginStore *store, QWidget *parent)
    : QWidget(parent), plugins_(plugins), store_(store)
{
    find_ = new QLineEdit(this);
    find_->setObjectName("find");
    find_->setPlaceholderText(tr("Search plugins"));
    find_->setClearButtonEnabled(true);
    refresh_ = new QPushButton(tr("Re&fresh"), this);
    auto *shops = new QPushButton(tr("&Stores..."), this);
    shops->setObjectName("shops");
    auto *top = new QHBoxLayout;
    top->addWidget(find_, 1);
    top->addWidget(refresh_);
    top->addWidget(shops);

    list_ = new QListWidget(this);
    list_->setObjectName("offers");
    list_->setIconSize(QSize(24, 24));
    auto *right = new QWidget;
    icon_ = new QLabel(right);
    title_ = new QLabel(right);
    QFont f = title_->font();
    f.setPointSizeF(f.pointSizeF() * 1.3);
    f.setBold(true);
    title_->setFont(f);
    title_->setTextFormat(Qt::PlainText);
    title_->setWordWrap(true);
    auto *head = new QHBoxLayout;
    head->addWidget(icon_);
    head->addWidget(title_, 1);
    about_ = new QLabel(right);
    about_->setWordWrap(true);
    about_->setTextFormat(Qt::PlainText);
    versions_ = new QComboBox(right);
    versions_->setObjectName("versions");
    versions_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    install_ = new QPushButton(right);
    install_->setObjectName("install");
    auto *row = new QHBoxLayout;
    row->addWidget(versions_);
    row->addWidget(install_);
    row->addStretch();
    text_ = new PageView(right);
    text_->setObjectName("page");
    auto *rl = new QVBoxLayout(right);
    rl->addLayout(head);
    rl->addWidget(about_);
    rl->addLayout(row);
    rl->addWidget(text_, 1);
    auto *split = new QSplitter(this);
    split->addWidget(list_);
    split->addWidget(right);
    split->setStretchFactor(1, 1);
    split->setSizes({250, 450});

    status_ = new QLabel(this);
    status_->setObjectName("status");
    status_->setWordWrap(true);
    status_->setTextFormat(Qt::PlainText);
    updateAll_ = new QPushButton(tr("&Update All"), this);
    updateAll_->setObjectName("updateall");
    auto *bottom = new QHBoxLayout;
    bottom->addWidget(status_, 1);
    bottom->addWidget(updateAll_);

    auto *lay = new QVBoxLayout(this);
    lay->addLayout(top);
    lay->addWidget(split, 1);
    lay->addLayout(bottom);

    connect(find_, &QLineEdit::textChanged, this, &PluginBrowse::fill);
    connect(list_, &QListWidget::currentRowChanged, this, &PluginBrowse::showOffer);
    connect(versions_, &QComboBox::currentIndexChanged, this, &PluginBrowse::showPage);
    connect(shops, &QPushButton::clicked, this, &PluginBrowse::editShops);
    connect(updateAll_, &QPushButton::clicked, this, &PluginBrowse::updateAll);
    connect(refresh_, &QPushButton::clicked, this, [this]() {
        say(tr("Fetching the stores' lists..."));
        store_->refresh();
        fill();
    });
    connect(install_, &QPushButton::clicked, this, [this]() {
        const PluginOffer *o = current();
        const PluginPage page = o ? pages_.value(key(*o)) : PluginPage();
        const int i = versions_->currentIndex();
        if (o) {
            install(PluginOffer(*o), i >= 0 && i < page.versions.size() ? page.versions[i] : o->newest);
        }
    });
    connect(plugins_, &Plugins::changed, this, &PluginBrowse::fill);
    connect(store_, &PluginStore::changed, this, [this]() {
        pages_.clear(); // the lists may name other ones now
        fill();
    });
    connect(store_, &PluginStore::refreshed, this, [this](const QStringList &errors) {
        say(errors.join('\n'));
        fill();
    });
    connect(store_, &PluginStore::pageReady, this,
            [this](const QString &shop, const QString &id, const PluginPage &page, const QString &error) {
                pages_[shop + '\n' + id] = page;
                const PluginOffer *o = current();
                if (o && o->shop == shop && o->id == id) {
                    showVersions();
                }
                if (!error.isEmpty()) {
                    say(error);
                }
            });
    connect(store_, &PluginStore::iconReady, this, [this](const QString &shop, const QString &id, const QPixmap &icon) {
        icons_[shop + '\n' + id] = icon;
        for (int i = 0; i < list_->count(); i++) {
            if (list_->item(i)->data(Qt::UserRole).toString() == shop + '\n' + id) {
                list_->item(i)->setIcon(icon);
            }
        }
        const PluginOffer *o = current();
        if (o && o->shop == shop && o->id == id) {
            icon_->setPixmap(icon.scaled(48, 48, Qt::KeepAspectRatio));
        }
    });
    connect(store_, &PluginStore::downloaded, this, [this](const PluginOffer &o, const QString &dir, const QString &error) {
        busy_ = false;
        bool ok = false;
        if (!error.isEmpty()) {
            failed_ << o.name + ": " + error;
        } else {
            ok = PluginsDialog::installFolder(plugins_, dir, this, o.shop);
            updated_ += ok;
        }
        const bool one = !all_; // Update All says it itself
        next();
        if (one) {
            say(!failed_.isEmpty() ? failed_.join('\n') : ok ? tr("%1 is installed.").arg(o.name) : QString());
        }
        fill();
    });
    connect(store_, &PluginStore::keyFetched, this, [this](const QString &url, const QByteArray &k, const QString &error) {
        if (url != adding_) {
            return;
        }
        adding_.clear();
        say(QString());
        if (!error.isEmpty()) {
            QMessageBox::warning(this, tr("Add Store"), url + "\n\n" + error);
            return;
        }
        const PluginShop *old = store_->shop(url);
        const bool other = old && old->key != k;
        QMessageBox q(other ? QMessageBox::Warning : QMessageBox::Question, tr("Add Store"),
                      (other ? "<p><b>" + tr("This store's key is not the one you trusted before.") + "</b></p>" : QString()) +
                          "<p>" + tr("The key of %1 has this fingerprint:").arg(url.toHtmlEscaped()) + "</p><p><code>" +
                          PluginStore::fingerprint(k) + "</code></p><p>" +
                          tr("Compare it with the one the store shows on its website. Studio then takes only lists "
                             "signed with this key.") +
                          "</p>",
                      QMessageBox::Cancel, this);
        q.setTextFormat(Qt::RichText);
        QPushButton *yes = q.addButton(tr("It Is the Same: Add"), QMessageBox::AcceptRole);
        q.setDefaultButton(QMessageBox::Cancel);
        q.exec();
        if (q.clickedButton() == yes) {
            store_->addShop({QUrl(url).host(), url, k});
            say(tr("Fetching the stores' lists..."));
            store_->refresh();
        }
    });
    fill();
}

void PluginBrowse::say(const QString &text)
{
    status_->setText(text);
}

const PluginOffer *PluginBrowse::current() const
{
    const QListWidgetItem *it = list_->currentItem();
    for (const PluginOffer &o : store_->offers()) {
        if (it && key(o) == it->data(Qt::UserRole).toString()) {
            return &o;
        }
    }
    return nullptr;
}

void PluginBrowse::select(const QString &id, const QString &shop)
{
    find_->clear();
    for (int i = 0; i < list_->count(); i++) {
        if (list_->item(i)->data(Qt::UserRole).toString() == shop + '\n' + id) {
            list_->setCurrentRow(i);
        }
    }
}

void PluginBrowse::fill()
{
    const QString was = list_->currentItem() ? list_->currentItem()->data(Qt::UserRole).toString() : QString();
    const QStringList words = find_->text().split(' ', Qt::SkipEmptyParts);
    list_->blockSignals(true);
    list_->clear();
    int row = 0, updates = 0;
    for (const PluginOffer &o : store_->offers()) {
        updates += store_->isUpdate(o);
        const QString all = o.name + ' ' + o.id + ' ' + o.author + ' ' + o.summary;
        if (std::any_of(words.begin(), words.end(), [&all](const QString &w) { return !all.contains(w, Qt::CaseInsensitive); })) {
            continue;
        }
        const PluginInfo *p = plugins_->find(o.id);
        const PluginShop *s = store_->shop(o.shop);
        const QString state = store_->isUpdate(o)                                  ? tr("update to %1").arg(o.newest.version)
                              : p && !p->trial && plugins_->origin(o.id) == o.shop ? tr("installed")
                              : PluginStore::tooNew(o.newest)                      ? tr("needs a newer Studio")
                                                                                   : o.author;
        auto *it = new QListWidgetItem(o.name + "\n" + state, list_);
        it->setData(Qt::UserRole, key(o));
        it->setToolTip(store_->shops().size() > 1 && s ? o.summary + "\n" + s->name : o.summary);
        if (icons_.contains(key(o))) {
            it->setIcon(icons_[key(o)]);
        }
        if (key(o) == was) {
            row = list_->count() - 1;
        }
    }
    list_->blockSignals(false);
    list_->setCurrentRow(list_->count() ? row : -1);
    updateAll_->setText(updates ? tr("&Update All (%1)").arg(updates) : tr("&Update All"));
    updateAll_->setEnabled(updates && !busy_);
    refresh_->setEnabled(!store_->shops().isEmpty() && !store_->refreshing());
    showOffer();
}

void PluginBrowse::showOffer()
{
    const PluginOffer *o = current();
    icon_->clear();
    versions_->setVisible(o);
    install_->setVisible(o);
    if (!o) {
        title_->setText(store_->shops().isEmpty()    ? tr("No Stores Yet")
                        : store_->offers().isEmpty() ? tr("No Plugins Here Yet")
                                                     : tr("Nothing Found"));
        about_->setText(store_->shops().isEmpty() ? tr("Plugins come from Almanac stores. Choose Stores... and add the "
                                                       "address of one you trust.")
                                                  : QString());
        text_->clear();
        return;
    }
    title_->setText(o->name);
    const PluginShop *s = store_->shop(o->shop);
    about_->setText(tr("By %1, from %2, %3").arg(o->author.isEmpty() ? tr("an unnamed author") : o->author,
                                                  s ? s->name : o->shop, o->newest.date));
    if (icons_.contains(key(*o))) {
        icon_->setPixmap(icons_[key(*o)].scaled(48, 48, Qt::KeepAspectRatio));
    } else {
        store_->fetchIcon(*o);
    }
    if (!pages_.contains(key(*o))) {
        PluginPage only;
        only.versions << o->newest;
        pages_[key(*o)] = only; // until the page is here
        store_->fetchPage(*o);
    }
    showVersions();
}

void PluginBrowse::showVersions()
{
    const PluginOffer *o = current();
    if (!o) {
        return;
    }
    const PluginInfo *p = plugins_->find(o->id);
    versions_->blockSignals(true);
    versions_->clear();
    for (const PluginVersion &v : pages_[key(*o)].versions) {
        const bool here = p && !p->trial && p->version == v.version && plugins_->origin(o->id) == o->shop;
        versions_->addItem(here                       ? tr("%1 (installed)").arg(v.version)
                           : PluginStore::tooNew(v)   ? tr("%1 (needs a newer Studio)").arg(v.version)
                           : versions_->count() == 0 ? tr("%1 (newest)").arg(v.version)
                                                      : v.version,
                           here);
    }
    versions_->blockSignals(false);
    showPage();
}

void PluginBrowse::showPage()
{
    const PluginOffer *o = current();
    const PluginPage page = o ? pages_.value(key(*o)) : PluginPage();
    const int i = versions_->currentIndex();
    if (!o || i < 0 || i >= page.versions.size()) {
        return;
    }
    const PluginVersion v = page.versions[i];
    const PluginInfo *p = plugins_->find(o->id);
    const bool ours = p && !p->trial && plugins_->origin(o->id) == o->shop;
    const bool here = versions_->currentData().toBool();
    install_->setText(busy_                      ? tr("Installing...")
                      : here                     ? tr("Installed")
                      : ours && i == 0           ? tr("&Update")
                      : ours                     ? tr("&Change to This")
                      : p && !p->trial           ? tr("&Replace Yours...")
                                                 : tr("&Install..."));
    install_->setEnabled(!busy_ && !here && !PluginStore::tooNew(v));
    QString s = "<p>" + o->summary.toHtmlEscaped() + "</p>";
    if (o->permissions.contains("helpers")) {
        s += "<p><b>" + tr("It starts its own programs on this computer. Studio can't hold them back: install it only "
                           "if you trust its author.") + "</b></p>";
    }
    if (o->permissions.isEmpty()) {
        s += "<p>" + tr("It asks for nothing beyond its own commands and settings.") + "</p>";
    } else {
        s += "<p>" + (i == 0 ? tr("It asks to:") : tr("Its newest version asks to:")) + "</p><ul>";
        for (const QString &perm : o->permissions) {
            const QString t = pluginPermissionText(perm);
            s += "<li>" + (t.isEmpty() ? perm : t).toHtmlEscaped() + "</li>";
        }
        s += "</ul>";
    }
    if (!v.changes.isEmpty()) {
        s += "<h3>" + tr("What's new in %1").arg(v.version) + "</h3>" + bodyOf(markdownHtml(v.changes));
    }
    if (!page.description.isEmpty()) {
        s += "<hr>" + bodyOf(markdownHtml(page.description));
    }
    text_->setHtml(s);
}

void PluginBrowse::install(const PluginOffer &o, const PluginVersion &v)
{
    if (busy_) {
        return;
    }
    if (!all_) {
        failed_.clear();
        updated_ = 0;
    }
    busy_ = true;
    say(tr("Fetching %1 %2...").arg(o.name, v.version));
    showPage();
    store_->download(o, v);
}

void PluginBrowse::update(const QString &id)
{
    if (const PluginOffer *o = store_->updateFor(id)) {
        select(id, o->shop);
        install(PluginOffer(*o), o->newest);
    }
}

void PluginBrowse::updateAll()
{
    if (busy_) {
        return;
    }
    toUpdate_.clear();
    failed_.clear();
    updated_ = 0;
    for (const PluginOffer &o : store_->offers()) {
        if (store_->isUpdate(o)) {
            toUpdate_ << o.id;
        }
    }
    all_ = !toUpdate_.isEmpty();
    next();
}

// The next of Update All's.
void PluginBrowse::next()
{
    while (!busy_ && !toUpdate_.isEmpty()) {
        if (const PluginOffer *o = store_->updateFor(toUpdate_.takeFirst())) {
            install(PluginOffer(*o), o->newest);
        }
    }
    if (!busy_ && all_) {
        all_ = false;
        say((QStringList{updated_ == 1 ? tr("1 plugin updated.") : tr("%1 plugins updated.").arg(updated_)} + failed_).join('\n'));
    }
}

void PluginBrowse::addShop(const QString &address)
{
    char url[STORE_URL_MAX];
    if (!store_source_url(address.trimmed().toUtf8().constData(), url, sizeof(url))) {
        QMessageBox::warning(this, tr("Add Store"), tr("That is not a store's address."));
        return;
    }
    adding_ = QString::fromUtf8(url);
    say(tr("Asking %1 for its key...").arg(adding_));
    store_->fetchKey(adding_);
}

void PluginBrowse::editShops()
{
    QDialog d(this);
    d.setWindowTitle(tr("Plugin Stores"));
    auto *lay = new QVBoxLayout(&d);
    auto *intro = new QLabel(tr("Studio shows the plugins of these stores. Each store signs its list with its own key, "
                                "which Studio keeps from when you added it."),
                             &d);
    intro->setWordWrap(true);
    auto *list = new QListWidget(&d);
    list->setObjectName("shoplist");
    for (const PluginShop &s : store_->shops()) {
        auto *it = new QListWidgetItem(s.name + "\n" + s.url + "\n" + PluginStore::fingerprint(s.key), list);
        it->setData(Qt::UserRole, s.url);
    }
    auto *box = new QDialogButtonBox(QDialogButtonBox::Close, &d);
    QPushButton *add = box->addButton(tr("&Add..."), QDialogButtonBox::ActionRole);
    QPushButton *remove = box->addButton(tr("&Remove"), QDialogButtonBox::ActionRole);
    remove->setEnabled(false);
    remove->setToolTip(tr("Its plugins stay installed, without updates"));
    lay->addWidget(intro);
    lay->addWidget(list, 1);
    lay->addWidget(box);
    d.resize(520, 320);
    connect(box, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    connect(list, &QListWidget::currentRowChanged, &d, [remove](int r) { remove->setEnabled(r >= 0); });
    connect(remove, &QPushButton::clicked, &d, [this, list]() {
        store_->removeShop(list->currentItem()->data(Qt::UserRole).toString());
        delete list->takeItem(list->currentRow());
    });
    QString address;
    connect(add, &QPushButton::clicked, &d, [this, &d, &address]() {
        bool ok = false;
        const QString t = QInputDialog::getText(&d, tr("Add Store"), tr("The store's address:"), QLineEdit::Normal,
                                                store_->shops().isEmpty() ? QSettings().value("store/last").toString() : QString(),
                                                &ok);
        if (ok && !t.trimmed().isEmpty()) {
            address = t;
            d.accept();
        }
    });
    d.exec();
    if (!address.isEmpty()) {
        addShop(address);
    }
}
