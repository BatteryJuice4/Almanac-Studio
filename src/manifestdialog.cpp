// manifestdialog.cpp — App Details.
#include "manifestdialog.h"
#include "theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QHeaderView>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>

ManifestDialog::ManifestDialog(const QString &path, const QString &id, QWidget *parent)
    : QDialog(parent), path_(path)
{
    setWindowTitle(tr("App Details"));
    QString err;
    if (QFileInfo::exists(path) && !Manifest::load(path, &base_, &err)) {
        QMessageBox::warning(parent, tr("App Details"),
                             tr("%1\nOpen manifest.json in the editor to fix it.").arg(err));
        loaded_ = false;
        return;
    }
    name_ = new QLineEdit(base_.name);
    name_->setPlaceholderText(id);
    name_->setToolTip(tr("Shown under the icon in the launcher, and in the title. About 8 "
                         "characters fit under an icon."));
    version_ = new QLineEdit(base_.version);
    author_ = new QLineEdit(base_.author);
    api_ = new QSpinBox;
    api_->setRange(1, qMax(Manifest::currentApi(), base_.api));
    api_->setValue(qMax(1, base_.api));
    api_->setToolTip(tr("The app API version the app needs. The device skips apps that need "
                        "a newer one. This OS has API %1.")
                         .arg(Manifest::currentApi()));

    // Categories: the standard ones (ticked if listed) plus the app's own, in order.
    cats_ = new QListWidget;
    QStringList names = base_.categories;
    for (const QString &s : Manifest::standardCategories()) {
        if (!names.contains(s)) {
            names << s;
        }
    }
    for (const QString &n : names) {
        auto *item = new QListWidgetItem(n, cats_);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsDragEnabled);
        item->setCheckState(base_.categories.contains(n) ? Qt::Checked : Qt::Unchecked);
    }
    cats_->setDragDropMode(QAbstractItemView::InternalMove);
    cats_->setToolTip(tr("Tick up to 4, best first (drag to reorder). The launcher files the "
                         "app under the first one the user has."));
    cats_->setMaximumHeight(170);
    custom_ = new QLineEdit;
    custom_->setPlaceholderText(tr("Your own category"));
    auto *add = new QPushButton(tr("Add"));
    add->setAutoDefault(false);
    connect(add, &QPushButton::clicked, this, [this]() {
        QString n = custom_->text().trimmed();
        if (n.isEmpty() || !cats_->findItems(n, Qt::MatchFixedString).isEmpty()) {
            return;
        }
        auto *item = new QListWidgetItem(n);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsDragEnabled);
        item->setCheckState(Qt::Checked);
        cats_->insertItem(0, item);
        custom_->clear();
        updateProblems();
    });
    connect(custom_, &QLineEdit::returnPressed, add, &QPushButton::click);
    auto *customRow = new QHBoxLayout;
    customRow->addWidget(custom_, 1);
    customRow->addWidget(add);

    anyScreen_ = new QCheckBox(tr("Lays itself out for any screen size"));
    anyScreen_->setChecked(base_.anyScreen);
    anyScreen_->setToolTip(tr("Tick if the app reads pda.screen() and places its controls "
                              "to fit: it then gets the whole app area of bigger screens. "
                              "Otherwise it always gets 240 × 240."));

    net_ = new QCheckBox(tr("Goes online (the device asks the user the first time)"));
    net_->setChecked(base_.net);
    net_->setToolTip(tr("Needed for pda.fetch and pda.connect (revision 29): without it "
                        "every network call answers \"denied\"."));

    records_ = new QCheckBox(tr("Reads and changes the calendar, contacts, to-dos and expenses"));
    records_->setChecked(base_.records);
    records_->setToolTip(tr("Needed for pda.records, pda.record, pda.put_record and "
                            "pda.delete_record (revision 31, for sync apps): the device asks "
                            "the user the first time; without it every call answers \"not "
                            "allowed\"."));

    tracks_ = new QCheckBox(tr("Reads the GPS app's tracks"));
    tracks_->setChecked(base_.tracks);
    tracks_->setToolTip(tr("Needed for pda.documents(\"track\") and "
                           "pda.read_document(\"track\", ...) (revision 32): tracks show where "
                           "the user has been, so the device asks the first time; without it "
                           "the calls answer \"not allowed\"."));

    mic_ = new QCheckBox(tr("Listens to the microphone"));
    mic_->setChecked(base_.mic);
    mic_->setToolTip(tr("Needed for pda.mic_open (revision 39): the device asks the user the "
                        "first time; without it the call answers \"not allowed\"."));

    bluetooth_ = new QCheckBox(tr("Talks to Bluetooth devices"));
    bluetooth_->setChecked(base_.bluetooth);
    bluetooth_->setToolTip(tr("Needed for pda.ble_scan and pda.ble_connect (revision 50): the "
                              "device asks the user the first time; without it the calls answer "
                              "\"not allowed\"."));

    background_ = new QCheckBox(tr("Runs while the device is off"));
    background_->setChecked(base_.background);
    background_->setToolTip(tr("Needed for pda.background (revision 44): the app runs by itself "
                               "every 15 minutes or more while the device is off, with the screen "
                               "dark. The device asks the user the first time; without it the call "
                               "answers \"not allowed\"."));

    opens_ = new QLineEdit(base_.opens.join(", "));
    opens_->setPlaceholderText(tr("postcard:, .card"));
    opens_->setToolTip(tr("Links (a scheme and its colon) and files (an extension and its dot) the "
                          "app opens, up to eight (revision 45): pda.open in other apps and Files "
                          "offer it for them, and it starts with pda.launch_reason() \"open\"."));
    receives_ = new QCheckBox(tr("Takes text sent to it"));
    receives_->setChecked(base_.receivesText);
    receives_->setToolTip(tr("Offered in Send To (pda.share, Memo Pad's Record menu; revision 45): "
                             "it starts with pda.launch_reason() \"share\" and the text in "
                             "pda.launch_text()."));

    sync_ = new QLineEdit(base_.sync.join(", "));
    sync_->setPlaceholderText(tr("*.md, notes/*.txt"));
    sync_->setToolTip(tr("The app's own files that Almanac Desktop keeps in step with the PC "
                         "when it syncs the card (* and ?, * within a folder). If both sides "
                         "changed a file, both copies are kept. The device ignores this."));

    find_ = new QLineEdit(base_.find.join(", "));
    find_->setPlaceholderText(tr("log.txt, *.md"));
    find_->setToolTip(tr("The app's own text files that the device's Find button looks in "
                         "(revision 41), up to four, * for any characters. A match tapped opens "
                         "the app, which asks pda.find_target() what to show."));

    auto features = Manifest::features(); // those it uses first
    std::stable_partition(features.begin(), features.end(),
                          [this](const auto &f) { return base_.uses.contains(f.first); });
    uses_ = new QTableWidget(int(features.size()), 2);
    uses_->setObjectName("uses");
    uses_->horizontalHeader()->hide();
    uses_->verticalHeader()->hide();
    uses_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    uses_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    uses_->setSelectionMode(QAbstractItemView::NoSelection);
    uses_->setToolTip(tr("The device's parts the app needs or can use (revision 37), built in "
                         "or from a module. The Store shows them, and the device says what is "
                         "missing when the app opens. Ask with pda.feature(name)."));
    for (int r = 0; r < features.size(); r++) {
        auto *it = new QTableWidgetItem(features[r].second);
        it->setData(Qt::UserRole, features[r].first);
        it->setToolTip(QString("pda.feature(\"%1\")").arg(features[r].first));
        it->setFlags(Qt::ItemIsEnabled);
        uses_->setItem(r, 0, it);
        auto *how = new QComboBox;
        how->addItem(tr("Not used"), QString());
        how->addItem(tr("Can use"), QString("optional"));
        how->addItem(tr("Needs"), QString("needed"));
        if (base_.uses.contains(features[r].first)) { // any other word is "optional" to the device
            how->setCurrentIndex(base_.uses.value(features[r].first).toString() == "needed" ? 2 : 1);
        }
        how->setFocusPolicy(Qt::StrongFocus);
        connect(how, &QComboBox::currentIndexChanged, this, &ManifestDialog::updateProblems);
        uses_->setCellWidget(r, 1, how);
    }
    uses_->verticalHeader()->setDefaultSectionSize(QComboBox().sizeHint().height());
    uses_->setMaximumHeight(150);

    langs_ = new QLineEdit(base_.languages.join(", "));
    langs_->setPlaceholderText(tr("en (when empty)"));
    langs_->setToolTip(tr("The languages the app's text comes in, the default first, as tags "
                          "such as en, de, pt-BR (revision 33). The device shows the first "
                          "of the user's languages the app has. Each one's text goes in "
                          "lang/<tag>.txt (Project: Add String Files)."));
    names_ = new QTableWidget(0, 1);
    names_->setHorizontalHeaderLabels({tr("Name in the launcher")});
    names_->horizontalHeader()->setStretchLastSection(true);
    names_->setToolTip(tr("The app's name in each of its other languages. Left empty, the "
                          "launcher shows Name."));
    names_->verticalHeader()->setDefaultSectionSize(names_->fontMetrics().height() + 8);
    names_->setMaximumHeight(names_->horizontalHeader()->sizeHint().height() +
                             4 * names_->verticalHeader()->defaultSectionSize() + 4);
    updateNames();
    connect(langs_, &QLineEdit::textChanged, this, [this]() {
        updateNames();
        updateProblems();
    });
    connect(names_, &QTableWidget::itemChanged, this, &ManifestDialog::updateProblems);

    problems_ = new QLabel;
    problems_->setWordWrap(true);
    problems_->setStyleSheet(QString("color: %1").arg(Theme::warningColor().name()));

    auto *form = new QFormLayout;
    form->addRow(tr("Name:"), name_);
    form->addRow(tr("Version:"), version_);
    form->addRow(tr("Author:"), author_);
    form->addRow(tr("Needs API:"), api_);
    form->addRow(tr("Categories:"), cats_);
    form->addRow(QString(), customRow);
    form->addRow(tr("Screen:"), anyScreen_);
    form->addRow(tr("Network:"), net_);
    form->addRow(tr("Records:"), records_);
    form->addRow(tr("Tracks:"), tracks_);
    form->addRow(tr("Microphone:"), mic_);
    form->addRow(tr("Bluetooth:"), bluetooth_);
    form->addRow(tr("Background:"), background_);
    form->addRow(tr("Find looks in:"), find_);
    form->addRow(tr("Opens:"), opens_);
    form->addRow(tr("Send To:"), receives_);
    form->addRow(tr("Desktop syncs:"), sync_);
    form->addRow(tr("Device parts:"), uses_);
    form->addRow(tr("Languages:"), langs_);
    form->addRow(tr("Names:"), names_);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &ManifestDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *main = new QVBoxLayout(this);
    main->addWidget(new QLabel(tr("App id: <b>%1</b> (the package folder's name)").arg(id)));
    main->addLayout(form);
    main->addWidget(problems_);
    main->addStretch(1);
    main->addWidget(bb);

    for (QLineEdit *e : {name_, version_, author_}) {
        connect(e, &QLineEdit::textChanged, this, &ManifestDialog::updateProblems);
    }
    connect(api_, &QSpinBox::valueChanged, this, &ManifestDialog::updateProblems);
    connect(cats_, &QListWidget::itemChanged, this, &ManifestDialog::updateProblems);
    connect(cats_->model(), &QAbstractItemModel::rowsMoved, this, &ManifestDialog::updateProblems);
    updateProblems();
    resize(480, 680);
}

