#!/usr/bin/env python3
"""DW4_PC's icon: one source for every icon of the port (docs/DEVELOPMENT.md "The icon").

Our own "4", drawn here from its own construction (no picture, logo texture or outline of the game is used,
traced or shipped): a heavy italic "4" with a closed top, a diagonal a little lighter than the stem and a cross
bar that reaches past the stem on the right and past the diagonal on the left, in the shape language and the
colours of the "4" of the Digimon World 4 title logo: a pale yellow face that warms to orange at the foot, a
thin dark keyline, a thick blue rim with bevelled facets (light on the left and below, dark on the right and
above) and a blue counter. The construction below is the only source; this script draws it (Pillow,
supersampled) and writes:

  src/game/res/dw4_pc.ico                      Windows: 16..256 px (src/game/res/dw4_pc.rc embeds it)
  android/app/src/main/res/mipmap-anydpi/ic_launcher.xml         Android's adaptive icon: the three
  android/app/src/main/res/drawable/ic_launcher_foreground.xml   vector layers below (108 dp canvas;
  android/app/src/main/res/drawable/ic_launcher_background.xml   the "4" inside the 66 dp safe zone).
  android/app/src/main/res/drawable/ic_launcher_monochrome.xml   No bitmaps: the app needs Android 13
                                                                 (minSdk 33), which always takes these.
  tools/icon/dw4_icon.svg                      the same "4" as SVG (to look at; not used by a build)
and with --web DIR (the online server's repository: server/DW4Online/src/DW4Online.Web/Assets/img)
  mark.svg        the website's mark and favicon (that SVG)
  touch-180.png   its home-screen icon (180 px, opaque)

  make_icon.py [--preview FILE.png]   also a preview sheet: every size on a dark and a light ground,
                                      the Android icon under a circle and a rounded-square mask.

Small sizes (16..32 px) draw a plainer "4" (no facets or keyline, a relatively thicker rim, larger), so it
stays readable. Needs Pillow. Run from anywhere; the paths are the repository's.
"""
import argparse
import io
import math
import pathlib
import struct

from PIL import Image, ImageDraw

ROOT = pathlib.Path(__file__).resolve().parents[2]

# ---- colours
FACE_TOP = (255, 246, 150)      # the face: pale yellow ...
FACE_FOOT = (255, 178, 96)      # ... warming to orange at the foot
KEYLINE = (17, 17, 22)          # the thin dark line around the face
RIM_LIGHT = (28, 134, 210)      # the blue rim's facets: lit ...
RIM_MID = (6, 88, 160)          # ... edge-on ...
RIM_DARK = (20, 48, 98)         # ... and in shadow
RIM_EDGE = (10, 30, 66)         # the rim's outer edge
COUNTER = (8, 100, 170)         # the counter (the triangle inside)
BACKGROUND_IN = (178, 182, 240)  # Android's background: a light blue-violet in the middle ...
BACKGROUND_OUT = (78, 84, 170)   # ... darker towards the edges

# ---- the "4", upright, in glyph units (y down, 0 at the top, 100 at the foot); SLANT shears it
STEM_LEFT, STEM_RIGHT = 57.0, 81.0       # the stem
BAR_TOP, BAR_FOOT = 55.0, 79.0           # the cross bar
BAR_LEFT, BAR_RIGHT = 5.0, 94.0          # its ends (past the diagonal's foot on the left, past the stem on the right)
DIAGONAL_TOP = 50.0                      # where the diagonal's outer edge meets the top
DIAGONAL_FOOT = 13.0                     # where it meets the cross bar
DIAGONAL_WIDTH = 16.0                    # its stroke, across (the stem is 24 wide)
SLANT = 0.26                             # the italic: x moves by SLANT per unit of height

# The rim, the keyline and the counter's own bevel, in glyph units: the full drawing (>= 40 px) and the small one
# (16..32 px: less slant and shorter bar ends, so the "4" is nearer a square and fills more of the icon; a plain
# rim, relatively thicker, no keyline).
FULL = dict(rim=6.0, edge=0.9, keyline=1.5, counter_bevel=3.2, facets=True, slant=SLANT, bar=(BAR_LEFT, BAR_RIGHT))
SMALL = dict(rim=8.5, edge=0.0, keyline=0.0, counter_bevel=0.0, facets=False, slant=0.15, bar=(10.0, 91.0))
LIGHT = (-0.80, 0.60)                    # where the facets' light comes from (left and below; y down)
ARC_STEP = math.radians(12)              # the rim's round corners: one facet per 12 degrees at most

