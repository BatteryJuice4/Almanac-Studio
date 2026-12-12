// pluginwindow.cpp — see pluginwindow.h.
#include "pluginwindow.h"

#include "aichat.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

#include "codeeditor.h"
#include "mainwindow.h"
#include "mcptools.h"
#include "plugins.h"
#include "search.h"
#include "secretstore.h"
#include "simlib.h"

PluginWindow::PluginWindow(MainWindow *w) : QObject(w), w_(w) {}

// ---- The project and its files ------------------------------------------------------------

PluginProject PluginWindow::project() const
{
    const Project &p = w_->project_;
    if (!p.isOpen()) {
        return {};
    }
    return {p.id, p.name,
            p.plugin                        ? QStringLiteral("plugin")
            : p.lang == Project::Lang::C    ? QStringLiteral("c")
            : p.lang == Project::Lang::Rust ? QStringLiteral("rust")
                                            : QStringLiteral("lua")};
}

QStringList PluginWindow::files() const
{
    return w_->project_.isOpen() ? searchableFiles(w_->project_.dir) : QStringList();
}

bool PluginWindow::read(const QString &rel, QString *text, QString *error) const
{
    QString abs;
    if (!w_->project_.isOpen()) {
        *error = tr("no project is open");
        return false;
    }
    if (!w_->mcpTools_->insideProject(rel, &abs)) {
        *error = tr("%1 is outside the project").arg(rel);
        return false;
    }
    bool unsaved = false, ok = true;
    if (QFileInfo(abs).size() > (8 << 20)) {
        *error = tr("%1 is too big").arg(rel);
        return false;
    }
    *text = w_->mcpTools_->currentText(
        QDir(w_->project_.dir).relativeFilePath(QDir::cleanPath(w_->project_.path(rel))), abs,
        &unsaved, &ok);
    if (!ok) {
        *error = QFileInfo(abs).isFile() ? tr("%1 is not a text file").arg(rel)
                                         : tr("there is no %1").arg(rel);
    }
    return ok;
}

bool PluginWindow::readBytes(const QString &rel, QByteArray *data, QString *error) const
{
    QString abs;
    if (!w_->project_.isOpen()) {
        *error = tr("no project is open");
        return false;
    }
    if (!w_->mcpTools_->insideProject(rel, &abs)) {
        *error = tr("%1 is outside the project").arg(rel);
        return false;
    }
    QFile f(abs);
    if (!QFileInfo(abs).isFile() || !f.open(QIODevice::ReadOnly)) {
        *error = tr("there is no %1").arg(rel);
        return false;
    }
    if (f.size() > (8 << 20)) {
        *error = tr("%1 is too big").arg(rel);
        return false;
    }
    *data = f.readAll();
    return true;
}

bool PluginWindow::write(const QString &rel, const QString &text, QString *error)
{
    return w_->mcpTools_->writeNow(QDir::cleanPath(rel), text, error);
}

bool PluginWindow::open(const QString &rel, int line)
{
    QString abs;
    if (!w_->mcpTools_->insideProject(rel, &abs) || !QFileInfo(abs).isFile()) {
        return false;
    }
    CodeEditor *ed = w_->openFile(QDir::cleanPath(rel));
    if (ed && line > 0) {
        ed->goToLine(line);
    }
    return true;
}

static CodeEditor *editorIn(MainWindow *w, const QString &dir, QString *rel)
{
    auto *ed = qobject_cast<CodeEditor *>(w->currentTab());
    *rel = ed && !dir.isEmpty() ? QDir(dir).relativeFilePath(ed->path()) : QString();
    return rel->isEmpty() || rel->startsWith("..") ? nullptr : ed;
}

QString PluginWindow::editorFile() const
{
    QString rel;
    return editorIn(w_, w_->project_.dir, &rel) ? rel : QString();
}

QString PluginWindow::selection() const
{
    QString rel;
    CodeEditor *ed = editorIn(w_, w_->project_.dir, &rel);
    return ed ? ed->textCursor().selectedText().replace(QChar::ParagraphSeparator, '\n')
              : QString();
}

bool PluginWindow::insert(const QString &text)
{
    QString rel, abs;
    CodeEditor *ed = editorIn(w_, w_->project_.dir, &rel);
    if (!ed || ed->isReadOnly() || !w_->mcpTools_->refusal(rel, &abs).isEmpty()) {
        return false;
    }
    ed->textCursor().insertText(text); // one step for Undo; the user saves
    return true;
}

