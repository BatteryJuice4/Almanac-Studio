// tiled.cpp — Tiled's JSON maps and tilesets (tiled.h).
#include "tiled.h"

#include <memory>

extern "C" {
#include "os/crc32.h"
#include "os/gzip.h"
}

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QtEndian>

namespace tiled {

static QString tr(const char *s)
{
    return QCoreApplication::translate("Tiled", s);
}

// ---- Properties ----------------------------------------------------------------------------

QJsonValue prop(const QJsonArray &props, const QString &key)
{
    for (const QJsonValue &v : props) {
        QJsonObject p = v.toObject();
        if (p.value("name").toString() == key) {
            return p.value("value");
        }
    }
    return QJsonValue();
}

static QString typeOf(const QJsonValue &v)
{
    if (v.isBool()) {
        return "bool";
    }
    if (v.isDouble()) {
        double d = v.toDouble();
        return d == double(qint64(d)) ? "int" : "float";
    }
    return "string";
}

void setProp(QJsonArray &props, const QString &key, const QJsonValue &value)
{
    for (int i = 0; i < props.size(); i++) {
        QJsonObject p = props[i].toObject();
        if (p.value("name").toString() == key) {
            p["type"] = typeOf(value);
            p["value"] = value;
            props[i] = p;
            return;
        }
    }
    props.append(QJsonObject{{"name", key}, {"type", typeOf(value)}, {"value", value}});
}

void removeProp(QJsonArray &props, const QString &key)
{
    for (int i = props.size() - 1; i >= 0; i--) {
        if (props[i].toObject().value("name").toString() == key) {
            props.removeAt(i);
        }
    }
}

QString propsText(const QJsonArray &props)
{
    QStringList lines;
    for (const QJsonValue &v : props) {
        QJsonObject p = v.toObject();
        QJsonValue val = p.value("value");
        QString s = val.isBool() ? (val.toBool() ? "true" : "false")
                    : val.isDouble() ? QString::number(val.toDouble())
                                     : val.toString();
        lines << p.value("name").toString() + " = " + s;
    }
    return lines.join('\n');
}

QJsonArray propsFromText(const QString &text)
{
    QJsonArray out;
    for (const QString &line : text.split('\n')) {
        int eq = line.indexOf('=');
        if (eq <= 0) {
            continue;
        }
        QString key = line.left(eq).trimmed(), val = line.mid(eq + 1).trimmed();
        if (key.isEmpty()) {
            continue;
        }
        bool ok = false;
        qlonglong n = val.toLongLong(&ok);
        double d = ok ? 0 : val.toDouble(&ok);
        QJsonValue v = val == "true"    ? QJsonValue(true)
                       : val == "false" ? QJsonValue(false)
                       : ok && !val.contains('.') ? QJsonValue(qint64(n))
                       : ok                       ? QJsonValue(d)
                                                  : QJsonValue(val);
        setProp(out, key, v);
    }
    return out;
}

// ---- Files ---------------------------------------------------------------------------------

static bool readJson(const QString &path, QJsonObject *out, QString *err)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        *err = tr("%1 can't be read.").arg(QFileInfo(path).fileName());
        return false;
    }
    QJsonParseError pe;
    QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (!doc.isObject()) {
        *err = tr("%1 is not a Tiled JSON file: %2.").arg(QFileInfo(path).fileName(), pe.errorString());
        return false;
    }
    *out = doc.object();
    return true;
}

static bool writeJson(const QString &path, const QJsonObject &o, QString *err)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(o).toJson(QJsonDocument::Indented)) < 0 ||
        !f.commit()) {
        *err = tr("%1 can't be written.").arg(QFileInfo(path).fileName());
        return false;
    }
    return true;
}

// ---- Tilesets ------------------------------------------------------------------------------

