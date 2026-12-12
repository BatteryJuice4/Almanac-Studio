// aipanel.cpp — see aipanel.h.
#include "aipanel.h"

#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QGuiApplication>
#include <QLocale>
#include <QMenu>
#include <QMimeData>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTextBlock>
#include <QTextDocumentFragment>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include "aichat.h"
#include "plugins.h"
#include "theme.h"

namespace
{
// In place of what an answer wants loaded. (Not "nothing": Qt would then read the file itself.)
QVariant blank(int type)
{
    if (type != QTextDocument::ImageResource) {
        return QByteArray("");
    }
    QImage i(1, 1, QImage::Format_ARGB32);
    i.fill(Qt::transparent);
    return i;
}

class MarkdownDocument : public QTextDocument
{
  protected:
    QVariant loadResource(int type, const QUrl &) override
    {
        return blank(type);
    }
};
} // namespace

// ---- The conversation --------------------------------------------------------------------------

AiTranscript::AiTranscript(AiChat *chat, QWidget *parent) : QTextBrowser(parent), chat_(chat)
{
    setObjectName("ai-transcript");
    setOpenLinks(false);
    setFrameShape(QFrame::NoFrame);
    document()->setDocumentMargin(8);
    connect(this, &QTextBrowser::anchorClicked, this, &AiTranscript::follow);
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int v) {
        if (!resizing_) {
            atEnd_ = v >= verticalScrollBar()->maximum() - 4;
        }
    });
}

void AiTranscript::resizeEvent(QResizeEvent *e)
{
    resizing_ = true;
    QTextBrowser::resizeEvent(e);
    resizing_ = false;
    if (atEnd_) {
        verticalScrollBar()->setValue(verticalScrollBar()->maximum());
    }
}

// Only the conversation's own pictures: an answer can't make Studio open a file or an address.
QVariant AiTranscript::loadResource(int type, const QUrl &name)
{
    if (type == QTextDocument::ImageResource && name.scheme() == "ai-picture") {
        const QStringList at = name.path().split('-');
        const auto &all = chat_->entries();
        const int e = at.value(0).toInt(), i = at.value(1).toInt();
        if (e >= 0 && e < all.size() && i >= 0 && i < all[e].images.size()) {
            return all[e].images[i];
        }
    }
    return blank(type);
}

void AiTranscript::follow(const QUrl &url)
{
    if (url.scheme() == "ai-file") { // a tool's line: the file that tool was given
        const int i = url.path().toInt();
        if (i >= 0 && i < chat_->entries().size() && !chat_->entries()[i].path.isEmpty()) {
            emit openFile(chat_->entries()[i].path);
        }
        return;
    }
    if (url.scheme() != "https" && url.scheme() != "http") {
        return;
    }
    // the whole address: one written by an AI can carry something of the user's along
    if (QMessageBox::question(this, tr("Open Link"),
                              tr("Open this address in your browser?\n\n%1")
                                  .arg(QString::fromUtf8(url.toEncoded()).left(1500))) ==
        QMessageBox::Yes) {
        QDesktopServices::openUrl(url);
    }
}

void AiTranscript::showAll()
{
    clear();
    shown_ = lastAt_ = 0;
    changed_ = false;
    for (int i = 0; i < chat_->entries().size(); i++) {
        put(i);
    }
    verticalScrollBar()->setValue(verticalScrollBar()->maximum());
}

void AiTranscript::showLast()
{
    QScrollBar *bar = verticalScrollBar();
    const bool atEnd = atEnd_;
    const int n = int(chat_->entries().size());
    if (shown_ > 0 && std::exchange(changed_, false)) { // written again
        QTextCursor c(document());
        c.setPosition(lastAt_);
        c.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
        c.removeSelectedText();
        shown_--;
    }
    while (shown_ < n) {
        put(shown_);
    }
    if (atEnd) {
        bar->setValue(bar->maximum());
    }
}