// ---- Problems ------------------------------------------------------------------------------

void PluginWindow::problems(PluginHost *host, const QString &source,
                            const QVector<PluginProblem> &list)
{
    problems_[host][source] = list;
    w_->problemsTimer_->start();
}

QVector<PluginWindow::Found> PluginWindow::allProblems() const
{
    QVector<Found> out;
    for (auto h = problems_.constBegin(); h != problems_.constEnd(); ++h) {
        for (const QVector<PluginProblem> &l : h.value()) {
            for (const PluginProblem &p : l) {
                out << Found{h.key()->info().name, p};
            }
        }
    }
    return out;
}

void PluginWindow::clearProblems()
{
    problems_.clear();
}

// ---- The device ----------------------------------------------------------------------------

bool PluginWindow::deviceRuns() const
{
    return w_->device_->isRunning();
}

bool PluginWindow::command(const QString &text)
{
    if (!pluginMayCommand(text)) {
        return false;
    }
    w_->device_->command(text);
    return true;
}

void PluginWindow::tap(int x, int y)
{
    w_->device_->pen(SimDevice::PenDown, x, y);
    QTimer::singleShot(60, this, [this, x, y]() { w_->device_->pen(SimDevice::PenUp, x, y); });
}

bool PluginWindow::key(const QString &name)
{
    const int k = int(pluginKeys().indexOf(name));
    if (k < 0) {
        return false;
    }
    w_->device_->key(SIMLIB_KEY_POWER + k, true);
    QTimer::singleShot(80, this, [this, k]() { w_->device_->key(SIMLIB_KEY_POWER + k, false); });
    return true;
}

// ---- Panels: a picture ----------------------------------------------------------------------

// Shown as it is, or in whole multiples: pixel art stays sharp.
class PluginPicture : public QWidget
{
  public:
    explicit PluginPicture(int scale) : scale_(scale)
    {
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }
    void setPicture(const QImage &i)
    {
        image_ = i;
        updateGeometry();
        update();
    }
    const QImage &picture() const
    {
        return image_;
    }
    QSize sizeHint() const override
    {
        return image_.isNull() ? QSize(16, 16) : image_.size() * scale_;
    }
    std::function<void(QPoint)> clicked;

  protected:
    void paintEvent(QPaintEvent *) override
    {
        if (!image_.isNull()) {
            QPainter p(this);
            p.drawImage(QRect(QPoint(0, 0), image_.size() * scale_), image_);
        }
    }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        const QPoint at = e->position().toPoint() / scale_;
        if (clicked && e->button() == Qt::LeftButton && e->position().x() >= 0 &&
            e->position().y() >= 0 && image_.rect().contains(at)) {
            clicked(at);
        }
    }

  private:
    QImage image_;
    int scale_;
};

// ---- Panels --------------------------------------------------------------------------------

void PluginWindow::panel(PluginHost *host, const QString &id, const QString &title,
                         const QString &dock)
{
    QPointer<QDockWidget> &d = panels_[host][id];
    if (d) {
        d->setWindowTitle(title);
        return;
    }
    d = new QDockWidget(title, w_);
    d->setObjectName("plugin-" + host->info().id + "-" + id);
    d->setWidget(new QWidget);
    w_->addPluginDock(d, dock);
}

// A tree's item by its number, 0: none.
static void choose(QTreeWidget *t, int number)
{
    for (QTreeWidgetItemIterator i(t); *i; ++i) {
        if ((*i)->data(0, Qt::UserRole).toInt() == number) {
            t->setCurrentItem(*i); // opens what it is in
            return;
        }
    }
    t->setCurrentItem(nullptr);
}

