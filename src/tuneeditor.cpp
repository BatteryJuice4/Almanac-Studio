// tuneeditor.cpp — see tuneeditor.h.
#include "tuneeditor.h"

#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QTextBlock>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#ifdef STUDIO_AUDIO
#include <QAudioFormat>
#include <QAudioSink>
#include <QMediaDevices>
#endif

// ---- Sound out --------------------------------------------------------------------------------

// Plays samples (mml::kRate, mono) once; position() in ms while it plays, -1 when not.
class TunePlayer : public QObject
{
  public:
    using QObject::QObject;
    ~TunePlayer() override
    {
        stop();
    }
    bool play(const QVector<int16_t> &s)
    {
        stop();
#ifdef STUDIO_AUDIO
        QAudioFormat f;
        f.setSampleRate(mml::kRate);
        f.setChannelCount(1);
        f.setSampleFormat(QAudioFormat::Int16);
        QAudioDevice dev = QMediaDevices::defaultAudioOutput();
        if (dev.isNull() || !dev.isFormatSupported(f)) {
            return false;
        }
        data_ = QByteArray(reinterpret_cast<const char *>(s.constData()), s.size() * 2);
        buf_ = new QBuffer(&data_, this);
        buf_->open(QIODevice::ReadOnly);
        sink_ = new QAudioSink(dev, f, this);
        sink_->start(buf_);
        lengthMs_ = int(qint64(s.size()) * 1000 / mml::kRate);
        clock_.start();
        return sink_->error() == QAudio::NoError;
#else
        Q_UNUSED(s);
        return false;
#endif
    }
    void stop()
    {
#ifdef STUDIO_AUDIO
        if (sink_) {
            sink_->stop();
            delete sink_;
            sink_ = nullptr;
        }
        delete buf_;
        buf_ = nullptr;
#endif
        lengthMs_ = -1;
    }
    int position() const
    {
        if (lengthMs_ < 0) {
            return -1;
        }
        int ms = int(clock_.elapsed());
        return ms <= lengthMs_ ? ms : -1;
    }

  private:
#ifdef STUDIO_AUDIO
    QAudioSink *sink_ = nullptr;
    QBuffer *buf_ = nullptr;
    QByteArray data_;
#endif
    QElapsedTimer clock_;
    int lengthMs_ = -1;
};

bool TuneEditor::canPlay()
{
#ifdef STUDIO_AUDIO
    return true;
#else
    return false;
#endif
}

// ---- The piano roll ---------------------------------------------------------------------------

static const QColor kVoiceColour[mml::kVoices] = {QColor(0x2f, 0x6f, 0xc0), QColor(0xd9, 0x7a, 0x1e),
                                                  QColor(0x3a, 0x9a, 0x4a)};
static constexpr int kRow = 6, kGutter = 34;

TuneRoll::TuneRoll(QWidget *parent) : QWidget(parent)
{
    setBackgroundRole(QPalette::Base);
    setAutoFillBackground(true);
}

void TuneRoll::setVoices(const QVector<mml::Note> voices[mml::kVoices])
{
    int lo = 200, hi = -1;
    totalMs_ = 0;
    for (int k = 0; k < mml::kVoices; k++) {
        v_[k] = voices[k];
        startMs_[k].clear();
        int t = 0;
        for (const mml::Note &n : v_[k]) {
            startMs_[k] << t;
            t += n.ms;
            if (n.midi >= 0) {
                lo = qMin(lo, n.midi);
                hi = qMax(hi, n.midi);
            }
        }
        totalMs_ = qMax(totalMs_, t);
    }
    if (hi < 0) {
        lo = 60;
        hi = 72;
    }
    lo_ = lo - 2;
    hi_ = qMax(hi + 2, lo_ + 14);
    updateGeometry();
    resize(sizeHint());
    update();
}

void TuneRoll::setPlayhead(int ms)
{
    if (ms != playhead_) {
        playhead_ = ms;
        update();
    }
}

