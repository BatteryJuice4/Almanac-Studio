// mml.cpp — see mml.h. parse() follows firmware/os/game_tune.c's parse() step by step: keep them the same.
#include "mml.h"

#include <QCoreApplication>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QtEndian>

namespace mml
{

static QString tr(const char *s)
{
    return QCoreApplication::translate("Tune", s);
}

int Parsed::ms() const
{
    int t = 0;
    for (const Note &n : notes) {
        t += n.ms;
    }
    return t;
}

// The notes' frequencies in octave 4 (C4 .. B4), times 100 (as the device).
static const uint32_t kOct4[12] = {26163, 27718, 29366, 31113, 32963, 34923, 36999, 39200, 41530, 44000, 46616, 49388};

Parsed parse(const QString &voice)
{
    Parsed out;
    const QByteArray b = voice.toLatin1(); // anything outside Latin-1 is a mistake anyway
    const char *s0 = b.constData(), *s = s0;
    int octave = 4, len = 4, tempo = 120, vol = 12;
    auto fail = [&](const char *at, const char *why) {
        out.errorPos = int(at - s0);
        out.error = tr(why);
        return out;
    };
    while (*s) {
        const char *start = s;
        char c = *s++;
        if (c >= 'a' && c <= 'z') {
            c = char(c - 32);
        }
        if (c == ' ' || c == '\t' || c == '\n' || c == '|') {
            continue;
        }
        int num = -1;
        auto number = [&]() {
            if (*s >= '0' && *s <= '9') {
                num = 0;
                while (*s >= '0' && *s <= '9' && num < 1000) {
                    num = num * 10 + (*s++ - '0');
                }
            }
        };
        switch (c) {
        case 'O':
            number();
            if (num < 1 || num > 7) {
                return fail(start, QT_TRANSLATE_NOOP("Tune", "The octave is 1 to 7."));
            }
            octave = num;
            continue;
        case '<':
            octave = octave > 1 ? octave - 1 : 1;
            continue;
        case '>':
            octave = octave < 7 ? octave + 1 : 7;
            continue;
        case 'L':
            number();
            if (num < 1 || num > 64) {
                return fail(start, QT_TRANSLATE_NOOP("Tune", "A length is 1 to 64."));
            }
            len = num;
            continue;
        case 'T':
            number();
            if (num < 32 || num > 255) {
                return fail(start, QT_TRANSLATE_NOOP("Tune", "The tempo is 32 to 255."));
            }
            tempo = num;
            continue;
        case 'V':
            number();
            if (num < 0 || num > 15) {
                return fail(start, QT_TRANSLATE_NOOP("Tune", "The loudness is 0 to 15."));
            }
            vol = num;
            continue;
        default:
            break;
        }
        static const int8_t kSemi[7] = {9, 11, 0, 2, 4, 5, 7}; // A B C D E F G
        int semi = 0;
        if (c >= 'A' && c <= 'G') {
            semi = kSemi[c - 'A'];
            if (*s == '#' || *s == '+') {
                semi++;
                s++;
            } else if (*s == '-') {
                semi--;
                s++;
            }
        } else if (c != 'R') {
            return fail(start, QT_TRANSLATE_NOOP("Tune", "The device doesn't know this."));
        }
        number();
        int l = num > 0 ? num : len;
        if (l > 64) {
            return fail(start, QT_TRANSLATE_NOOP("Tune", "A length is 1 to 64."));
        }
        uint32_t ms = 240000u / uint32_t(tempo * l); // a whole note is four beats
        while (*s == '.') {
            ms += ms / 2;
            s++;
        }
        if (out.notes.size() >= kNotesMax) {
            return fail(start, QT_TRANSLATE_NOOP("Tune", "Over 1,000 notes."));
        }
        Note n;
        if (c != 'R') {
            int o = octave;
            if (semi < 0) {
                semi += 12;
                o--;
            } else if (semi > 11) {
                semi -= 12;
                o++;
            }
            uint32_t hz = kOct4[semi];
            hz = o >= 4 ? hz << (o - 4) : hz >> (4 - o);
            n.hz = int(qMin<uint32_t>((hz + 50) / 100, 15000));
            n.midi = (o + 1) * 12 + semi;
        }
        n.ms = int(qMin<uint32_t>(ms, 60000));
        n.vol = vol;
        n.pos = int(start - s0);
        n.len = int(s - start);
        out.notes << n;
    }
    return out;
}

bool Voice::used() const
{
    return !text.trimmed().isEmpty() || line >= 0;
}

Tune split(const QString &file)
{
    Tune t;
    int cur = 0, at = 0;
    const QStringList lines = file.split('\n');
    for (int i = 0; i < lines.size(); i++) {
        QString l = lines[i];
        int start = at;
        at += int(l.size()) + 1;
        if (l.endsWith('\r')) {
            l.chop(1);
        }
        QString tl = l.trimmed();
        if (tl.startsWith(';') || tl.isEmpty()) {
            continue;
        }
        static const QRegularExpression head(QStringLiteral("^@([0-2])\\s*$"));
        auto m = head.match(tl);
        if (m.hasMatch()) {
            cur = m.captured(1).toInt();
            t.voices[cur].line = i;
            continue;
        }
        Voice &v = t.voices[cur];
        if (!v.text.isEmpty()) {
            v.text += '\n';
            v.at << start - 1;
        }
        v.text += l;
        for (int k = 0; k < l.size(); k++) {
            v.at << start + k;
        }
    }
    return t;
}

QString oneLine(const QString &voice)
{
    return voice.simplified();
}

QVector<int16_t> render(const QVector<Note> voices[kVoices])
{
    struct V {
        const QVector<Note> *notes;
        int at = 0;
        uint32_t left = 0, phase = 0;
        bool on = false;
    } v[kVoices];
    size_t total = 0;
    for (int k = 0; k < kVoices; k++) {
        v[k].notes = &voices[k];
        v[k].on = !voices[k].isEmpty();
        v[k].left = v[k].on ? uint32_t(voices[k][0].ms) * 48 : 0;
        size_t t = 0;
        for (const Note &n : voices[k]) {
            t += size_t(n.ms) * 48;
        }
        total = qMax(total, t);
    }
    QVector<int16_t> out;
    out.reserve(int(total));
    for (size_t i = 0; i < total; i++) {
        int32_t mix = 0;
        for (V &x : v) {
            if (!x.on) {
                continue;
            }
            if (x.left == 0) { // the device's advance()
                if (++x.at >= x.notes->size()) {
                    x.on = false;
                    continue;
                }
                x.left = uint32_t((*x.notes)[x.at].ms) * 48;
            }
            const Note &n = (*x.notes)[x.at];
            if (n.hz && n.vol) {
                x.phase += uint32_t(n.hz) * 65536u / 48000u;
                int amp = n.vol * 400;
                mix += (x.phase & 0x8000u) ? amp : -amp;
            }
            x.left--;
        }
        out << int16_t(qBound(-32767, mix, 32767));
    }
    return out;
}

QVector<int16_t> renderNotes(const QVector<Note> &notes)
{
    QVector<Note> v[kVoices];
    v[0] = notes;
    return render(v);
}

QByteArray wav(const QVector<int16_t> &samples)
{
    QByteArray w;
    auto u32 = [&w](quint32 x) {
        char b[4];
        qToLittleEndian(x, b);
        w.append(b, 4);
    };
    auto u16 = [&w](quint16 x) {
        char b[2];
        qToLittleEndian(x, b);
        w.append(b, 2);
    };
    quint32 data = quint32(samples.size()) * 2;
    w += "RIFF";
    u32(36 + data);
    w += "WAVEfmt ";
    u32(16);
    u16(1); // PCM
    u16(1); // mono
    u32(kRate);
    u32(kRate * 2);
    u16(2);
    u16(16);
    w += "data";
    u32(data);
    for (int16_t s : samples) {
        u16(quint16(s));
    }
    return w;
}

QString codeSuffix(Lang lang)
{
    return lang == Lang::Lua ? QStringLiteral("lua") : lang == Lang::C ? QStringLiteral("h") : QStringLiteral("rs");
}

static const char kMark[] = "made by Almanac Studio from";

bool isGenerated(const QByteArray &head)
{
    return head.left(200).contains(kMark);
}

static QString quoted(const QString &s)
{
    QString q = s;
    q.replace('\\', QStringLiteral("\\\\")).replace('"', QStringLiteral("\\\""));
    return '"' + q + '"';
}

QString code(const Tune &t, Lang lang, const QString &base)
{
    QString id = base;
    id.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_]")), QStringLiteral("_"));
    if (id.isEmpty() || id[0].isDigit()) {
        id.prepend('t');
    }
    QString notes[kVoices];
    for (int k = 0; k < kVoices; k++) {
        notes[k] = oneLine(t.voices[k].text);
    }
    QString c;
    const QString head = QStringLiteral("%1.%2: %3 %1.mml (change that file, not this one).")
                             .arg(base, codeSuffix(lang), QLatin1String(kMark));
    if (lang == Lang::Lua) {
        c += "-- " + head + "\n-- In the app: local " + id + " = require(\"sounds." + base + "\") then " + id +
             ".play() or " + id + ".play(true) to loop.\nlocal voices = {\n";
        for (int k = 0; k < kVoices; k++) {
            if (!notes[k].isEmpty()) {
                c += QStringLiteral("  [%1] = %2,\n").arg(k).arg(quoted(notes[k]));
            }
        }
        c += "}\nlocal tune = {voices = voices}\n"
             "function tune.play(loop)\n  for v, notes in pairs(voices) do pda.tune(v, notes, loop) end\nend\n"
             "function tune.stop()\n  for v in pairs(voices) do pda.tune_stop(v) end\nend\n"
             "function tune.playing()\n  for v in pairs(voices) do\n    if pda.tune_playing(v) then return true end\n"
             "  end\n  return false\nend\nreturn tune\n";
    } else if (lang == Lang::C) {
        c += "/* " + head + "\n * In the app: #include \"../sounds/" + base + ".h\" then " + id + "_play(false). */\n"
             "#pragma once\n#include <stddef.h>\n#include \"pda.h\"\n\nstatic const char *const " + id +
             "_voices[PDA_TUNE_VOICES] = {\n";
        for (int k = 0; k < kVoices; k++) {
            c += "    " + (notes[k].isEmpty() ? QStringLiteral("NULL") : quoted(notes[k])) + ",\n";
        }
        c += "};\n\nstatic inline void " + id + "_play(bool loop)\n{\n    for (int v = 0; v < PDA_TUNE_VOICES; v++) {\n"
             "        if (" + id + "_voices[v]) {\n            pda_tune_play(v, " + id + "_voices[v], loop);\n"
             "        }\n    }\n}\n\nstatic inline void " + id + "_stop(void)\n{\n"
             "    for (int v = 0; v < PDA_TUNE_VOICES; v++) {\n        if (" + id + "_voices[v]) {\n"
             "            pda_tune_stop(v);\n        }\n    }\n}\n";
    } else {
        c += "// " + head + "\n// In the app: mod " + id + " { include!(\"../sounds/" + base + ".rs\"); } then " + id +
             "::play(false).\npub const VOICES: [Option<&str>; 3] = [\n";
        for (int k = 0; k < kVoices; k++) {
            c += "    " + (notes[k].isEmpty() ? QStringLiteral("None") : "Some(" + quoted(notes[k]) + ")") + ",\n";
        }
        c += "];\n\n#[allow(dead_code)]\npub fn play(looping: bool) {\n"
             "    for (v, n) in VOICES.iter().enumerate() {\n        if let Some(n) = n {\n"
             "            let _ = pda::game::tune(v as u32, n, looping);\n        }\n    }\n}\n\n"
             "#[allow(dead_code)]\npub fn stop() {\n    for (v, n) in VOICES.iter().enumerate() {\n"
             "        if n.is_some() {\n            pda::game::tune_stop(Some(v as u32));\n        }\n    }\n}\n";
    }
    return c;
}