void PluginWindow::showRows(PluginHost *host, const QString &id, const PluginRows &rows)
{
    QDockWidget *d = panels_.value(host).value(id);
    if (!d) {
        return;
    }
    auto *page = new QWidget;
    auto *lay = new QVBoxLayout(page);
    bool grows = false;
    const QPointer<PluginHost> h(host);
    for (const QVector<PluginItem> &row : rows) {
        auto *line = new QHBoxLayout;
        bool tall = false, wide = false;
        for (const PluginItem &it : row) {
            QWidget *w = nullptr;
            // told after the event is over: the plugin may put another page in place
            const auto tell = [this, h, on = it.on](QWidget *from) {
                const QPointer<QWidget> p(from);
                QTimer::singleShot(0, this, [h, on, p]() {
                    if (h && p && p->property("live").toBool()) {
                        h->panelUsed(on, valueOf(p));
                    }
                });
            };
            if (it.kind == "button") {
                auto *b = new QPushButton(QString(it.text).replace('&', "&&"));
                connect(b, &QPushButton::clicked, b, [tell, b]() { tell(b); });
                w = b;
            } else if (it.kind == "field" || it.kind == "password") {
                auto *f = new QLineEdit(it.text);
                if (it.kind == "password") {
                    f->setEchoMode(QLineEdit::Password);
                }
                connect(f, &QLineEdit::editingFinished, f, [tell, f]() {
                    if (f->isModified()) { // also comes when it loses the focus
                        f->setModified(false);
                        tell(f);
                    }
                });
                w = f;
                wide = true;
            } else if (it.kind == "text") {
                auto *t = new QPlainTextEdit(it.text);
                t->setReadOnly(it.on < 0);
                if (it.on >= 0) {
                    auto *soon = new QTimer(t);
                    soon->setSingleShot(true);
                    soon->setInterval(400);
                    connect(t, &QPlainTextEdit::textChanged, soon, qOverload<>(&QTimer::start));
                    connect(soon, &QTimer::timeout, t, [tell, t]() { tell(t); });
                }
                w = t;
                tall = wide = true;
            } else if (it.kind == "check") {
                auto *c = new QCheckBox(QString(it.text).replace('&', "&&"));
                c->setChecked(it.chosen);
                connect(c, &QCheckBox::clicked, c, [tell, c]() { tell(c); });
                w = c;
            } else if (it.kind == "list") {
                auto *l = new QListWidget;
                l->addItems(it.items);
                l->setCurrentRow(it.chosen - 1);
                connect(l, &QListWidget::itemClicked, l, [tell, l]() { tell(l); });
                w = l;
                tall = wide = true;
            } else if (it.kind == "tree") {
                auto *t = new QTreeWidget;
                t->setHeaderHidden(true);
                QVector<QTreeWidgetItem *> above;
                for (int i = 0; i < it.items.size(); i++) {
                    const int level = int(qMin(qsizetype(it.levels[i]), above.size()));
                    above.resize(level);
                    auto *n = level ? new QTreeWidgetItem(above.last(), {it.items[i]})
                                    : new QTreeWidgetItem(t, {it.items[i]});
                    n->setData(0, Qt::UserRole, i + 1);
                    n->setExpanded(it.opened[i]);
                    above << n;
                }
                choose(t, it.chosen);
                connect(t, &QTreeWidget::itemClicked, t, [tell, t]() { tell(t); });
                w = t;
                tall = wide = true;
            } else if (it.kind == "picture") {
                auto *p = new PluginPicture(it.scale);
                p->setPicture(it.picture);
                if (it.on >= 0) {
                    p->setCursor(Qt::PointingHandCursor);
                    p->clicked = [h, on = it.on, p](QPoint at) {
                        const QPointer<QWidget> from(p);
                        QTimer::singleShot(0, p, [h, on, from, at]() {
                            if (h && from && from->property("live").toBool()) {
                                PluginValue v;
                                v.known = v.isPoint = true;
                                v.x = at.x();
                                v.y = at.y();
                                h->panelUsed(on, v);
                            }
                        });
                    };
                }
                w = p;
            } else if (it.kind == "choice") {
                auto *c = new QComboBox;
                c->addItems(it.items);
                c->setCurrentIndex(it.chosen - 1);
                connect(c, &QComboBox::activated, c, [tell, c]() { tell(c); });
                w = c;
            } else {
                auto *l = new QLabel(it.text);
                l->setTextFormat(Qt::PlainText); // a plugin's text is never markup
                l->setWordWrap(true);
                w = l;
                wide = true;
            }
            w->setProperty("plugin-id", it.id);
            w->setProperty("live", true);
            line->addWidget(
                w, it.kind == "button" || it.kind == "check" || it.kind == "choice" ||
                           it.kind == "picture"
                       ? 0
                       : 1);
        }
        if (!wide) {
            line->addStretch();
        }
        lay->addLayout(line, tall ? 1 : 0);
        grows = grows || tall;
    }
    if (!grows) {
        lay->addStretch();
    }
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(page);
    if (QWidget *old = d->widget()) {
        for (QWidget *w : old->findChildren<QWidget *>()) {
            w->setProperty("live", false);
        }
        old->deleteLater();
    }
    d->setWidget(scroll);
}

