#include "guideview.h"

#include <QAbstractTextDocumentLayout>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSplitter>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextTable>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace
{
// mdBook's heading ids: lower case, spaces to '-', other punctuation dropped.
QString slug(const QString &heading)
{
    QString out;
    for (QChar c : heading.trimmed().toLower()) {
        if (c.isLetterOrNumber() || c == '_' || c == '-') {
            out += c;
        } else if (c == ' ') {
            out += '-';
        }
    }
    return out;
}
} // namespace

QVariant GuideBrowser::loadResource(int type, const QUrl &name)
{
    if (type == QTextDocument::ImageResource) {
        QImage im = guide_->image(name.toString(), 1);
        if (!im.isNull()) {
            return im;
        }
    }
    return QTextBrowser::loadResource(type, name);
}

GuideView::GuideView(const QString &osDir, QWidget *parent) : QWidget(parent), guide_(osDir)
{
    contents_ = new QTreeWidget;
    contents_->setHeaderHidden(true);
    contents_->setRootIsDecorated(false);
    QTreeWidgetItem *chapter = nullptr;
    int n = 0;
    for (const GuidePage &p : guide_.pages()) {
        QTreeWidgetItem *item;
        if (p.level > 0 && chapter) {
            item = new QTreeWidgetItem(chapter, {p.title});
        } else {
            QString num = p.file == "introduction.md" ? QString() : QString("%1. ").arg(++n);
            item = new QTreeWidgetItem(contents_, {num + p.title});
            chapter = item;
        }
        item->setData(0, Qt::UserRole, p.file);
    }
    contents_->expandAll();
    connect(contents_, &QTreeWidget::itemClicked, this,
            [this](QTreeWidgetItem *item) { showPage(item->data(0, Qt::UserRole).toString()); });

    text_ = new GuideBrowser(&guide_);
    text_->setOpenLinks(false);
    text_->document()->setDocumentMargin(16);
    connect(text_, &QTextBrowser::anchorClicked, this, &GuideView::openLink);

    auto tool = [this](const QString &text, const QString &tip) {
        auto *b = new QToolButton;
        b->setText(text);
        b->setToolTip(tip);
        b->setAutoRaise(true);
        return b;
    };
    backBtn_ = tool(tr("◀ Back"), tr("The page before"));
    fwdBtn_ = tool(tr("Forward ▶"), tr("The next page in your history"));
    webBtn_ =
        tool(tr("Open in Browser"), tr("The built guide (tools/docs.sh) in your web browser"));
    connect(backBtn_, &QToolButton::clicked, this, [this]() {
        if (back_.isEmpty()) {
            return;
        }
        forward_.append({page_, text_->verticalScrollBar()->value()});
        Place p = back_.takeLast();
        showPage(p.file, QString(), false);
        text_->verticalScrollBar()->setValue(p.scroll);
        updateButtons();
    });
    connect(fwdBtn_, &QToolButton::clicked, this, [this]() {
        if (forward_.isEmpty()) {
            return;
        }
        back_.append({page_, text_->verticalScrollBar()->value()});
        Place p = forward_.takeLast();
        showPage(p.file, QString(), false);
        text_->verticalScrollBar()->setValue(p.scroll);
        updateButtons();
    });
    connect(webBtn_, &QToolButton::clicked, this, [this]() {
        QString html = guide_.builtPage(page_);
        if (!html.isEmpty()) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(html));
        }
    });
    find_ = new QLineEdit;
    find_->setPlaceholderText(tr("Find in page"));
    find_->setClearButtonEnabled(true);
    find_->setMaximumWidth(240);
    connect(find_, &QLineEdit::returnPressed, this, &GuideView::findNext);

    auto *bar = new QHBoxLayout;
    bar->setContentsMargins(4, 2, 4, 2);
    bar->addWidget(backBtn_);
    bar->addWidget(fwdBtn_);
    bar->addStretch(1);
    bar->addWidget(find_);
    bar->addWidget(webBtn_);

    auto *right = new QWidget;
    auto *rl = new QVBoxLayout(right);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->setSpacing(0);
    rl->addLayout(bar);
    rl->addWidget(text_, 1);

    auto *split = new QSplitter;
    split->addWidget(contents_);
    split->addWidget(right);
    split->setStretchFactor(1, 1);
    split->setSizes({200, 700});
    auto *main = new QVBoxLayout(this);
    main->setContentsMargins(0, 0, 0, 0);
    main->addWidget(split);

    if (!guide_.isValid()) {
        text_->setPlainText(tr("The guide isn't in %1/sdk/docs.").arg(osDir));
    } else {
        showPage(guide_.pages().first().file, QString(), false);
    }
    updateButtons();
}