bool Tileset::fromJson(const QJsonObject &o, QString *err)
{
    raw = o;
    name = o.value("name").toString();
    image = o.value("image").toString();
    imageW = o.value("imagewidth").toInt();
    imageH = o.value("imageheight").toInt();
    tileW = o.value("tilewidth").toInt(16);
    tileH = o.value("tileheight").toInt(16);
    margin = o.value("margin").toInt();
    spacing = o.value("spacing").toInt();
    columns = o.value("columns").toInt();
    count = o.value("tilecount").toInt();
    props = o.value("properties").toArray();
    if (image.isEmpty() && o.contains("tiles") && columns == 0) {
        *err = tr("Tilesets of separate pictures aren't supported: use one picture cut into tiles.");
        return false;
    }
    if (tileW <= 0 || tileH <= 0) {
        *err = tr("The tileset's tile size is missing.");
        return false;
    }
    if (columns <= 0) {
        recount();
    }
    tiles.clear();
    for (const QJsonValue &v : o.value("tiles").toArray()) {
        QJsonObject t = v.toObject();
        Tile tile;
        tile.raw = t;
        tile.id = t.value("id").toInt();
        tile.cls = t.contains("class") ? t.value("class").toString() : t.value("type").toString();
        tile.props = t.value("properties").toArray();
        for (const QJsonValue &f : t.value("animation").toArray()) {
            tile.anim << Frame{f.toObject().value("tileid").toInt(), f.toObject().value("duration").toInt(100)};
        }
        for (const QJsonValue &s : t.value("objectgroup").toObject().value("objects").toArray()) {
            QJsonObject r = s.toObject();
            if (!r.value("point").toBool() && !r.contains("polygon") && !r.contains("polyline")) {
                tile.box = QRect(qRound(r.value("x").toDouble()), qRound(r.value("y").toDouble()),
                                 qRound(r.value("width").toDouble()), qRound(r.value("height").toDouble()));
                break;
            }
        }
        tiles.insert(tile.id, tile);
    }
    return true;
}

QJsonObject Tileset::toJson() const
{
    QJsonObject o = raw;
    o["type"] = "tileset";
    o["name"] = name;
    o["image"] = image;
    o["imagewidth"] = imageW;
    o["imageheight"] = imageH;
    o["tilewidth"] = tileW;
    o["tileheight"] = tileH;
    o["margin"] = margin;
    o["spacing"] = spacing;
    o["columns"] = columns;
    o["tilecount"] = count;
    if (!o.contains("version")) {
        o["version"] = "1.10";
    }
    if (props.isEmpty()) {
        o.remove("properties");
    } else {
        o["properties"] = props;
    }
    QJsonArray ts;
    for (const Tile &t : tiles) {
        if (t.empty()) {
            continue;
        }
        QJsonObject j = t.raw;
        j["id"] = t.id;
        // Tiled (to 1.12 at least) writes a tile's class as "type", as it does an object's; a file
        // that said "class" keeps it
        const char *key = t.raw.contains("class") ? "class" : "type";
        j.remove("type");
        j.remove("class");
        if (!t.cls.isEmpty()) {
            j[key] = t.cls;
        }
        if (t.props.isEmpty()) {
            j.remove("properties");
        } else {
            j["properties"] = t.props;
        }
        if (t.anim.isEmpty()) {
            j.remove("animation");
        } else {
            QJsonArray a;
            for (const Frame &f : t.anim) {
                a.append(QJsonObject{{"tileid", f.tile}, {"duration", f.ms}});
            }
            j["animation"] = a;
        }
        if (t.box.isEmpty()) {
            j.remove("objectgroup");
        } else if (t.raw.contains("objectgroup") &&
                   !t.raw.value("objectgroup").toObject().value("objects").toArray().isEmpty()) {
            // the first shape moved to the box, the rest of what Tiled wrote kept
            QJsonObject g = t.raw.value("objectgroup").toObject();
            QJsonArray objs = g.value("objects").toArray();
            QJsonObject first = objs[0].toObject();
            first["x"] = t.box.x();
            first["y"] = t.box.y();
            first["width"] = t.box.width();
            first["height"] = t.box.height();
            objs[0] = first;
            g["objects"] = objs;
            j["objectgroup"] = g;
        } else {
            QJsonObject box{{"id", 1}, {"x", t.box.x()}, {"y", t.box.y()}, {"width", t.box.width()},
                            {"height", t.box.height()}, {"rotation", 0}, {"visible", true}, {"name", ""}, {"type", ""}};
            j["objectgroup"] = QJsonObject{{"type", "objectgroup"}, {"draworder", "index"}, {"objects", QJsonArray{box}},
                                           {"name", ""}, {"x", 0}, {"y", 0}, {"opacity", 1}, {"visible", true}};
        }
        ts.append(j);
    }
    if (ts.isEmpty()) {
        o.remove("tiles");
    } else {
        o["tiles"] = ts;
    }
    return o;
}

