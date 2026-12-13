// lesson.cpp — see lesson.h.
#include "lesson.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QTextBrowser>
#include <QTimer>
#include <QVBoxLayout>

namespace
{
const int kStillRunning = 700; // ms: an app with a mistake has stopped by then

QString readText(const QString &name)
{
    QFile f(QStringLiteral(ALMANAC_STUDIO_DIR "/lessons/first-app/") + name);
    return f.open(QIODevice::ReadOnly | QIODevice::Text) ? QString::fromUtf8(f.readAll()) : QString();
}
} // namespace

QList<LessonStep> lessonSteps()
{
    QList<LessonStep> out;
    bool code = false;
    for (const QString &l : readText("steps.md").split('\n')) {
        if (l.startsWith("```")) {
            code = !code;
        }
        if (!code && l.startsWith("# ")) {
            out << LessonStep{l.mid(2).trimmed(), QString(), {}};
        } else if (out.isEmpty()) {
            continue;
        } else if (!code && l.startsWith('@')) {
            const QString kind = l.section(' ', 0, 0), rest = l.section(' ', 1);
            LessonCheck c;
            c.kind = kind == "@run"     ? LessonCheck::Run
                     : kind == "@error" ? LessonCheck::Error
                     : kind == "@tap"   ? LessonCheck::Tap
                                        : LessonCheck::Code;
            c.text = c.kind == LessonCheck::Code ? rest.section(" :: ", 1) : rest;
            if (c.kind == LessonCheck::Code) {
                c.re = QRegularExpression(rest.section(" :: ", 0, 0));
            }
            out.last().checks << c;
        } else {
            out.last().text += l + '\n';
        }
    }
    return out;
}

QString lessonCode(int step)
{
    return readText(QString("%1.lua").arg(step));
}

QString withoutComments(const QString &lua)
{
    QString out;
    for (const QString &l : lua.split('\n')) {
        QChar quote;
        int end = int(l.size());
        for (int i = 0; i < l.size(); i++) {
            if (!quote.isNull()) {
                if (l[i] == '\\') {
                    i++;
                } else if (l[i] == quote) {
                    quote = QChar();
                }
            } else if (l[i] == '"' || l[i] == '\'') {
                quote = l[i];
            } else if (l.mid(i, 2) == "--") {
                end = i;
                break;
            }
        }
        out += l.left(end) + '\n';
    }
    return out;
}

LessonPanel::LessonPanel(QWidget *parent) : QWidget(parent), steps_(lessonSteps())
{
    title_ = new QLabel;
    title_->setObjectName("lesson-title");
    title_->setWordWrap(true);
    text_ = new QTextBrowser;
    text_->setObjectName("lesson-text");
    text_->setOpenLinks(false);
    connect(text_, &QTextBrowser::anchorClicked, this, [this](const QUrl &u) {
        if (u.scheme() == "guide") {
            emit showGuide(u.path());
        }
    });
    checks_ = new QLabel;
    checks_->setObjectName("lesson-checks");
    checks_->setWordWrap(true);
    checks_->setTextFormat(Qt::RichText);
    back_ = new QPushButton(tr("Back"));
    forMe_ = new QPushButton(tr("Do It for Me"));
    forMe_->setObjectName("lesson-forme");
    forMe_->setToolTip(tr("Puts this step's finished code in main.lua, in place of what is there "
                          "(Ctrl+Z brings yours back)"));
    next_ = new QPushButton(tr("Next"));
    next_->setObjectName("lesson-next");
    connect(back_, &QPushButton::clicked, this, [this]() { go(step_ - 1); });
    connect(next_, &QPushButton::clicked, this, [this]() { go(step_ + 1); });
    connect(forMe_, &QPushButton::clicked, this, [this]() {
        QString code = lessonCode(step_ + 1);
        // the app keeps the name it was given
        static const QRegularExpression re("pda\\.title\\s*\\(\\s*\"([^\"\\n]*)\"");
        const auto mine = re.match(source_ ? withoutComments(source_()) : QString());
        if (mine.hasMatch() && mine.captured(1) != "Tally" && !mine.captured(1).isEmpty()) {
            code.replace("\"My Tally\"", "\"" + mine.captured(1) + "\"");
        }
        emit useCode(code);
        look();
    });
    auto *row = new QHBoxLayout;
    row->addWidget(back_);
    row->addWidget(forMe_);
    row->addStretch(1);
    row->addWidget(next_);
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(6, 6, 6, 6);
    v->addWidget(title_);
    v->addWidget(text_, 1);
    v->addWidget(checks_);
    v->addLayout(row);
    looking_ = new QTimer(this); // the editor's text, while the lesson is on
    looking_->setInterval(500);
    connect(looking_, &QTimer::timeout, this, &LessonPanel::look);
    running_ = new QTimer(this);
    running_->setSingleShot(true);
    running_->setInterval(kStillRunning);
    connect(running_, &QTimer::timeout, this, [this]() { tick(LessonCheck::Run); });
    show();
}

