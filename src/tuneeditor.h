// tuneeditor.h — the tune editor and the sound-effect maker (the user's go-ahead 2026-12-21; the OS's
// docs/games.md "Tunes"): a .mml file's three voices as text, drawn as a piano roll, played as the
// device's speaker plays them (when Studio is built with Qt Multimedia), saved with code beside it
// for the app (mml.h). The sound-effect maker turns a few numbers into a short tune for a voice.
#pragma once

#include <QDialog>

#include "gamedoc.h"
#include "mml.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTimer;
class TunePlayer;

// The voices as bars: time across, pitch up; a click picks a note.
class TuneRoll : public QWidget
{
    Q_OBJECT
  public:
    explicit TuneRoll(QWidget *parent = nullptr);
    void setVoices(const QVector<mml::Note> voices[mml::kVoices]);
    void setPlayhead(int ms); // -1: none
    int playhead() const
    {
        return playhead_;
    }
    double pxPerMs() const
    {
        return scale_;
    }
    void setPxPerMs(double s);
    QRect noteRect(int voice, int index) const;
    QSize sizeHint() const override;

  signals:
    void picked(int voice, int index);

  protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;

  private:
    int yOf(int midi) const;
    QVector<mml::Note> v_[mml::kVoices];
    QVector<int> startMs_[mml::kVoices];
    int lo_ = 48, hi_ = 84, totalMs_ = 0, playhead_ = -1;
    double scale_ = 0.12;
};

class TuneEditor : public GameDoc
{
    Q_OBJECT
  public:
    TuneEditor(const QString &path, mml::Lang lang, QWidget *parent = nullptr);
    ~TuneEditor() override;
    QString path() const override
    {
        return path_;
    }
    bool isModified() const override;
    bool save(QString *err) override;
    bool load(QString *err) override;

    static bool create(const QString &path, const QString &text, QString *err);
    static QString starter(); // a new tune's notes
    static bool canPlay();    // built with Qt Multimedia

    QString text() const;
    void setText(const QString &t);
    QString codePath() const; // the code made beside it
    QString problem() const
    {
        return problem_;
    }
    mml::Tune tune() const
    {
        return tune_;
    }
    const mml::Parsed &voice(int k) const
    {
        return parsed_[k];
    }
    QVector<int16_t> samples() const;
    // The voice's notes put in place of what it had (a new "@n" section when it has none).
    void setVoice(int k, const QString &notes);
    TuneRoll *roll() const
    {
        return roll_;
    }
    QPlainTextEdit *edit() const
    {
        return text_;
    }
    void insertNote(const QString &name); // at the cursor, with the chosen length
    void play();
    void stop();
    bool exportWav(const QString &file, QString *err) const;

  public slots:
    void makeEffect(); // the sound-effect maker, for voice 1 by default

  private:
    void reread();
    void pick(int voice, int index);
    QString path_;
    mml::Lang lang_;
    QPlainTextEdit *text_;
    TuneRoll *roll_;
    QLabel *status_;
    QComboBox *len_;
    QCheckBox *dot_, *loop_;
    QPushButton *play_;
    TunePlayer *player_ = nullptr;
    QTimer *tick_;
    mml::Tune tune_;
    mml::Parsed parsed_[mml::kVoices];
    QString problem_;
    bool loading_ = false;
};

class SfxDialog : public QDialog
{
    Q_OBJECT
  public:
    explicit SfxDialog(QWidget *parent = nullptr);
    mml::Sfx sfx() const;
    void setSfx(const mml::Sfx &s);
    QString notes() const;
    int voice() const;
    void setVoice(int v);

  private:
    void changed();
    QComboBox *preset_, *len_, *voice_;
    QSpinBox *start_, *end_, *steps_, *tempo_, *volA_, *volB_, *repeats_, *shift_, *jitter_, *tail_;
    QLineEdit *notes_;
    TunePlayer *player_ = nullptr;
    quint32 seed_ = 1;
    bool setting_ = false;
};