Manifest ManifestDialog::current() const
{
    Manifest m = base_;
    m.name = name_->text().trimmed();
    m.version = version_->text().trimmed();
    m.author = author_->text().trimmed();
    m.api = api_->value();
    m.categories.clear();
    for (int i = 0; i < cats_->count(); i++) {
        if (cats_->item(i)->checkState() == Qt::Checked) {
            m.categories << cats_->item(i)->text();
        }
    }
    m.anyScreen = anyScreen_->isChecked();
    m.net = net_->isChecked();
    m.records = records_->isChecked();
    m.tracks = tracks_->isChecked();
    m.mic = mic_->isChecked();
    m.bluetooth = bluetooth_->isChecked();
    m.background = background_->isChecked();
    static const QRegularExpression gap(R"([\s,]+)");
    m.find = find_->text().split(gap, Qt::SkipEmptyParts);
    m.opens = opens_->text().split(gap, Qt::SkipEmptyParts);
    m.receivesText = receives_->isChecked();
    m.sync = sync_->text().split(gap, Qt::SkipEmptyParts);
    for (int r = 0; r < uses_->rowCount(); r++) {
        const QString key = uses_->item(r, 0)->data(Qt::UserRole).toString();
        const QString how = static_cast<QComboBox *>(uses_->cellWidget(r, 1))->currentData().toString();
        if (how.isEmpty()) {
            m.uses.remove(key);
        } else {
            m.uses[key] = how;
        }
    }
    m.languages.clear();
    for (const QString &l : langs_->text().split(QRegularExpression("[,\\s]+"),
                                                 Qt::SkipEmptyParts)) {
        m.languages << l;
    }
    // Names for languages listed now; names for others are kept as they were.
    QStringList shown;
    for (int r = 0; r < names_->rowCount(); r++) {
        shown << names_->verticalHeaderItem(r)->text();
    }
    for (const QString &k : base_.names.keys()) {
        if (shown.contains(Manifest::normTag(k))) {
            m.names.remove(k);
        }
    }
    for (int r = 0; r < names_->rowCount(); r++) {
        QTableWidgetItem *it = names_->item(r, 0);
        QString n = it ? it->text().trimmed() : QString();
        if (!n.isEmpty()) {
            m.names[shown[r]] = n;
        }
    }
    return m;
}

