// pretendweb.cpp — see pretendweb.h.
#include "pretendweb.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QLineEdit>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTableWidget>
#include <QTextStream>
#include <QUrl>
#include <QVBoxLayout>

namespace
{
const char kOff[] = "# pretend: off";

QString testsDir(const QString &projectDir)
{
    return projectDir + "/tests";
}

// A path as one word of a simulator command: %20 a space, %25 a %.
QString oneWord(const QString &path)
{
    QString s = path;
    s.replace('%', "%25");
    s.replace(' ', "%20");
    return s;
}
} // namespace

QString PretendWeb::listPath(const QString &projectDir)
{
    return testsDir(projectDir) + "/pretend.txt";
}

bool PretendWeb::validUrl(const QString &url)
{
    static const QRegularExpression re("^https?://[^/\\s:]+(:\\d+)?(/\\S*)?$",
                                       QRegularExpression::CaseInsensitiveOption);
    return re.match(url).hasMatch();
}

QList<PretendAnswer> PretendWeb::load(const QString &projectDir, bool *on)
{
    QList<PretendAnswer> out;
    if (on) {
        *on = true;
    }
    QFile f(listPath(projectDir));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return out;
    }
    QTextStream in(&f);
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line == kOff) {
            if (on) {
                *on = false;
            }
            continue;
        }
        const QStringList w = line.split(' ', Qt::SkipEmptyParts);
        if (w.size() < 4 || w[0] != "web" || w[1] != "pretend") {
            continue;
        }
        PretendAnswer a;
        a.url = w[2];
        a.file = QString(w[3]).replace("%20", " ").replace("%25", "%");
        for (int i = 4; i < w.size(); i++) { // a number is the status, anything else the type
            bool num = false;
            const int n = w[i].toInt(&num);
            if (num) {
                a.status = n;
            } else {
                a.type = w[i];
            }
        }
        out << a;
    }
    return out;
}

bool PretendWeb::save(const QString &projectDir, const QList<PretendAnswer> &answers, bool on,
                      QString *error)
{
    if (answers.isEmpty() && on) { // nothing to keep
        QFile::remove(listPath(projectDir));
        return true;
    }
    QDir().mkpath(testsDir(projectDir));
    QSaveFile f(listPath(projectDir));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        *error = f.errorString();
        return false;
    }
    QTextStream out(&f);
    out << "# Almanac Studio's Pretend Web (Device > Pretend Web...): addresses the app asks for,\n"
           "# answered from files under tests/pretend/. Each line also works in a test script.\n";
    if (!on) {
        out << kOff << "\n";
    }
    for (const PretendAnswer &a : answers) {
        out << "web pretend " << a.url << ' ' << oneWord(a.file);
        if (a.status != 200 || !a.type.isEmpty()) {
            out << ' ' << a.status;
        }
        if (!a.type.isEmpty()) {
            out << ' ' << a.type;
        }
        out << "\n";
    }
    out.flush();
    if (!f.commit()) {
        *error = f.errorString();
        return false;
    }
    return true;
}

QStringList PretendWeb::commands(const QString &projectDir)
{
    QStringList out{"web pretend-clear"};
    bool on = true;
    const QList<PretendAnswer> list = load(projectDir, &on);
    if (!on || list.isEmpty()) {
        return out;
    }
    out << "wifi join HomeNet secret123"; // one of the simulator's networks
    for (const PretendAnswer &a : list) {
        QString line = "web pretend " + a.url + ' ' +
                       (a.file == "-" ? QString("-") : oneWord(QDir(testsDir(projectDir)).absoluteFilePath(a.file)));
        if (a.status != 200 || !a.type.isEmpty()) {
            line += ' ' + QString::number(a.status);
        }
        if (!a.type.isEmpty()) {
            line += ' ' + a.type;
        }
        out << line;
    }
    return out;
}

QString PretendWeb::summary(const QString &projectDir)
{
    bool on = true;
    const QList<PretendAnswer> list = load(projectDir, &on);
    if (!on || list.isEmpty()) {
        return QString();
    }
    QStringList hosts;
    for (const PretendAnswer &a : list) {
        const QString h = QUrl(QString(a.url).remove('*')).host();
        if (!hosts.contains(h)) {
            hosts << h;
        }
    }
    const QString line =
        list.size() == 1
            ? QCoreApplication::translate("PretendWeb", "Pretend web: 1 answer for %2 (Device > Pretend Web...); "
                                                        "Wi-Fi is joined to the simulator's network.")
            : QCoreApplication::translate("PretendWeb", "Pretend web: %1 answers for %2 (Device > Pretend Web...); "
                                                        "Wi-Fi is joined to the simulator's network.");
    return line.contains("%1") ? line.arg(list.size()).arg(hosts.join(", ")) : line.arg(hosts.join(", "));
}

// ---- The dialog ---------------------------------------------------------------------------

