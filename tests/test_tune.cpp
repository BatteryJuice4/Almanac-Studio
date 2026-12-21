// test_tune.cpp — tunes (mml.h): a voice read as the device reads it (the OS's firmware/os/game_tune.c),
// voices split from a .mml file, the sound as the device's speaker makes it, the WAV, the code made
// for the app in each language, the sound-effect maker; and the tune editor (tuneeditor.h): the
// piano roll, picking a note, putting notes in, a voice replaced, mistakes shown, saving.
#include <QApplication>
#include <QComboBox>
#include <QFile>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QtTest>

#include "mml.h"
#include "tuneeditor.h"

class TestTune : public QObject
{
    Q_OBJECT
  private slots:
    void parsesAsTheDevice()
    {
        auto p = mml::parse(QStringLiteral("A4 a8. R2 o5 C c#16 D-32 > b1 < < e"));
        QCOMPARE(p.errorPos, -1);
        QCOMPARE(p.notes.size(), 8);
        QCOMPARE(p.notes[0].hz, 440); // T120: a quarter is 500 ms
        QCOMPARE(p.notes[0].ms, 500);
        QCOMPARE(p.notes[0].midi, 69);
        QCOMPARE(p.notes[1].ms, 375); // 250 and a half
        QCOMPARE(p.notes[2].hz, 0);
        QCOMPARE(p.notes[2].ms, 1000);
        QCOMPARE(p.notes[3].hz, 523); // C5
        QCOMPARE(p.notes[4].hz, 554);
        QCOMPARE(p.notes[4].ms, 125);
        QCOMPARE(p.notes[5].hz, 554); // D-5 = C#5
        QCOMPARE(p.notes[5].ms, 62);
        QCOMPARE(p.notes[6].hz, 1976); // B6, a whole note
        QCOMPARE(p.notes[6].ms, 2000);
        QCOMPARE(p.notes[7].hz, 330); // E4
    }

    void octavesAndEdges()
    {
        auto p = mml::parse(QStringLiteral("O4 B > B O4 C- B+ O1 C O7 B T255 L64 C"));
        QCOMPARE(p.errorPos, -1);
        QCOMPARE(p.notes[0].hz, 494);
        QCOMPARE(p.notes[1].hz, 988);
        QCOMPARE(p.notes[2].hz, 247); // C-4 is B3
        QCOMPARE(p.notes[2].midi, 59);
        QCOMPARE(p.notes[3].hz, 523); // B+4 is C5
        QCOMPARE(p.notes[4].hz, 33);
        QCOMPARE(p.notes[5].hz, 3951);
        QCOMPARE(p.notes[6].ms, 14); // 240000 / (255 * 64)
        QCOMPARE(p.notes[6].pos, int(QStringLiteral("O4 B > B O4 C- B+ O1 C O7 B T255 L64 ").size()));
    }

    void mistakesWhereTheDeviceStops()
    {
        struct {
            const char *s;
            int at;
        } bad[] = {{"C D X", 4}, {"O8 C", 0}, {"L65", 0}, {"T31 C", 0}, {"V16", 0}, {"C128", 0}, {"C D;", 3}};
        for (auto b : bad) {
            auto p = mml::parse(QString::fromLatin1(b.s));
            QVERIFY2(p.errorPos == b.at, b.s);
            QVERIFY(!p.error.isEmpty());
        }
        QString many;
        for (int i = 0; i < 1001; i++) {
            many += "C64 ";
        }
        QVERIFY(mml::parse(many).errorPos >= 0);
        QCOMPARE(mml::parse(many.left(4000)).notes.size(), 1000);
    }

    void splitsVoices()
    {
        const QString f = QStringLiteral("; a note\nC D\r\nE\n@2\n; drums\nO2 C\n@1\nG\n");
        mml::Tune t = mml::split(f);
        QCOMPARE(t.voices[0].text, QStringLiteral("C D\nE"));
        QCOMPARE(t.voices[2].text, QStringLiteral("O2 C"));
        QCOMPARE(t.voices[1].text, QStringLiteral("G"));
        QCOMPARE(t.voices[2].line, 3);
        // each character's place in the file, for showing mistakes
        QCOMPARE(f.mid(t.voices[1].at[0], 1), QStringLiteral("G"));
        QCOMPARE(f.mid(t.voices[0].at[4], 1), QStringLiteral("E"));
        QCOMPARE(mml::oneLine(t.voices[0].text), QStringLiteral("C D E"));
    }