void TuneRoll::setPxPerMs(double s)
{
    scale_ = qBound(0.02, s, 1.0);
    updateGeometry();
    resize(sizeHint());
    update();
}

QSize TuneRoll::sizeHint() const
{
    return {kGutter + int(totalMs_ * scale_) + 40, (hi_ - lo_ + 1) * kRow + 2};
}

int TuneRoll::yOf(int midi) const
{
    return (hi_ - midi) * kRow + 1;
}

QRect TuneRoll::noteRect(int voice, int index) const
{
    if (voice < 0 || voice >= mml::kVoices || index < 0 || index >= v_[voice].size()) {
        return {};
    }
    const mml::Note &n = v_[voice][index];
    int x = kGutter + int(startMs_[voice][index] * scale_);
    int w = qMax(2, int(n.ms * scale_) - 1);
    if (n.midi < 0) {
        return QRect(x, height() - 4, w, 3); // a rest: a mark along the bottom
    }
    return QRect(x, yOf(n.midi), w, kRow - 1);
}

void TuneRoll::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    const QColor line = palette().color(QPalette::Mid);
    const QColor text = palette().color(QPalette::Text);
    QFont f = font();
    f.setPointSizeF(f.pointSizeF() * 0.8);
    p.setFont(f);
    for (int m = lo_; m <= hi_; m++) { // the black keys' rows shaded, the Cs named
        int y = yOf(m);
        int pc = m % 12;
        if (pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10) {
            p.fillRect(kGutter, y, width() - kGutter, kRow, palette().color(QPalette::AlternateBase));
        }
        if (pc == 0) {
            p.setPen(line);
            p.drawLine(kGutter, y + kRow - 1, width(), y + kRow - 1);
            p.setPen(text);
            p.drawText(QRect(0, y - 6, kGutter - 4, kRow + 10), Qt::AlignRight | Qt::AlignVCenter,
                       mml::noteName(m));
        }
    }
    p.setPen(QPen(line, 1, Qt::DotLine));
    for (int s = 1000; s <= totalMs_ + 1000; s += 1000) { // seconds
        int x = kGutter + int(s * scale_);
        p.drawLine(x, 0, x, height());
    }
    for (int k = 0; k < mml::kVoices; k++) {
        for (int i = 0; i < v_[k].size(); i++) {
            if (v_[k][i].midi < 0 && v_[k][i].hz == 0) {
                continue; // rests are the gaps
            }
            QColor c = kVoiceColour[k];
            c.setAlphaF(0.35 + 0.65 * v_[k][i].vol / 15.0);
            p.fillRect(noteRect(k, i), c);
        }
    }
    if (playhead_ >= 0) {
        int x = kGutter + int(playhead_ * scale_);
        p.setPen(QPen(palette().color(QPalette::Highlight), 2));
        p.drawLine(x, 0, x, height());
    }
}

void TuneRoll::mousePressEvent(QMouseEvent *e)
{
    for (int k = 0; k < mml::kVoices; k++) {
        for (int i = 0; i < v_[k].size(); i++) {
            if (v_[k][i].midi >= 0 && noteRect(k, i).adjusted(0, -1, 0, 1).contains(e->pos())) {
                emit picked(k, i);
                return;
            }
        }
    }
}

void TuneRoll::wheelEvent(QWheelEvent *e)
{
    if (e->modifiers() & Qt::ControlModifier) { // zoom, as the map editor
        setPxPerMs(scale_ * (e->angleDelta().y() > 0 ? 1.25 : 0.8));
        e->accept();
        return;
    }
    QWidget::wheelEvent(e);
}

// ---- The editor -------------------------------------------------------------------------------