# Android's adaptive icon: a 108 dp canvas, the safe zone a circle of 66 dp around (54, 54); the "4" reaches a
# little past it (every mask shows at least the circle of 72 dp).
ADAPTIVE = 108.0
SAFE_RADIUS = 34.5


# ---- polygons
def area(poly):
    n = len(poly)
    return 0.5 * sum(poly[i][0] * poly[(i + 1) % n][1] - poly[(i + 1) % n][0] * poly[i][1] for i in range(n))


def unit(dx, dy):
    length = math.hypot(dx, dy)
    return dx / length, dy / length


def outward_normals(poly):
    """Each edge's (i -> i + 1) normal pointing out of the polygon."""
    ccw = area(poly) > 0
    out = []
    for i in range(len(poly)):
        dx, dy = unit(poly[(i + 1) % len(poly)][0] - poly[i][0], poly[(i + 1) % len(poly)][1] - poly[i][1])
        out.append((dy, -dx) if ccw else (-dy, dx))
    return out


def intersect(p, u, q, v):
    cross = u[0] * v[1] - u[1] * v[0]
    t = ((q[0] - p[0]) * v[1] - (q[1] - p[1]) * v[0]) / cross
    return p[0] + u[0] * t, p[1] + u[1] * t


def grow(poly, d):
    """The polygon grown by d (d < 0: shrunk) with mitred corners; one point per corner (small d only)."""
    normals = outward_normals(poly)
    n = len(poly)
    out = []
    for i in range(n):
        a, b = normals[i - 1], normals[i]
        pa = (poly[i][0] + a[0] * d, poly[i][1] + a[1] * d)
        pb = (poly[i][0] + b[0] * d, poly[i][1] + b[1] * d)
        ua = unit(poly[i][0] - poly[i - 1][0], poly[i][1] - poly[i - 1][1])
        ub = unit(poly[(i + 1) % n][0] - poly[i][0], poly[(i + 1) % n][1] - poly[i][1])
        if abs(ua[0] * ub[1] - ua[1] * ub[0]) < 1e-9:
            out.append(pb)
        else:
            out.append(intersect(pa, ua, pb, ub))
    return out


def rim(poly, width):
    """The rim around a polygon: its outer outline (round outer corners) and its facets, each (points, normal)."""
    normals = outward_normals(poly)
    ccw = area(poly) > 0
    n = len(poly)
    corners = []   # per corner: the outer points, in order
    fans = []
    for i in range(n):
        a, b = normals[i - 1], normals[i]
        ua = unit(poly[i][0] - poly[i - 1][0], poly[i][1] - poly[i - 1][1])
        ub = unit(poly[(i + 1) % n][0] - poly[i][0], poly[(i + 1) % n][1] - poly[i][1])
        turn = ua[0] * ub[1] - ua[1] * ub[0]
        p = poly[i]
        if (turn > 0) == ccw:
            # A convex corner: an arc from the one edge's normal to the other's.
            start, end = math.atan2(a[1], a[0]), math.atan2(b[1], b[0])
            sweep = (end - start + math.pi) % (2 * math.pi) - math.pi
            steps = max(1, math.ceil(abs(sweep) / ARC_STEP))
            points = []
            for k in range(steps + 1):
                t = start + sweep * k / steps
                points.append((p[0] + math.cos(t) * width, p[1] + math.sin(t) * width))
            for k in range(steps):
                t = start + sweep * (k + 0.5) / steps
                fans.append(([p, points[k], points[k + 1]], (math.cos(t), math.sin(t))))
            corners.append(points)
        else:
            pa = (p[0] + a[0] * width, p[1] + a[1] * width)
            pb = (p[0] + b[0] * width, p[1] + b[1] * width)
            corners.append([intersect(pa, ua, pb, ub)])
    facets = []
    for i in range(n):
        j = (i + 1) % n
        facets.append(([poly[i], poly[j], corners[j][0], corners[i][-1]], normals[i]))
    outline = [q for points in corners for q in points]
    return outline, facets + fans


def mix(a, b, t):
    return tuple(round(a[k] + (b[k] - a[k]) * t) for k in range(3))


def shade(normal):
    """A facet's colour by how its normal faces the light."""
    lx, ly = unit(*LIGHT)
    s = normal[0] * lx + normal[1] * ly
    if s >= 0:
        return mix(RIM_MID, RIM_LIGHT, s)
    return mix(RIM_MID, RIM_DARK, -s)


