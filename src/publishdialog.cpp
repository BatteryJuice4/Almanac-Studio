#include "publishdialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QVBoxLayout>

#include "project.h"
#include "storeclient.h"

static QString tokenKey(const QString &store)
{
    return "store/token/" + QString::fromLatin1(store.toUtf8().toBase64(QByteArray::Base64UrlEncoding));
}

PublishDialog::PublishDialog(const Project &p, const QString &version, QWidget *parent)
    : QDialog(parent), notesPath_(storeNotesPath(p)), changesPath_(storeChangesPath(p, version)),
      client_(new StoreClient(this))
{
    setWindowTitle(tr("Publish to Store"));
    auto *lay = new QVBoxLayout(this);
    auto *intro = new QLabel(
        (p.plugin ? tr("Publishes the plugin <b>%1 %2</b> (<code>%3</code>) to an Almanac store, "
                       "for everyone who uses Almanac Studio. It is in the store straight away. "
                       "Its page shows the \"description\" from plugin.json and README.md. The "
                       "first account to publish a plugin's id owns it, and each new version "
                       "needs a higher \"version\" in plugin.json.")
                  : tr("Publishes <b>%1 %2</b> (<code>%3</code>) to an Almanac app store. It is checked "
           "as a device checks it, and is in the store straight away. The first account to "
           "publish an app's id owns it, and each new version needs a higher version in App "
           "Details."))
            .arg(p.name.toHtmlEscaped(), version.toHtmlEscaped(), p.id),
        this);
    intro->setWordWrap(true);
    lay->addWidget(intro);

    auto *form = new QFormLayout;
    store_ = new QComboBox(this);
    store_->setEditable(true);
    store_->addItems(QSettings().value("store/addresses").toStringList());
    store_->setCurrentText(QSettings().value("store/last").toString());
    store_->lineEdit()->setPlaceholderText(tr("The store's address, such as store.example"));
    form->addRow(tr("&Store:"), store_);
    token_ = new QLineEdit(this);
    token_->setEchoMode(QLineEdit::Password);
    token_->setPlaceholderText(tr("alm_... (made on the store's website, under your account)"));
    checkBtn_ = new QPushButton(tr("C&heck"), this);
    auto *row = new QHBoxLayout;
    row->addWidget(token_, 1);
    row->addWidget(checkBtn_);
    auto *tokenLabel = new QLabel(tr("API &token:"), this);
    tokenLabel->setBuddy(token_);
    form->addRow(tokenLabel, row);
    remember_ = new QCheckBox(tr("&Remember the token on this computer (in Studio's settings)"), this);
    form->addRow(QString(), remember_);
    who_ = new QLabel(this);
    who_->setWordWrap(true);
    form->addRow(QString(), who_);
    lay->addLayout(form);

    auto *nl = new QLabel(tr("&Notes for the store (kept in %1): the first paragraph is the "
                             "summary, up to 100 characters; the rest is the description, in "
                             "Markdown. Left empty, the last version's are kept.")
                              .arg(QFileInfo(notesPath_).fileName()),
                          this);
    nl->setWordWrap(true);
    lay->addWidget(nl);
    notes_ = new QPlainTextEdit(this);
    nl->setBuddy(notes_);
    QFile f(notesPath_);
    if (f.open(QIODevice::ReadOnly)) {
        notes_->setPlainText(QString::fromUtf8(f.readAll()));
    }
    lay->addWidget(notes_, 2);
    if (p.plugin) { // plugin.json and README.md say it
        nl->hide();
        notes_->hide();
        notes_->clear();
        notesPath_.clear();
    }

    auto *cl = new QLabel(tr("&What's new in %1 (kept in %2; Markdown, up to 2,000 bytes; may "
                             "be empty). The store shows it with the update.")
                              .arg(version.toHtmlEscaped(), QFileInfo(changesPath_).fileName()),
                          this);
    cl->setWordWrap(true);
    lay->addWidget(cl);
    changes_ = new QPlainTextEdit(this);
    cl->setBuddy(changes_);
    QFile cf(changesPath_);
    if (cf.open(QIODevice::ReadOnly)) {
        changes_->setPlainText(QString::fromUtf8(cf.readAll()));
    }
    lay->addWidget(changes_, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    buttons->addButton(tr("&Publish"), QDialogButtonBox::AcceptRole);
    lay->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &PublishDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(checkBtn_, &QPushButton::clicked, this, &PublishDialog::check);
    connect(store_, &QComboBox::currentTextChanged, this, &PublishDialog::tokenChanged);
    connect(client_, &StoreClient::whoamiDone, this,
            [this](bool ok, const QString &author, const QString &storeName, const QString &error) {
                checkBtn_->setEnabled(true);
                who_->setText(ok ? tr("Publishes as <b>%1</b> to %2.")
                                       .arg(author.toHtmlEscaped(), storeName.toHtmlEscaped())
                                 : error.toHtmlEscaped());
            });
    tokenChanged();
    resize(560, p.plugin ? 440 : 640);
}

void PublishDialog::tokenChanged()
{
    QString s = store();
    QString saved = s.isEmpty() ? QString() : QSettings().value(tokenKey(s)).toString();
    token_->setText(saved);
    remember_->setChecked(!saved.isEmpty());
    who_->clear();
}

QString PublishDialog::store() const
{
    return StoreAddress::normalize(store_->currentText());
}

QString PublishDialog::token() const
{
    return token_->text().trimmed();
}

QString PublishDialog::notes() const
{
    return notes_->toPlainText();
}

QString PublishDialog::changes() const
{
    return changes_->toPlainText();
}

// Writes a text file beside the project, unless it would be a new empty one.
static bool saveText(const QString &path, const QString &text, QString *error)
{
    if (text.trimmed().isEmpty() && !QFile::exists(path)) {
        return true;
    }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(text.toUtf8()) < 0 || !f.commit()) {
        *error = QObject::tr("Could not save %1.").arg(path);
        return false;
    }
    return true;
}

void PublishDialog::check()
{
    if (store().isEmpty() || token().isEmpty()) {
        who_->setText(tr("Type the store's address and a token first."));
        return;
    }
    checkBtn_->setEnabled(false);
    who_->setText(tr("Asking the store..."));
    client_->whoami(store(), token());
}

bool PublishDialog::saveChoices(QString *error)
{
    QSettings s;
    QString st = store();
    QStringList list = s.value("store/addresses").toStringList();
    list.removeAll(st);
    list.prepend(st);
    s.setValue("store/addresses", list.mid(0, 10));
    s.setValue("store/last", st);
    if (remember_->isChecked()) {
        s.setValue(tokenKey(st), token());
    } else {
        s.remove(tokenKey(st));
    }
    return (notesPath_.isEmpty() || saveText(notesPath_, notes(), error)) && saveText(changesPath_, changes(), error);
}

void PublishDialog::accept()
{
    if (store().isEmpty()) {
        QMessageBox::warning(this, windowTitle(), tr("Type the store's address."));
        return;
    }
    if (token().isEmpty()) {
        QMessageBox::warning(this, windowTitle(),
                             tr("Type an API token. Make one on the store's website: sign in, "
                                "then Your account > Make a token."));
        return;
    }
    QString err;
    if (!saveChoices(&err)) {
        QMessageBox::warning(this, windowTitle(), err);
        return;
    }
    QDialog::accept();
}