PretendWebDialog::PretendWebDialog(const QString &projectDir, QWidget *parent)
    : QDialog(parent), dir_(projectDir)
{
    setWindowTitle(tr("Pretend Web"));
    setObjectName("pretendWeb");
    resize(720, 520);
    auto *v = new QVBoxLayout(this);
    auto *intro = new QLabel(
        tr("When the app asks for one of these addresses, the simulated device answers with the file "
           "instead of going to the internet: try the app offline, with an error such as 503, or with "
           "an answer the real service seldom gives. Other addresses on the same host answer 404. "
           "A * at the end of an address matches whatever follows it."));
    intro->setWordWrap(true);
    v->addWidget(intro);

    table_ = new QTableWidget(0, 4);
    table_->setObjectName("pretendTable");
    table_->setHorizontalHeaderLabels({tr("Address"), tr("Status"), tr("Answer file"), tr("Type")});
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Interactive);
    table_->setColumnWidth(3, 150);
    table_->horizontalHeaderItem(3)->setToolTip(tr("Empty: from the file's extension (.json, .html, .xml, .png, .jpg, else text)"));
    table_->verticalHeader()->hide();
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    v->addWidget(table_, 2);

    auto *row = new QHBoxLayout;
    auto *addB = new QPushButton(tr("Add..."));
    auto *removeB = new QPushButton(tr("Remove"));
    auto *fileB = new QPushButton(tr("Answer From File..."));
    fileB->setToolTip(tr("Copy a file (a saved answer, a picture) into tests/pretend/ as this address's answer"));
    row->addWidget(addB);
    row->addWidget(removeB);
    row->addWidget(fileB);
    row->addStretch();
    v->addLayout(row);

    bodyNote_ = new QLabel;
    v->addWidget(bodyNote_);
    body_ = new QPlainTextEdit;
    body_->setObjectName("pretendBody");
    body_->setLineWrapMode(QPlainTextEdit::NoWrap);
    QFont mono("monospace");
    mono.setStyleHint(QFont::Monospace);
    body_->setFont(mono);
    v->addWidget(body_, 3);

    use_ = new QCheckBox(tr("Use these answers when the app runs"));
    use_->setObjectName("pretendOn");
    v->addWidget(use_);
    auto *note = new QLabel(tr("Kept in the project's tests/pretend.txt, as lines a test script takes too; "
                               "nothing of it goes to the device."));
    note->setWordWrap(true);
    note->setEnabled(false);
    v->addWidget(note);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    v->addWidget(buttons);

    bool on = true;
    for (const PretendAnswer &a : PretendWeb::load(dir_, &on)) {
        addRow(a);
    }
    use_->setChecked(on);
    connect(addB, &QPushButton::clicked, this, &PretendWebDialog::add);
    connect(removeB, &QPushButton::clicked, this, &PretendWebDialog::remove);
    connect(fileB, &QPushButton::clicked, this, &PretendWebDialog::chooseFile);
    connect(table_, &QTableWidget::itemSelectionChanged, this, &PretendWebDialog::showBody);
    connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
        QString err;
        if (saveAll(&err)) {
            accept();
        } else {
            QMessageBox::warning(this, windowTitle(), err);
        }
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    if (table_->rowCount() > 0) {
        table_->selectRow(0);
    }
    showBody();
}

void PretendWebDialog::addRow(const PretendAnswer &a)
{
    const int r = table_->rowCount();
    table_->insertRow(r);
    table_->setItem(r, 0, new QTableWidgetItem(a.url));
    table_->setItem(r, 1, new QTableWidgetItem(QString::number(a.status)));
    auto *file = new QTableWidgetItem(a.file);
    file->setFlags(file->flags() & ~Qt::ItemIsEditable);
    table_->setItem(r, 2, file);
    table_->setItem(r, 3, new QTableWidgetItem(a.type));
}

QString PretendWebDialog::freeName(const QString &url, const QString &body) const
{
    // the address's last part, made safe ("forecast.json"; "answer.txt" when there is none)
    QString last = QUrl(QString(url).remove('*')).path().section('/', -1);
    last.replace(QRegularExpression("[^A-Za-z0-9._-]"), "_");
    if (last.isEmpty() || last == "." || last == "..") {
        last = "answer";
    }
    if (!last.contains('.')) { // from what the answer looks like
        const QString b = body.trimmed();
        last += b.startsWith('{') || b.startsWith('[') ? ".json" : b.startsWith('<') ? ".html" : ".txt";
    }
    const QString base = QFileInfo(last).completeBaseName(), ext = QFileInfo(last).suffix();
    QString name = "pretend/" + last;
    auto taken = [this](const QString &n) {
        if (QFile::exists(testsDir(dir_) + "/" + n) || edited_.contains(n)) {
            return true;
        }
        for (int r = 0; r < table_->rowCount(); r++) {
            if (table_->item(r, 2)->text() == n) {
                return true;
            }
        }
        return false;
    };
    for (int i = 2; taken(name); i++) {
        name = QString("pretend/%1-%2.%3").arg(base).arg(i).arg(ext);
    }
    return name;
}

