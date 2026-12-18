// battery.h — what the running app would cost the device's battery: its work (the processor,
// the display's bus, the card) from the Performance dock's figures, how often it wakes the
// device, and what it keeps on (staying awake, the radios, web requests, the front light), turned
// into milliamps with typical currents. Estimates, like the device's own Battery Use (the OS's
// os/battuse.h, whose currents these follow), until the parts are measured (docs/power-log.md).
#pragma once

#include <QString>
#include <QStringList>

#include "simdevice.h"

class BatteryEstimate
{
  public:
    // Typical currents, mA (os/battuse.h's BATTUSE_MA_* where it has them).
    static constexpr double kAwakeMa = 25.0;   // the processor running (BATTUSE_MA_AWAKE)
    static constexpr double kWaitMa = 4.0;     // waiting for the next event, the screen showing
    static constexpr double kLcdMa = 3.0;      // more while the display's lines are sent
    static constexpr double kWakeMs = 0.6;     // waking up and going back to wait, each time
    static constexpr double kWifiMa = 20.0;    // Wi-Fi on (BATTUSE_MA_WIFI)
    static constexpr double kBtMa = 3.0;       // Bluetooth on (BATTUSE_MA_BT)
    static constexpr double kLightMa = 20.0;   // the front light at full (BATTUSE_MA_LIGHT), × level²
    static constexpr double kRequestMas = 120; // a web request: the radio busy about 2 s at 60 mA
    static constexpr double kOffMa = 0.3;      // turned off (CLAUDE.md §3)
    static constexpr double kBatteryMah = 1000; // a BL-5C-type cell

    void clear();
    // One piece of work, `ms` after the run started (the computer's clock: the time on screen).
    void add(const DeviceWork &w, qint64 ms);
    // The time the app has been on screen so far (the last work, or now if later).
    void at(qint64 ms);

    struct Parts {
        double wait = 0, processor = 0, display = 0, wakes = 0, requests = 0, light = 0, radios = 0;
        double total() const
        {
            return wait + processor + display + wakes + requests + light + radios;
        }
    };
    // Average milliamps while the app is on screen; the parts' shares.
    Parts average() const;
    double seconds() const
    {
        return ms_ / 1000.0;
    }
    // Days a charge lasts with the app on screen `minutesADay` and the device off the rest.
    double days(double minutesADay) const;
    // What stands out (a timer waking it often, staying awake, many requests...), in English for tr().
    QStringList advice() const;
    // "About 5.3 mA on screen ..." for the dock.
    QString summary() const;
    bool keepsAwake() const
    {
        return awake_;
    }
    double wakesPerSecond() const;
    // Background runs while the device was off (their work, not on screen), and their charge.
    int backgroundRuns() const
    {
        return bgRuns_;
    }
    double backgroundMas() const
    {
        return bgMas_;
    }

  private:
    qint64 ms_ = 0; // the time covered
    double busyMs_ = 0, lcdMs_ = 0;
    int wakes_ = 0, timerWakes_ = 0;
    quint32 lastNet_ = 0, requests_ = 0;
    bool first_ = true;
    // what was on since the last work, integrated as mA × ms
    double lightMams_ = 0, radioMams_ = 0;
    DeviceWork state_;
    bool awake_ = false;
    int bgRuns_ = 0;
    double bgMas_ = 0; // background runs' charge, mA × s
    bool inBg_ = false;
};