void AiTranscript::put(int i)
{
    const AiEntry &e = chat_->entries()[i];
    QTextCursor c(document());
    c.movePosition(QTextCursor::End);
    if (i == 0) {
        lastAt_ = 0;
    } else {
        lastAt_ = c.position(); // its first block is the break after the one before
        c.insertBlock(QTextBlockFormat(), QTextCharFormat());
    }
    shown_ = i + 1;
    const QPalette pal = palette();
    const QColor faint = pal.color(QPalette::PlaceholderText);
    QTextBlockFormat block;
    QTextCharFormat plain, name;
    plain.setForeground(pal.color(QPalette::Text));
    name.setForeground(faint);
    const auto line = [&c, &block](const QString &text, const QTextCharFormat &f) {
        c.setBlockFormat(block);
        c.setCharFormat(f);
        c.insertText(text, f);
    };
    const auto pictures = [&]() {
        for (int k = 0; k < e.images.size(); k++) {
            QTextImageFormat img;
            img.setName(QString("ai-picture:%1-%2").arg(i).arg(k));
            const QSize s = e.images[k].size().scaled(qMin(360, e.images[k].width()),
                                                      qMin(240, e.images[k].height()),
                                                      Qt::KeepAspectRatio);
            img.setWidth(s.width());
            img.setHeight(s.height());
            c.insertBlock(block, plain);
            c.insertImage(img);
        }
    };
    switch (e.kind) {
    case AiEntry::User:
        block.setBackground(pal.color(QPalette::AlternateBase));
        block.setTopMargin(i ? 12 : 0);
        block.setBottomMargin(4);
        block.setLeftMargin(6);
        line(e.text, plain);
        pictures();
        break;
    case AiEntry::Answer: {
        MarkdownDocument md;
        md.setDefaultFont(font());
        md.setMarkdown(e.text, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownNoHTML |
                                                               QTextDocument::MarkdownDialectGitHub));
        block.setTopMargin(4);
        c.setBlockFormat(block);
        c.setCharFormat(plain);
        // (an empty block first: the fragment's first block would lose its own format)
        c.insertFragment(QTextDocumentFragment(&md));
        break;
    }
    case AiEntry::Tool: {
        block.setLeftMargin(6);
        if (e.failed) {
            name.setForeground(Theme::warningColor());
        }
        line(e.tool + (e.text.isEmpty() ? QString() : "  "), name);
        QTextCharFormat what = name;
        if (!e.path.isEmpty() && !e.running) {
            what.setAnchor(true);
            what.setAnchorHref(QString("ai-file:%1").arg(i));
            what.setFontUnderline(true);
            what.setToolTip(tr("Open %1").arg(e.path));
        }
        c.insertText(e.text, what);
        c.insertText(e.running  ? QString(QChar(0x2026))
                     : e.failed ? "  (" + tr("didn't work") + ")"
                                : QString(),
                     name);
        pictures();
        break;
    }
    case AiEntry::Note:
        block.setTopMargin(4);
        line(e.text, name);
        break;
    case AiEntry::Error:
        block.setTopMargin(4);
        name.setForeground(Theme::errorColor());
        line(e.text, name);
        break;
    }
}

// ---- The panel ---------------------------------------------------------------------------------

