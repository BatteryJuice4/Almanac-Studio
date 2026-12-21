// mml.h — tunes for games (the OS's pda_tune_play, docs/games.md "Tunes"): a tune file (.mml) with up to
// three voices, read exactly as the device reads a voice (firmware/os/game_tune.c's parse, ported: same
// notes, lengths, limits and mistakes), played as the device's speaker plays it (square waves, 48 kHz),
// written out as a WAV, and turned into code for the app (Lua, C or Rust). Also the sound-effect maker:
// a few numbers (pitches, steps, loudness, repeats) to a short tune for voice 1 or 2.
//
// A .mml file: lines "@0", "@1", "@2" start a voice (voice 0 without one); lines starting with ";" are
// notes for people. Everything else is the voice's notes, as pda_tune_play takes them.
#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>
#include <cstdint>

namespace mml
{

constexpr int kVoices = 3;     // PDA_TUNE_VOICES
constexpr int kNotesMax = 1000; // the device's NOTES_MAX
constexpr int kRate = 48000;

struct Note {
    int hz = 0;   // 0: a rest
    int ms = 0;
    int vol = 12; // 0-15
    int midi = -1; // the note as a MIDI number (60 = C4), -1 for a rest
    int pos = 0, len = 0; // where it is in the voice's text
};

struct Parsed {
    QVector<Note> notes;
    int errorPos = -1; // in the voice's text; -1: none
    QString error;     // what the device would say, in words
    int ms() const;    // the whole voice
};

// One voice, read as the device reads it.
Parsed parse(const QString &voice);

struct Voice {
    QString text;     // the voice's notes, lines joined with '\n'
    QVector<int> at;  // for each character of text, its place in the file
    int line = -1;    // the file's line with "@n", -1 for none
    bool used() const;
};

struct Tune {
    Voice voices[kVoices];
};

Tune split(const QString &file);
// The voice's text as one line for code (whitespace runs become one space).
QString oneLine(const QString &voice);

// The voices played together as the device's speaker plays them: mono, kRate samples a second.
QVector<int16_t> render(const QVector<Note> voices[kVoices]);
QVector<int16_t> renderNotes(const QVector<Note> &notes);
QByteArray wav(const QVector<int16_t> &samples);

enum class Lang { Lua, C, Rust };
// The code an app uses to play the tune: Lua "<base>.lua" (require("sounds.<base>")), C "<base>.h",
// Rust "<base>.rs" (include!). Its first line says Studio made it from the .mml.
QString code(const Tune &t, Lang lang, const QString &base);
QString codeSuffix(Lang lang);
bool isGenerated(const QByteArray &head);

// ---- The sound-effect maker -----------------------------------------------------------------

struct Sfx {
    int start = 72, end = 84;  // MIDI notes, the first and the last step
    int steps = 6;             // notes from start to end (1-64)
    int len = 64;              // each step's length: 16, 32 or 64
    int tempo = 255;           // 32-255
    int volStart = 12, volEnd = 6;
    int repeats = 1;           // the run played this many times (1-8)
    int shift = 0;             // semitones up (or down) each repeat
    int jitter = 0;            // each step moved by up to this many semitones, at random (0-12)
    int tail = 0;              // the last note's length (1-32), 0: as the steps
    quint32 seed = 1;          // for the jitter
};

QStringList presets();                       // their names (Coin, Jump ...)
Sfx preset(int index);
Sfx randomized(quint32 seed);                // a preset with its numbers moved about
QString sfxNotes(const Sfx &s);              // the voice's notes

QString noteName(int midi); // "C#4"

} // namespace mml