# ---- the "4"
def glyph(bar_left=BAR_LEFT, bar_right=BAR_RIGHT):
    """The upright "4": the outer contour and the counter."""
    # The diagonal's inner edge: parallel to its outer edge, DIAGONAL_WIDTH inside (towards the stem).
    d = unit(DIAGONAL_FOOT - DIAGONAL_TOP, BAR_TOP)
    inward = (-d[1], d[0]) if -d[1] > 0 else (d[1], -d[0])
    p = (DIAGONAL_TOP + inward[0] * DIAGONAL_WIDTH, inward[1] * DIAGONAL_WIDTH)
    counter_top = intersect(p, d, (STEM_LEFT, 0.0), (0.0, 1.0))
    counter_left = intersect(p, d, (0.0, BAR_TOP), (1.0, 0.0))
    four = [(DIAGONAL_TOP, 0.0), (STEM_RIGHT, 0.0), (STEM_RIGHT, BAR_TOP), (bar_right, BAR_TOP), (bar_right, BAR_FOOT),
            (STEM_RIGHT, BAR_FOOT), (STEM_RIGHT, 100.0), (STEM_LEFT, 100.0), (STEM_LEFT, BAR_FOOT), (bar_left, BAR_FOOT),
            (bar_left, BAR_TOP), (DIAGONAL_FOOT, BAR_TOP)]
    counter = [counter_top, (STEM_LEFT, BAR_TOP), counter_left]
    return four, counter


def slanted(points, slant):
    return [(x + slant * (100.0 - y), y) for x, y in points]


class Drawing:
    """The "4" with its rim as layers in glyph units (slanted): what every output draws."""

    def __init__(self, style):
        four, counter = glyph(*style["bar"])
        self.four, self.counter = slanted(four, style["slant"]), slanted(counter, style["slant"])
        self.style = style
        self.outline, self.facets = rim(self.four, style["rim"])
        self.edge = rim(self.four, style["rim"] + style["edge"])[0] if style["edge"] else None
        k = style["keyline"]
        self.face = grow(self.four, -k) if k else self.four
        self.face_hole = grow(self.counter, k) if k else self.counter
        self.counter_facets = []
        if style["counter_bevel"]:
            # The counter's bevel: facets just inside it, lit as the rim (their normals point into the counter).
            inner = grow(self.counter, -style["counter_bevel"])
            normals = outward_normals(self.counter)
            n = len(self.counter)
            for i in range(n):
                j = (i + 1) % n
                self.counter_facets.append(([self.counter[i], self.counter[j], inner[j], inner[i]],
                                            (-normals[i][0], -normals[i][1])))
        outer = self.edge or self.outline
        xs, ys = [p[0] for p in outer], [p[1] for p in outer]
        self.box = (min(xs), min(ys), max(xs), max(ys))

    def layers(self):
        """(kind, points or (outer, hole), colour) in drawing order; the face is a gradient over its height."""
        out = []
        if self.edge:
            out.append(("fill", self.edge, RIM_EDGE))
        out.append(("fill", self.outline, RIM_MID))
        if self.style["facets"]:
            for points, normal in self.facets:
                out.append(("fill", points, shade(normal)))
        out.append(("fill", self.four, KEYLINE if self.style["keyline"] else RIM_MID))
        out.append(("fill", self.counter, COUNTER))
        for points, normal in self.counter_facets:
            out.append(("fill", points, shade(normal)))
        out.append(("face", (self.face, self.face_hole), None))
        return out


def face_stops():
    """The face's gradient (glyph y, colour): pale yellow down to the cross bar, orange at the foot."""
    return [(0.0, FACE_TOP), (BAR_FOOT - 4.0, FACE_TOP), (100.0, FACE_FOOT)]


def face_colour(y):
    stops = face_stops()
    for (y0, c0), (y1, c1) in zip(stops, stops[1:]):
        if y <= y1:
            return mix(c0, c1, 0.0 if y1 == y0 else max(0.0, (y - y0) / (y1 - y0)))
    return stops[-1][1]


