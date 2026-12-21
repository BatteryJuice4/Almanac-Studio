#!/usr/bin/env python3
"""mkstarterart.py — the game starters' pictures, tilesets and maps (starters/{platformer,adventure,
puzzle}/common/). Original art, drawn here pixel by pixel, in black outlines that read on the device's
black-and-white screen. Maps are Tiled's JSON (.tmj, .tsj), as Studio's editors and the device read
them. Run from anywhere; needs Pillow."""
import json, os
from PIL import Image, ImageDraw

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "starters")
T = 16
BLACK, WHITE = (0, 0, 0, 255), (255, 255, 255, 255)
GREY = (150, 150, 150, 255)
GREEN, BROWN, YELLOW, RED, BLUE = (40, 160, 60, 255), (150, 90, 40, 255), (250, 210, 40, 255), (200, 40, 40, 255), (60, 110, 220, 255)
CLEAR = (0, 0, 0, 0)


def out(starter, name):
    d = os.path.join(ROOT, starter, "common")
    os.makedirs(d, exist_ok=True)
    return os.path.join(d, name)


def prop(name, value):
    kind = "bool" if isinstance(value, bool) else "int" if isinstance(value, int) else "string"
    return {"name": name, "type": kind, "value": value}


def tileset(starter, name, cols, count, tiles, image=None):
    image = image or name + ".png"
    w, h = Image.open(out(starter, image)).size
    tsj = {"name": name, "image": image, "imagewidth": w, "imageheight": h, "tilewidth": T, "tileheight": T,
           "tilecount": count, "columns": cols, "margin": 0, "spacing": 0, "type": "tileset", "tiles": tiles}
    with open(out(starter, name + ".tsj"), "w") as f:
        json.dump(tsj, f, indent=1)


def tmap(starter, name, cols, rows, ground, objects, sets, props=None):
    layers = [{"id": 1, "name": "ground", "type": "tilelayer", "width": cols, "height": rows, "x": 0, "y": 0,
               "opacity": 1, "visible": True, "data": ground},
              {"id": 2, "name": "things", "type": "objectgroup", "draworder": "topdown", "x": 0, "y": 0,
               "opacity": 1, "visible": True, "objects": objects}]
    m = {"type": "map", "version": "1.10", "orientation": "orthogonal", "renderorder": "right-down",
         "width": cols, "height": rows, "tilewidth": T, "tileheight": T, "infinite": False,
         "nextlayerid": 3, "nextobjectid": len(objects) + 1, "layers": layers,
         "tilesets": [{"firstgid": g, "source": s} for g, s in sets]}
    if props:
        m["properties"] = [prop(k, v) for k, v in props.items()]
    with open(out(starter, name), "w") as f:
        json.dump(m, f, indent=1)


def grid(rows_text, key):
    assert len(set(len(r) for r in rows_text)) == 1, [len(r) for r in rows_text]
    data = []
    for line in rows_text:
        for ch in line:
            data.append(key.get(ch, 0))
    return data


def objs(rows_text, key, gids):
    """Objects from letters in the map's text: key[ch] = (name, class)."""
    o = []
    for r, line in enumerate(rows_text):
        for c, ch in enumerate(line):
            if ch in key:
                name, cls = key[ch]
                ob = {"id": len(o) + 1, "name": name, "type": cls, "x": c * T, "y": r * T, "width": 0,
                      "height": 0, "rotation": 0, "visible": True}
                if cls in gids:  # a tile object: its y is the bottom
                    ob.update(gid=gids[cls], width=T, height=T, y=(r + 1) * T)
                else:
                    ob["point"] = True
                o.append(ob)
    return o


