#!/usr/bin/env python3
"""The Image Converter plugin's helper: PNG in, one bit a pixel out.

Messages come on stdin and answers go to stdout, as JSON-RPC with a Content-Length header.
Only Python's own library is used.
"""
import json
import struct
import sys
import zlib


def read_png(data):
    """Width, height and rows of brightness, 0 to 255 (see-through is white)."""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("it is not a PNG file")
    pos, packed, palette, clear = 8, b"", [], b""
    while pos + 8 <= len(data):
        size, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + size]
        pos += 12 + size
        if kind == b"IHDR":
            w, h, depth, color, _, _, interlaced = struct.unpack(">IIBBBBB", body)
        elif kind == b"PLTE":
            palette = [body[i:i + 3] for i in range(0, len(body), 3)]
        elif kind == b"tRNS":
            clear = body
        elif kind == b"IDAT":
            packed += body
    if interlaced or depth == 16:
        raise ValueError("save it without interlacing and with 8 bits a channel")
    if w * h > 4000 * 4000:
        raise ValueError("it is too big")
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[color]
    raw = zlib.decompress(packed)
    stride, step = (w * channels * depth + 7) // 8, max(1, channels * depth // 8)
    rows, before = [], bytearray(stride)
    for y in range(h):
        start = y * (stride + 1)
        how, line = raw[start], bytearray(raw[start + 1:start + 1 + stride])
        for i in range(stride):
            left = line[i - step] if i >= step else 0
            up, corner = before[i], before[i - step] if i >= step else 0
            if how == 1:
                line[i] = (line[i] + left) & 255
            elif how == 2:
                line[i] = (line[i] + up) & 255
            elif how == 3:
                line[i] = (line[i] + (left + up) // 2) & 255
            elif how == 4:
                p = left + up - corner
                near = min((abs(p - left), 0, left), (abs(p - up), 1, up), (abs(p - corner), 2, corner))
                line[i] = (line[i] + near[2]) & 255
        before = line
        row = []
        for x in range(w):
            if depth < 8:
                v = line[x * depth // 8] >> (8 - depth - x * depth % 8) & ((1 << depth) - 1)
                v = v if color == 3 else v * 255 // ((1 << depth) - 1)
                px = [v]
            else:
                px = line[x * channels:(x + 1) * channels]
            alpha = 255
            if color == 3:
                alpha = clear[px[0]] if px[0] < len(clear) else 255
                px = palette[px[0]]
            elif color in (4, 6):
                alpha = px[-1]
            light = px[0] if color in (0, 4) else (px[0] * 299 + px[1] * 587 + px[2] * 114) // 1000
            row.append(255 - (255 - light) * alpha // 255)
        rows.append(row)
    return w, h, rows


def shrink(w, h, rows, width):
    """No wider than `width`, each new pixel the average of those it covers."""
    if not width or w <= width:
        return w, h, rows
    nh = max(1, h * width // w)
    out = []
    for y in range(nh):
        y0, y1 = y * h // nh, max(y * h // nh + 1, (y + 1) * h // nh)
        row = []
        for x in range(width):
            x0, x1 = x * w // width, max(x * w // width + 1, (x + 1) * w // width)
            cells = [v for r in rows[y0:y1] for v in r[x0:x1]]
            row.append(sum(cells) // len(cells))
        out.append(row)
    return width, nh, out


def dither(w, h, rows):
    """Floyd and Steinberg's: rows of bits, a set bit is black."""
    err = [0.0] * (w + 2)
    out = bytearray()
    for row in rows:
        below, right = [0.0] * (w + 2), 0.0
        line = bytearray((w + 7) // 8)
        for x in range(w):
            v = row[x] + right + err[x + 1]
            black = v < 128
            if black:
                line[x // 8] |= 128 >> x % 8
            e = v - (0 if black else 255)
            right = e * 7 / 16
            below[x] += e * 3 / 16
            below[x + 1] += e * 5 / 16
            below[x + 2] += e / 16
        err = below
        out += line
    return bytes(out)


def answer(message):
    data = json.dumps(message).encode()
    sys.stdout.buffer.write(b"Content-Length: %d\r\n\r\n" % len(data) + data)
    sys.stdout.buffer.flush()


def main():
    while True:
        size = 0
        while True:
            line = sys.stdin.buffer.readline()
            if not line:
                return  # Studio closed it
            if line == b"\r\n":
                break
            if line.lower().startswith(b"content-length:"):
                size = int(line.split(b":")[1])
        message = json.loads(sys.stdin.buffer.read(size))
        try:
            p = message["params"]
            w, h, rows = shrink(*read_png(bytes.fromhex(p["png"])), int(p.get("width") or 0))
            answer({"id": message["id"], "result": {"w": w, "h": h, "bits": dither(w, h, rows).hex()}})
        except Exception as e:  # a broken file must not stop the helper
            answer({"id": message["id"], "error": {"code": 1, "message": str(e) or "it can't be read"}})


main()