# ---- raster (Pillow)
def render(drawing, size, place):
    """The drawing at `size` px (RGBA, transparent), supersampled 8x; place(x, y) maps glyph units to 0..1."""
    ss = 8
    n = size * ss
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)

    def to(points):
        return [(place(x, y)[0] * n, place(x, y)[1] * n) for x, y in points]

    for kind, shape, colour in drawing.layers():
        if kind == "fill":
            d.polygon(to(shape), fill=colour + (255,))
            continue
        outer, hole = shape
        mask = Image.new("L", (n, n), 0)
        m = ImageDraw.Draw(mask)
        m.polygon(to(outer), fill=255)
        m.polygon(to(hole), fill=0)
        gradient = Image.new("RGBA", (n, n))
        g = ImageDraw.Draw(gradient)
        # (The face's gradient runs over the glyph's height: canvas rows back to glyph units.)
        top, foot = place(0.0, 0.0)[1] * n, place(0.0, 100.0)[1] * n
        for row in range(n):
            g.line([(0, row), (n, row)], fill=face_colour((row - top) / (foot - top) * 100.0) + (255,))
        img.paste(gradient, (0, 0), mask)
    return img.resize((size, size), Image.LANCZOS)


def fit(drawing, inset):
    """place() for a square: the drawing's box centred, `inset` (0..1) left free on the wider side."""
    x0, y0, x1, y1 = drawing.box
    scale = (1.0 - 2 * inset) / max(x1 - x0, y1 - y0)
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    return lambda x, y: (0.5 + (x - cx) * scale, 0.5 + (y - cy) * scale)


def icon_image(size):
    drawing = Drawing(SMALL if size <= 32 else FULL)
    return render(drawing, size, fit(drawing, 0.0 if size <= 32 else 0.02))