void ManifestDialog::updateNames()
{
    // What is typed now, else the manifest's name, for each tag.
    QMap<QString, QString> typed;
    for (auto it = base_.names.begin(); it != base_.names.end(); ++it) {
        typed[Manifest::normTag(it.key())] = it.value().toString();
    }
    for (int r = 0; r < names_->rowCount(); r++) {
        QTableWidgetItem *it = names_->item(r, 0);
        typed[names_->verticalHeaderItem(r)->text()] = it ? it->text() : QString();
    }
    QStringList tags;
    for (const QString &l : langs_->text().split(QRegularExpression("[,\\s]+"),
                                                 Qt::SkipEmptyParts)) {
        QString t = Manifest::normTag(l);
        if (!t.isEmpty() && !tags.contains(t)) {
            tags << t;
        }
    }
    if (!tags.isEmpty()) {
        tags.removeFirst(); // the default language's name is Name
    }
    QSignalBlocker block(names_);
    names_->setRowCount(tags.size());
    for (int r = 0; r < tags.size(); r++) {
        names_->setVerticalHeaderItem(r, new QTableWidgetItem(tags[r]));
        names_->setItem(r, 0, new QTableWidgetItem(typed.value(tags[r])));
    }
    names_->setEnabled(!tags.isEmpty());
}

void ManifestDialog::updateProblems()
{
    QStringList p = current().problems();
    problems_->setText(p.isEmpty() ? QString() : "• " + p.join("\n• "));
}

void ManifestDialog::accept()
{
    QString err;
    if (!current().save(path_, &err)) {
        QMessageBox::warning(this, tr("App Details"), err);
        return;
    }
    QDialog::accept();
}