bool Tileset::load(const QString &path, QString *err)
{
    QJsonObject o;
    return readJson(path, &o, err) && fromJson(o, err);
}

bool Tileset::save(const QString &path, QString *err) const
{
    return writeJson(path, toJson(), err);
}

void Tileset::recount()
{
    int step = tileW + spacing;
    columns = step > 0 ? qMax(0, (imageW - 2 * margin + spacing) / step) : 0;
    int rows = tileH + spacing > 0 ? qMax(0, (imageH - 2 * margin + spacing) / (tileH + spacing)) : 0;
    count = columns * rows;
}

QRect Tileset::tileRect(int id) const
{
    if (columns <= 0 || id < 0) {
        return QRect();
    }
    return QRect(margin + (id % columns) * (tileW + spacing), margin + (id / columns) * (tileH + spacing), tileW, tileH);
}

Tile &Tileset::tile(int id)
{
    auto it = tiles.find(id);
    if (it == tiles.end()) {
        Tile t;
        t.id = id;
        it = tiles.insert(id, t);
    }
    return it.value();
}

Tile Tileset::tileOr(int id) const
{
    Tile t = tiles.value(id);
    t.id = id;
    return t;
}

void Tileset::tidy()
{
    for (auto it = tiles.begin(); it != tiles.end();) {
        it = it->empty() ? tiles.erase(it) : std::next(it);
    }
}

int Tileset::animTile(const QString &n) const
{
    for (const Tile &t : tiles) {
        if (!t.anim.isEmpty() && prop(t.props, "name").toString() == n) {
            return t.id;
        }
    }
    return -1;
}

QStringList Tileset::animNames() const
{
    QStringList out;
    for (const Tile &t : tiles) {
        QString n = prop(t.props, "name").toString();
        if (!t.anim.isEmpty() && !n.isEmpty()) {
            out << n;
        }
    }
    return out;
}

// ---- Objects and maps ----------------------------------------------------------------------

QRectF Object::rect() const
{
    return gid ? QRectF(x, y - h, w, h) : QRectF(x, y, w, h);
}

Map Map::blank(int w, int h, int tw, int th)
{
    Map m;
    m.width = w;
    m.height = h;
    m.tileW = tw;
    m.tileH = th;
    m.addLayer(Layer::Tiles, QStringLiteral("ground"));
    return m;
}

// gzip (RFC 1952) both ways: read with the device's own os/gzip.c, written as zlib's deflate (Qt's
// qCompress without its length, header and check) in a gzip member.
static QByteArray gunzip(const QByteArray &in)
{
    auto z = std::make_unique<inflate_t>();
    QByteArray out;
    auto put = [](void *ctx, const uint8_t *data, int n) -> int {
        auto *o = static_cast<QByteArray *>(ctx);
        if (o->size() + n > 64 * 1024 * 1024) {
            return -1;
        }
        o->append(reinterpret_cast<const char *>(data), n);
        return 0;
    };
    if (gzip_unpack(reinterpret_cast<const uint8_t *>(in.constData()), int(in.size()), z.get(), put, &out) != GZIP_OK) {
        return {};
    }
    return out;
}

static QByteArray gzipped(const QByteArray &in)
{
    QByteArray z = qCompress(in); // 4 bytes of length, a 2-byte zlib header, deflate, a 4-byte Adler-32
    QByteArray g("\x1f\x8b\x08\x00\x00\x00\x00\x00\x00\xff", 10); // no name, no time, "unknown OS"
    g += z.mid(6, z.size() - 10);
    char tail[8];
    qToLittleEndian<quint32>(crc32_update(0, in.constData(), int(in.size())), tail);
    qToLittleEndian<quint32>(quint32(in.size()), tail + 4);
    g.append(tail, 8);
    return g;
}