// ---- The sound-effect maker -----------------------------------------------------------------

QString noteName(int midi)
{
    static const char *const names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    if (midi < 0) {
        return QStringLiteral("R");
    }
    return QString::fromLatin1(names[midi % 12]) + QString::number(midi / 12 - 1);
}

struct PresetDef {
    const char *name;
    Sfx s;
};

static const PresetDef kPresets[] = {
    {QT_TRANSLATE_NOOP("Tune", "Coin"), {83, 88, 2, 16, 200, 12, 12, 1, 0, 0, 4, 1}},
    {QT_TRANSLATE_NOOP("Tune", "Jump"), {60, 79, 8, 64, 255, 12, 8, 1, 0, 0, 0, 1}},
    {QT_TRANSLATE_NOOP("Tune", "Hit"), {52, 38, 6, 64, 255, 14, 5, 1, 0, 3, 0, 7}},
    {QT_TRANSLATE_NOOP("Tune", "Laser"), {96, 70, 10, 64, 255, 12, 4, 1, 0, 0, 0, 1}},
    {QT_TRANSLATE_NOOP("Tune", "Power-up"), {60, 67, 4, 32, 255, 11, 11, 3, 5, 0, 0, 1}},
    {QT_TRANSLATE_NOOP("Tune", "Explosion"), {45, 28, 16, 64, 200, 15, 1, 1, 0, 6, 0, 3}},
    {QT_TRANSLATE_NOOP("Tune", "Blip"), {84, 84, 1, 32, 255, 10, 10, 1, 0, 0, 0, 1}},
    {QT_TRANSLATE_NOOP("Tune", "Fall"), {80, 40, 16, 32, 255, 12, 6, 1, 0, 0, 0, 1}},
};