QString LessonPanel::begunIn()
{
    const QString d = QSettings().value("lesson/dir").toString();
    return !d.isEmpty() && QFile::exists(d + "/main.lua") ? d : QString();
}

bool LessonPanel::create(const QString &parent, Project *out, QString *error)
{
    QString id = "tally";
    for (int n = 2; QFile::exists(parent + "/" + id + ".pda"); n++) {
        id = QString("tally%1").arg(n);
    }
    if (!Project::create(parent, id, "Tally", out, error)) {
        return false;
    }
    QFile f(out->path("main.lua"));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(lessonCode(0).toUtf8()) <= 0) {
        *error = tr("Cannot write %1.").arg(f.fileName());
        return false;
    }
    QSettings().setValue("lesson/dir", QDir::cleanPath(out->dir));
    QSettings().setValue("lesson/step", 0);
    QSettings().setValue("lesson/reached", 0);
    return true;
}

void LessonPanel::setProject(const Project &p)
{
    running_->stop();
    on_ = p.isOpen() && !steps_.isEmpty() && QDir::cleanPath(p.dir) == begunIn();
    if (on_) {
        reached_ = QSettings().value("lesson/reached").toInt();
        looking_->start();
        go(QSettings().value("lesson/step").toInt());
    } else {
        looking_->stop();
        show();
    }
}

void LessonPanel::go(int step)
{
    step_ = qBound(0, step, int(steps_.size()) - 1);
    reached_ = qMax(reached_, step_);
    QSettings().setValue("lesson/step", step_);
    QSettings().setValue("lesson/reached", reached_);
    running_->stop();
    done_ = QList<bool>(steps_[step_].checks.size(), false);
    look();
    show();
    text_->verticalScrollBar()->setValue(0);
}

void LessonPanel::look()
{
    if (!on_ || !source_) {
        return;
    }
    const QString code = withoutComments(source_());
    const auto &checks = steps_[step_].checks;
    bool changed = false;
    for (int i = 0; i < checks.size(); i++) {
        if (checks[i].kind == LessonCheck::Code) {
            const bool ok = checks[i].re.match(code).hasMatch();
            changed |= ok != done_[i];
            done_[i] = ok;
        }
    }
    if (changed) {
        show();
    }
}

void LessonPanel::tick(LessonCheck::Kind kind)
{
    if (!on_) {
        return;
    }
    look();
    const auto &checks = steps_[step_].checks;
    for (int i = 0; i < checks.size(); i++) {
        if (!done_[i]) {
            if (checks[i].kind == kind) {
                done_[i] = true;
                show();
            }
            return; // one at a time, and only what comes next
        }
    }
}

void LessonPanel::appStarted()
{
    running_->start();
}

void LessonPanel::appFailed()
{
    running_->stop();
    tick(LessonCheck::Error);
}

void LessonPanel::deviceTapped()
{
    tick(LessonCheck::Tap);
}

bool LessonPanel::allDone() const
{
    return step_ < reached_ || !done_.contains(false);
}

void LessonPanel::show()
{
    for (QWidget *w : {(QWidget *)text_, (QWidget *)checks_, (QWidget *)back_, (QWidget *)forMe_, (QWidget *)next_}) {
        w->setVisible(on_);
    }
    if (!on_) {
        title_->setText(tr("Help ▸ First App Lesson makes a small app with you, step by step."));
        return;
    }
    const LessonStep &s = steps_[step_];
    const bool last = step_ == steps_.size() - 1;
    title_->setText(QString("<span style='font-size:large'><b>%1</b></span><br>%2")
                        .arg(s.title.toHtmlEscaped(), tr("Step %1 of %2").arg(step_ + 1).arg(steps_.size())));
    if (text_->property("step").toInt() != step_ + 1) { // setting it scrolls to the top
        text_->setProperty("step", step_ + 1);
        text_->setMarkdown(s.text);
    }
    QStringList l;
    bool nextOne = true; // the first that isn't done is what to do now
    for (int i = 0; i < s.checks.size(); i++) {
        QString t = s.checks[i].text.toHtmlEscaped();
        if (!done_[i] && nextOne) {
            t = "<b>" + t + "</b>";
            nextOne = false;
        }
        l << (done_[i] ? "☑ " : "☐ ") + t;
    }
    checks_->setText(l.join("<br>"));
    checks_->setVisible(!l.isEmpty());
    back_->setEnabled(step_ > 0);
    forMe_->setVisible(!last && step_ > 0);
    next_->setVisible(!last);
    next_->setEnabled(allDone());
    next_->setDefault(allDone());
}
