// languagesdialog.cpp — see languagesdialog.h.
#include "languagesdialog.h"

#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QVBoxLayout>

#include "manifest.h"
#include "theme.h"

extern "C" {
#include "simlib.h"
}

namespace
{
const char *const kPanel = "ls044"; // the device's own screen: its words are the ones to fit

// A language's name for the column ("de" -> "Deutsch (de)"), as the system knows it.
QString languageLabel(const QString &tag)
{
    QLocale l(tag);
    QString name = l.language() == QLocale::C ? QString()
                   : tag.contains('-')        ? l.nativeLanguageName()
                                              : QLocale::languageToCode(l.language()) == tag
                                                    ? QLocale(l.language()).nativeLanguageName()
                                                    : QString();
    if (tag == "en") {
        name = "English"; // not "American English": the tag names no country
    }
    if (!name.isEmpty()) {
        name[0] = name[0].toUpper();
        return QString("%1 (%2)").arg(name, tag);
    }
    return tag;
}
} // namespace

bool parseLanguageCut(const QString &line, LanguageCut *out)
{
    static const QRegularExpression re(R"re(^cut (-?\d+),(-?\d+) (-?\d+) "(.*)"$)re");
    QRegularExpressionMatch m = re.match(line.trimmed());
    if (!m.hasMatch()) {
        return false;
    }
    out->x = m.captured(1).toInt();
    out->y = m.captured(2).toInt();
    out->width = m.captured(3).toInt();
    out->text = m.captured(4);
    return true;
}

QString describeLanguageCut(const QString &tag, const LanguageCut &cut)
{
    if (cut.width < 0) {
        return QCoreApplication::translate(
                   "LanguagesDialog", "%1: “%2” is longer than a control holds (63 bytes): "
                                      "its end is left out")
            .arg(tag, cut.text);
    }
    return QCoreApplication::translate("LanguagesDialog",
                                       "%1: “%2” is cut short (%3 pixels at %4, %5)")
        .arg(tag, cut.text)
        .arg(cut.width)
        .arg(cut.x)
        .arg(cut.y);
}

LanguagesDialog::LanguagesDialog(QWidget *parent)
    : QDialog(parent), program_(QCoreApplication::applicationFilePath())
{
    setWindowTitle(tr("In Every Language"));
    what_ = new QLabel;
    QFont f = what_->font();
    f.setBold(true);
    what_->setFont(f);
    row_ = new QWidget;
    rowLayout_ = new QHBoxLayout(row_);
    auto *scroll = new QScrollArea;
    scroll->setWidget(row_);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    note_ = new QLabel;
    note_->setWordWrap(true);
    issues_ = new QListWidget;
    issues_->setMaximumHeight(130);
    issues_->setWordWrap(true);

    auto *box = new QDialogButtonBox(QDialogButtonBox::Close);
    again_ = box->addButton(tr("Draw &Again"), QDialogButtonBox::ActionRole);
    again_->setToolTip(tr("The app as it is saved now (a C or Rust app: as last built)"));
    connect(again_, &QPushButton::clicked, this, &LanguagesDialog::draw);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::close);
    for (QAbstractButton *b : box->buttons()) {
        static_cast<QPushButton *>(b)->setAutoDefault(false);
    }

    auto *l = new QVBoxLayout(this);
    l->addWidget(what_);
    l->addWidget(scroll, 1);
    l->addWidget(note_);
    l->addWidget(issues_);
    l->addWidget(box);
    resize(4 * 256 + 40, 320 + 300);
}

LanguagesDialog::~LanguagesDialog()
{
    cancel();
}

void LanguagesDialog::setProject(const Project &p)
{
    project_ = p;
}

QStringList LanguagesDialog::issues() const
{
    QStringList out;
    for (int i = 0; i < issues_->count(); i++) {
        out << issues_->item(i)->text();
    }
    return out;
}

void LanguagesDialog::cancel()
{
    if (proc_) {
        proc_->disconnect(this);
        proc_->kill();
        proc_->waitForFinished(2000);
        delete proc_;
        proc_ = nullptr;
    }
}