void PretendWebDialog::addAnswer(const QString &url, const QString &body, int status)
{
    keepBody();
    PretendAnswer a;
    a.url = url;
    a.status = status;
    a.file = freeName(url, body);
    edited_[a.file] = body;
    addRow(a);
    table_->selectRow(table_->rowCount() - 1);
    showBody();
}

void PretendWebDialog::add()
{
    bool ok = false;
    const QString url = QInputDialog::getText(this, tr("Add an Answer"),
                                              tr("The address the app asks for (https://... or http://...):"),
                                              QLineEdit::Normal, "https://", &ok)
                            .trimmed();
    if (!ok) {
        return;
    }
    if (!PretendWeb::validUrl(url)) {
        QMessageBox::warning(this, tr("Add an Answer"),
                             tr("\"%1\" is not a web address: it starts with https:// or http:// and a host.").arg(url));
        return;
    }
    addAnswer(url, QString());
    body_->setFocus();
}

void PretendWebDialog::remove()
{
    const int r = table_->currentRow();
    if (r < 0) {
        return;
    }
    const QString file = table_->item(r, 2)->text();
    edited_.remove(file);
    shown_ = -1;
    table_->removeRow(r); // its file stays in tests/pretend/ (a test may use it)
    showBody();
}

void PretendWebDialog::chooseFile()
{
    const int r = table_->currentRow();
    if (r < 0) {
        return;
    }
    const QString from = QFileDialog::getOpenFileName(this, tr("Answer From File"));
    if (from.isEmpty()) {
        return;
    }
    QString name = "pretend/" + QFileInfo(from).fileName().replace(' ', '_');
    if (QFileInfo(testsDir(dir_) + "/" + name).canonicalFilePath() != QFileInfo(from).canonicalFilePath()) {
        QDir().mkpath(testsDir(dir_) + "/pretend");
        QFile::remove(testsDir(dir_) + "/" + name);
        if (!QFile::copy(from, testsDir(dir_) + "/" + name)) {
            QMessageBox::warning(this, windowTitle(), tr("%1 could not be copied.").arg(from));
            return;
        }
    }
    edited_.remove(name);
    shown_ = -1;
    table_->item(r, 2)->setText(name);
    showBody();
}

void PretendWebDialog::keepBody()
{
    if (shown_ >= 0 && shown_ < table_->rowCount() && body_->isEnabled() && !body_->isReadOnly() &&
        body_->toPlainText() != loaded_) {
        edited_[table_->item(shown_, 2)->text()] = body_->toPlainText();
    }
}

void PretendWebDialog::showBody()
{
    keepBody();
    const int r = table_->currentRow();
    shown_ = r;
    body_->setReadOnly(false);
    if (r < 0) {
        body_->clear();
        loaded_.clear();
        body_->setEnabled(false);
        bodyNote_->setText(tr("Add an address, then type its answer here."));
        return;
    }
    body_->setEnabled(true);
    const QString file = table_->item(r, 2)->text();
    QString text;
    if (edited_.contains(file)) {
        text = edited_.value(file);
    } else {
        QFile f(testsDir(dir_) + "/" + file);
        if (f.open(QIODevice::ReadOnly)) {
            const QByteArray b = f.read(256 * 1024);
            if (b.contains('\0')) { // a picture or other binary answer: shown, not edited
                body_->setPlainText(tr("(%1 bytes, not text)").arg(QFileInfo(f).size()));
                body_->setReadOnly(true);
                bodyNote_->setText(tr("The answer, %1:").arg(file));
                return;
            }
            text = QString::fromUtf8(b);
        }
    }
    body_->setPlainText(text);
    loaded_ = text;
    bodyNote_->setText(tr("The answer, %1 (typed here or chosen with Answer From File...):").arg(file));
}

bool PretendWebDialog::saveAll(QString *error)
{
    keepBody();
    QList<PretendAnswer> list;
    for (int r = 0; r < table_->rowCount(); r++) {
        PretendAnswer a;
        a.url = table_->item(r, 0)->text().trimmed();
        a.file = table_->item(r, 2)->text();
        a.type = table_->item(r, 3)->text().trimmed().remove(' ');
        bool num = false;
        a.status = table_->item(r, 1)->text().trimmed().toInt(&num);
        if (!PretendWeb::validUrl(a.url)) {
            *error = tr("Row %1: \"%2\" is not a web address.").arg(r + 1).arg(a.url);
            return false;
        }
        if (!num || a.status < 100 || a.status > 599) {
            *error = tr("Row %1: the status is a number from 100 to 599, such as 200 or 503.").arg(r + 1);
            return false;
        }
        list << a;
    }
    for (auto it = edited_.cbegin(); it != edited_.cend(); ++it) {
        const QString path = testsDir(dir_) + "/" + it.key();
        QDir().mkpath(QFileInfo(path).path());
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(it.value().toUtf8()) < 0 || !f.commit()) {
            *error = tr("%1 could not be saved: %2").arg(it.key(), f.errorString());
            return false;
        }
    }
    edited_.clear();
    return PretendWeb::save(dir_, list, use_->isChecked(), error);
}
