// tiled.h — Tiled's JSON files: maps (.tmj) and tilesets (.tsj), read and written by Studio's map
// and sprite editors (the user's choice of format, 2026-12-20: the OS's docs/games.md). What the
// editors don't change is kept as it was read (each part's `raw`), so a file made in Tiled comes
// back with its other keys. The device reads the same files (os/firmware/os/game_map.c).
#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QRect>
#include <QString>
#include <QVector>

namespace tiled {

// Tiled's flip bits on a tile number, and the number without them.
constexpr uint32_t kFlipX = 0x80000000u, kFlipY = 0x40000000u, kTurn = 0x20000000u;
constexpr uint32_t kFlips = 0xF0000000u; // with the hexagonal bit, cleared too
inline uint32_t gidOf(uint32_t tile)
{
    return tile & ~kFlips;
}

// Properties: Tiled keeps them as [{name, type, value}].
QJsonValue prop(const QJsonArray &props, const QString &key);
void setProp(QJsonArray &props, const QString &key, const QJsonValue &value); // type from the value
void removeProp(QJsonArray &props, const QString &key);
// "key = value" lines (true/false, whole numbers, else text) and back.
QString propsText(const QJsonArray &props);
QJsonArray propsFromText(const QString &text);

struct Frame {
    int tile = 0;
    int ms = 100;
};

// A tile's extras in a tileset: its class, properties, animation and collision box.
struct Tile {
    int id = 0;
    QString cls;
    QJsonArray props;
    QVector<Frame> anim;
    QRect box; // the first rectangle of its collision shapes; empty: none
    QJsonObject raw;
    bool empty() const
    {
        return cls.isEmpty() && props.isEmpty() && anim.isEmpty() && box.isEmpty();
    }
};

struct Tileset {
    int firstGid = 1;
    QString source; // in a map: the .tsj file, from the map's folder; empty: kept in the map
    QString name;
    QString image; // from the tileset's own folder
    int imageW = 0, imageH = 0;
    int tileW = 16, tileH = 16;
    int columns = 0, count = 0;
    int margin = 0, spacing = 0;
    QMap<int, Tile> tiles;
    QJsonArray props;
    QJsonObject raw;

    bool fromJson(const QJsonObject &o, QString *err);
    QJsonObject toJson() const;
    bool load(const QString &path, QString *err);
    bool save(const QString &path, QString *err) const;

    void recount(); // columns and count from the picture's size and the tile size
    QRect tileRect(int id) const;
    Tile &tile(int id); // made when missing
    Tile tileOr(int id) const;
    void tidy(); // drops tiles with nothing on them
    // The tile whose "name" property is an animation's name, or -1.
    int animTile(const QString &name) const;
    QStringList animNames() const;
};

struct Object {
    int id = 0;
    QString name, cls;
    double x = 0, y = 0, w = 0, h = 0; // as Tiled keeps them: a tile object's y is its bottom
    uint32_t gid = 0;
    bool point = false, ellipse = false, visible = true;
    QJsonArray props;
    QJsonObject raw;
    QRectF rect() const; // its top left and size, tile objects too
};

struct Layer {
    enum Kind { Tiles, Objects, Image, Group };
    Kind kind = Tiles;
    int id = 0;
    QString name;
    bool visible = true;
    QJsonArray props;
    QVector<uint32_t> data; // tile layers: width x height
    QString encoding, compression; // how it was kept, to keep it so: "" (an array), "base64"; "", "zlib"
    QList<Object> objects;
    QJsonObject raw; // a group's without its "layers": they follow it in Map::layers
    int depth = 0;   // inside this many groups: a group's layers follow it, one deeper
    bool above() const
    {
        return prop(props, "above").toBool();
    }
};

struct Map {
    int width = 20, height = 15;
    int tileW = 16, tileH = 16;
    QList<Layer> layers;
    QList<Tileset> tilesets;
    QJsonArray props;
    int nextLayerId = 1, nextObjectId = 1;
    QJsonObject raw;

    static Map blank(int w, int h, int tileW, int tileH);
    bool fromJson(const QJsonObject &o, const QString &dir, QString *err); // dir: for .tsj files
    QJsonObject toJson() const;
    bool load(const QString &path, QString *err);
    bool save(const QString &path, QString *err) const; // the map only: .tsj files are their own

    int tilesetOf(uint32_t gid) const; // -1 for none
    bool shown(int layer) const;       // visible, and every group it is in too
    int blockEnd(int layer) const;     // after the layer and, for a group, the layers in it
    void resize(int w, int h); // tiles kept at their place from the top left
    Layer &addLayer(Layer::Kind kind, const QString &name);
    int addObject(int layer, Object o); // gives it an id: its index in the layer
    QString uniqueLayerName(const QString &base) const;

  private:
    bool readLayers(const QJsonArray &arr, int depth, QString *err);
    QJsonArray writeLayers(int &at, int depth) const;
};

} // namespace tiled