static bool readData(const QJsonValue &v, Layer *l, int n, QString *err)
{
    l->data.fill(0, n);
    if (v.isArray()) {
        QJsonArray a = v.toArray();
        for (int i = 0; i < n && i < a.size(); i++) {
            l->data[i] = uint32_t(a[i].toDouble());
        }
        return true;
    }
    QByteArray bytes = QByteArray::fromBase64(v.toString().toLatin1());
    if (l->compression == "zlib") {
        QByteArray sized(4, 0);
        qToBigEndian<quint32>(quint32(n * 4), sized.data());
        bytes = qUncompress(sized + bytes);
    } else if (l->compression == "gzip") { // with the device's own reader
        bytes = gunzip(bytes);
    } else if (!l->compression.isEmpty()) {
        *err = tr("Layer \"%1\" is kept with %2, which Studio can't read: in Tiled, keep it as CSV, zlib or gzip.")
                   .arg(l->name, l->compression);
        return false;
    }
    if (bytes.size() < n * 4) {
        *err = tr("Layer \"%1\"'s tiles can't be read.").arg(l->name);
        return false;
    }
    for (int i = 0; i < n; i++) {
        l->data[i] = qFromLittleEndian<quint32>(bytes.constData() + 4 * i);
    }
    return true;
}

static QJsonValue writeData(const Layer &l)
{
    if (l.encoding != "base64") {
        QJsonArray a;
        for (uint32_t t : l.data) {
            a.append(qint64(t));
        }
        return a;
    }
    QByteArray bytes(l.data.size() * 4, 0);
    for (int i = 0; i < l.data.size(); i++) {
        qToLittleEndian<quint32>(l.data[i], bytes.data() + 4 * i);
    }
    if (l.compression == "zlib") {
        bytes = qCompress(bytes).mid(4); // Qt's own length first
    } else if (l.compression == "gzip") {
        bytes = gzipped(bytes);
    }
    return QString::fromLatin1(bytes.toBase64());
}

static bool readObject(const QJsonObject &j, Object *o)
{
    o->raw = j;
    o->id = j.value("id").toInt();
    o->name = j.value("name").toString();
    o->cls = j.contains("class") ? j.value("class").toString() : j.value("type").toString();
    o->x = j.value("x").toDouble();
    o->y = j.value("y").toDouble();
    o->w = j.value("width").toDouble();
    o->h = j.value("height").toDouble();
    o->gid = uint32_t(j.value("gid").toDouble());
    o->point = j.value("point").toBool();
    o->ellipse = j.value("ellipse").toBool();
    o->visible = j.value("visible").toBool(true);
    o->props = j.value("properties").toArray();
    return true;
}

static QJsonObject writeObject(const Object &o)
{
    QJsonObject j = o.raw;
    j["id"] = o.id;
    j["name"] = o.name;
    j.remove("class");
    j["type"] = o.cls; // Tiled 1.9 on reads "type" as the class too, and older ones read it
    j["x"] = o.x;
    j["y"] = o.y;
    j["width"] = o.w;
    j["height"] = o.h;
    j["rotation"] = j.value("rotation").toDouble();
    j["visible"] = o.visible;
    if (o.gid) {
        j["gid"] = qint64(o.gid);
    } else {
        j.remove("gid");
    }
    if (o.point) {
        j["point"] = true;
    } else {
        j.remove("point");
    }
    if (o.props.isEmpty()) {
        j.remove("properties");
    } else {
        j["properties"] = o.props;
    }
    return j;
}

