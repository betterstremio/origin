#!/usr/bin/env python3
"""packaging/tvos/make-icon.py (run: python3 -I make-icon.py): rebuilds packaging/tvos/Assets.xcassets/*/*.png (the layers of the Apple TV icon,
and the Top Shelf banners the Home screen shows above the top row when Origin is there) from docs/logo-pill.png. Needs only python3 and sips (macOS). The result is committed; pack.sh does not run this."""
import json, os, struct, subprocess, sys, tempfile, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
CAT = os.path.join(HERE, "Assets.xcassets", "App Icon & Top Shelf Image.brandassets")


def read_png(path):
    d = open(path, "rb").read()
    p, idat, w, h, ct = 8, b"", 0, 0, 0
    while p < len(d):
        n, t = struct.unpack(">I4s", d[p:p + 8]); b = d[p + 8:p + 8 + n]; p += 12 + n
        if t == b"IHDR": w, h, depth, ct, _, _, il = struct.unpack(">IIBBBBB", b); assert depth == 8 and il == 0
        elif t == b"IDAT": idat += b
    ch = {2: 3, 6: 4}[ct]; raw = zlib.decompress(idat); st = w * ch
    rows, prev = [], bytearray(st)
    for y in range(h):
        f = raw[y * (st + 1)]; cur = bytearray(raw[y * (st + 1) + 1:(y + 1) * (st + 1)])
        for i in range(st):
            a = cur[i - ch] if i >= ch else 0; b = prev[i]; c = prev[i - ch] if i >= ch else 0
            if f == 1: cur[i] = (cur[i] + a) & 255
            elif f == 2: cur[i] = (cur[i] + b) & 255
            elif f == 3: cur[i] = (cur[i] + (a + b) // 2) & 255
            elif f == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                cur[i] = (cur[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(cur); prev = cur
    return w, h, ch, rows


def write_png(path, w, h, rows, alpha):
    def chunk(t, b): return struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b))
    raw = b"".join(b"\0" + bytes(r) for r in rows)
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6 if alpha else 2, 0, 0, 0))
                           + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def disc(tmp):
    """the round logo out of the 1024 px artwork (white page), with a smooth edge, as RGBA"""
    w, h, ch, rows = read_png(os.path.join(ROOT, "docs", "logo-pill.png"))
    cx, cy, r, S = 512, 410, 266.0, 560
    out = []
    for y in range(S):
        row = bytearray()
        for x in range(S):
            px = rows[cy - S // 2 + y][(cx - S // 2 + x) * ch:(cx - S // 2 + x) * ch + 3]
            d = ((x - S / 2 + .5) ** 2 + (y - S / 2 + .5) ** 2) ** .5
            a = max(0.0, min(1.0, r - d + .5))
            row += bytes(px) + bytes([int(a * 255)])
        out.append(row)
    p = os.path.join(tmp, "disc.png"); write_png(p, S, S, out, True); return p


def layers(tmp, disc_png, W, H, size, back_path, front_path):
    sized = os.path.join(tmp, "d%d.png" % size)
    subprocess.run(["sips", "-z", str(size), str(size), disc_png, "--out", sized], check=True, capture_output=True)
    _, _, ch, dr = read_png(sized)
    top, bot = (0x2A, 0x16, 0x6E), (0x07, 0x04, 0x1A)  # deep indigo to near black, from the logo's dark centre
    back = [bytes(c for _ in range(W) for c in tuple(int(top[i] + (bot[i] - top[i]) * y / (H - 1)) for i in range(3)))
            for y in range(H)]
    write_png(back_path, W, H, back, False)
    ox, oy = (W - size) // 2, (H - size) // 2
    front = []
    for y in range(H):
        row = bytearray(W * 4)
        if oy <= y < oy + size: row[ox * 4:(ox + size) * 4] = dr[y - oy]
        front.append(row)
    write_png(front_path, W, H, front, True)


def shelf(tmp, disc_png, W, H, size, path):
    """a Top Shelf banner: the icon's backdrop with the logo in its middle, flat (RGB)"""
    sized = os.path.join(tmp, "d%d.png" % size)
    subprocess.run(["sips", "-z", str(size), str(size), disc_png, "--out", sized], check=True, capture_output=True)
    _, _, ch, dr = read_png(sized)
    top, bot = (0x2A, 0x16, 0x6E), (0x07, 0x04, 0x1A)
    ox, oy = (W - size) // 2, (H - size) // 2
    rows = []
    for y in range(H):
        bg = tuple(int(top[i] + (bot[i] - top[i]) * y / (H - 1)) for i in range(3))
        row = bytearray(bytes(bg) * W)
        if oy <= y < oy + size:
            src = dr[y - oy]
            for x in range(size):
                r, g, b, a = src[x * 4:x * 4 + 4]
                o = (ox + x) * 3
                row[o:o + 3] = bytes((c * a + k * (255 - a) + 127) // 255 for c, k in zip((r, g, b), bg))
        rows.append(row)
    write_png(path, W, H, rows, False)


def jwrite(path, obj):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, "w").write(json.dumps(obj, indent=2) + "\n")


INFO = {"info": {"author": "xcode", "version": 1}}
tmp = tempfile.mkdtemp()
d = disc(tmp)
stacks = [("App Icon - Large", 1280, 768, 520), ("App Icon - Small", 400, 240, 162)]
# the Top Shelf banners (name, role, width and height at 1x, the logo's size there): 1x and 2x (a 4K Apple TV)
shelves = [("Top Shelf Image", "top-shelf-image", 1920, 720, 260), ("Top Shelf Image Wide", "top-shelf-image-wide", 2320, 720, 260)]
jwrite(os.path.join(CAT, "Contents.json"), {
    "assets": [{"filename": s[0] + ".imagestack", "idiom": "tv", "role": "primary-app-icon", "size": "%dx%d" % (s[1], s[2])}
               for s in stacks] +
              [{"filename": s[0] + ".imageset", "idiom": "tv", "role": s[1], "size": "%dx%d" % (s[2], s[3])} for s in shelves],
    **INFO})
for name, W, H, size in stacks:
    st = os.path.join(CAT, name + ".imagestack")
    jwrite(os.path.join(st, "Contents.json"), {"layers": [{"filename": "Front.imagestacklayer"}, {"filename": "Back.imagestacklayer"}], **INFO})
    paths = {}
    for layer in ("Front", "Back"):
        ld = os.path.join(st, layer + ".imagestacklayer")
        jwrite(os.path.join(ld, "Contents.json"), INFO)
        jwrite(os.path.join(ld, "Content.imageset", "Contents.json"),
               {"images": [{"filename": layer.lower() + ".png", "idiom": "tv", "scale": "1x"}], **INFO})
        paths[layer] = os.path.join(ld, "Content.imageset", layer.lower() + ".png")
    layers(tmp, d, W, H, size, paths["Back"], paths["Front"])
for name, role, W, H, size in shelves:
    st = os.path.join(CAT, name + ".imageset")
    jwrite(os.path.join(st, "Contents.json"), {"images": [{"filename": "shelf.png", "idiom": "tv", "scale": "1x"},
                                                          {"filename": "shelf@2x.png", "idiom": "tv", "scale": "2x"}], **INFO})
    shelf(tmp, d, W, H, size, os.path.join(st, "shelf.png"))
    shelf(tmp, d, W * 2, H * 2, size * 2, os.path.join(st, "shelf@2x.png"))
print("ok", CAT)
