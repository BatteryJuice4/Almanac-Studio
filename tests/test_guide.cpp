// test_guide.cpp — the SDK guide read from os/sdk/docs: contents, includes, figures,
// screenshots cropped from the test references, and finding a pda.* call's page.
#include <QtTest>

#include "codeeditor.h"
#include "guide.h"
#include "plugins.h"
#include "guideview.h"

#include <QScrollBar>
#include <QTextBlock>
#include <QTextCursor>

class TestGuide : public QObject
{
    Q_OBJECT
  private slots:
    void contents()
    {
        Guide g(ALMANAC_OS_DIR);
        QVERIFY(g.isValid());
        QCOMPARE(g.pages().first().file, QString("introduction.md"));
        QCOMPARE(g.title("tutorial.md"), QString("Your first app: Tally"));
        QCOMPARE(g.pages().last().file, QString("reference.md"));
    }

    void includesAndFigures()
    {
        Guide g(ALMANAC_OS_DIR);
        QString t = g.markdown("tutorial.md");
        QVERIFY(!t.contains("{{#include"));
        QVERIFY(!t.contains("ANCHOR"));
        QVERIFY(t.contains("function app.control(id, value)")); // from tally.pda
        QVERIFY(!t.contains("<figure>"));
        QVERIFY(t.contains("](img/tally-start.png)"));
        // The reference is sdk/README.md's reference part.
        QString r = g.markdown("reference.md");
        QVERIFY(r.contains("pda.button  {id = 1"));
        QVERIFY(!r.contains("{{#include"));
    }

    void screenshots()
    {
        Guide g(ALMANAC_OS_DIR);
        QImage a = g.image("img/tally-start.png"); // app crop, 2x
        QCOMPARE(a.size(), QSize(480, 480));
        QImage f = g.image("img/start-launcher.png"); // full screen, 1x
        QCOMPARE(f.width(), 240);
        QVERIFY(f.height() >= 320);
        QVERIFY(g.image("img/nope.png").isNull());
        QCOMPARE(g.image("img/tally-start.png", 1).size(), QSize(240, 240)); // Studio's size
    }

    void findsCalls()
    {
        Guide g(ALMANAC_OS_DIR);
        QCOMPARE(g.pageFor("pda.button"), QString("reference.md"));
        QCOMPARE(g.pageFor("app.control"), QString("reference.md"));
        QCOMPARE(g.pageFor("pda.no_such_call"), QString());
        QCOMPARE(g.pageFor("os.execute"), QString());
        QCOMPARE(g.pageFor("studio.nothing"), QString());
        for (const QString &call : pluginApiNames()) { // a plugin's calls: all in their chapter
            if (call != "studio.api" && !call.startsWith("studio.plugin.")) {
                QVERIFY2(g.pageFor(call) == "studio-plugins.md", qPrintable(call));
            }
        }
    }

    void callAtCursor()
    {
        CodeEditor e("main.lua");
        e.setPlainText("function app.control(id)\n  pda.set(id, pda . get(2))\nend\n");
        auto at = [&](int line, int col) {
            QTextCursor c(e.document()->findBlockByNumber(line));
            c.setPosition(c.position() + col);
            e.setTextCursor(c);
            return e.callAtCursor();
        };
        QCOMPARE(at(0, 12), QString("app.control"));
        QCOMPARE(at(1, 4), QString("pda.set"));
        QCOMPARE(at(1, 20), QString("pda.get")); // spaces around the dot
        QCOMPARE(at(1, 10), QString());          // on "id"
        QCOMPARE(at(2, 1), QString());
    }

    void view()
    {
        GuideView v(ALMANAC_OS_DIR);
        v.resize(900, 600);
        v.show();
        QVERIFY(QTest::qWaitForWindowExposed(&v));
        QCOMPARE(v.page(), QString("introduction.md"));
        // Help on a call: the reference, with the call selected and in view.
        QVERIFY(v.showApi("pda.slider"));
        QCOMPARE(v.page(), QString("reference.md"));
        QCOMPARE(v.browser()->textCursor().selectedText(), QString("pda.slider"));
        QVERIFY(v.browser()->verticalScrollBar()->value() > 0);
        QVERIFY(v.showApi("app.pen_down"));
        QCOMPARE(v.browser()->textCursor().selectedText(), QString("pen_down("));
        QVERIFY(!v.showApi("pda.nothing_here"));
        // A heading by its mdBook id.
        v.showPage("reference.md", "the-sandbox");
        QVERIFY(v.browser()->textCursor().block().text().contains("sandbox", Qt::CaseInsensitive));
        // Pages' pictures load (cropped from the test references).
        v.showPage("tutorial.md");
        QVariant img =
            v.browser()->loadResource(QTextDocument::ImageResource, QUrl("img/tally-start.png"));
        QCOMPARE(img.value<QImage>().size(), QSize(240, 240));
    }
};

QTEST_MAIN(TestGuide)
#include "test_guide.moc"