void GuideView::showPage(const QString &file, const QString &fragment, bool record)
{
    if (file != page_) {
        if (record && !page_.isEmpty()) {
            back_.append({page_, text_->verticalScrollBar()->value()});
            forward_.clear();
        }
        page_ = file;
        text_->document()->clear();
        text_->document()->setMarkdown(guide_.markdown(file), QTextDocument::MarkdownDialectGitHub);
        text_->verticalScrollBar()->setValue(0);
        for (QTreeWidgetItemIterator it(contents_); *it; ++it) {
            if ((*it)->data(0, Qt::UserRole).toString() == file) {
                QSignalBlocker b(contents_);
                contents_->setCurrentItem(*it);
            }
        }
    }
    if (!fragment.isEmpty() && !scrollToHeading(fragment)) {
        scrollToText(fragment, false);
    }
    updateButtons();
}

bool GuideView::showApi(const QString &api)
{
    QString file = guide_.pageFor(api);
    if (file.isEmpty()) {
        return false;
    }
    showPage(file);
    // The table row or code line that describes it; app.<name> is "<name>(" in the
    // reference's app table.
    if (api.startsWith("app.") && scrollToText(api.section('.', 1) + "(", true)) {
        return true;
    }
    return scrollToText(api + "(", true) || scrollToText(api, true) || true;
}

void GuideView::openLink(const QUrl &url)
{
    if (url.scheme().startsWith("http")) {
        QDesktopServices::openUrl(url);
        return;
    }
    QString path = url.path(), frag = url.fragment();
    if (path.isEmpty() && !frag.isEmpty()) {
        scrollToHeading(frag);
        return;
    }
    QString file = path.section('/', -1);
    if (file.endsWith(".md") && !guide_.title(file).isEmpty()) {
        showPage(file, frag);
    } else if (file.endsWith(".md")) {
        // A link out of the book (e.g. ../README.md): the reference holds it.
        showPage("reference.md", frag);
    }
}

bool GuideView::scrollToHeading(const QString &id)
{
    for (QTextBlock b = text_->document()->begin(); b.isValid(); b = b.next()) {
        if (b.blockFormat().headingLevel() > 0 && slug(b.text()) == id) {
            QTextCursor c(b);
            text_->setTextCursor(c);
            text_->verticalScrollBar()->setValue(
                (int)text_->document()->documentLayout()->blockBoundingRect(b).top() - 8);
            return true;
        }
    }
    return false;
}

bool GuideView::scrollToText(const QString &needle, bool preferTables)
{
    QTextDocument *doc = text_->document();
    QTextCursor first, best;
    for (QTextCursor c = doc->find(needle, 0, QTextDocument::FindCaseSensitively); !c.isNull();
         c = doc->find(needle, c, QTextDocument::FindCaseSensitively)) {
        if (first.isNull()) {
            first = c;
        }
        // A table cell or a code line is where a call is described.
        if (c.currentTable() || c.block().blockFormat().nonBreakableLines() ||
            c.charFormat().fontFixedPitch()) {
            if (!preferTables || c.currentTable() || best.isNull()) {
                best = c;
            }
            if (c.currentTable()) {
                break;
            }
        }
    }
    QTextCursor c = best.isNull() ? first : best;
    if (c.isNull()) {
        return false;
    }
    text_->setTextCursor(c); // selected, so it stands out
    QRect r = text_->cursorRect(c);
    text_->verticalScrollBar()->setValue(text_->verticalScrollBar()->value() + r.top() - 60);
    return true;
}

void GuideView::findNext()
{
    QString t = find_->text();
    if (t.isEmpty()) {
        return;
    }
    if (!text_->find(t)) {
        text_->moveCursor(QTextCursor::Start);
        text_->find(t);
    }
}

void GuideView::updateButtons()
{
    backBtn_->setEnabled(!back_.isEmpty());
    fwdBtn_->setEnabled(!forward_.isEmpty());
    webBtn_->setVisible(!guide_.builtPage(page_.isEmpty() ? "index.md" : page_).isEmpty());
}
