// runjournal.h — Run ▸ Reload Keeping State: the app started again with the code as it is now and
// brought back to where it was. Each Run keeps a copy of what the app could change on the
// simulated device (its settings in flash/ and its own data in PDA/appdata/<id>/) as it was when
// the run began, and every tap, drag and button press of the run with its time. Reload puts that
// copy back, starts the app and plays the input again (long pauses shortened), so code that
// changed what a tap does is tried on the same screen without tapping there by hand. The rest of
// the card (records, other apps' files) is not put back.
#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QScopedPointer>
#include <QString>

class QTemporaryDir;
class QTimer;
class SimDevice;

class RunJournal : public QObject
{
    Q_OBJECT
  public:
    struct Input {
        qint64 ms = 0;   // since the app's first frame
        bool key = false;
        int a = 0, b = 0, c = 0; // pen: what, x, y; key: simlib key, down
    };
    static constexpr qint64 kLongestPause = 400; // ms: a pause in the replay at most

    explicit RunJournal(SimDevice *device, QObject *parent = nullptr);
    ~RunJournal() override;

    // A run of `app` starts (the device is off): copies what it could change, forgets the input.
    bool begin(const QString &dataDir, const QString &app, QString *error = nullptr);
    // The app's first frame: the input's clock starts.
    void started();
    bool canReload(const QString &app) const; // this app has a run to go back to
    int inputs() const { return int(inputs_.size()); }
    const QList<Input> &list() const { return inputs_; }
    // The device is off: puts the copy back. The input stays, to be played by replay().
    bool restore(QString *error = nullptr);
    // Plays the input on the running device; done() when it has all been sent.
    void replay();
    bool replaying() const { return replaying_; }
    void cancel(); // stops a replay (the user's own tap)

  signals:
    void done(int inputs);

  private:
    void record(bool key, int a, int b, int c);
    void next();

    SimDevice *device_;
    QScopedPointer<QTemporaryDir> copy_;
    QString dataDir_, app_;
    QList<Input> inputs_, playing_;
    QElapsedTimer clock_;
    bool recording_ = false, replaying_ = false;
    int at_ = 0;
    QTimer *timer_;
};
