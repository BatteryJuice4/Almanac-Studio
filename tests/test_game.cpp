// test_game.cpp — the game editors (the OS's docs/games.md): Tiled maps and tilesets read and written
// back with what Studio doesn't edit kept (the OS's own test map, os/tests/ui/game/hopper.pda),
// the map editor painting, filling, erasing, picking, snapping objects to a grid of any size, undo,
// layers, and saving a file the device reads.
#include <QApplication>
#include <QCheckBox>
#include <QLineEdit>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QMouseEvent>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include "mapeditor.h"
#include "sheeteditor.h"
#include "tiled.h"

class TestGame : public QObject
{
    Q_OBJECT
  private:
    static QString hopper()
    {
        return QStringLiteral(ALMANAC_OS_DIR "/tests/ui/game/hopper.pda");
    }
    static bool copyHopper(const QString &to)
    {
        QDir d(hopper());
        for (const QString &f : d.entryList(QDir::Files)) {
            if (!QFile::copy(d.filePath(f), QDir(to).filePath(f))) {
                return false;
            }
        }
        return true;
    }
    // A click on the map editor's canvas at a map pixel.
    static void click(MapEditor *ed, QPointF at, Qt::KeyboardModifiers mods = {}, Qt::MouseButton b = Qt::LeftButton)
    {
        auto *c = ed->findChild<MapCanvas *>();
        QPoint w = (at * ed->zoom()).toPoint();
        QTest::mousePress(c, b, mods, w);
        QTest::mouseRelease(c, b, mods, w);
    }
    static void drag(MapEditor *ed, QPointF from, QPointF to, Qt::KeyboardModifiers mods = {})
    {
        auto *c = ed->findChild<MapCanvas *>();
        QPoint a = (from * ed->zoom()).toPoint(), b = (to * ed->zoom()).toPoint();
        QTest::mousePress(c, Qt::LeftButton, mods, a);
        QMouseEvent move(QEvent::MouseMove, b, c->mapToGlobal(b), Qt::NoButton, Qt::LeftButton, mods);
        QApplication::sendEvent(c, &move);
        QTest::mouseRelease(c, Qt::LeftButton, mods, b);
    }