def at(i, cols=8):
    return (i % cols) * T, (i // cols) * T


# ---- The platformer -------------------------------------------------------------------------

def platformer():
    s = "platformer"
    im = Image.new("RGBA", (8 * T, T), CLEAR)
    d = ImageDraw.Draw(im)
    x, y = at(0)  # 1 grass
    d.rectangle([x, y, x + 15, y + 15], fill=WHITE)
    d.rectangle([x, y, x + 15, y + 4], fill=GREEN)
    d.line([x, y, x + 15, y], fill=BLACK)
    d.line([x, y + 5, x + 15, y + 5], fill=BLACK)
    for k in range(1, 16, 5):
        d.point([(x + k + 1, y + 9), (x + k + 3, y + 12)], fill=BLACK)
    x, y = at(1)  # 2 earth
    d.rectangle([x, y, x + 15, y + 15], fill=WHITE)
    for k in range(0, 16, 5):
        d.point([(x + k + 1, y + 3), (x + k + 3, y + 8), (x + k, y + 13)], fill=BLACK)
    x, y = at(2)  # 3 stone block
    d.rectangle([x, y, x + 15, y + 15], fill=GREY, outline=BLACK)
    d.line([x + 2, y + 2, x + 13, y + 2], fill=WHITE)
    d.line([x + 2, y + 2, x + 2, y + 13], fill=WHITE)
    x, y = at(3)  # 4 a ledge: stops only what falls onto it
    d.rectangle([x, y, x + 15, y + 4], fill=BROWN, outline=BLACK)
    for k in (2, 13):
        d.line([x + k, y + 5, x + k, y + 10], fill=BLACK)
    x, y = at(4)  # 5 a gem
    d.polygon([(x + 8, y + 2), (x + 13, y + 8), (x + 8, y + 14), (x + 3, y + 8)], fill=YELLOW, outline=BLACK)
    d.line([x + 6, y + 6, x + 8, y + 4], fill=WHITE)
    x, y = at(5)  # 6 thorns: back to the start
    for k in range(4):
        d.polygon([(x + k * 4, y + 15), (x + k * 4 + 2, y + 7), (x + k * 4 + 4, y + 15)], fill=WHITE, outline=BLACK)
    x, y = at(6)  # 7 a door, the way out
    d.rectangle([x + 2, y, x + 13, y + 15], fill=BROWN, outline=BLACK)
    d.arc([x + 2, y - 1, x + 13, y + 8], 180, 360, fill=BLACK)
    d.point([(x + 11, y + 9)], fill=YELLOW)
    d.rectangle([x + 10, y + 8, x + 11, y + 9], fill=BLACK)
    x, y = at(7)  # 8 a cloud (over the hero)
    d.ellipse([x, y + 4, x + 15, y + 13], fill=WHITE, outline=BLACK)
    im.save(out(s, "tiles.png"))
    tileset(s, "tiles", 8, 8, [
        {"id": 0, "properties": [prop("solid", True)]},
        {"id": 1, "properties": [prop("solid", True)]},
        {"id": 2, "properties": [prop("solid", True)]},
        {"id": 3, "properties": [prop("platform", True)]},
        {"id": 4, "type": "gem"},
        {"id": 5, "properties": [prop("hurts", True)]},
        {"id": 6, "type": "door"},
    ])

    im = Image.new("RGBA", (4 * T, T), CLEAR)
    d = ImageDraw.Draw(im)
    for f in range(4):
        x = f * T
        d.ellipse([x + 4, 1, x + 11, 8], fill=WHITE, outline=BLACK)  # head
        d.point([(x + 9, 4)], fill=BLACK)  # an eye, looking right
        d.rectangle([x + 5, 8, x + 10, 12], fill=BLUE, outline=BLACK)  # body
        legs = {0: [(6, 6), (9, 9)], 1: [(5, 4), (10, 11)], 2: [(7, 8), (8, 8)], 3: [(4, 3), (11, 12)]}[f]
        for (a, b) in legs:
            d.line([x + a, 12, x + b, 15], fill=BLACK)
    im.save(out(s, "hero.png"))
    tileset(s, "hero", 4, 4, [
        {"id": 0, "properties": [prop("name", "stand")],
         "objectgroup": {"objects": [{"id": 1, "x": 4, "y": 1, "width": 8, "height": 15}]}},
        {"id": 1, "properties": [prop("name", "walk")],
         "animation": [{"tileid": 1, "duration": 120}, {"tileid": 2, "duration": 120}]},
    ])

    rows = [
        "................................................",
        "................................................",
        "...........8...................8................",
        "..................8.....................8.......",
        "................................................",
        "...............g.g...............g.g............",
        "..............4444..............33333...........",
        "........g.......................................",
        ".......444...........g...g....3.........g.g..D..",
        "....................444.444...3........44444.D..",
        "..P..........g.g..............3...g.............",
        "............33333.........3...3..444............",
        "........................6.3...3.......6666......",
        "11111111111111111111111111111111..11111111111111",
        "22222222222222222222222222222222..22222222222222",
    ]
    ground = grid(rows, {"1": 1, "2": 2, "3": 3, "4": 4, "6": 6, "8": 8})
    things = objs(rows, {"P": ("player", "start"), "g": ("gem", "gem"), "D": ("door", "door")},
                  {"gem": 5, "door": 7})
    # the door is two tiles tall: keep the lower one only
    things = [o for o in things if not (o["name"] == "door" and o["y"] == 9 * T)]
    for i, o in enumerate(things):
        o["id"] = i + 1
    tmap(s, "level.tmj", 48, 15, ground, things, [(1, "tiles.tsj")], {"title": "The Meadow"})


# ---- The adventure --------------------------------------------------------------------------

def adventure():
    s = "adventure"
    im = Image.new("RGBA", (8 * T, 2 * T), CLEAR)
    d = ImageDraw.Draw(im)
    x, y = at(0)  # 1 grass
    d.rectangle([x, y, x + 15, y + 15], fill=WHITE)
    for (a, b) in ((3, 5), (11, 11)):
        d.line([x + a, y + b + 2, x + a + 1, y + b], fill=BLACK)
        d.line([x + a + 1, y + b, x + a + 2, y + b + 2], fill=BLACK)
    x, y = at(1)  # 2 path
    d.rectangle([x, y, x + 15, y + 15], fill=WHITE)
    for (a, b) in ((2, 3), (9, 6), (5, 12), (13, 13), (12, 1)):
        d.point([(x + a, y + b)], fill=GREY)
    x, y = at(2)  # 3 wall
    d.rectangle([x, y, x + 15, y + 15], fill=GREY, outline=BLACK)
    for r in range(4):
        d.line([x, y + r * 4 + 3, x + 15, y + r * 4 + 3], fill=BLACK)
        off = 0 if r % 2 else 4
        for c in range(off, 16, 8):
            d.line([x + c, y + r * 4, x + c, y + r * 4 + 3], fill=BLACK)
    x, y = at(3)  # 4 water
    d.rectangle([x, y, x + 15, y + 15], fill=BLUE)
    for r in (4, 11):
        for c in range(0, 16, 6):
            d.arc([x + c, y + r - 2, x + c + 5, y + r + 2], 200, 340, fill=WHITE)
    x, y = at(4)  # 5 tree
    d.rectangle([x + 6, y + 10, x + 9, y + 15], fill=BROWN, outline=BLACK)
    d.ellipse([x + 1, y, x + 14, y + 12], fill=GREEN, outline=BLACK)
    x, y = at(5)  # 6 a locked door
    d.rectangle([x, y, x + 15, y + 15], fill=BROWN, outline=BLACK)
    d.line([x + 5, y, x + 5, y + 15], fill=BLACK)
    d.line([x + 10, y, x + 10, y + 15], fill=BLACK)
    d.ellipse([x + 6, y + 6, x + 9, y + 9], fill=BLACK)
    d.line([x + 7, y + 9, x + 7, y + 12], fill=BLACK)
    x, y = at(6)  # 7 the door's way, open
    d.rectangle([x, y, x + 15, y + 15], fill=WHITE)
    d.line([x, y, x, y + 15], fill=BROWN)
    d.line([x + 15, y, x + 15, y + 15], fill=BROWN)
    x, y = at(7)  # 8 flowers
    d.rectangle([x, y, x + 15, y + 15], fill=WHITE)
    for (a, b) in ((4, 4), (11, 9), (5, 12)):
        d.ellipse([x + a - 2, y + b - 2, x + a + 2, y + b + 2], fill=YELLOW, outline=BLACK)
    x, y = at(8)  # 9 a key
    d.ellipse([x + 2, y + 5, x + 7, y + 10], fill=YELLOW, outline=BLACK)
    d.rectangle([x + 7, y + 7, x + 14, y + 8], fill=YELLOW, outline=BLACK)
    d.line([x + 12, y + 9, x + 12, y + 11], fill=BLACK)
    x, y = at(9)  # 10 a chest
    d.rectangle([x + 1, y + 5, x + 14, y + 14], fill=BROWN, outline=BLACK)
    d.line([x + 1, y + 8, x + 14, y + 8], fill=BLACK)
    d.rectangle([x + 7, y + 7, x + 8, y + 10], fill=YELLOW, outline=BLACK)
    x, y = at(10)  # 11 a heart (the screen's top row)
    d.polygon([(x + 8, y + 14), (x + 1, y + 7), (x + 2, y + 3), (x + 5, y + 2), (x + 8, y + 5),
               (x + 11, y + 2), (x + 14, y + 3), (x + 15, y + 7)], fill=RED, outline=BLACK)
    x, y = at(11)  # 12 an empty heart
    d.polygon([(x + 8, y + 14), (x + 1, y + 7), (x + 2, y + 3), (x + 5, y + 2), (x + 8, y + 5),
               (x + 11, y + 2), (x + 14, y + 3), (x + 15, y + 7)], fill=WHITE, outline=BLACK)
    im.save(out(s, "tiles.png"))
    tileset(s, "tiles", 8, 16, [
        {"id": 2, "properties": [prop("solid", True)]},
        {"id": 3, "properties": [prop("solid", True)]},
        {"id": 4, "properties": [prop("solid", True)]},
        {"id": 5, "properties": [prop("solid", True)]},
        {"id": 8, "type": "key"},
        {"id": 9, "type": "chest"},
    ])

    # the hero: down, up, left, right; two steps each. A slime: two frames.
    im = Image.new("RGBA", (8 * T, 2 * T), CLEAR)
    d = ImageDraw.Draw(im)
    for dirn in range(4):
        for step in range(2):
            x = (dirn * 2 + step) * T
            d.ellipse([x + 4, 1, x + 11, 8], fill=WHITE, outline=BLACK)  # head
            eyes = {0: [(6, 4), (9, 4)], 1: [], 2: [(5, 4)], 3: [(10, 4)]}[dirn]
            for e in eyes:
                d.point([(x + e[0], e[1])], fill=BLACK)
            if dirn == 1:
                d.line([x + 5, 3, x + 10, 3], fill=BLACK)  # hair, from behind
            d.rectangle([x + 4, 8, x + 11, 13], fill=GREEN, outline=BLACK)  # tunic
            feet = [(5, 7), (8, 10)] if step == 0 else [(4, 6), (9, 11)]
            for (a, b) in feet:
                d.rectangle([x + a, 13, x + b, 15], fill=BLACK)
    for f in range(2):
        x, y = f * T, T
        top = 5 if f == 0 else 7
        d.chord([x + 1, y + top, x + 14, y + 15 + (15 - top)], 180, 360, fill=WHITE, outline=BLACK)
        d.line([x + 1, y + 15, x + 14, y + 15], fill=BLACK)
        d.point([(x + 5, y + 11), (x + 10, y + 11)], fill=BLACK)
    im.save(out(s, "people.png"))
    walk = []
    for n, name in enumerate(("down", "up", "left", "right")):
        walk.append({"id": n * 2, "properties": [prop("name", name)],
                     "objectgroup": {"objects": [{"id": 1, "x": 4, "y": 8, "width": 8, "height": 8}]},
                     "animation": [{"tileid": n * 2, "duration": 160}, {"tileid": n * 2 + 1, "duration": 160}]})
    walk.append({"id": 8, "properties": [prop("name", "slime")],
                 "objectgroup": {"objects": [{"id": 1, "x": 2, "y": 7, "width": 12, "height": 9}]},
                 "animation": [{"tileid": 8, "duration": 300}, {"tileid": 9, "duration": 300}]})
    tileset(s, "people", 8, 16, walk)

    rows = [
        "33333333333333333333333333333333",
        "3....5........8.......5........3",
        "3.P..5..55.......444.....s.....3",
        "3....2222222....44444..........3",
        "3.8..2.....2....44444....55....3",
        "3....2.....2.....444...........3",
        "3....2.....222222222222222.....3",
        "3....2...........8.......2.....3",
        "3.5..2..5.....5..........2..8..3",
        "3....2...................2.....3",
        "3....22222222222222.k....2.....3",
        "3..................2.....2.....3",
        "3..55....s.........2.....2..5..3",
        "3..................2.....2.....3",
        "33333333333333333336333333333333",
        "3..............................3",
        "3..444....8.......2......8.....3",
        "3..444............2..........c.3",
        "3.................2..s.........3",
        "33333333333333333333333333333333",
    ]
    ground = grid(rows, {".": 1, "s": 1, "k": 2, "c": 2, "P": 1, "2": 3, "3": 3, "4": 4, "5": 5, "6": 6, "8": 8})
    things = objs(rows, {"P": ("player", "start"), "k": ("key", "key"), "c": ("chest", "chest"),
                         "s": ("slime", "slime"), "6": ("door", "door")}, {"key": 9, "chest": 10})
    tmap(s, "world.tmj", 32, 20, ground, things, [(1, "tiles.tsj"), (17, "people.tsj")], {"title": "The Old Garden"})


# ---- The puzzle -----------------------------------------------------------------------------

def puzzle():
    s = "puzzle"
    im = Image.new("RGBA", (8 * T, T), CLEAR)
    d = ImageDraw.Draw(im)
    x, y = at(0)  # 1 floor
    d.rectangle([x, y, x + 15, y + 15], fill=WHITE)
    d.point([(x + 4, y + 4), (x + 12, y + 12)], fill=GREY)
    x, y = at(1)  # 2 wall
    d.rectangle([x, y, x + 15, y + 15], fill=BLACK)
    d.rectangle([x + 2, y + 2, x + 13, y + 13], outline=GREY)
    x, y = at(2)  # 3 a mark, where a crate goes
    d.rectangle([x, y, x + 15, y + 15], fill=WHITE)
    d.rectangle([x + 4, y + 4, x + 11, y + 11], outline=BLACK)
    d.rectangle([x + 6, y + 6, x + 9, y + 9], fill=GREY)
    x, y = at(3)  # 4 a crate
    d.rectangle([x + 1, y + 1, x + 14, y + 14], fill=BROWN, outline=BLACK)
    d.line([x + 1, y + 1, x + 14, y + 14], fill=BLACK)
    d.line([x + 14, y + 1, x + 1, y + 14], fill=BLACK)
    x, y = at(4)  # 5 a crate on its mark
    d.rectangle([x + 1, y + 1, x + 14, y + 14], fill=YELLOW, outline=BLACK)
    d.rectangle([x + 4, y + 4, x + 11, y + 11], fill=BLACK)
    x, y = at(5)  # 6 the mover
    d.ellipse([x + 3, y + 1, x + 12, y + 10], fill=WHITE, outline=BLACK)
    d.point([(x + 6, y + 5), (x + 9, y + 5)], fill=BLACK)
    d.rectangle([x + 4, y + 10, x + 11, y + 15], fill=BLUE, outline=BLACK)
    im.save(out(s, "tiles.png"))
    tileset(s, "tiles", 8, 8, [
        {"id": 1, "properties": [prop("solid", True)]},
        {"id": 2, "type": "mark"},
        {"id": 3, "type": "crate"},
        {"id": 5, "type": "mover"},
    ])
    levels = [
        ["###############", "#.............#", "#.............#", "#.............#", "#.............#",
         "#....#####....#", "#....#...#....#", "#....#.c.m.P..#", "#....#...#....#", "#....#####....#",
         "#.............#", "#.............#", "#.............#", "#.............#", "###############"],
        ["###############", "#.............#", "#.............#", "#....######...#", "#....#....#...#",
         "#....#.c..#...#", "#..###..c.###.#", "#..#.m..P...#.#", "#..#...#.m..#.#", "#..#####.####.#",
         "#......#.#....#", "#......###....#", "#.............#", "#.............#", "###############"],
        ["###############", "#.............#", "#...#######...#", "#...#..m..#...#", "#...#.c.c.#...#",
         "#...#m.P.m#...#", "#...#.c.c.#...#", "#...#..m..#...#", "#...#######...#", "#.............#",
         "#.............#", "#.............#", "#.............#", "#.............#", "###############"],
    ]
    for n, rows in enumerate(levels, 1):
        ground = grid(rows, {".": 1, "#": 2, "m": 3, "c": 1, "P": 1})
        things = objs(rows, {"P": ("mover", "mover"), "c": ("crate", "crate")}, {"crate": 4, "mover": 6})
        tmap(s, "level%d.tmj" % n, 15, 15, ground, things, [(1, "tiles.tsj")], {"title": "Room %d" % n})


if __name__ == "__main__":
    platformer()
    adventure()
    puzzle()
