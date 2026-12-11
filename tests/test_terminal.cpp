// test_terminal.cpp — the Terminal docks' parts: TerminalView (the OS's vt.c drawn),
// PtyShell (a shell on this computer) and the device's command line through SimDevice.
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "ptyshell.h"
#include "simdevice.h"
#include "terminalview.h"

class TestTerminal : public QObject
{
    Q_OBJECT
  private slots:
    void screen()
    {
        TerminalView v;
        v.resize(640, 240);
        v.show();
        QVERIFY(QTest::qWaitForWindowExposed(&v));
        QVERIFY(v.cols() >= 40);
        v.feed("hello\r\n\033[1mbold\033[0m \033[31mred\033[0m\r\nab\bc");
        QCOMPARE(v.screenText(), QString("hello\nbold red\nac"));
        v.feed("\033[2J\033[H");
        QCOMPARE(v.screenText(), QString());

        QSignalSpy in(&v, &TerminalView::input);
        QTest::keyClicks(&v, "ls");
        QTest::keyClick(&v, Qt::Key_Return);
        QTest::keyClick(&v, Qt::Key_Up);
        QTest::keyClick(&v, Qt::Key_C, Qt::ControlModifier);
        QByteArray all;
        for (const auto &a : in) {
            all += a[0].toByteArray();
        }
        QCOMPARE(all, QByteArray("ls\r\033[A\x03"));
    }

    void pcShell()
    {
        if (!PtyShell::available()) {
            QSKIP("no pseudo-terminals here");
        }
        qputenv("SHELL", "/bin/sh");
        QTemporaryDir dir;
        PtyShell sh;
        QByteArray out;
        connect(&sh, &PtyShell::output, this, [&out](const QByteArray &b) { out += b; });
        QVERIFY(sh.start(dir.path(), 80, 24));
        sh.write("echo $TERM-$ALMANAC_STUDIO; pwd\r");
        QTRY_VERIFY_WITH_TIMEOUT(out.contains("xterm-1"), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(out.contains(QFileInfo(dir.path()).canonicalFilePath().toUtf8()), 5000);
        QSignalSpy done(&sh, &PtyShell::finished);
        sh.write("exit\r");
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 5000);
        QVERIFY(!sh.isRunning());
    }

    void deviceShell()
    {
        QTemporaryDir tmp;
        SimDevice dev(tmp.path() + "/device");
        QByteArray out;
        connect(&dev, &SimDevice::shellOutput, this, [&out](const QByteArray &b) { out += b; });
        dev.shell(QByteArray(), 60); // not running: nothing
        dev.start("launcher");
        QTRY_VERIFY_WITH_TIMEOUT(dev.isRunning(), 5000);
        dev.shell(QByteArray(), 60);
        QTRY_VERIFY_WITH_TIMEOUT(out.contains("Almanac command line"), 5000);
        dev.shell("echo from studio\r");
        QTRY_VERIFY_WITH_TIMEOUT(out.contains("from studio\r\n"), 5000);
        dev.stop();
    }
};

QTEST_MAIN(TestTerminal)
#include "test_terminal.moc"