QWidget *PluginWindow::widget(PluginHost *host, const QString &id, const QString &item) const
{
    const QDockWidget *d = panels_.value(host).value(id);
    if (d && d->widget() && !item.isEmpty()) {
        for (QWidget *w : d->widget()->findChildren<QWidget *>()) {
            if (w->property("plugin-id").toString() == item) {
                return w;
            }
        }
    }
    return nullptr;
}

PluginValue PluginWindow::valueOf(const QWidget *w)
{
    PluginValue v;
    v.known = w;
    if (auto *c = qobject_cast<const QCheckBox *>(w)) {
        v.isCheck = true;
        v.number = c->isChecked();
    } else if (auto *l = qobject_cast<const QListWidget *>(w)) {
        v.isChoice = true;
        v.number = l->currentRow() + 1;
        v.text = l->currentItem() ? l->currentItem()->text() : QString();
    } else if (auto *p = dynamic_cast<const PluginPicture *>(w)) {
        const QSize s = p->picture().size();
        v.text = s.isEmpty() ? QString() : QString("%1 x %2").arg(s.width()).arg(s.height());
    } else if (auto *t = qobject_cast<const QTreeWidget *>(w)) {
        v.isChoice = true;
        if (const QTreeWidgetItem *i = t->currentItem()) {
            v.number = i->data(0, Qt::UserRole).toInt();
            v.text = i->text(0);
        }
    } else if (auto *c = qobject_cast<const QComboBox *>(w)) {
        v.isChoice = true;
        v.number = c->currentIndex() + 1;
        v.text = c->currentText();
    } else if (auto *f = qobject_cast<const QLineEdit *>(w)) {
        v.text = f->text();
    } else if (auto *t = qobject_cast<const QPlainTextEdit *>(w)) {
        v.text = t->toPlainText();
    } else if (auto *l = qobject_cast<const QLabel *>(w)) {
        v.text = l->text();
    } else if (auto *b = qobject_cast<const QPushButton *>(w)) {
        v.text = b->text().replace("&&", "&");
    }
    return v;
}

PluginValue PluginWindow::value(PluginHost *host, const QString &id, const QString &item) const
{
    return valueOf(widget(host, id, item));
}

bool PluginWindow::setValue(PluginHost *host, const QString &id, const QString &item,
                            const PluginValue &v)
{
    QWidget *w = widget(host, id, item);
    if (!w) {
        return false;
    }
    const QSignalBlocker quiet(w);
    if (auto *c = qobject_cast<QCheckBox *>(w)) {
        c->setChecked(v.number);
    } else if (auto *l = qobject_cast<QListWidget *>(w)) {
        l->setCurrentRow(v.number - 1);
        l->viewport()->update();
    } else if (auto *t = qobject_cast<QTreeWidget *>(w)) {
        choose(t, v.number);
        t->viewport()->update();
    } else if (auto *p = dynamic_cast<PluginPicture *>(w)) {
        p->setPicture(v.picture);
    } else if (auto *c = qobject_cast<QComboBox *>(w)) {
        c->setCurrentIndex(v.number - 1);
        c->update();
    } else if (auto *f = qobject_cast<QLineEdit *>(w)) {
        f->setText(v.text);
    } else if (auto *t = qobject_cast<QPlainTextEdit *>(w)) {
        t->setPlainText(v.text);
    } else if (auto *l = qobject_cast<QLabel *>(w)) {
        l->setText(v.text);
    } else if (auto *b = qobject_cast<QPushButton *>(w)) {
        b->setText(QString(v.text).replace('&', "&&"));
    }
    return true;
}

QList<QDockWidget *> PluginWindow::docks(PluginHost *host) const
{
    QList<QDockWidget *> out;
    for (const QPointer<QDockWidget> &d : panels_.value(host)) {
        if (d) {
            out << d;
        }
    }
    return out;
}

// ---- Questions, files, the screen -----------------------------------------------------------