// One column a language: its name over the picture.
void LanguagesDialog::build()
{
    qDeleteAll(row_->findChildren<QWidget *>(Qt::FindDirectChildrenOnly));
    while (QLayoutItem *it = rowLayout_->takeAt(0)) {
        delete it;
    }
    pictures_.clear();
    names_.clear();
    int w = 240, h = 320, pitch = 0;
    simlib_panel_size(kPanel, &w, &h, &pitch);
    for (const QString &tag : tags_) {
        auto *col = new QWidget(row_);
        auto *cl = new QVBoxLayout(col);
        cl->setContentsMargins(0, 0, 0, 0);
        auto *name = new QLabel(languageLabel(tag));
        name->setAlignment(Qt::AlignHCenter);
        auto *pic = new QLabel(tr("Drawing..."));
        pic->setFrameShape(QFrame::Box);
        pic->setAlignment(Qt::AlignCenter);
        pic->setFixedSize(w + 2, h + 2);
        cl->addWidget(name);
        cl->addWidget(pic, 0, Qt::AlignHCenter);
        cl->addStretch(1);
        rowLayout_->addWidget(col);
        pictures_ << pic;
        names_ << name;
    }
    rowLayout_->addStretch(1);
}

void LanguagesDialog::draw()
{
    cancel();
    issues_->clear();
    found_ = 0;
    Manifest m;
    QString err;
    tags_.clear();
    if (Manifest::load(project_.path("manifest.json"), &m, &err)) {
        tags_ = m.languages;
    }
    what_->setText(tr("%1: its first screen in each of its languages").arg(project_.name));
    if (tags_.size() < 2) {
        // English, or its one language: a screen to look at all the same
        if (tags_.isEmpty()) {
            tags_ << "en";
        }
        note_->setText(tr("This app has one language. App Details ▸ Languages adds more, and "
                          "Add String Files makes the files to translate."));
    } else {
        note_->setText(tr("Each picture is the device's own screen with that language first in "
                          "Settings ▸ Language. A translation is often longer than the English it "
                          "was made from: where it doesn't fit, the device cuts it with \"...\"."));
    }
    build();
    tmp_.reset(new QTemporaryDir);
    at_ = 0;
    again_->setEnabled(false);
    next();
}

void LanguagesDialog::next()
{
    if (at_ >= tags_.size()) {
        if (found_ == 0) {
            new QListWidgetItem(Theme::icon(Theme::Check),
                                tr("Nothing is cut short on the first screen."), issues_);
        }
        again_->setEnabled(true);
        emit done();
        return;
    }
    const int i = at_;
    const QString tag = tags_[i];
    const QString out = tmp_->path() + QString("/%1.png").arg(i);
    QStringList args{"--draw-screen", out,     "--project", project_.dir, "--work",
                     tmp_->path() + "/work", "--panel", kPanel, "--lang", tag};
    proc_ = new QProcess(this);
    connect(proc_, &QProcess::finished, this, [this, i, tag, out](int code, QProcess::ExitStatus st) {
        const QStringList lines = QString::fromUtf8(proc_->readAllStandardOutput()).split('\n');
        const QString err = QString::fromUtf8(proc_->readAllStandardError()).trimmed();
        proc_->deleteLater();
        proc_ = nullptr;
        QImage img(out);
        if (img.isNull()) {
            pictures_[i]->setText(tr("Not drawn"));
        } else {
            pictures_[i]->setPixmap(QPixmap::fromImage(img));
        }
        int here = 0;
        QStringList tooLong; // told once: not again when drawn cut too
        for (const QString &line : lines) {
            LanguageCut c;
            if (parseLanguageCut(line, &c) && c.width < 0) {
                tooLong << c.text;
            }
        }
        for (const QString &line : lines) {
            LanguageCut c;
            bool again = false;
            if (parseLanguageCut(line, &c) && c.width >= 0) {
                for (const QString &t : tooLong) {
                    again = again || t.startsWith(c.text);
                }
            }
            if (!again && parseLanguageCut(line, &c)) {
                new QListWidgetItem(Theme::icon(Theme::Warning), describeLanguageCut(tag, c),
                                    issues_);
                here++;
            }
        }
        if (st != QProcess::NormalExit || code != 0) {
            new QListWidgetItem(Theme::icon(Theme::Problem),
                                tr("%1: %2").arg(tag, err.isEmpty() ? tr("the app failed") : err),
                                issues_);
            here++;
        }
        found_ += here;
        if (here) {
            names_[i]->setText(languageLabel(tag) + " ⚠");
        }
        at_++;
        next();
    });
    proc_->start(program_, args);
}