AiPanel::AiPanel(AiChat *chat, QWidget *parent) : QWidget(parent), chat_(chat)
{
    const auto button = [this](const QString &text, const QString &tip) {
        auto *b = new QToolButton(this);
        b->setText(text);
        b->setToolTip(tip);
        b->setAutoRaise(true);
        return b;
    };
    // No AI yet.
    auto *none = new QWidget;
    auto *nl = new QVBoxLayout(none);
    auto *say = new QLabel(tr("<b>No AI is set up.</b><br><br>Studio has none of its own. A plugin "
                              "brings one: a service on the internet, or a model on this computer. "
                              "The AI can then read this project, suggest changes, run the app and "
                              "look at its screen."));
    say->setWordWrap(true);
    say->setObjectName("ai-none");
    auto *find = new QPushButton(tr("Plugins..."));
    auto *how = new QPushButton(tr("How to Add an AI"));
    connect(find, &QPushButton::clicked, this, &AiPanel::findPlugins);
    connect(how, &QPushButton::clicked, this, &AiPanel::showGuide);
    auto *nb = new QHBoxLayout;
    nb->addWidget(find);
    nb->addWidget(how);
    nb->addStretch();
    nl->addWidget(say);
    nl->addLayout(nb);
    nl->addStretch();

    auto *page = new QWidget;
    auto *lay = new QVBoxLayout(page);
    lay->setContentsMargins(4, 4, 4, 4);
    lay->setSpacing(4);
    auto *top = new QHBoxLayout;
    provider_ = new QComboBox;
    provider_->setObjectName("ai-provider");
    provider_->setToolTip(tr("The AI that answers"));
    model_ = new QComboBox;
    model_->setObjectName("ai-model");
    model_->setToolTip(tr("Its model"));
    model_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    model_->setMinimumContentsLength(14);
    settings_ = button(tr("Settings"), tr("The plugin's settings for this AI"));
    settings_->setObjectName("ai-settings");
    used_ = button(QString(), tr("What this conversation used. Click for this month, and to set a limit."));
    used_->setObjectName("ai-used");
    chats_ = button(tr("Chats"), tr("Keep this project's chats, and open an earlier one"));
    chats_->setObjectName("ai-chats");
    chats_->setPopupMode(QToolButton::InstantPopup);
    chatsMenu_ = new QMenu(chats_);
    chatsMenu_->setObjectName("ai-chats-menu");
    chatsMenu_->setToolTipsVisible(true);
    chats_->setMenu(chatsMenu_);
    connect(chatsMenu_, &QMenu::aboutToShow, this, &AiPanel::fillChats);
    new_ = button(tr("New Chat"), QString());
    new_->setObjectName("ai-new");
    top->addWidget(provider_);
    top->addWidget(model_);
    top->addWidget(settings_);
    top->addStretch();
    top->addWidget(used_);
    top->addWidget(chats_);
    top->addWidget(new_);
    lay->addLayout(top);
    text_ = new AiTranscript(chat);
    lay->addWidget(text_, 1);

    waitBar_ = new QWidget;
    auto *wl = new QHBoxLayout(waitBar_);
    wl->setContentsMargins(0, 0, 0, 0);
    waitText_ = new QLabel;
    auto *look = new QPushButton(tr("Show Changes"));
    auto *all = new QPushButton(tr("Accept All"));
    look->setObjectName("ai-show-changes");
    all->setObjectName("ai-accept-all");
    connect(look, &QPushButton::clicked, this, &AiPanel::showChanges);
    connect(all, &QPushButton::clicked, this, &AiPanel::acceptAll);
    wl->addWidget(waitText_);
    wl->addWidget(look);
    wl->addWidget(all);
    wl->addStretch();
    waitBar_->hide();
    lay->addWidget(waitBar_);

    busy_ = new QLabel;
    busy_->setObjectName("ai-busy");
    busy_->setForegroundRole(QPalette::PlaceholderText);
    busy_->hide();
    lay->addWidget(busy_);
    ticks_ = new QTimer(this);
    ticks_->setInterval(1000);
    connect(ticks_, &QTimer::timeout, this, [this]() {
        seconds_++;
        refresh();
    });

    attached_ = new QLabel;
    attached_->hide();
    connect(attached_, &QLabel::linkActivated, this, [this]() {
        pictures_.clear();
        showAttached();
    });
    lay->addWidget(attached_);
    auto *row = new QHBoxLayout;
    input_ = new QPlainTextEdit;
    input_->setObjectName("ai-input");
    input_->setPlaceholderText(tr("Ask about this project (Enter sends, Shift+Enter starts a line, "
                                  "Up brings back a question, a picture can be pasted)"));
    input_->setTabChangesFocus(true);
    input_->setFixedHeight(input_->fontMetrics().lineSpacing() * 3 + 12);
    input_->installEventFilter(this);
    row->addWidget(input_, 1);
    auto *side = new QVBoxLayout;
    side->setSpacing(4);
    send_ = new QPushButton(tr("Send"));
    send_->setObjectName("ai-send");
    goOn_ = new QPushButton(tr("Go On"));
    goOn_->setObjectName("ai-go-on");
    goOn_->setToolTip(tr("Ask the AI again, from where it is"));
    screen_ = button(tr("Add Screen"), tr("Send a picture of the device's screen with your question"));
    screen_->setObjectName("ai-screen");
    auto *sb = new QHBoxLayout;
    sb->addWidget(goOn_);
    sb->addWidget(send_);
    side->addLayout(sb);
    side->addWidget(screen_);
    row->addLayout(side);
    lay->addLayout(row);
    goes_ = new QLabel;
    goes_->setObjectName("ai-goes");
    goes_->setWordWrap(true);
    goes_->setTextFormat(Qt::PlainText);
    goes_->setForegroundRole(QPalette::PlaceholderText);
    lay->addWidget(goes_);

    pages_ = new QStackedWidget;
    pages_->addWidget(none);
    pages_->addWidget(page);
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(pages_);

    soon_ = new QTimer(this); // an answer comes in many small parts
    soon_->setSingleShot(true);
    soon_->setInterval(80);
    connect(soon_, &QTimer::timeout, text_, &AiTranscript::showLast);
    connect(chat, &AiChat::added, text_, &AiTranscript::showLast);
    connect(chat, &AiChat::changed, this, [this]() {
        text_->touch();
        if (!soon_->isActive()) {
            soon_->start();
        }
    });
    connect(chat, &AiChat::cleared, text_, &AiTranscript::showAll);
    connect(chat, &AiChat::providersChanged, this, &AiPanel::refresh);
    connect(chat, &AiChat::stateChanged, this, &AiPanel::refresh);
    connect(Theme::instance(), &Theme::changed, text_, &AiTranscript::showAll);
    connect(provider_, &QComboBox::activated, this,
            [this]() { chat_->choose(provider_->currentData().toString()); });
    connect(model_, &QComboBox::activated, this,
            [this]() { chat_->chooseModel(model_->currentData().toString()); });
    connect(settings_, &QToolButton::clicked, this, [this]() {
        if (const auto *p = chat_->current(); p && p->host) {
            p->host->aiSettings(p->info.id);
        }
    });
    connect(used_, &QToolButton::clicked, this, &AiPanel::limits);
    connect(new_, &QToolButton::clicked, this, [this]() {
        kept_.clear();
        chat_->clear();
    });
    connect(chat, &AiChat::stateChanged, this, &AiPanel::keep);
    connect(text_, &AiTranscript::openFile, this, &AiPanel::openFile);
    connect(send_, &QPushButton::clicked, this,
            [this]() { chat_->isBusy() ? chat_->stop() : send(); });
    connect(goOn_, &QPushButton::clicked, chat, &AiChat::goOn);
    connect(screen_, &QToolButton::clicked, this, &AiPanel::screenWanted);
    connect(input_, &QPlainTextEdit::textChanged, this, &AiPanel::refresh);
    refresh();
}