TuneEditor::TuneEditor(const QString &path, mml::Lang lang, QWidget *parent)
    : GameDoc(parent), path_(path), lang_(lang)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(4, 4, 4, 4);

    auto *bar = new QHBoxLayout;
    play_ = new QPushButton(tr("Play"), this);
    auto *stopB = new QPushButton(tr("Stop"), this);
    loop_ = new QCheckBox(tr("Loop"), this);
    auto *wavB = new QPushButton(tr("Export WAV..."), this);
    auto *fx = new QPushButton(tr("Sound Effect..."), this);
    fx->setToolTip(tr("Make a short effect (a coin, a jump, a hit) for a voice from a few numbers."));
    if (!canPlay()) {
        play_->setEnabled(false);
        stopB->setEnabled(false);
        loop_->setEnabled(false);
        play_->setToolTip(tr("This Studio was built without sound (Qt Multimedia): export a WAV to listen."));
    }
    bar->addWidget(play_);
    bar->addWidget(stopB);
    bar->addWidget(loop_);
    bar->addWidget(wavB);
    bar->addWidget(fx);
    bar->addStretch();
    v->addLayout(bar);

    // the notes: a click puts one at the cursor, with the length chosen
    auto *keys = new QHBoxLayout;
    keys->setSpacing(2);
    for (const char *n : {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B", "R"}) {
        auto *b = new QPushButton(QString::fromLatin1(n), this);
        b->setObjectName(QStringLiteral("note-") + QString::fromLatin1(n));
        b->setFixedWidth(fontMetrics().horizontalAdvance(QStringLiteral("C#")) + 16);
        connect(b, &QPushButton::clicked, this, [this, n]() { insertNote(QString::fromLatin1(n)); });
        keys->addWidget(b);
    }
    for (const char *n : {"<", ">"}) {
        auto *b = new QPushButton(QString::fromLatin1(n), this);
        b->setToolTip(QString::fromLatin1(n) == "<" ? tr("An octave down") : tr("An octave up"));
        b->setFixedWidth(fontMetrics().horizontalAdvance(QStringLiteral("C#")) + 16);
        connect(b, &QPushButton::clicked, this, [this, n]() { text_->insertPlainText(QString::fromLatin1(n) + ' '); });
        keys->addWidget(b);
    }
    len_ = new QComboBox(this);
    for (int l : {1, 2, 4, 8, 16, 32}) {
        len_->addItem(QStringLiteral("1/%1").arg(l), l);
    }
    len_->setCurrentIndex(3);
    len_->setToolTip(tr("The length of the notes put in"));
    dot_ = new QCheckBox(tr("Dotted"), this);
    keys->addSpacing(8);
    keys->addWidget(len_);
    keys->addWidget(dot_);
    keys->addStretch();
    v->addLayout(keys);

    auto *split = new QSplitter(Qt::Vertical, this);
    roll_ = new TuneRoll;
    auto *scroll = new QScrollArea(split);
    scroll->setWidget(roll_);
    scroll->setWidgetResizable(false);
    scroll->setMinimumHeight(140);
    text_ = new QPlainTextEdit(split);
    text_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    text_->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    split->addWidget(scroll);
    split->addWidget(text_);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    v->addWidget(split, 1);
    status_ = new QLabel(this);
    status_->setWordWrap(true);
    v->addWidget(status_);

    tick_ = new QTimer(this);
    tick_->setInterval(30);
    connect(tick_, &QTimer::timeout, this, [this]() {
        int at = player_ ? player_->position() : -1;
        if (at < 0 && player_ && loop_->isChecked() && tick_->isActive()) {
            play();
            return;
        }
        roll_->setPlayhead(at);
        if (at < 0) {
            tick_->stop();
        }
    });
    connect(play_, &QPushButton::clicked, this, &TuneEditor::play);
    connect(stopB, &QPushButton::clicked, this, &TuneEditor::stop);
    connect(wavB, &QPushButton::clicked, this, [this]() {
        QString f = QFileDialog::getSaveFileName(this, tr("Export WAV"),
                                                 QFileInfo(path_).dir().filePath(QFileInfo(path_).completeBaseName() + ".wav"),
                                                 tr("WAV files (*.wav)"));
        QString err;
        if (!f.isEmpty() && !exportWav(f, &err)) {
            QMessageBox::warning(this, tr("Export WAV"), err);
        }
    });
    connect(fx, &QPushButton::clicked, this, &TuneEditor::makeEffect);
    connect(roll_, &TuneRoll::picked, this, &TuneEditor::pick);
    connect(text_, &QPlainTextEdit::textChanged, this, &TuneEditor::reread);
    connect(text_->document(), &QTextDocument::modificationChanged, this, &GameDoc::modifiedChanged);
}