    void soundsAsTheSpeaker()
    {
        QVector<mml::Note> v[mml::kVoices];
        v[0] = mml::parse(QStringLiteral("T120 L4 V10 A")).notes;
        v[1] = mml::parse(QStringLiteral("T120 L8 V5 A R")).notes;
        QVector<int16_t> s = mml::render(v);
        QCOMPARE(s.size(), 500 * 48);
        int peak = 0;
        for (int i = 0; i < 6000; i++) {
            peak = qMax(peak, qAbs(int(s[i])));
        }
        QCOMPARE(peak, 10 * 400 + 5 * 400); // both voices
        peak = 0;
        for (int i = 13000; i < s.size(); i++) {
            peak = qMax(peak, qAbs(int(s[i])));
        }
        QCOMPARE(peak, 4000); // voice 1 rests
        QByteArray w = mml::wav(s);
        QCOMPARE(w.left(4), QByteArray("RIFF"));
        QCOMPARE(w.size(), 44 + s.size() * 2);
    }

    void codeForEachLanguage()
    {
        mml::Tune t = mml::split(QStringLiteral("@0\nC D\nE\n@2\nG\"\n"));
        QString lua = mml::code(t, mml::Lang::Lua, "theme");
        QVERIFY(mml::isGenerated(lua.toUtf8()));
        QVERIFY(lua.contains("[0] = \"C D E\""));
        QVERIFY(lua.contains("[2] = \"G\\\"\""));
        QVERIFY(!lua.contains("[1]"));
        QVERIFY(lua.contains("pda.tune(v, notes, loop)"));
        QString c = mml::code(t, mml::Lang::C, "1-up");
        QVERIFY(c.contains("t1_up_voices[PDA_TUNE_VOICES]"));
        QVERIFY(c.contains("    NULL,\n"));
        QString rs = mml::code(t, mml::Lang::Rust, "theme");
        QVERIFY(rs.contains("Some(\"C D E\"), None,") || rs.contains("Some(\"C D E\"),\n    None,"));
        QVERIFY(rs.contains("pda::game::tune(v as u32, n, looping)"));
        QVERIFY(!mml::isGenerated("-- my own module"));
    }

    void soundEffects()
    {
        QVERIFY(mml::presets().size() >= 8);
        for (int i = 0; i < mml::presets().size(); i++) {
            QString n = mml::sfxNotes(mml::preset(i));
            auto p = mml::parse(n);
            QVERIFY2(p.errorPos < 0, qPrintable(n + ": " + p.error));
            QVERIFY(p.ms() > 0 && p.ms() < 2500); // short
        }
        QCOMPARE(mml::sfxNotes(mml::preset(0)), QStringLiteral("T200 L16 V12 O5 B O6 E4")); // the coin
        mml::Sfx s = mml::preset(1); // the jump: rising, getting quieter
        auto p = mml::parse(mml::sfxNotes(s));
        QCOMPARE(p.notes.size(), s.steps);
        QVERIFY(p.notes.first().hz < p.notes.last().hz);
        QVERIFY(p.notes.first().vol > p.notes.last().vol);
        s = mml::preset(4); // power-up: three runs, each higher
        p = mml::parse(mml::sfxNotes(s));
        QCOMPARE(p.notes.size(), s.steps * s.repeats);
        QVERIFY(p.notes[s.steps].hz > p.notes[0].hz);
        // the same seed, the same noise
        QCOMPARE(mml::sfxNotes(mml::randomized(42)), mml::sfxNotes(mml::randomized(42)));
        for (quint32 seed = 1; seed < 60; seed++) {
            QVERIFY(mml::parse(mml::sfxNotes(mml::randomized(seed))).errorPos < 0);
        }
    }

    void editor()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("sounds/theme.mml");
        QString err;
        QVERIFY(TuneEditor::create(path, TuneEditor::starter(), &err));
        TuneEditor ed(path, mml::Lang::Lua);
        QVERIFY(ed.load(&err));
        ed.resize(900, 560);
        ed.show();
        QVERIFY(ed.problem().isEmpty());
        QCOMPARE(ed.voice(0).notes.size(), 14);
        QCOMPARE(ed.voice(1).notes.size(), 8);
        QVERIFY(!ed.isModified());