bool Map::fromJson(const QJsonObject &o, const QString &dir, QString *err)
{
    raw = o;
    if (o.value("orientation").toString("orthogonal") != "orthogonal") {
        *err = tr("Only orthogonal maps are supported (this one is %1).").arg(o.value("orientation").toString());
        return false;
    }
    if (o.value("infinite").toBool()) {
        *err = tr("Infinite maps aren't supported: in Tiled, untick Map ▸ Map Properties ▸ Infinite.");
        return false;
    }
    width = o.value("width").toInt();
    height = o.value("height").toInt();
    tileW = o.value("tilewidth").toInt(16);
    tileH = o.value("tileheight").toInt(16);
    if (width <= 0 || height <= 0 || tileW <= 0 || tileH <= 0) {
        *err = tr("The map's size is missing.");
        return false;
    }
    props = o.value("properties").toArray();
    nextLayerId = o.value("nextlayerid").toInt(1);
    nextObjectId = o.value("nextobjectid").toInt(1);
    tilesets.clear();
    for (const QJsonValue &v : o.value("tilesets").toArray()) {
        QJsonObject t = v.toObject();
        Tileset ts;
        if (t.contains("source")) {
            QString src = t.value("source").toString();
            if (src.endsWith(".tsx", Qt::CaseInsensitive)) {
                *err = tr("%1 is a Tiled XML tileset: in Tiled, export it as JSON (.tsj).").arg(src);
                return false;
            }
            if (!ts.load(QDir(dir).filePath(src), err)) {
                return false;
            }
            ts.source = src;
        } else if (!ts.fromJson(t, err)) {
            return false;
        }
        ts.firstGid = t.value("firstgid").toInt(1);
        tilesets << ts;
    }
    layers.clear();
    return readLayers(o.value("layers").toArray(), 0, err);
}

// Tiled's layers, groups' layers after them one deeper (Layer::depth).
bool Map::readLayers(const QJsonArray &arr, int depth, QString *err)
{
    if (depth > 8) {
        return true; // as the device: deeper groups are left out
    }
    for (const QJsonValue &v : arr) {
        QJsonObject j = v.toObject();
        Layer l;
        l.raw = j;
        l.depth = depth;
        l.id = j.value("id").toInt();
        l.name = j.value("name").toString();
        l.visible = j.value("visible").toBool(true);
        l.props = j.value("properties").toArray();
        QString type = j.value("type").toString();
        if (type == "tilelayer") {
            l.kind = Layer::Tiles;
            l.encoding = j.value("encoding").toString();
            l.compression = j.value("compression").toString();
            if (!readData(j.value("data"), &l, width * height, err)) {
                return false;
            }
        } else if (type == "objectgroup") {
            l.kind = Layer::Objects;
            for (const QJsonValue &ov : j.value("objects").toArray()) {
                Object ob;
                readObject(ov.toObject(), &ob);
                l.objects << ob;
            }
        } else if (type == "group") {
            l.kind = Layer::Group;
            l.raw.remove("layers");
            layers << l;
            if (!readLayers(j.value("layers").toArray(), depth + 1, err)) {
                return false;
            }
            continue;
        } else {
            l.kind = Layer::Image; // kept as it is (and a kind Studio doesn't know)
        }
        layers << l;
    }
    return true;
}

bool Map::shown(int layer) const
{
    if (layer < 0 || layer >= layers.size() || !layers[layer].visible) {
        return false;
    }
    for (int i = layer - 1, d = layers[layer].depth; i >= 0 && d > 0; i--) {
        if (layers[i].depth < d) { // the group it is in
            if (!layers[i].visible) {
                return false;
            }
            d = layers[i].depth;
        }
    }
    return true;
}

int Map::blockEnd(int layer) const
{
    int i = layer + 1;
    while (i < layers.size() && layers[i].depth > layers[layer].depth) {
        i++;
    }
    return i;
}

QJsonObject Map::toJson() const
{
    QJsonObject o = raw;
    o["type"] = "map";
    if (!o.contains("version")) {
        o["version"] = "1.10";
    }
    o["orientation"] = "orthogonal";
    if (!o.contains("renderorder")) {
        o["renderorder"] = "right-down";
    }
    o["infinite"] = false;
    o["width"] = width;
    o["height"] = height;
    o["tilewidth"] = tileW;
    o["tileheight"] = tileH;
    o["nextlayerid"] = nextLayerId;
    o["nextobjectid"] = nextObjectId;
    if (props.isEmpty()) {
        o.remove("properties");
    } else {
        o["properties"] = props;
    }
    QJsonArray ts;
    for (const Tileset &t : tilesets) {
        if (t.source.isEmpty()) {
            QJsonObject j = t.toJson();
            j.remove("type");
            j.remove("version");
            j["firstgid"] = t.firstGid;
            ts.append(j);
        } else {
            ts.append(QJsonObject{{"firstgid", t.firstGid}, {"source", t.source}});
        }
    }
    o["tilesets"] = ts;
    int at = 0;
    o["layers"] = writeLayers(at, 0);
    return o;
}