TuneEditor::~TuneEditor() = default;

QString TuneEditor::starter()
{
    return QStringLiteral("; A tune for the device's pda_tune_play (docs/games.md \"Tunes\").\n"
                          "; @0 is the music's voice, @1 and @2 the others (or effects).\n"
                          "@0\nT132 O4 L8 C E G > C < G E C4 | D F A > D < A F D4\n"
                          "@1\nT132 O3 L4 C G C G | D A D A\n");
}

bool TuneEditor::create(const QString &path, const QString &text, QString *err)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(text.toUtf8()) < 0 || !f.commit()) {
        *err = tr("Can't write %1.").arg(path);
        return false;
    }
    return true;
}

QString TuneEditor::text() const
{
    return text_->toPlainText();
}

void TuneEditor::setText(const QString &t)
{
    text_->setPlainText(t);
    text_->document()->setModified(true);
}

bool TuneEditor::isModified() const
{
    return text_->document()->isModified();
}

QString TuneEditor::codePath() const
{
    QFileInfo fi(path_);
    return fi.dir().filePath(fi.completeBaseName() + '.' + mml::codeSuffix(lang_));
}

bool TuneEditor::load(QString *err)
{
    QFile f(path_);
    if (!f.open(QIODevice::ReadOnly)) {
        *err = tr("Can't read %1.").arg(path_);
        return false;
    }
    loading_ = true;
    text_->setPlainText(QString::fromUtf8(f.readAll()));
    text_->document()->setModified(false);
    loading_ = false;
    reread();
    return true;
}

bool TuneEditor::save(QString *err)
{
    if (!create(path_, text(), err)) {
        return false;
    }
    text_->document()->setModified(false);
    // the code beside it, when every voice reads (else the last good code stays)
    if (problem_.isEmpty()) {
        QString code = codePath();
        QFile old(code);
        if (old.exists() && (!old.open(QIODevice::ReadOnly) || !mml::isGenerated(old.read(300)))) {
            status_->setText(tr("%1 is someone's own file: it is left as it is.").arg(QFileInfo(code).fileName()));
        } else {
            old.close();
            QSaveFile c(code);
            if (!c.open(QIODevice::WriteOnly) ||
                c.write(mml::code(tune_, lang_, QFileInfo(path_).completeBaseName()).toUtf8()) < 0 || !c.commit()) {
                *err = tr("Can't write %1.").arg(code);
                return false;
            }
        }
    }
    emit saved();
    return true;
}

void TuneEditor::reread()
{
    tune_ = mml::split(text());
    problem_.clear();
    QVector<mml::Note> notes[mml::kVoices];
    QList<QTextEdit::ExtraSelection> marks;
    int voices = 0, longest = 0;
    for (int k = 0; k < mml::kVoices; k++) {
        parsed_[k] = mml::parse(tune_.voices[k].text);
        notes[k] = parsed_[k].notes;
        if (!notes[k].isEmpty()) {
            voices++;
            longest = qMax(longest, parsed_[k].ms());
        }
        const mml::Voice &vo = tune_.voices[k];
        if (parsed_[k].errorPos >= 0 && problem_.isEmpty()) {
            int at = parsed_[k].errorPos < vo.at.size() ? vo.at[parsed_[k].errorPos] : int(text().size());
            int line = text_->document()->findBlock(at).blockNumber() + 1;
            problem_ = tr("Voice %1, line %2: %3").arg(k).arg(line).arg(parsed_[k].error);
            QTextEdit::ExtraSelection s;
            s.cursor = QTextCursor(text_->document());
            s.cursor.setPosition(at);
            s.cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
            s.format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
            s.format.setUnderlineColor(Qt::red);
            s.format.setBackground(QColor(255, 0, 0, 40));
            marks << s;
        }
    }
    text_->setExtraSelections(marks);
    roll_->setVoices(notes);
    if (!problem_.isEmpty()) {
        status_->setText(problem_);
        status_->setStyleSheet(QStringLiteral("color: #c00"));
    } else {
        status_->setStyleSheet(QString());
        status_->setText(tr("%1 voices, %2 s. Saving also writes %3 for the app.")
                             .arg(voices)
                             .arg(longest / 1000.0, 0, 'f', 1)
                             .arg(QFileInfo(codePath()).fileName()));
    }
}