        // a note picked on the roll is selected in the text
        QRect r = ed.roll()->noteRect(0, 3);
        QVERIFY(r.isValid());
        QTest::mouseClick(ed.roll(), Qt::LeftButton, {}, r.center());
        QCOMPARE(ed.edit()->textCursor().selectedText(), QStringLiteral("C"));

        // a mistake: shown with its line, and saving keeps the last good code
        QTextCursor c = ed.edit()->textCursor();
        c.movePosition(QTextCursor::End);
        c.insertText("Q");
        QVERIFY2(ed.problem().contains("line 7"), qPrintable(ed.problem()));
        QVERIFY(ed.isModified());
        c.deletePreviousChar();
        QVERIFY(ed.problem().isEmpty());

        // notes put in with the chosen length
        c.movePosition(QTextCursor::End);
        ed.edit()->setTextCursor(c);
        ed.findChild<QComboBox *>()->setCurrentIndex(4); // 1/16
        ed.findChild<QPushButton *>("note-F#")->click();
        QVERIFY(ed.text().endsWith("\nF#16 "));
        QCOMPARE(ed.voice(1).notes.size(), 9);

        // an effect put in voice 2 (new) and then voice 1 (replaced; the note for people stays)
        ed.setVoice(2, "T255 L64 C D E");
        QCOMPARE(ed.voice(2).notes.size(), 3);
        QVERIFY(ed.text().contains("\n@2\nT255 L64 C D E\n"));
        ed.setVoice(1, "O2 C1");
        QCOMPARE(ed.voice(1).notes.size(), 1);
        QCOMPARE(ed.voice(0).notes.size(), 14);
        QCOMPARE(ed.voice(2).notes.size(), 3);
        ed.edit()->undo();
        QCOMPARE(ed.voice(1).notes.size(), 9);
        ed.edit()->redo();

        if (const QString shots = qEnvironmentVariable("STUDIO_SHOT_DIR"); !shots.isEmpty()) {
            ed.grab().save(shots + "/tune-editor.png");
        }

        // saving writes the code beside it
        QVERIFY(ed.save(&err));
        QFile lua(dir.filePath("sounds/theme.lua"));
        QVERIFY(lua.open(QIODevice::ReadOnly));
        QByteArray code = lua.readAll();
        QVERIFY(mml::isGenerated(code));
        QVERIFY(code.contains("[1] = \"O2 C1\""));
        // someone's own file of that name is left alone
        lua.close();
        QFile own(dir.filePath("sounds/theme.lua"));
        QVERIFY(own.open(QIODevice::WriteOnly));
        own.write("-- mine\n");
        own.close();
        ed.setVoice(1, "O2 D1");
        QVERIFY(ed.save(&err));
        QVERIFY(own.open(QIODevice::ReadOnly));
        QCOMPARE(own.readAll(), QByteArray("-- mine\n"));

        // a WAV of it
        QVERIFY(ed.exportWav(dir.filePath("t.wav"), &err));
        QVERIFY(QFileInfo(dir.filePath("t.wav")).size() > 44);
        QVERIFY(ed.samples().size() >= ed.voice(0).ms() * 48);

        // voice 0 written without "@0" is replaced in place
        TuneEditor plain(dir.filePath("p.mml"), mml::Lang::C);
        plain.setText("; mine\nC D E\n");
        plain.setVoice(0, "G A");
        QCOMPARE(plain.text(), QStringLiteral("; mine\nG A\n"));
        plain.setVoice(1, "C");
        QCOMPARE(plain.text(), QStringLiteral("; mine\nG A\n@1\nC\n"));
    }

    void effectDialog()
    {
        SfxDialog d;
        auto *preset = d.findChild<QComboBox *>();
        preset->setCurrentIndex(1);
        QCOMPARE(d.notes(), mml::sfxNotes(mml::preset(1)));
        QCOMPARE(d.voice(), 1);
        mml::Sfx s = d.sfx();
        s.steps = 3;
        d.setSfx(s);
        QCOMPARE(mml::parse(d.notes()).notes.size(), 3);
        if (const QString shots = qEnvironmentVariable("STUDIO_SHOT_DIR"); !shots.isEmpty()) {
            d.show();
            d.grab().save(shots + "/sound-effect.png");
        }
    }
};

QTEST_MAIN(TestTune)
#include "test_tune.moc"