QJsonArray Map::writeLayers(int &at, int depth) const
{
    QJsonArray ls;
    while (at < layers.size() && layers[at].depth >= depth) {
        const Layer &l = layers[at++];
        QJsonObject j = l.raw;
        j["id"] = l.id;
        j["name"] = l.name;
        j["visible"] = l.visible;
        if (!j.contains("opacity")) {
            j["opacity"] = 1;
        }
        if (!j.contains("x")) {
            j["x"] = 0;
            j["y"] = 0;
        }
        if (l.props.isEmpty()) {
            j.remove("properties");
        } else {
            j["properties"] = l.props;
        }
        if (l.kind == Layer::Tiles) {
            j["type"] = "tilelayer";
            j["width"] = width;
            j["height"] = height;
            j["data"] = writeData(l);
            if (l.encoding.isEmpty()) {
                j.remove("encoding");
                j.remove("compression");
            } else {
                j["encoding"] = l.encoding;
                if (l.compression.isEmpty() && !l.raw.contains("compression")) {
                    j.remove("compression"); // (Tiled writes "compression": "" for plain base64)
                } else {
                    j["compression"] = l.compression;
                }
            }
        } else if (l.kind == Layer::Objects) {
            j["type"] = "objectgroup";
            if (!j.contains("draworder")) {
                j["draworder"] = "topdown";
            }
            QJsonArray objs;
            for (const Object &ob : l.objects) {
                objs.append(writeObject(ob));
            }
            j["objects"] = objs;
        } else if (l.kind == Layer::Group) {
            j["type"] = "group";
            j["layers"] = writeLayers(at, l.depth + 1);
        }
        ls.append(j);
    }
    return ls;
}

bool Map::load(const QString &path, QString *err)
{
    QJsonObject o;
    return readJson(path, &o, err) && fromJson(o, QFileInfo(path).absolutePath(), err);
}

bool Map::save(const QString &path, QString *err) const
{
    return writeJson(path, toJson(), err);
}

int Map::tilesetOf(uint32_t gid) const
{
    gid = gidOf(gid);
    int best = -1;
    for (int i = 0; i < tilesets.size(); i++) {
        if (gid >= uint32_t(tilesets[i].firstGid) && (best < 0 || tilesets[i].firstGid > tilesets[best].firstGid)) {
            best = i;
        }
    }
    return gid ? best : -1;
}

void Map::resize(int w, int h)
{
    w = qMax(1, w);
    h = qMax(1, h);
    for (Layer &l : layers) {
        if (l.kind != Layer::Tiles) {
            continue;
        }
        QVector<uint32_t> d(w * h, 0);
        for (int r = 0; r < qMin(h, height); r++) {
            for (int c = 0; c < qMin(w, width); c++) {
                d[r * w + c] = l.data.value(r * width + c);
            }
        }
        l.data = d;
    }
    width = w;
    height = h;
}

Layer &Map::addLayer(Layer::Kind kind, const QString &n)
{
    Layer l;
    l.kind = kind;
    l.id = nextLayerId++;
    l.name = uniqueLayerName(n);
    if (kind == Layer::Tiles) {
        l.data.fill(0, width * height);
    }
    layers << l;
    return layers.last();
}

int Map::addObject(int layer, Object o)
{
    o.id = nextObjectId++;
    layers[layer].objects << o;
    return layers[layer].objects.size() - 1;
}

QString Map::uniqueLayerName(const QString &base) const
{
    QString n = base;
    for (int k = 2;; k++) {
        bool taken = false;
        for (const Layer &l : layers) {
            taken = taken || l.name == n;
        }
        if (!taken) {
            return n;
        }
        n = base + " " + QString::number(k);
    }
}

} // namespace tiled