void TuneEditor::pick(int voice, int index)
{
    const mml::Note &n = parsed_[voice].notes[index];
    const mml::Voice &vo = tune_.voices[voice];
    if (n.pos >= vo.at.size()) {
        return;
    }
    QTextCursor c(text_->document());
    c.setPosition(vo.at[n.pos]);
    c.setPosition(vo.at[qMin(n.pos + n.len, int(vo.at.size())) - 1] + 1, QTextCursor::KeepAnchor);
    text_->setTextCursor(c);
    text_->setFocus();
    if (canPlay()) { // hear it
        if (!player_) {
            player_ = new TunePlayer(this);
        }
        player_->play(mml::renderNotes({n}));
    }
}

void TuneEditor::insertNote(const QString &name)
{
    QString s = name + QString::number(len_->currentData().toInt()) + (dot_->isChecked() ? "." : "") + ' ';
    QTextCursor c = text_->textCursor();
    if (c.position() > 0 && !text_->document()->characterAt(c.position() - 1).isSpace()) {
        s.prepend(' ');
    }
    c.insertText(s);
    text_->setTextCursor(c);
}

QVector<int16_t> TuneEditor::samples() const
{
    QVector<mml::Note> v[mml::kVoices];
    for (int k = 0; k < mml::kVoices; k++) {
        v[k] = parsed_[k].notes;
    }
    return mml::render(v);
}

void TuneEditor::play()
{
    if (!canPlay()) {
        return;
    }
    if (!player_) {
        player_ = new TunePlayer(this);
    }
    if (player_->play(samples())) {
        tick_->start();
    } else {
        status_->setText(tr("No sound output was found."));
    }
}

void TuneEditor::stop()
{
    tick_->stop();
    if (player_) {
        player_->stop();
    }
    roll_->setPlayhead(-1);
}

bool TuneEditor::exportWav(const QString &file, QString *err) const
{
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly) || f.write(mml::wav(samples())) < 0 || !f.commit()) {
        *err = tr("Can't write %1.").arg(file);
        return false;
    }
    return true;
}

void TuneEditor::setVoice(int k, const QString &notes)
{
    QStringList lines = text().split('\n');
    static const QRegularExpression head(QStringLiteral("^\\s*@([0-2])\\s*$"));
    QVector<int> heads;
    int mine = -1;
    for (int i = 0; i < lines.size(); i++) {
        auto m = head.match(lines[i]);
        if (m.hasMatch()) {
            heads << i;
            if (mine < 0 && m.captured(1).toInt() == k) {
                mine = int(heads.size()) - 1;
            }
        }
    }
    auto isNotes = [](const QString &l) { return !l.trimmed().isEmpty() && !l.trimmed().startsWith(';'); };
    int from = -1, to = -1; // the voice's lines [from, to)
    if (mine >= 0) {
        from = heads[mine] + 1;
        to = mine + 1 < heads.size() ? heads[mine + 1] : int(lines.size());
    } else if (k == 0) { // the lines before any "@n" are voice 0
        int end = heads.isEmpty() ? int(lines.size()) : heads[0];
        bool any = heads.isEmpty();
        for (int i = 0; i < end; i++) {
            any |= isNotes(lines[i]);
        }
        if (any) {
            from = 0;
            to = end;
        }
    }
    if (from < 0) { // a new section at the end
        while (!lines.isEmpty() && lines.last().trimmed().isEmpty()) {
            lines.removeLast();
        }
        lines << QStringLiteral("@%1").arg(k) << notes << QString();
    } else {
        QStringList mid;
        for (int i = from; i < to; i++) {
            if (!isNotes(lines[i]) && !lines[i].trimmed().isEmpty()) {
                mid << lines[i]; // notes for people stay
            }
        }
        mid << notes << QString(); // a blank line before the next voice, or the file's last newline
        lines = lines.mid(0, from) + mid + lines.mid(to);
    }
    QTextCursor c(text_->document());
    c.select(QTextCursor::Document);
    c.insertText(lines.join('\n')); // one undo step
}

