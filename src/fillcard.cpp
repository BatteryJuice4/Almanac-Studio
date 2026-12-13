// fillcard.cpp — see fillcard.h. The formats: os/apps/address/addr_db.h, dbk_db.h, todo_db.h.
#include "fillcard.h"

#include <QCoreApplication>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStringList>
#include <QTime>

namespace
{
const QStringList &words()
{
    static const QStringList w =
        QString("meeting lunch call review plan garden dentist ticket report invoice train window "
                "paper coffee budget school party phone letter visit repair trip book order market "
                "river stone bridge winter summer music paint")
            .split(' ');
    return w;
}

const QStringList &firstNames()
{
    static const QStringList w =
        QString("Ana Bea Chidi Dora Emil Fatima Gus Hana Ivan Jun Kofi Lena Mei Nora Omar Pia Quin "
                "Rosa Sven Tariq Uma Vera Wes Xiao Yuri Zoë")
            .split(' ');
    return w;
}

const QStringList &lastNames()
{
    static const QStringList w =
        QString("Adeyemi Baker Castro Dvořák Evans Fischer Grant Hall Ito Jansen Kaur López Müller "
                "Novak Okafor Petrov Quill Rossi Silva Tanaka Usman Varga Weber Xu Young Zeman")
            .split(' ');
    return w;
}

struct Maker {
    QRandomGenerator rnd{2026};
    int upTo(int n)
    {
        return int(rnd.bounded(n));
    }
    QString one(const QStringList &l)
    {
        return l[upTo(int(l.size()))];
    }
    QString text(int n)
    {
        QStringList out;
        for (int i = 0; i < n; i++) {
            out << one(words());
        }
        return out.join(' ');
    }
};

bool save(const QString &path, const QString &text, QString *error)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(text.toUtf8()) < 0 || !f.commit()) {
        *error = QCoreApplication::translate("FillCard", "Cannot write %1: %2").arg(path, f.errorString());
        return false;
    }
    return true;
}
} // namespace

bool cardHasRecords(const QString &cardRoot)
{
    const QString d = cardRoot + "/PDA/";
    return QFile::exists(d + "contacts.vcf") || QFile::exists(d + "datebook.ics") ||
           QFile::exists(d + "todo.json");
}

bool fillCard(const QString &cardRoot, const CardFill &n, QString *error)
{
    const QString dir = cardRoot + "/PDA/";
    if (!QDir().mkpath(dir + "memos")) {
        *error = QCoreApplication::translate("FillCard", "Cannot make the folder %1").arg(dir);
        return false;
    }
    for (const char *name : {"contacts.vcf.new", "datebook.ics.new"}) {
        QFile::remove(dir + name); // changes to the files that go (os/firmware/os/late.h)
    }
    Maker m;
    QString t;
    for (int i = 0; i < n.contacts; i++) {
        QString a = m.one(firstNames()), b = m.one(lastNames()), co = m.text(2);
        t += QString("BEGIN:VCARD\r\nVERSION:3.0\r\nUID:fill-c%1\r\nN:%2;%3;;;\r\nFN:%3 %2\r\nORG:%4\r\n")
                 .arg(i, 5, 10, QChar('0'))
                 .arg(b, a, co);
        t += QString("TEL;TYPE=WORK:555-%1\r\nEMAIL:person%2@mail.example\r\n")
                 .arg(i, 4, 10, QChar('0'))
                 .arg(i);
        if (i % 3 == 0) {
            t += QString("BDAY:%1-%2-%3\r\n")
                     .arg(1940 + m.upTo(70))
                     .arg(1 + m.upTo(12), 2, 10, QChar('0'))
                     .arg(1 + m.upTo(28), 2, 10, QChar('0'));
        }
        t += QString("NOTE:%1\r\nEND:VCARD\r\n").arg(m.text(8));
    }
    if (!save(dir + "contacts.vcf", t, error)) {
        return false;
    }
    // four years back and one ahead, so there is something on every day
    const QDate from = QDate::currentDate().addYears(-4);
    t = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Almanac Studio//Fill the Card//EN\r\n";
    for (int i = 0; i < n.events; i++) {
        QString day = from.addDays(m.upTo(5 * 365)).toString("yyyyMMdd");
        int h = 8 + m.upTo(10);
        t += QString("BEGIN:VEVENT\r\nUID:fill-e%1\r\nDTSTAMP:20260101T000000Z\r\nDTSTART:%2T%3\r\n")
                 .arg(i, 5, 10, QChar('0'))
                 .arg(day, QTime(h, 0).toString("hhmmss"));
        t += QString("DTEND:%1T%2\r\nSUMMARY:%3\r\n")
                 .arg(day, QTime(h + 1, 0).toString("hhmmss"), m.text(4));
        if (i % 60 == 0) {
            t += "RRULE:FREQ=WEEKLY;COUNT=52\r\n";
        }
        if (i % 3 == 0) {
            t += QString("DESCRIPTION:%1\r\n").arg(m.text(12));
        }
        t += "END:VEVENT\r\n";
    }
    t += "END:VCALENDAR\r\n";
    if (!save(dir + "datebook.ics", t, error)) {
        return false;
    }
    t = "[\n";
    for (int i = 0; i < n.todos; i++) {
        // as the device keeps them: by priority, then by date, those without one last
        const int per = qMax(1, (n.todos + 4) / 5), at = i % per;
        QString due;
        if (at < per / 2) {
            due = QString(", \"due\": \"%1\"")
                      .arg(QDate::currentDate().addDays(at * 90 / per - 15).toString(Qt::ISODate));
        }
        t += QString("  {\"id\": \"fill-t%1\", \"text\": \"%2\", \"done\": %3, \"priority\": %4%5}%6\n")
                 .arg(i, 5, 10, QChar('0'))
                 .arg(m.text(5), i % 4 == 0 ? "true" : "false")
                 .arg(1 + i / per)
                 .arg(due, i + 1 < n.todos ? "," : "");
    }
    if (!save(dir + "todo.json", t + "]\n", error)) {
        return false;
    }
    for (int i = 0; i < n.memos; i++) {
        t = m.text(4) + "\n\n";
        for (int k = 3 + m.upTo(40); k > 0; k--) {
            t += m.text(10) + "\n";
        }
        if (!save(dir + QString("memos/fill %1.md").arg(i + 1, 4, 10, QChar('0')), t, error)) {
            return false;
        }
    }
    return true;
}