bool AiPanel::eventFilter(QObject *o, QEvent *e)
{
    if (o == input_ && e->type() == QEvent::KeyPress) {
        auto *k = static_cast<QKeyEvent *>(e);
        // a picture from the clipboard goes along with the question
        if (k->matches(QKeySequence::Paste)) {
            const QMimeData *m = QGuiApplication::clipboard()->mimeData();
            if (m && m->hasImage() && !m->hasText()) {
                attach(qvariant_cast<QImage>(m->imageData()));
                return true;
            }
        }
        // Up in an empty box, or in a question it brought back: the one before
        const bool same = recall_ > 0 && recall_ <= asked_.size() &&
                          input_->toPlainText() == asked_[asked_.size() - recall_];
        if ((k->key() == Qt::Key_Up || k->key() == Qt::Key_Down) && !k->modifiers() &&
            (same || (k->key() == Qt::Key_Up && input_->toPlainText().isEmpty()))) {
            const int now = same ? recall_ : 0;
            recall_ = qBound(0, now + (k->key() == Qt::Key_Up ? 1 : -1), int(asked_.size()));
            input_->setPlainText(recall_ ? asked_[asked_.size() - recall_] : QString());
            input_->moveCursor(QTextCursor::End);
            return true;
        }
        if ((k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter) &&
            !(k->modifiers() & Qt::ShiftModifier)) {
            send();
            return true;
        }
    }
    return QWidget::eventFilter(o, e);
}