void TuneEditor::makeEffect()
{
    SfxDialog d(this);
    if (d.exec() == QDialog::Accepted) {
        setVoice(d.voice(), d.notes());
    }
}

// ---- The sound-effect maker -------------------------------------------------------------------

namespace
{
// A MIDI number shown as a note ("C#5").
class NoteSpin : public QSpinBox
{
  public:
    explicit NoteSpin(QWidget *p) : QSpinBox(p)
    {
        setRange(24, 107);
    }

  protected:
    QString textFromValue(int v) const override
    {
        return mml::noteName(v);
    }
    int valueFromText(const QString &t) const override
    {
        static const QRegularExpression re(QStringLiteral("^\\s*([A-Ga-g])([#b+-]?)(\\d)\\s*$"));
        auto m = re.match(t);
        if (!m.hasMatch()) {
            return value();
        }
        static const int semi[7] = {9, 11, 0, 2, 4, 5, 7};
        int s = semi[m.captured(1).toUpper()[0].unicode() - 'A'];
        QString acc = m.captured(2);
        s += acc == "#" || acc == "+" ? 1 : acc == "b" || acc == "-" ? -1 : 0;
        return (m.captured(3).toInt() + 1) * 12 + s;
    }
    QValidator::State validate(QString &, int &) const override
    {
        return QValidator::Acceptable;
    }
};
} // namespace