QStringList presets()
{
    QStringList out;
    for (const PresetDef &p : kPresets) {
        out << tr(p.name);
    }
    return out;
}

Sfx preset(int index)
{
    const int n = int(sizeof(kPresets) / sizeof(kPresets[0]));
    return kPresets[qBound(0, index, n - 1)].s;
}

Sfx randomized(quint32 seed)
{
    QRandomGenerator r(seed);
    const int n = int(sizeof(kPresets) / sizeof(kPresets[0]));
    Sfx s = kPresets[r.bounded(n)].s;
    auto move = [&r](int v, int by, int lo, int hi) { return qBound(lo, v + r.bounded(-by, by + 1), hi); };
    s.start = move(s.start, 8, 24, 108);
    s.end = move(s.end, 8, 24, 108);
    s.steps = move(s.steps, 3, 1, 64);
    s.volStart = move(s.volStart, 2, 1, 15);
    s.volEnd = move(s.volEnd, 3, 0, 15);
    s.jitter = move(s.jitter, 1, 0, 12);
    s.seed = seed;
    return s;
}

QString sfxNotes(const Sfx &s0)
{
    Sfx s = s0;
    s.steps = qBound(1, s.steps, 64);
    s.repeats = qBound(1, s.repeats, 8);
    s.len = s.len >= 64 ? 64 : s.len >= 32 ? 32 : 16;
    s.tempo = qBound(32, s.tempo, 255);
    s.jitter = qBound(0, s.jitter, 12);
    QRandomGenerator r(s.seed);
    QString out = QStringLiteral("T%1 L%2").arg(s.tempo).arg(s.len);
    int octave = -1, vol = -1;
    const int total = s.steps * s.repeats;
    for (int rep = 0, i = 0; rep < s.repeats; rep++) {
        for (int k = 0; k < s.steps; k++, i++) {
            int midi = s.steps == 1 ? s.start : s.start + (s.end - s.start) * k / (s.steps - 1);
            midi += rep * s.shift;
            if (s.jitter) {
                midi += int(r.bounded(2 * s.jitter + 1)) - s.jitter;
            }
            midi = qBound(24, midi, 107); // O1 C to O7 B
            int v = total == 1 ? s.volStart : s.volStart + (s.volEnd - s.volStart) * i / (total - 1);
            v = qBound(0, v, 15);
            if (v != vol) {
                out += QStringLiteral(" V%1").arg(v);
                vol = v;
            }
            int o = midi / 12 - 1;
            if (o != octave) {
                out += QStringLiteral(" O%1").arg(o);
                octave = o;
            }
            QString name = noteName(midi);
            name.chop(QString::number(o).size()); // the octave is set apart
            out += ' ' + name;
            if (i == total - 1 && s.tail > 0) {
                out += QString::number(qBound(1, s.tail, 32));
            }
        }
    }
    return out;
}

} // namespace mml