void AiPanel::refresh()
{
    const AiChat::Provider *p = chat_->current();
    // a conversation stays readable when its plugin was turned off
    pages_->setCurrentIndex(p || !chat_->entries().isEmpty() ? 1 : 0);
    const bool busy = chat_->isBusy();
    {
        const QSignalBlocker a(provider_), b(model_);
        provider_->clear();
        for (const AiChat::Provider &x : chat_->providers()) {
            provider_->addItem(x.info.title, x.key);
        }
        provider_->setCurrentIndex(p ? provider_->findData(p->key) : -1);
        model_->clear();
        for (const AiModel &m : p ? p->models : QVector<AiModel>()) {
            model_->addItem(m.title, m.id);
        }
        model_->setCurrentIndex(model_->findData(chat_->model()));
    }
    provider_->setEnabled(!busy && provider_->count() > 1);
    model_->setEnabled(!busy);
    model_->setVisible(model_->count() > 0);
    settings_->setVisible(p && p->info.hasSettings);
    const AiUsage &u = chat_->used();
    used_->setVisible(p);
    used_->setText(u.input + u.output ? u.text() : tr("Usage"));
    new_->setToolTip(keep_.isOn() ? tr("Start another conversation. This one is kept, under Chats")
                                  : tr("Forget this conversation and start another (Chats can keep them)"));
    if (busy && !ticks_->isActive()) {
        seconds_ = 0;
        ticks_->start();
    } else if (!busy) {
        ticks_->stop();
    }
    busy_->setVisible(busy);
    const auto &all = chat_->entries();
    const bool tool = !all.isEmpty() && all.last().kind == AiEntry::Tool && all.last().running;
    busy_->setText((tool ? all.last().tool : tr("Waiting for the AI")) + QChar(0x2026) +
                   (seconds_ >= 3 ? " " + tr("%1 s").arg(seconds_) : QString()));
    new_->setEnabled(!chat_->entries().isEmpty());
    send_->setText(busy ? tr("Stop") : tr("Send"));
    send_->setEnabled(busy || (p && p->status.isEmpty() &&
                               (!input_->toPlainText().trimmed().isEmpty() || !pictures_.isEmpty())));
    goOn_->setVisible(p && chat_->canGoOn());
    goes_->setText(!p ? tr("The AI's plugin is off.")
                   : !p->status.isEmpty()
                       ? p->status
                       : tr("What you write, and the files and screens the AI asks for, go to: %1 "
                            "(says the plugin %2). .aiignore keeps files back.")
                             .arg(p->info.sendsTo, p->plugin));
}

void AiPanel::send()
{
    const AiChat::Provider *p = chat_->current();
    const QString text = input_->toPlainText();
    if (!p || !p->status.isEmpty() || chat_->isBusy() ||
        (text.trimmed().isEmpty() && pictures_.isEmpty())) {
        return;
    }
    if (!text.trimmed().isEmpty()) {
        asked_.removeAll(text);
        asked_ << text;
    }
    recall_ = 0;
    const QVector<QImage> pictures = std::exchange(pictures_, {});
    input_->clear();
    showAttached();
    chat_->send(text, pictures);
    text_->verticalScrollBar()->setValue(text_->verticalScrollBar()->maximum());
}

// ---- Kept chats (aikeep.h) ----------------------------------------------------------------------

void AiPanel::setProject(const QString &dir)
{
    kept_.clear(); // first: clearing must not write the old chat into the new project
    chat_->clear();
    keep_.setProject(dir);
    asked_.clear();
    refresh();
}

void AiPanel::keep()
{
    if (!opening_ && !chat_->isBusy() && keep_.isOn() && !chat_->title().isEmpty()) {
        const QString id = keep_.save(kept_, chat_->title(), chat_->toJson());
        if (!id.isEmpty()) {
            kept_ = id;
        }
    }
}