  private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
    }

    // The OS's test map: its size, tilesets, layers (one kept as base64 + zlib) and objects.
    void readsTiled()
    {
        tiled::Map m;
        QString err;
        QVERIFY2(m.load(hopper() + "/meadow.tmj", &err), qPrintable(err));
        QCOMPARE(m.width, 40);
        QCOMPARE(m.height, 15);
        QCOMPARE(m.tilesets.size(), 1);
        QCOMPARE(m.tilesets[0].source, QString("tiles.tsj"));
        QCOMPARE(m.tilesets[0].columns, 8);
        QCOMPARE(m.layers.size(), 3);
        QCOMPARE(m.layers[2].compression, QString("zlib"));
        QCOMPARE(m.layers[2].data[10 * 40 + 5], 9u); // the treetop, from the zlib layer
        QVERIFY(m.layers[2].above());
        QCOMPARE(m.layers[0].data[13 * 40 + 0], 1u);
        QCOMPARE(m.layers[1].objects.size(), 8);
        QCOMPARE(m.layers[1].objects[1].cls, QString("coin"));
        QCOMPARE(tiled::prop(m.props, "title").toString(), QString("Meadow"));
        QVERIFY(tiled::prop(m.tilesets[0].tileOr(0).props, "solid").toBool());
        QCOMPARE(m.tilesets[0].tileOr(4).anim.size(), 2);

        tiled::Tileset hero;
        QVERIFY2(hero.load(hopper() + "/hero.tsj", &err), qPrintable(err));
        QCOMPARE(hero.tileOr(0).box, QRect(4, 1, 8, 15));
        QCOMPARE(hero.animNames(), QStringList{"walk"});
        QCOMPARE(hero.animTile("walk"), 1);
    }

    // Written back, it reads the same, and keys Studio doesn't know are kept.
    void roundTrip()
    {
        QTemporaryDir tmp;
        QVERIFY(copyHopper(tmp.path()));
        QString path = tmp.filePath("meadow.tmj"), err;
        tiled::Map m;
        QVERIFY(m.load(path, &err));
        m.raw["editorsettings"] = QJsonObject{{"chunksize", 16}};
        QVERIFY(m.save(path, &err));
        tiled::Map again;
        QVERIFY2(again.load(path, &err), qPrintable(err));
        QCOMPARE(again.toJson(), m.toJson());
        QCOMPARE(again.raw.value("editorsettings").toObject().value("chunksize").toInt(), 16);
        QCOMPARE(again.layers[2].data, m.layers[2].data);

        tiled::Tileset ts;
        QVERIFY(ts.load(tmp.filePath("hero.tsj"), &err));
        QVERIFY(ts.save(tmp.filePath("hero2.tsj"), &err));
        tiled::Tileset ts2;
        QVERIFY(ts2.load(tmp.filePath("hero2.tsj"), &err));
        QCOMPARE(ts2.tileOr(0).box, ts.tileOr(0).box);
        QCOMPARE(ts2.tileOr(1).anim.size(), 2);
        QCOMPARE(ts2.tileOr(1).anim[1].ms, 120);

        QCOMPARE(tiled::propsText(tiled::propsFromText("solid = true\nhp = 3\nname = Ann")),
                 QString("solid = true\nhp = 3\nname = Ann"));
    }

    // Painting, filling, erasing and picking; undo; a brush of several tiles.
    void paints()
    {
        QTemporaryDir tmp;
        QVERIFY(copyHopper(tmp.path()));
        MapEditor ed(tmp.filePath("meadow.tmj"));
        QString err;
        QVERIFY2(ed.load(&err), qPrintable(err));
        ed.resize(1200, 700);
        ed.show();
        QVERIFY(QTest::qWaitForWindowExposed(&ed));
        QCOMPARE(ed.map().layers[ed.currentLayer()].name, QString("ground"));
        const int w = ed.map().width;
        auto tile = [&](int c, int r) { return ed.map().layers[0].data[r * w + c]; };

        ed.setBrush(0, QRect(2, 0, 1, 1)); // brick
        ed.setTool(MapEditor::Stamp);
        click(&ed, QPointF(3 * 16 + 5, 2 * 16 + 5));
        QCOMPARE(tile(3, 2), 3u);
        QVERIFY(ed.isModified());
        ed.undoStack()->undo();
        QCOMPARE(tile(3, 2), 0u);
        ed.undoStack()->redo();
        QCOMPARE(tile(3, 2), 3u);

        ed.setBrush(0, QRect(0, 0, 2, 1)); // grass and dirt side by side
        click(&ed, QPointF(10 * 16 + 1, 4 * 16 + 1));
        QCOMPARE(tile(10, 4), 1u);
        QCOMPARE(tile(11, 4), 2u);

        ed.setTool(MapEditor::Rectangle);
        ed.setBrush(0, QRect(3, 0, 1, 1)); // plank
        drag(&ed, QPointF(20 * 16 + 2, 1 * 16 + 2), QPointF(23 * 16 + 2, 2 * 16 + 2));
        for (int c = 20; c <= 23; c++) {
            QCOMPARE(tile(c, 1), 4u);
            QCOMPARE(tile(c, 2), 4u);
        }

        ed.setTool(MapEditor::Erase);
        click(&ed, QPointF(21 * 16 + 2, 1 * 16 + 2));
        QCOMPARE(tile(21, 1), 0u);

        ed.setTool(MapEditor::Fill); // the empty sky around the shapes, all of it
        ed.setBrush(0, QRect(1, 0, 1, 1));
        click(&ed, QPointF(0 * 16 + 2, 0 * 16 + 2));
        QCOMPARE(tile(0, 0), 2u);
        QCOMPARE(tile(39, 12), 2u);
        QCOMPARE(tile(17, 13), 2u); // the gap in the ground too
        QCOMPARE(tile(3, 2), 3u);   // not the brick
        ed.undoStack()->undo();
        QCOMPARE(tile(0, 0), 0u);

        click(&ed, QPointF(3 * 16 + 2, 2 * 16 + 2), {}, Qt::RightButton); // picks the brick
        QCOMPARE(ed.brushTiles(), QRect(2, 0, 1, 1));
        ed.setTool(MapEditor::Pick);
        click(&ed, QPointF(0 * 16 + 2, 13 * 16 + 2));
        QCOMPARE(ed.brushTiles(), QRect(0, 0, 1, 1));
    }

    // Objects snap to a grid of any size and offset, Alt places them freely; drag to move; a
    // rectangle drawn; a tile object; the fields; saved, the device's file.
    void objects()
    {
        QTemporaryDir tmp;
        QVERIFY(copyHopper(tmp.path()));
        MapEditor ed(tmp.filePath("meadow.tmj"));
        QString err;
        QVERIFY(ed.load(&err));
        ed.resize(1200, 700);
        ed.show();
        QVERIFY(QTest::qWaitForWindowExposed(&ed));
        ed.setTool(MapEditor::Objects);
        QCOMPARE(ed.map().layers[ed.currentLayer()].name, QString("things"));
        const int layer = ed.currentLayer();
        // looked up each time: an edit's undo step shares the lists, so they move when changed
        auto objs = [&]() -> const QList<tiled::Object> & { return ed.map().layers[layer].objects; };
        int n = objs().size();

        ed.setGrid(QSize(8, 8), QPoint(4, 0));
        ed.setObjectKind(MapEditor::PointObject);
        click(&ed, QPointF(103, 51)); // nearest 4 + 8k across, 8k down: 100, 48
        QCOMPARE(objs().size(), n + 1);
        QCOMPARE(QPointF(objs().last().x, objs().last().y), QPointF(100, 48));
        QVERIFY(objs().last().point);
        click(&ed, QPointF(203, 131), Qt::AltModifier); // free
        QCOMPARE(QPointF(objs().last().x, objs().last().y), QPointF(203, 131));
        QCOMPARE(ed.selectedObject(), qMakePair(layer, n + 1));

        drag(&ed, QPointF(203, 131), QPointF(215, 147)); // moved, snapped again
        QCOMPARE(objs().size(), n + 2);
        QCOMPARE(QPointF(objs().last().x, objs().last().y), QPointF(212, 144));

        ed.setGrid(QSize(16, 16), QPoint());
        ed.setObjectKind(MapEditor::RectObject);
        drag(&ed, QPointF(300, 20), QPointF(345, 60));
        QCOMPARE(objs().last().rect(), QRectF(304, 16, 48, 48));

        ed.setObjectKind(MapEditor::TileObject);
        ed.setBrush(0, QRect(4, 0, 1, 1)); // a coin
        click(&ed, QPointF(400, 100));
        QCOMPARE(objs().last().gid, 5u);
        QCOMPARE(objs().last().cls, QString("coin")); // the tile's class
        QCOMPARE(objs().last().rect(), QRectF(400, 96, 16, 16)); // its middle near the pointer, snapped

        ed.setSnap(false); // snapping off: where the pointer is
        ed.setObjectKind(MapEditor::PointObject);
        click(&ed, QPointF(77, 33));
        QCOMPARE(QPointF(objs().last().x, objs().last().y), QPointF(77, 33));

        auto *name = ed.findChild<QLineEdit *>("objectName");
        QVERIFY(name);
        name->setText("checkpoint");
        emit name->editingFinished();
        QCOMPARE(objs().last().name, QString("checkpoint"));

        QVERIFY2(ed.save(&err), qPrintable(err));
        QVERIFY(!ed.isModified());
        tiled::Map back;
        QVERIFY2(back.load(tmp.filePath("meadow.tmj"), &err), qPrintable(err));
        QCOMPARE(back.layers[layer].objects.last().name, QString("checkpoint"));
        QCOMPARE(back.layers[layer].objects.size(), n + 5);
        QVERIFY(back.nextObjectId > ed.map().layers[layer].objects.last().id);
    }

    // A new map; layers added, moved, hidden, put over the sprites; tile properties saved to
    // the tileset's own file; the map's size changed.
    void layersAndTiles()
    {
        QTemporaryDir tmp;
        QVERIFY(copyHopper(tmp.path()));
        QString path = tmp.filePath("new.tmj"), err;
        QVERIFY(MapEditor::create(path, 10, 8, 8, 8, &err));
        MapEditor ed(path);
        QVERIFY(ed.load(&err));
        QCOMPARE(ed.map().layers.size(), 2);
        QCOMPARE(ed.gridSize(), QSize(8, 8));
        QVERIFY(ed.addTileset(tmp.filePath("tiles.png"), &err)); // its .tsj there already
        QCOMPARE(ed.map().tilesets[0].source, QString("tiles.tsj"));
        QCOMPARE(ed.map().tilesets[0].tileW, 16);
        QVERIFY(!ed.addTileset(tmp.filePath("tiles.tsj"), &err)); // only once

        ed.setBrush(0, QRect(6, 0, 1, 1)); // spikes
        auto *solid = ed.findChild<QCheckBox *>("tileSolid");
        QVERIFY(solid && !solid->isChecked());
        solid->setChecked(true);
        QVERIFY(tiled::prop(ed.map().tilesets[0].tileOr(6).props, "solid").toBool());

        ed.setMapSize(12, 6, 8, 8);
        QCOMPARE(ed.map().layers[0].data.size(), 72);
        QVERIFY(ed.save(&err));
        tiled::Tileset ts;
        QVERIFY(ts.load(tmp.filePath("tiles.tsj"), &err));
        QVERIFY(tiled::prop(ts.tileOr(6).props, "solid").toBool());
        QCOMPARE(tiled::prop(ts.tileOr(6).props, "damage").toInt(), 1); // what was there is kept
        ed.undoStack()->undo(); // the size
        QCOMPARE(ed.map().width, 10);
    }

    // The sprite editor: drawing, filling, erasing and picking colours; collision boxes; frame
    // size and a new row; animations as the device plays them; saved, the PNG and the .tsj.
    void sheets()
    {
        QTemporaryDir tmp;
        QVERIFY(copyHopper(tmp.path()));
        QString err;
        QVERIFY(SheetEditor::create(tmp.filePath("bat.tsj"), 8, 8, 4, 1, &err));
        QVERIFY(!SheetEditor::create(tmp.filePath("bat.tsj"), 8, 8, 4, 1, &err)); // not over it
        SheetEditor ed(tmp.filePath("bat.tsj"));
        QVERIFY2(ed.load(&err), qPrintable(err));
        QCOMPARE(ed.sheet().count, 4);
        QCOMPARE(ed.image().size(), QSize(32, 8));

        ed.setFrame(1);
        ed.setColor(SheetEditor::colors()[4]); // red
        ed.drawPixel(QPoint(2, 3));
        QCOMPARE(ed.image().pixelColor(8 + 2, 3), QColor(255, 0, 0));
        QVERIFY(ed.isModified());
        ed.setTool(SheetEditor::Fill);
        ed.setColor(SheetEditor::colors()[0]);
        ed.drawPixel(QPoint(0, 0)); // the clear frame around the red pixel, frame 1 only
        QCOMPARE(ed.image().pixelColor(8 + 7, 7), QColor(0, 0, 0));
        QCOMPARE(ed.image().pixelColor(8 + 2, 3), QColor(255, 0, 0));
        QCOMPARE(ed.image().pixelColor(0, 0).alpha(), 0);
        QCOMPARE(ed.image().pixelColor(16, 0).alpha(), 0);
        ed.undoStack()->undo();
        QCOMPARE(ed.image().pixelColor(8 + 7, 7).alpha(), 0);
        ed.setTool(SheetEditor::Picker);
        ed.drawPixel(QPoint(2, 3));
        QCOMPARE(ed.color(), QColor(255, 0, 0));
        ed.setTool(SheetEditor::Eraser);
        ed.drawPixel(QPoint(2, 3));
        QCOMPARE(ed.image().pixelColor(8 + 2, 3).alpha(), 0);
        ed.undoStack()->undo();

        ed.setBox(QRect(1, 2, 6, 20)); // kept inside the frame
        QCOMPARE(ed.sheet().tileOr(1).box, QRect(1, 2, 6, 6));

        QVERIFY(ed.addAnimation("flap", &err));
        QVERIFY(!ed.addAnimation("flap", &err));
        ed.setAnimation("flap", {{1, 100}, {2, 50}, {3, 150}});
        QCOMPARE(ed.animFrame("flap", 0), 1);
        QCOMPARE(ed.animFrame("flap", 120), 2);
        QCOMPARE(ed.animFrame("flap", 299), 3);
        QCOMPARE(ed.animFrame("flap", 300), 1); // round again
        QCOMPARE(ed.sheet().animNames(), QStringList{"flap"});

        ed.addRow();
        QCOMPARE(ed.sheet().count, 8);
        QCOMPARE(ed.image().height(), 16);
        QVERIFY2(ed.save(&err), qPrintable(err));
        QVERIFY(!ed.isModified());

        tiled::Tileset back;
        QVERIFY2(back.load(tmp.filePath("bat.tsj"), &err), qPrintable(err));
        QCOMPARE(back.count, 8);
        QCOMPARE(back.tileOr(1).box, QRect(1, 2, 6, 6));
        QCOMPARE(back.animTile("flap"), 1);
        QCOMPARE(back.tileOr(1).anim.size(), 3);
        QImage png(tmp.filePath("bat.png"));
        QCOMPARE(png.size(), QSize(32, 16));
        QCOMPARE(png.pixelColor(8 + 2, 3), QColor(255, 0, 0));

        ed.removeAnimation("flap");
        QVERIFY(ed.sheet().animNames().isEmpty());
        ed.setFrameSize(16, 8); // two frames a row now
        QCOMPARE(ed.sheet().count, 4);

        SheetEditor hero(tmp.filePath("hero.tsj")); // the OS's sheet: its walk kept
        QVERIFY(hero.load(&err));
        QCOMPARE(hero.sheet().animNames(), QStringList{"walk"});
        QCOMPARE(hero.animFrame("walk", 130), 2);
    }
};

QTEST_MAIN(TestGame)
#include "test_game.moc"
