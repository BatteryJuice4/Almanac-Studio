#include "battery.h"

#include <QCoreApplication>
#include <QLocale>
#include <algorithm>

namespace
{
QString tr(const char *s, const char *what = nullptr, int n = -1)
{
    return QCoreApplication::translate("BatteryEstimate", s, what, n);
}
} // namespace

void BatteryEstimate::clear()
{
    *this = BatteryEstimate();
}

void BatteryEstimate::at(qint64 ms)
{
    if (ms <= ms_) {
        return;
    }
    // what was on since the last time looked at stays on until now
    const double dt = double(ms - ms_);
    const double level = state_.light / 100.0;
    lightMams_ += kLightMa * level * level * dt;
    radioMams_ += ((state_.wifi ? kWifiMa : 0) + (state_.bluetooth ? kBtMa : 0)) * dt;
    ms_ = ms;
}

void BatteryEstimate::add(const DeviceWork &w, qint64 ms)
{
    const quint32 asked = first_ ? 0 : w.netRequests - std::min(w.netRequests, lastNet_);
    lastNet_ = w.netRequests;
    first_ = false;
    if (w.background) { // the screen off: its own account
        bgRuns_ += !inBg_;
        inBg_ = true;
        bgMas_ += kAwakeMa * (w.cpuMs + w.storageMs + kWakeMs) / 1000.0 + asked * kRequestMas;
        return;
    }
    inBg_ = false;
    at(ms);
    requests_ += asked;
    busyMs_ += w.cpuMs + w.storageMs;
    lcdMs_ += w.lcdMs;
    wakes_++;
    timerWakes_ += w.why == DeviceWork::Other;
    awake_ = w.keepsAwake;
    state_ = w;
}

BatteryEstimate::Parts BatteryEstimate::average() const
{
    Parts p;
    if (ms_ <= 0) {
        return p;
    }
    const double t = double(ms_);
    const double busy = std::min(busyMs_ + wakes_ * kWakeMs, t);
    p.processor = kAwakeMa * (busyMs_ / t);
    p.wakes = kAwakeMa * (std::min(wakes_ * kWakeMs, t) / t);
    p.wait = kWaitMa * std::max(0.0, (t - busy) / t);
    p.display = kLcdMa * std::min(1.0, lcdMs_ / t);
    p.requests = requests_ * kRequestMas * 1000.0 / t;
    p.light = lightMams_ / t;
    p.radios = radioMams_ / t;
    return p;
}

double BatteryEstimate::wakesPerSecond() const
{
    return ms_ > 0 ? timerWakes_ * 1000.0 / double(ms_) : 0;
}

double BatteryEstimate::days(double minutesADay) const
{
    const double on = average().total() * minutesADay / 60.0;
    const double off = kOffMa * (24.0 - minutesADay / 60.0);
    return kBatteryMah / (on + off);
}

QStringList BatteryEstimate::advice() const
{
    QStringList out;
    if (ms_ < 3000) {
        return out;
    }
    const Parts p = average();
    const double w = wakesPerSecond();
    if (w >= 4) {
        out << tr("Its timer wakes the device %1 times a second: a longer timeout when nothing moves saves the "
                  "battery.")
                   .arg(QLocale().toString(w, 'f', 0));
    }
    if (awake_) {
        out << tr("It keeps the device awake (pda_stay_awake), so it does not turn itself off while the app is "
                  "in front: let it go when the work is done.");
    }
    if (p.processor > 5) {
        out << tr("The processor is busy %1% of the time.").arg(QLocale().toString(100 * p.processor / kAwakeMa, 'f', 0));
    }
    if (p.requests > 2) {
        out << tr("%n web request(s) so far: each keeps the radio busy for a moment; fewer, larger ones cost less.",
                  nullptr, int(requests_));
    }
    if (bgRuns_ > 0) {
        out << tr("%n background run(s), about %1 mA·s each.", nullptr, bgRuns_)
                   .arg(QLocale().toString(bgMas_ / bgRuns_, 'f', 1));
    }
    if (p.light > 1) {
        out << tr("The front light is on: the user's choice, counted here as the device would.");
    }
    return out;
}

QString BatteryEstimate::summary() const
{
    if (ms_ < 1000) {
        return tr("Battery: run the app for a while to see what it would cost.");
    }
    const Parts p = average();
    const QLocale l;
    QString s = tr("Battery: about %1 mA while on screen").arg(l.toString(p.total(), 'f', 1));
    s += " (" + tr("processor %1, waiting %2, waking %3, display %4")
                    .arg(l.toString(p.processor, 'f', 1), l.toString(p.wait, 'f', 1), l.toString(p.wakes, 'f', 1),
                         l.toString(p.display, 'f', 1));
    if (p.requests >= 0.05) {
        s += ", " + tr("web %1").arg(l.toString(p.requests, 'f', 1));
    }
    if (p.radios >= 0.05) {
        s += ", " + tr("radios %1").arg(l.toString(p.radios, 'f', 1));
    }
    if (p.light >= 0.05) {
        s += ", " + tr("light %1").arg(l.toString(p.light, 'f', 1));
    }
    s += "). ";
    s += tr("Used an hour a day, a charge would last about %1 days.").arg(l.toString(days(60), 'f', 0));
    return s;
}