void PluginWindow::ask(PluginHost *host, const QString &text, const QStringList &buttons,
                       std::function<void(int)> done)
{
    // not exec(): the plugin's call goes on
    auto *box =
        new QMessageBox(QMessageBox::Question, host->info().name, text, QMessageBox::NoButton, w_);
    box->setTextFormat(Qt::PlainText);
    QList<QAbstractButton *> made;
    for (const QString &b : buttons) {
        made << box->addButton(QString(b).replace('&', "&&"), QMessageBox::AcceptRole);
    }
    QPushButton *none = box->addButton(QMessageBox::Cancel);
    none->hide(); // so that Escape and the close button answer "none"
    box->setEscapeButton(none);
    connect(box, &QDialog::finished, this, [box, made, done]() {
        box->deleteLater();
        done(int(made.indexOf(box->clickedButton())) + 1);
    });
    dialogs_[host] << box;
    box->open();
}

void PluginWindow::chooseFile(
    PluginHost *host, const QString &title, const QString &filter,
    std::function<void(const QString &, const QByteArray &, const QString &)> done)
{
    auto *d = new QFileDialog(w_, tr("%1: %2").arg(host->info().name, title), QString(), filter);
    d->setFileMode(QFileDialog::ExistingFile);
    connect(d, &QDialog::finished, this, [d, done](int result) {
        d->deleteLater();
        const QString path = result == QDialog::Accepted ? d->selectedFiles().value(0) : QString();
        QFile f(path);
        if (path.isEmpty()) {
            done(QString(), QByteArray(), QString());
        } else if (QFileInfo(path).size() > (32 << 20) || !f.open(QIODevice::ReadOnly)) {
            done(QFileInfo(path).fileName(), QByteArray(),
                 tr("it can't be read, or is bigger than 32 MB"));
        } else {
            done(QFileInfo(path).fileName(), f.readAll(), QString());
        }
    });
    dialogs_[host] << d;
    d->open();
}

bool PluginWindow::saveScreen(const QString &rel, QString *error)
{
    QString abs;
    if (!rel.endsWith(".png", Qt::CaseInsensitive)) {
        *error = tr("the file's name must end in .png");
        return false;
    }
    if (*error = w_->mcpTools_->refusal(QDir::cleanPath(rel), &abs); !error->isEmpty()) {
        return false;
    }
    if (!w_->device_->isRunning() || w_->device_->frame().isNull()) {
        *error = tr("the device is not running");
        return false;
    }
    QDir().mkpath(QFileInfo(abs).path());
    if (!w_->device_->frame().save(abs, "PNG")) {
        *error = tr("cannot write %1").arg(rel);
        return false;
    }
    return true;
}

void PluginWindow::openPanel(PluginHost *host, const QString &id)
{
    if (QDockWidget *d = panels_.value(host).value(id)) {
        d->show();
        d->raise();
    }
}

void PluginWindow::secretGet(PluginHost *host, const QString &owner, const QString &name,
                             std::function<void(const QString &, const QString &)> done)
{
    SecretStore::get(owner, name, host, std::move(done));
}

void PluginWindow::secretSet(PluginHost *host, const QString &owner, const QString &name,
                             const QString &value, std::function<void(const QString &)> done)
{
    SecretStore::set(owner, name, value, host, std::move(done));
}

// ---- The AI panel -----------------------------------------------------------------------------

void PluginWindow::aiProvider(PluginHost *host, const AiProviderInfo &p)
{
    w_->aiChat_->addProvider(host, p);
}

void PluginWindow::aiModels(PluginHost *host, const QString &id, const QVector<AiModel> &models)
{
    w_->aiChat_->setModels(host, id, models);
}

void PluginWindow::aiStatus(PluginHost *host, const QString &id, const QString &text)
{
    w_->aiChat_->setStatus(host, id, text);
}

void PluginWindow::aiSaid(PluginHost *host, int request, const QJsonObject &event)
{
    w_->aiChat_->said(host, request, event);
}

void PluginWindow::gone(PluginHost *host)
{
    w_->aiChat_->gone(host);
    for (const QPointer<QDialog> &d : dialogs_.take(host)) {
        if (d) {
            d->disconnect(this); // no answer
            d->hide();
            d->deleteLater();
        }
    }
    for (QDockWidget *d : docks(host)) {
        d->hide();
        d->deleteLater();
    }
    panels_.remove(host);
    if (problems_.remove(host)) {
        w_->problemsTimer_->start();
    }
}
