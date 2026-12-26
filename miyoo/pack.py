"""Builds assets.pak: every sprite (row spans, palettes) and the bitmap fonts.

usage: pack.py meta.txt upstream/assets-src out.pak
meta.txt comes from the game (--dump-meta): "dex anim name w h n r" per line.

File: "PKS2", u32 species, u32 fonts, species table (i16 dex, u16 sheets, u32 offset,
u32 length), font table (u32 offset, u32 length), data. Little-endian, 4-byte aligned.
Species: per sheet {u8 anim, rows, frames, shiny, u32 offset}, then the sheets.
Sheet: u32 colours, u32 rgb[], (shiny) u32 rgb[], u32 frame_offset[rows*frames].
Frame: u8 y0, u8 rows, then per row u8 spans, {u8 x, u8 count, u8 index[count]}.
Font: u8 line_height, pad[3], 224 x (u8 adv, w, h, i8 ox, i8 oy, pad, u16 off), masks.
"""
import re
import struct
import sys
from collections import Counter, defaultdict
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

CLEAR = 255


def indexed(path):
    """-> (size, bytes with CLEAR where transparent, [rgb])"""
    im = Image.open(path)
    if im.mode == "P":
        rgba = im.convert("RGBA").im  # noqa: F841 (forces the load)
        pal = im.getpalette("RGBA")
        pal = [tuple(pal[i:i + 4]) for i in range(0, len(pal), 4)]
        raw = im.tobytes()
        if CLEAR not in raw or (len(pal) > CLEAR and pal[CLEAR][3] < 128):
            table = bytes(CLEAR if i >= len(pal) or pal[i][3] < 128 else i for i in range(256))
            return im.size, raw.translate(table), [r << 16 | g << 8 | b for r, g, b, _ in pal[:255]]
    px = im.convert("RGBA").tobytes()
    out, pal, index = bytearray(), [], {}
    for i in range(0, len(px), 4):
        if px[i + 3] < 128:
            out.append(CLEAR)
            continue
        c = px[i] << 16 | px[i + 1] << 8 | px[i + 2]
        if c not in index:
            index[c] = len(pal)
            pal.append(c)
            if len(pal) > 255:
                raise ValueError(f"{path}: too many colours")
        out.append(index[c])
    return im.size, bytes(out), pal


SPAN = re.compile(b"[^\xff]+", re.S)


def sheet(path, shiny, w, h, n, r):
    (sw, sh), raw, pal = indexed(path)
    if sw < w * n or sh < h * r:
        raise ValueError(f"{path}: {sw}x{sh}, expected {w}x{h} * {n}x{r}")
    alt = None
    if shiny.exists():
        size2, raw2, pal2 = indexed(shiny)
        if size2 == (sw, sh):
            votes = defaultdict(Counter)
            for (a, b), k in Counter(zip(raw, raw2)).items():
                if a != CLEAR and b != CLEAR:
                    votes[a][b] += k
            alt = [pal2[votes[i].most_common(1)[0][0]] if i in votes else c for i, c in enumerate(pal)]
            if alt == pal:
                alt = None
    frames = []
    for row in range(r):
        for f in range(n):
            rows = []
            for y in range(h):
                at = (row * h + y) * sw + f * w
                rows.append([(m.start(), m.group()) for m in SPAN.finditer(raw[at:at + w])])
            used = [y for y, s in enumerate(rows) if s]
            if not used:
                frames.append(b"\0\0")
                continue
            b = bytearray([used[0], used[-1] - used[0] + 1])
            for s in rows[used[0]:used[-1] + 1]:
                b.append(len(s))
                for x, idx in s:
                    b += bytes([x, len(idx)]) + idx
            frames.append(bytes(b))
    head = struct.pack(f"<I{len(pal)}I", len(pal), *pal)
    if alt:
        head += struct.pack(f"<{len(alt)}I", *alt)
    off, table, data = len(head) + 4 * len(frames), [], bytearray()
    for b in frames:
        table.append(off + len(data))
        data += b
    blob = head + struct.pack(f"<{len(table)}I", *table) + bytes(data)
    return blob + b"\0" * (-len(blob) % 4), alt is not None


def species(job):
    folder, metas = job
    recs, body, pos = b"", b"", 8 * len(metas)
    for anim, name, w, h, n, r in metas:
        blob, has_shiny = sheet(folder / f"{name}.png", folder / "s" / f"{name}.png", w, h, n, r)
        recs += struct.pack("<BBBBI", anim, r, n, has_shiny, pos + len(body))
        body += blob
    return recs + body


def font(path, size):
    f = ImageFont.truetype(str(path), size)
    asc, desc = f.getmetrics()
    recs, masks = b"", b""
    for code in range(32, 256):
        ch = chr(code)
        im = Image.new("1", (size * 3, size * 3), 0)
        d = ImageDraw.Draw(im)
        d.fontmode = "1"
        d.text((size, size), ch, fill=1, font=f)
        box = im.getbbox()
        adv = min(255, max(1, round(f.getlength(ch))))
        if not box:
            recs += struct.pack("<BBBbbBH", adv, 0, 0, 0, 0, 0, 0)
            continue
        g = im.crop(box)
        if ch in "BDEFPR":   # square off the left stem: at this size its cut corner reads as G / P
            for y in range(g.height):
                for x in range(max(1, size // 10)):
                    g.putpixel((x, y), 1)
        if ch == "T":            # its cut corners make it look like an arrow
            for x in range(g.width):
                for y in range(max(1, size // 10)):
                    g.putpixel((x, y), 1)
        recs += struct.pack("<BBBbbBH", adv, g.width, g.height, box[0] - size, box[1] - size, 0, len(masks))
        masks += bytes(1 if g.getpixel((x, y)) else 0 for y in range(g.height) for x in range(g.width))
    blob = struct.pack("<BBBB", asc + desc, 0, 0, 0) + recs + masks
    return blob + b"\0" * (-len(blob) % 4)


def main():
    meta, src, out = sys.argv[1], Path(sys.argv[2]), sys.argv[3]
    by_dex, missing = defaultdict(list), 0
    for line in open(meta):
        dex, anim, name, w, h, n, r = line.split()
        if (src / "pokemon" / dex / f"{name}.png").exists():
            by_dex[int(dex)].append((int(anim), name, int(w), int(h), int(n), int(r)))
        else:
            missing += 1
    dexes = sorted(by_dex)
    with ProcessPoolExecutor(8) as ex:
        blobs = list(ex.map(species, [(src / "pokemon" / str(d), by_dex[d]) for d in dexes], chunksize=8))
    fonts = [font(src / "fonts" / "PixelifyPS-400.ttf", s) for s in (10, 20)]
    pos = 12 + 12 * len(dexes) + 8 * len(fonts)
    table = b""
    for d, b in zip(dexes, blobs):
        table += struct.pack("<hHII", d, len(by_dex[d]), pos, len(b))
        pos += len(b)
    for b in fonts:
        table += struct.pack("<II", pos, len(b))
        pos += len(b)
    with open(out, "wb") as f:
        f.write(b"PKS2" + struct.pack("<II", len(dexes), len(fonts)) + table)
        for b in blobs + fonts:
            f.write(b)
    print(f"{out}: {len(dexes)} species, {pos / 1e6:.1f} MB, biggest {max(map(len, blobs)) / 1e6:.2f} MB, {missing} missing sheets")


if __name__ == "__main__":
    main()