# ---- Windows .ico: BMP entries up to 48 px (every Windows reads them), PNG above.
def bmp_entry(img):
    w, h = img.size
    px = img.load()
    rows = []
    for y in range(h - 1, -1, -1):
        for x in range(w):
            r, g, b, a = px[x, y]
            rows.append(bytes((b, g, r, a)))
    xor = b"".join(rows)
    mask_stride = ((w + 31) // 32) * 4
    and_mask = bytearray(mask_stride * h)
    for y in range(h):
        for x in range(w):
            if px[x, h - 1 - y][3] == 0:
                and_mask[y * mask_stride + x // 8] |= 0x80 >> (x % 8)
    header = struct.pack("<IiiHHIIiiII", 40, w, h * 2, 1, 32, 0, len(xor) + len(and_mask), 0, 0, 0, 0)
    return header + xor + bytes(and_mask)


def write_ico(path, images):
    entries, blobs = [], []
    offset = 6 + 16 * len(images)
    for img in images:
        w, h = img.size
        if w >= 64:
            buf = io.BytesIO()
            img.save(buf, "PNG", optimize=True)
            blob = buf.getvalue()
        else:
            blob = bmp_entry(img)
        entries.append(struct.pack("<BBBBHHII", w % 256, h % 256, 0, 0, 1, 32, len(blob), offset))
        blobs.append(blob)
        offset += len(blob)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(struct.pack("<HHH", 0, 1, len(images)) + b"".join(entries) + b"".join(blobs))


# ---- vectors (Android VectorDrawable, SVG)
def fmt(v):
    text = f"{v:.2f}".rstrip("0").rstrip(".")
    return text if text not in ("-0", "") else "0"


def poly_path(points):
    return "M" + " L".join(f"{fmt(x)},{fmt(y)}" for x, y in points) + " Z"


def hex_colour(c):
    return "#%02X%02X%02X" % c


HEADER = "<!-- Generated by tools/icon/make_icon.py (the DW4_PC icon); edit that script, not this file. -->\n"


def vector(paths, comment, aapt=False):
    ns = '\n    xmlns:aapt="http://schemas.android.com/aapt"' if aapt else ""
    return ('<?xml version="1.0" encoding="utf-8"?>\n' + HEADER + f"<!-- {comment} -->\n"
            f'<vector xmlns:android="http://schemas.android.com/apk/res/android"{ns}\n'
            '    android:width="108dp"\n    android:height="108dp"\n'
            '    android:viewportWidth="108"\n    android:viewportHeight="108">\n' + "".join(paths) + "</vector>\n")


def adaptive_place(drawing):
    """Glyph units -> dp: the drawing's outer outline inside the safe zone, centred on its box."""
    outer = drawing.edge or drawing.outline
    x0, y0, x1, y1 = drawing.box
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    scale = SAFE_RADIUS / max(math.hypot(x - cx, y - cy) for x, y in outer)
    return lambda x, y: (ADAPTIVE / 2 + (x - cx) * scale, ADAPTIVE / 2 + (y - cy) * scale)


def vector_path(points, colour, place):
    return (f'    <path\n        android:fillColor="{hex_colour(colour)}"\n'
            f'        android:pathData="{poly_path([place(x, y) for x, y in points])}" />\n')


def vector_face(outer, hole, place):
    top, foot = place(0.0, 0.0)[1], place(0.0, 100.0)[1]
    items = "".join(f'                <item android:offset="{fmt(y / 100.0)}" android:color="{hex_colour(c)}" />\n'
                    for y, c in face_stops())
    data = poly_path([place(x, y) for x, y in outer]) + " " + poly_path([place(x, y) for x, y in hole])
    return ('    <path\n        android:fillType="evenOdd"\n'
            f'        android:pathData="{data}">\n'
            '        <aapt:attr name="android:fillColor">\n'
            '            <gradient\n                android:type="linear"\n'
            f'                android:startX="0"\n                android:startY="{fmt(top)}"\n'
            f'                android:endX="0"\n                android:endY="{fmt(foot)}">\n'
            + items +
            '            </gradient>\n        </aapt:attr>\n    </path>\n')


def adaptive_foreground():
    drawing = Drawing(FULL)
    place = adaptive_place(drawing)
    out = []
    for kind, shape, colour in drawing.layers():
        out.append(vector_path(shape, colour, place) if kind == "fill" else vector_face(shape[0], shape[1], place))
    return out


def adaptive_monochrome():
    drawing = Drawing(FULL)
    place = adaptive_place(drawing)
    # The themed icon: the "4" with its rim as one shape, the counter open.
    data = poly_path([place(x, y) for x, y in drawing.outline]) + " " + poly_path([place(x, y) for x, y in drawing.counter])
    return ['    <path\n        android:fillColor="#FFFFFFFF"\n        android:fillType="evenOdd"\n'
            f'        android:pathData="{data}" />\n']


def adaptive_background():
    centre = fmt(ADAPTIVE / 2)
    return ['    <path\n        android:pathData="M0,0 L108,0 L108,108 L0,108 Z">\n'
            '        <aapt:attr name="android:fillColor">\n'
            '            <gradient\n                android:type="radial"\n'
            f'                android:centerX="{centre}"\n                android:centerY="{centre}"\n'
            '                android:gradientRadius="76">\n'
            f'                <item android:offset="0" android:color="{hex_colour(BACKGROUND_IN)}" />\n'
            f'                <item android:offset="1" android:color="{hex_colour(BACKGROUND_OUT)}" />\n'
            '            </gradient>\n        </aapt:attr>\n    </path>\n']


def svg_icon():
    drawing = Drawing(FULL)
    unit_place = fit(drawing, 0.02)

    def place(x, y):
        u, v = unit_place(x, y)
        return u * 100.0, v * 100.0

    top, foot = place(0.0, 0.0)[1], place(0.0, 100.0)[1]
    stops = "".join(f'<stop offset="{fmt(y / 100.0)}" stop-color="{hex_colour(c)}"/>' for y, c in face_stops())
    parts = [f'<defs><linearGradient id="face" gradientUnits="userSpaceOnUse" x1="0" y1="{fmt(top)}" x2="0" '
             f'y2="{fmt(foot)}">{stops}</linearGradient></defs>']
    for kind, shape, colour in drawing.layers():
        if kind == "fill":
            parts.append(f'<path d="{poly_path([place(x, y) for x, y in shape])}" fill="{hex_colour(colour)}"/>')
        else:
            data = poly_path([place(x, y) for x, y in shape[0]]) + " " + poly_path([place(x, y) for x, y in shape[1]])
            parts.append(f'<path d="{data}" fill="url(#face)" fill-rule="evenodd"/>')
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100" width="256" height="256">\n' + HEADER
            + "  " + "\n  ".join(parts) + "\n</svg>\n")


# ---- the preview sheet
def adaptive_preview(size, shape):
    """The Android icon as a launcher shows it: background + foreground, cut by a mask."""
    ss = 4
    n = size * ss
    k = n / ADAPTIVE
    img = Image.new("RGBA", (n, n))
    g = ImageDraw.Draw(img)
    radius = 76 * k
    for r in range(int(radius * 1.45), 0, -2):
        g.ellipse([n / 2 - r, n / 2 - r, n / 2 + r, n / 2 + r], fill=mix(BACKGROUND_IN, BACKGROUND_OUT, min(1.0, r / radius)) + (255,))
    drawing = Drawing(FULL)
    place = adaptive_place(drawing)
    img.alpha_composite(render(drawing, n, lambda x, y: (place(x, y)[0] / ADAPTIVE, place(x, y)[1] / ADAPTIVE)))
    # The launcher shows the middle 72 of 108 dp, under its mask.
    inner = int(n * 18 / 108)
    img = img.crop((inner, inner, n - inner, n - inner))
    w = img.size[0]
    cut = Image.new("L", (w, w), 0)
    c = ImageDraw.Draw(cut)
    if shape == "circle":
        c.ellipse([0, 0, w - 1, w - 1], fill=255)
    else:
        c.rounded_rectangle([0, 0, w - 1, w - 1], radius=w * 0.22, fill=255)
    out = Image.new("RGBA", (w, w), (0, 0, 0, 0))
    out.paste(img, (0, 0), cut)
    return out.resize((size * 72 // 108, size * 72 // 108), Image.LANCZOS)


def preview(path, images):
    sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
    pad = 16
    width = sum(sizes) + pad * (len(sizes) + 1) + 2 * (192 * 72 // 108 + pad)
    height = 2 * (256 + 2 * pad)
    sheet = Image.new("RGBA", (width, height), (0, 0, 0, 255))
    for row, ground in enumerate([(32, 32, 32, 255), (236, 236, 236, 255)]):
        y0 = row * (256 + 2 * pad)
        ImageDraw.Draw(sheet).rectangle([0, y0, width, y0 + 256 + 2 * pad], fill=ground)
        x = pad
        for s in sizes:
            sheet.alpha_composite(images[s], (x, y0 + pad + (256 - s) // 2))
            x += s + pad
        for shape in ("circle", "squircle"):
            a = adaptive_preview(192, shape)
            sheet.alpha_composite(a, (x, y0 + pad + (256 - a.size[1]) // 2))
            x += a.size[0] + pad
    path.parent.mkdir(parents=True, exist_ok=True)
    sheet.convert("RGB").save(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--preview", type=pathlib.Path, help="also write a preview sheet (PNG)")
    parser.add_argument("--web", type=pathlib.Path, help="also write the website's mark.svg and touch-180.png into this folder")
    args = parser.parse_args()

    sizes = (16, 20, 24, 32, 40, 48, 64, 128, 256)
    images = {s: icon_image(s) for s in sizes}
    write_ico(ROOT / "src/game/res/dw4_pc.ico", [images[s] for s in sizes])

    res = ROOT / "android/app/src/main/res"
    (res / "drawable").mkdir(parents=True, exist_ok=True)
    (res / "drawable/ic_launcher_foreground.xml").write_text(
        vector(adaptive_foreground(), "The adaptive icon's foreground: the \"4\" with its rim.", aapt=True),
        encoding="utf-8", newline="\n")
    (res / "drawable/ic_launcher_monochrome.xml").write_text(
        vector(adaptive_monochrome(), "The themed icon (Android 13): the \"4\" as one shape; the launcher colours it."),
        encoding="utf-8", newline="\n")
    (res / "drawable/ic_launcher_background.xml").write_text(
        vector(adaptive_background(), "The adaptive icon's background: blue-violet, lighter in the middle.", aapt=True),
        encoding="utf-8", newline="\n")
    (res / "mipmap-anydpi").mkdir(parents=True, exist_ok=True)
    (res / "mipmap-anydpi/ic_launcher.xml").write_text(
        '<?xml version="1.0" encoding="utf-8"?>\n' + HEADER +
        '<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">\n'
        '    <background android:drawable="@drawable/ic_launcher_background" />\n'
        '    <foreground android:drawable="@drawable/ic_launcher_foreground" />\n'
        '    <monochrome android:drawable="@drawable/ic_launcher_monochrome" />\n'
        '</adaptive-icon>\n', encoding="utf-8", newline="\n")
    (ROOT / "tools/icon/dw4_icon.svg").write_text(svg_icon(), encoding="utf-8", newline="\n")
    if args.web:
        # The website (DW4Online): the header mark and favicon, and a 180 px home-screen icon on the site's header blue
        # (an opaque square: iOS fills transparency with black; Android takes it too).
        if not args.web.is_dir():
            raise SystemExit(f"--web: no folder {args.web}")
        (args.web / "mark.svg").write_text(svg_icon(), encoding="utf-8", newline="\n")
        touch = Image.new("RGBA", (180, 180), (0x0A, 0x1E, 0x42, 255))
        touch.alpha_composite(icon_image(148), (16, 16))
        touch.convert("RGB").save(args.web / "touch-180.png", optimize=True)
    if args.preview:
        preview(args.preview, images)
        print("preview", args.preview)
    print("icons written")


if __name__ == "__main__":
    main()