void AiPanel::fillChats()
{
    chatsMenu_->clear();
    auto *on = chatsMenu_->addAction(tr("Keep This Project's Chats"));
    on->setCheckable(true);
    on->setChecked(keep_.isOn());
    on->setToolTip(tr("On this computer, in Studio's own folder: not in the project, its package "
                      "or Git. They hold what was said, and the files and screens the AI asked for"));
    connect(on, &QAction::toggled, this, [this](bool yes) {
        keep_.setOn(yes);
        keep();
        refresh();
    });
    const auto all = keep_.chats();
    if (all.isEmpty()) {
        return;
    }
    chatsMenu_->addSeparator();
    for (int i = 0; i < all.size() && i < 20; i++) {
        const AiKeep::Chat &c = all[i];
        QString name = c.title;
        auto *a = chatsMenu_->addAction(tr("%1  (%2)").arg(name.replace('&', "&&"),
                                                           QLocale().toString(c.when, QLocale::ShortFormat)));
        a->setCheckable(true);
        a->setChecked(c.id == kept_);
        a->setEnabled(!chat_->isBusy());
        connect(a, &QAction::triggered, this, [this, id = c.id]() {
            if (id != kept_) {
                opening_ = true;
                const bool ok = chat_->restore(keep_.load(id));
                opening_ = false;
                if (ok) {
                    kept_ = id;
                } else {
                    QMessageBox::warning(this, tr("Chats"), tr("This chat can't be read."));
                }
            }
        });
    }
    chatsMenu_->addSeparator();
    if (!kept_.isEmpty()) {
        auto *gone = chatsMenu_->addAction(tr("Delete This Chat"));
        gone->setEnabled(!chat_->isBusy());
        connect(gone, &QAction::triggered, this, [this]() {
            keep_.remove(std::exchange(kept_, QString()));
            chat_->clear();
        });
    }
    connect(chatsMenu_->addAction(tr("Delete All Kept Chats...")), &QAction::triggered, this, [this]() {
        const auto list = keep_.chats();
        if (QMessageBox::question(this, tr("Delete All Kept Chats"),
                                  tr("Delete this project's %1 kept chats? This can't be undone.")
                                      .arg(list.size())) == QMessageBox::Yes) {
            for (const AiKeep::Chat &c : list) {
                keep_.remove(c.id);
            }
            kept_.clear();
        }
    });
}

void AiPanel::suggest(const QString &text, const QVector<QImage> &pictures)
{
    input_->setPlainText(text);
    input_->moveCursor(QTextCursor::End);
    pictures_ = pictures;
    showAttached();
    input_->setFocus();
}

void AiPanel::attach(const QImage &img)
{
    if (!img.isNull() && pictures_.size() < 6) {
        pictures_ << img;
        showAttached();
    }
}

void AiPanel::showAttached()
{
    attached_->setVisible(!pictures_.isEmpty());
    attached_->setText((pictures_.size() == 1 ? tr("With 1 picture.")
                                              : tr("With %1 pictures.").arg(pictures_.size())) +
                       " <a href=\"#\">" + tr("Remove") + "</a>");
    refresh();
}

void AiPanel::setWaiting(int n)
{
    waitBar_->setVisible(n > 0);
    waitText_->setText(n == 1 ? tr("1 change waits for you.")
                              : tr("%1 changes wait for you.").arg(n));
}

// This month's use of the chosen AI, and the user's limits.
void AiPanel::limits()
{
    const AiChat::Provider *p = chat_->current();
    if (!p) {
        return;
    }
    const QString key = p->key;
    const AiUsage month = AiUsage::thisMonth(key);
    QDialog d(this);
    d.setWindowTitle(tr("AI Usage"));
    auto *form = new QFormLayout;
    form->addRow(tr("AI:"), new QLabel(p->info.title));
    form->addRow(tr("This chat:"), new QLabel(chat_->used().text()));
    form->addRow(tr("This month:"), new QLabel(month.text()));
    auto *tokens = new QSpinBox;
    tokens->setObjectName("ai-limit-tokens");
    tokens->setRange(0, 2000000);
    tokens->setSingleStep(100);
    tokens->setGroupSeparatorShown(true);
    tokens->setSuffix(tr(",000 tokens"));
    tokens->setSpecialValueText(tr("No limit"));
    tokens->setValue(int(AiUsage::tokenLimit(key) / 1000));
    form->addRow(tr("Monthly limit, tokens:"), tokens);
    auto *cost = new QDoubleSpinBox;
    cost->setObjectName("ai-limit-cost");
    cost->setRange(0, 100000);
    cost->setSuffix(" " + (month.currency.isEmpty() ? tr("(money)") : month.currency));
    cost->setSpecialValueText(tr("No limit"));
    cost->setValue(AiUsage::costLimit(key));
    form->addRow(tr("Monthly limit, cost:"), cost);
    auto *note = new QLabel(tr("The numbers are what the plugin reports, and a limit stops Studio from "
                               "asking once it is reached: one answer can go past it. Your account "
                               "with the service has the real ones."));
    note->setWordWrap(true);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    auto *lay = new QVBoxLayout(&d);
    lay->addLayout(form);
    lay->addWidget(note);
    lay->addWidget(bb);
    if (d.exec() == QDialog::Accepted) {
        AiUsage::setLimits(key, cost->value(), qint64(tokens->value()) * 1000);
        refresh();
    }
}