SfxDialog::SfxDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(tr("Sound Effect"));
    auto *f = new QFormLayout(this);
    auto *top = new QHBoxLayout;
    preset_ = new QComboBox(this);
    preset_->addItems(mml::presets());
    auto *rnd = new QPushButton(tr("Surprise Me"), this);
    rnd->setToolTip(tr("A preset with its numbers moved about"));
    top->addWidget(preset_, 1);
    top->addWidget(rnd);
    f->addRow(tr("Start from:"), top);
    auto spin = [this](int lo, int hi) {
        auto *s = new QSpinBox(this);
        s->setRange(lo, hi);
        return s;
    };
    start_ = new NoteSpin(this);
    end_ = new NoteSpin(this);
    auto *pitch = new QHBoxLayout;
    pitch->addWidget(start_);
    pitch->addWidget(new QLabel(QStringLiteral("→"), this));
    pitch->addWidget(end_);
    f->addRow(tr("From note to note:"), pitch);
    steps_ = spin(1, 64);
    len_ = new QComboBox(this);
    for (int l : {16, 32, 64}) {
        len_->addItem(QStringLiteral("1/%1").arg(l), l);
    }
    auto *st = new QHBoxLayout;
    st->addWidget(steps_);
    st->addWidget(new QLabel(tr("each"), this));
    st->addWidget(len_);
    f->addRow(tr("Steps:"), st);
    tempo_ = spin(32, 255);
    f->addRow(tr("Tempo:"), tempo_);
    volA_ = spin(0, 15);
    volB_ = spin(0, 15);
    auto *vol = new QHBoxLayout;
    vol->addWidget(volA_);
    vol->addWidget(new QLabel(QStringLiteral("→"), this));
    vol->addWidget(volB_);
    f->addRow(tr("Loudness:"), vol);
    repeats_ = spin(1, 8);
    shift_ = spin(-12, 12);
    auto *rep = new QHBoxLayout;
    rep->addWidget(repeats_);
    rep->addWidget(new QLabel(tr("times, moving up"), this));
    rep->addWidget(shift_);
    f->addRow(tr("Repeats:"), rep);
    jitter_ = spin(0, 12);
    jitter_->setToolTip(tr("Each step moved up or down at random by up to this many semitones: noise, for hits and explosions."));
    f->addRow(tr("Roughness:"), jitter_);
    tail_ = spin(0, 32);
    tail_->setSpecialValueText(tr("as the steps"));
    f->addRow(tr("Last note's length:"), tail_);
    voice_ = new QComboBox(this);
    voice_->addItems({tr("0 (music)"), tr("1 (effects)"), tr("2 (effects)")});
    voice_->setCurrentIndex(1);
    f->addRow(tr("For voice:"), voice_);
    notes_ = new QLineEdit(this);
    notes_->setReadOnly(true);
    notes_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    f->addRow(tr("Notes:"), notes_);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    auto *playB = bb->addButton(tr("Play"), QDialogButtonBox::ActionRole);
    playB->setEnabled(TuneEditor::canPlay());
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    f->addRow(bb);

    connect(preset_, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (!setting_) {
            setSfx(mml::preset(i));
        }
    });
    connect(rnd, &QPushButton::clicked, this, [this]() {
        seed_ = seed_ * 1103515245u + 12345u;
        setSfx(mml::randomized(seed_));
    });
    connect(playB, &QPushButton::clicked, this, [this]() {
        if (!player_) {
            player_ = new TunePlayer(this);
        }
        player_->play(mml::renderNotes(mml::parse(notes()).notes));
    });
    for (QSpinBox *s : {static_cast<QSpinBox *>(start_), static_cast<QSpinBox *>(end_), steps_, tempo_, volA_,
                        volB_, repeats_, shift_, jitter_, tail_}) {
        connect(s, &QSpinBox::valueChanged, this, &SfxDialog::changed);
    }
    connect(len_, &QComboBox::currentIndexChanged, this, &SfxDialog::changed);
    setSfx(mml::preset(0));
}

mml::Sfx SfxDialog::sfx() const
{
    mml::Sfx s;
    s.start = start_->value();
    s.end = end_->value();
    s.steps = steps_->value();
    s.len = len_->currentData().toInt();
    s.tempo = tempo_->value();
    s.volStart = volA_->value();
    s.volEnd = volB_->value();
    s.repeats = repeats_->value();
    s.shift = shift_->value();
    s.jitter = jitter_->value();
    s.tail = tail_->value();
    s.seed = seed_;
    return s;
}

void SfxDialog::setSfx(const mml::Sfx &s)
{
    setting_ = true;
    start_->setValue(s.start);
    end_->setValue(s.end);
    steps_->setValue(s.steps);
    len_->setCurrentIndex(qMax(0, len_->findData(s.len)));
    tempo_->setValue(s.tempo);
    volA_->setValue(s.volStart);
    volB_->setValue(s.volEnd);
    repeats_->setValue(s.repeats);
    shift_->setValue(s.shift);
    jitter_->setValue(s.jitter);
    tail_->setValue(s.tail);
    seed_ = s.seed;
    setting_ = false;
    changed();
}

void SfxDialog::changed()
{
    if (!setting_) {
        notes_->setText(mml::sfxNotes(sfx()));
    }
}

QString SfxDialog::notes() const
{
    return notes_->text();
}

int SfxDialog::voice() const
{
    return voice_->currentIndex();
}

void SfxDialog::setVoice(int v)
{
    voice_->setCurrentIndex(qBound(0, v, 2));
}
