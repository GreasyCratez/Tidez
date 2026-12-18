"""The Tidez face print: the flat artwork tools/render_pedal.py lays on the 3D box.

    python tools/face_paint.py            writes tools/chassis/face.png (the texture)

Laid out like the stereo A/B tremolo it recreates (positions in face_geom.py), drawn by us from code:
- navy enamel with a faint orange peel;
- a row of five knobs (TREM SHAPE, TREM RATE, TREM DEPTH, EXP OUT, VOLUME) and two below (LFO SHAPE, LFO RATE), each with
  its printed scale: little wave pictures round the shape knobs, tap ratios / beats round the rate knobs, dash rings
  that grow clockwise round DEPTH, EXP OUT and VOLUME;
- the ENDPOINTS box (A, four lamps, B, CLEAR), the PRESET, TRIGGER MODE and TAP SYNC boxes in orange and pale blue;
- the tide: a field of fine vertical lines, orange on the left to pale blue on the right, whose weight draws two swells
  crossing (the A and B tides) under a 45 rising as the moon; the stencil wordmark TIDEZ sits on it;
- dark tabs under the footswitches: BYPASS, TRIGGER, the Greasy.wtf mark and TAP.
Everything is drawn from code with fixed seeds. Nothing is traced or copied. MIT, (c) 2026 GreasyCratez.
"""
import math
import os
import sys

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import face_geom as G  # noqa: E402
import gc_mark  # noqa: E402

K = 5                                                # texture pixels per face unit
FONT_ARCHIVO = os.path.join(HERE, "fonts", "ArchivoBlack-Regular.ttf")
FONT_SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
FONT_MED = os.path.join(HERE, "fonts", "BarlowSemiCondensed-Medium.ttf")

NAVY = (16, 46, 92)                                  # the enamel (the 3D box's walls use the same colour)
NAVY_DEEP = (8, 22, 58)                              # the wordmark and the label tabs
INK = (206, 214, 226)                                # the light print
INK_DIM = (150, 168, 196)
ORANGE = (240, 146, 96)                              # box outlines and their words
ORANGE_HOT = (246, 112, 60)
BLUE = (150, 198, 224)
PEACH = (246, 206, 168)


def value_noise(w, h, cell, rng):
    small = rng.random((h // cell + 3, w // cell + 3)).astype(np.float32)
    im = Image.fromarray((small * 255).astype(np.uint8), "L").resize((w + 2 * cell, h + 2 * cell), Image.BICUBIC)
    return np.asarray(im.crop((cell, cell, cell + w, cell + h)), np.float32) / 255.0


def font(path, size):
    return ImageFont.truetype(path, int(round(size * K)))


def P(pts):
    return [(x * K, y * K) for x, y in pts]


class Canvas:
    def __init__(self, base):
        self.im = Image.fromarray(np.clip(base, 0, 255).astype(np.uint8), "RGB").convert("RGBA")
        self.d = ImageDraw.Draw(self.im, "RGBA")

    def refresh(self):
        self.d = ImageDraw.Draw(self.im, "RGBA")

    def text(self, xy, s, size, fill=INK, path=FONT_SEMI, track=0.0, anchor="mm", alpha=255):
        f = font(path, size)
        ws = [self.d.textlength(ch, font=f) for ch in s]
        total = sum(ws) + track * K * (len(s) - 1)
        x = xy[0] * K - (total / 2 if anchor[0] == "m" else (total if anchor[0] == "r" else 0))
        for ch, w_ in zip(s, ws):
            self.d.text((x, xy[1] * K), ch, font=f, fill=tuple(fill) + (alpha,), anchor="l" + anchor[1])
            x += w_ + track * K
        return total / K

    def width(self, s, size, path=FONT_SEMI, track=0.0):
        f = font(path, size)
        return (sum(self.d.textlength(ch, font=f) for ch in s) + track * K * (len(s) - 1)) / K

    def line(self, pts, w=1.0, fill=INK, alpha=255):
        self.d.line(P(pts), fill=tuple(fill) + (alpha,), width=max(1, int(round(w * K))), joint="curve")

    def disc(self, cx, cy, r, fill, alpha=255):
        self.d.ellipse([(cx - r) * K, (cy - r) * K, (cx + r) * K, (cy + r) * K], fill=tuple(fill) + (alpha,))

    def ring(self, cx, cy, r, w, fill, alpha=255):
        self.d.ellipse([(cx - r) * K, (cy - r) * K, (cx + r) * K, (cy + r) * K], outline=tuple(fill) + (alpha,),
                       width=max(1, int(round(w * K))))

    def rrect(self, box, r, fill=None, outline=None, w=1.0, alpha=255):
        self.d.rounded_rectangle([v * K for v in box], radius=r * K, fill=None if fill is None else tuple(fill) + (alpha,),
                                 outline=None if outline is None else tuple(outline) + (alpha,), width=max(1, int(round(w * K))))

    def quad(self, pts, fill, alpha=255):
        self.d.polygon(P(pts), fill=tuple(fill) + (alpha,))

    def paste_mask(self, mask, xy, fill, alpha=255):
        layer = Image.new("RGBA", mask.size, tuple(fill) + (255,))
        layer.putalpha(mask.point(lambda v: v * alpha // 255))
        self.im.alpha_composite(layer, (int(round(xy[0])), int(round(xy[1]))))
        self.refresh()


# ----------------------------------------------------------------------------------------------------------------
# Ground
# ----------------------------------------------------------------------------------------------------------------
def ground():
    w, h = G.FW * K, G.FH * K
    rng = np.random.default_rng(89)
    peel = (value_noise(w, h, 3, rng) - 0.5) * 0.035 + (value_noise(w, h, 40, rng) - 0.5) * 0.05
    v = np.linspace(0, 1, h, dtype=np.float32)[:, None]
    lum = 1.0 + peel - 0.06 * v
    return np.array(NAVY, np.float32)[None, None, :] * lum[..., None]


# ----------------------------------------------------------------------------------------------------------------
# Knob scales
# ----------------------------------------------------------------------------------------------------------------
SWEEP = 300.0


def ang_of(t):
    """0..1 round a knob's sweep -> angle from 12 o'clock (radians, clockwise)."""
    return math.radians(-SWEEP / 2 + SWEEP * t)


def at(c, r, a):
    return c[0] + r * math.sin(a), c[1] - r * math.cos(a)


def dash_ring(c, n=19, grow=True, fill=INK, r0=None, r1=None):
    """Rectangular dashes round a knob; growing ones get longer and wider clockwise (the depth / level look)."""
    r0 = G.RING_R0 if r0 is None else r0
    r1 = G.RING_R1 if r1 is None else r1
    for i in range(n):
        t = i / (n - 1)
        a = ang_of(t)
        if grow:
            ln = 3.0 + 7.5 * t ** 1.1
            wd = 1.7 + 3.3 * t ** 1.05
        else:
            ln, wd = 4.4, 2.2
        ra, rb = r0, min(r1, r0 + ln)
        ux, uy = math.sin(a), -math.cos(a)
        px, py = -uy, ux
        p0 = (c[0] + ux * ra, c[1] + uy * ra)
        p1 = (c[0] + ux * rb, c[1] + uy * rb)
        hw = wd / 2
        PAINT.quad([(p0[0] + px * hw, p0[1] + py * hw), (p1[0] + px * hw, p1[1] + py * hw),
                    (p1[0] - px * hw, p1[1] - py * hw), (p0[0] - px * hw, p0[1] - py * hw)], fill, 240)


def wave_icon(c, kind, cx, cy, w=12.0, h=8.0, lw=1.35, fill=INK):
    """A little waveform picture centred on cx, cy."""
    x0, x1, y0, y1 = cx - w / 2, cx + w / 2, cy - h / 2, cy + h / 2
    n = 28
    pts = []
    if kind in ("saw_up", "saw_dn", "shark", "hump", "sine", "tri", "log_ramp", "ramp", "exp_ramp", "log_tri", "exp_tri"):
        for i in range(n + 1):
            t = i / n
            if kind == "saw_up" or kind == "ramp":
                y = t
            elif kind == "saw_dn":
                y = 1 - t
            elif kind == "log_ramp":
                y = 1 - (1 - t) ** 3
            elif kind == "exp_ramp":
                y = t ** 3
            elif kind == "shark":
                y = 1 - (1 - min(1, t / 0.75)) ** 2 if t < 0.75 else 1 - (t - 0.75) / 0.25
            elif kind == "hump":
                y = math.sin(math.pi * t) ** 0.6
            elif kind == "sine":
                y = 0.5 - 0.5 * math.cos(2 * math.pi * t)
            elif kind == "tri":
                y = 1 - abs(2 * t - 1)
            elif kind == "log_tri":
                q = 1 - abs(2 * t - 1)
                y = 1 - (1 - q) ** 3
            else:  # exp_tri
                q = 1 - abs(2 * t - 1)
                y = q ** 3
            pts.append((x0 + w * t, y1 - h * y))
        if kind in ("saw_up", "ramp", "log_ramp", "exp_ramp"):
            pts.append((x1, y1))
        if kind == "saw_dn":
            pts.insert(0, (x0, y1))
        c.line(pts, lw, fill)
    elif kind == "square":
        c.line([(x0, y1), (x0, y0), (cx, y0), (cx, y1), (x1, y1), (x1, y0)], lw, fill)
    elif kind == "pulse":
        c.line([(x0, y1), (x0, y0), (x0 + w * 0.25, y0), (x0 + w * 0.25, y1), (x1, y1), (x1, y0)], lw, fill)
    elif kind == "steps":
        c.line([(x0, y1), (x0, cy + h * 0.15), (x0 + w / 3, cy + h * 0.15), (x0 + w / 3, y0), (x0 + 2 * w / 3, y0),
                (x0 + 2 * w / 3, cy - h * 0.05), (x1, cy - h * 0.05), (x1, y1)], lw, fill)


TREM_ICONS = ["saw_up", "saw_dn", "shark", "hump", "sine", "tri", "square", "pulse", "steps", "RND"]
LFO_ICONS = ["log_ramp", "ramp", "exp_ramp", "log_tri", "tri", "exp_tri", "sine", "square", "RND", "SEQ"]
RATIOS = ["1:1", "3:4", "2:3", "1:2", "1:3", "1:4", "1:6", "1:8"]
BEATS = ["32", "16", "12", "8", "6", "4", "3", "2", "1.5", "1"]


def icon_ring(c, knob, icons, r=45.0):
    u, v = G.KNOBS[knob]
    for i, kind in enumerate(icons):
        a = ang_of((i + 0.5) / len(icons))
        x, y = at((u, v), r, a)
        if kind == "RND":
            c.text((x, y), "RND", 8.6, INK, track=0.2)
        elif kind == "SEQ":
            wd = c.width("SEQ", 8.2) + 5.0
            c.rrect([x - wd / 2, y - 5.4, x + wd / 2, y + 5.4], 5.4, fill=INK)
            c.text((x, y + 0.2), "SEQ", 8.2, NAVY_DEEP, track=0.2)
        else:
            wave_icon(c, kind, x, y)
    # tick dots between the pictures, on the knob's side of them
    for i in range(len(icons)):
        a = ang_of((i + 0.5) / len(icons))
        x, y = at((u, v), G.RING_R0 - 0.5, a)
        c.disc(x, y, 1.2, INK, 220)


def word_ring(c, knob, words, r=47.0, size=8.8):
    u, v = G.KNOBS[knob]
    for i, wd in enumerate(words):
        a = ang_of((i + 0.5) / len(words))
        x, y = at((u, v), r, a)
        c.text((x, y), wd, size, INK, track=0.1)


def knob_scales(c):
    icon_ring(c, "TremShape", TREM_ICONS)
    dash_ring((G.KNOBS["TremRate"]), n=16, grow=False, r0=G.RING_R0, r1=G.RING_R0 + 4.2)
    word_ring(c, "TremRate", RATIOS, r=48.5)
    for k in ("TremDepth", "ExpOut", "Volume"):
        dash_ring(G.KNOBS[k], n=19, grow=True)
    icon_ring(c, "LfoShape", LFO_ICONS)
    dash_ring(G.KNOBS["LfoRate"], n=19, grow=False, r0=G.RING_R0, r1=G.RING_R0 + 4.2)
    word_ring(c, "LfoRate", BEATS, r=48.0, size=8.4)
    # end words
    u, v = G.KNOBS["ExpOut"]
    for t, w_ in ((0.0, "heel"), (1.0, "toe")):
        x, y = at((u, v), 50, ang_of(t))
        c.text((x + (-7 if t == 0 else 6), y + 4), w_, 8.6, INK, path=FONT_MED)
    u, v = G.KNOBS["Volume"]
    x, y = at((u, v), 50, ang_of(1.0))
    c.text((x + 4, y + 6), "+10dB", 8.6, INK, path=FONT_MED)


def knob_labels(c):
    names = {"TremShape": ("TREM SHAPE", None), "TremRate": ("TREM RATE", "TAP RATIO"), "TremDepth": ("TREM DEPTH", None),
             "ExpOut": ("EXP OUT", "TREM/LFO"), "Volume": ("VOLUME", "STEREO Ø"), "LfoShape": ("LFO SHAPE", None),
             "LfoRate": ("LFO RATE", "TAP RATIO")}
    for k, (main, sub) in names.items():
        u, v = G.KNOBS[k]
        dy = 64 if v < 100 else 57
        c.text((u, v + dy), main, 15.5, INK, track=0.4)
        if sub:
            c.text((u, v + dy + 14.5), sub, 10.5, BLUE, track=0.4)


# ----------------------------------------------------------------------------------------------------------------
# LEDs, buttons and boxes
# ----------------------------------------------------------------------------------------------------------------
def bezel(c, x, y, r):
    """The dark hole an LED or a button sits in (the 3D part stands in it)."""
    c.disc(x, y, r + 1.4, (4, 12, 30), 255)
    c.ring(x, y, r + 1.4, 0.5, (60, 84, 130), 160)


def box_frame(c, box, col, title, sub=None):
    x0, y0, x1, y1 = box
    tw = c.width(title, 13.5, track=0.6) + 10
    cx = (x0 + x1) / 2
    lw = 1.25
    # outline with a gap for the title
    c.rrect([x0, y0, x1, y1], 7, outline=col, w=lw)
    c.d.rectangle([(cx - tw / 2) * K, (y0 - 2) * K, (cx + tw / 2) * K, (y0 + 2) * K], fill=tuple(NAVY) + (255,))
    c.text((cx, y0 + 0.3), title, 13.5, col, track=0.6)
    if sub:
        c.text((cx, y0 + 13.5), sub, 9.6, col, path=FONT_MED, track=0.3)


def boxes(c):
    box_frame(c, G.BOX_ENDPOINTS, ORANGE, "ENDPOINTS", "tap to recall")
    box_frame(c, G.BOX_PRESET, ORANGE, "PRESET")
    box_frame(c, G.BOX_TRIG, ORANGE, "TRIGGER MODE")
    box_frame(c, G.BOX_SYNC, BLUE, "TAP SYNC")
    # endpoints: A and B, their +/- marks, the four lamps, CLEAR + STEP
    for k, (x, y) in G.AB.items():
        bezel(c, x, y, G.AB_R)
        side = -1 if k == "A" else 1
        c.text((x + side * 23, y - 4), k, 17.0, ORANGE, path=FONT_SEMI)
        c.ring(x + side * 23, y + 14, 5.2, 1.0, INK, 230)
        c.line([(x + side * 23 - 2.8, y + 14), (x + side * 23 + 2.8, y + 14)], 1.0, INK)
        if k == "A":
            c.line([(x + side * 23, y + 11.2), (x + side * 23, y + 16.8)], 1.0, INK)
    for x, y in G.FLOW_LEDS:
        bezel(c, x, y, G.LED_R)
    bx, by = G.BUTTONS["Clear"]
    bezel(c, bx, by, G.BTN_R)
    c.text((bx - 10, by + 19), "CLEAR", 14.0, INK, track=0.5)
    sw = c.width("STEP", 9.0) + 7
    c.rrect([bx + 18, by + 13.0, bx + 18 + sw, by + 25.0], 6.0, fill=BLUE)
    c.text((bx + 18 + sw / 2, by + 19.2), "STEP", 9.0, NAVY_DEEP, track=0.3)
    # PRESET
    bx, by = G.BUTTONS["Preset"]
    bezel(c, bx, by, G.BTN_R)
    c.text((bx, by + 17), "next", 9.6, INK, path=FONT_MED)
    c.text((bx, by + 27), "preset", 9.6, INK, path=FONT_MED)
    for i, (x, y) in enumerate(G.PRESET_LEDS):
        bezel(c, x, y, G.LED_R)
        c.text((x, y + 18), str(i + 1), 12.5, INK)
    # TRIGGER MODE
    bx, by = G.BUTTONS["TrigMode"]
    bezel(c, bx, by, G.BTN_R)
    for (x, y), (a, b) in zip(G.TRIG_LEDS, (("NON", "STOP"), ("ROUND", "TRIP"), ("ONE", "WAY"), ("JUMP", "A/B"))):
        bezel(c, x, y, G.LED_R)
        c.text((x, y + 17), a, 10.6, INK, track=0.1)
        c.text((x, y + 28.5), b, 10.6, INK, track=0.1)
    # TAP SYNC
    bx, by = G.BUTTONS["TapSync"]
    bezel(c, bx, by, G.BTN_R)
    for (x, y), (a, b) in zip(G.SYNC_LEDS.values(), (("TREM", "RATE"), ("LFO", "RATE"))):
        bezel(c, x, y, G.LED_R)
        c.text((x, y + 17), a, 10.6, INK, track=0.1)
        c.text((x, y + 28.5), b, 10.6, INK, track=0.1)
    # the LEDs under three knobs
    for x, y in G.KNOB_LEDS.values():
        bezel(c, x, y, G.LED_R)


# ----------------------------------------------------------------------------------------------------------------
# The tide: vertical lines whose weight draws two crossing swells and a 45 for a moon
# ----------------------------------------------------------------------------------------------------------------
TIDE_TOP = 360.0
PITCH = 3.9


def tide_colour(u):
    """Orange on the left, a warm peach in the middle, pale blue on the right."""
    t = u / G.FW
    stops = [(0.0, (238, 92, 52)), (0.22, (244, 128, 70)), (0.44, (250, 196, 150)), (0.62, (226, 214, 206)),
             (0.80, (150, 196, 226)), (1.0, (110, 168, 214))]
    for (t0, c0), (t1, c1) in zip(stops, stops[1:]):
        if t <= t1:
            q = (t - t0) / (t1 - t0)
            return tuple(c0[i] + (c1[i] - c0[i]) * q for i in range(3))
    return stops[-1][1]


def tide(c):
    """Fine vertical lines from TIDE_TOP (wavy) to the bottom edge. Each line is cut in small vertical runs; a run's
    width and brightness follow the tide field: two swells crossing (A rises left to right, B falls), and inside the
    moon (a 45) the grooves of the record."""
    w, h = G.FW * K, G.FH * K
    rgb = np.zeros((h, w, 3), np.float32)
    alpha = np.zeros((h, w), np.float32)
    yy = np.arange(h, dtype=np.float32) / K
    mx, my, mr = G.WORD_C[0], G.WORD_C[1] + 4, 66.0
    n = int(G.FW / PITCH)
    for i in range(n + 1):
        u = 2.0 + i * PITCH
        if u > G.FW - 2:
            break
        env = (0.5 + 0.5 * math.sin(u / 43.0 + 1.3)) * (0.55 + 0.45 * math.sin(u / 101.0 + 0.2))
        top = TIDE_TOP + 30.0 * (1.0 - env) + 3.0 * math.sin(u / 7.3) + 2.0 * math.sin(u / 3.1 + 2.0)
        # the swells: centre lines of two bands crossing
        sA = 500 - 118 * (u / G.FW) - 34 * math.sin(u / 95.0 + 0.4)
        sB = 395 + 104 * (u / G.FW) + 26 * math.sin(u / 80.0 + 2.1)
        d = yy[:, None] * 0 + yy[:, None]
        fA = np.exp(-((yy - sA) / 30.0) ** 2)
        fB = np.exp(-((yy - sB) / 26.0) ** 2)
        field = 0.26 + 0.74 * np.clip(fA + fB * 0.9, 0, 1.25)
        # the moon: a 45 behind the wordmark
        dist = np.sqrt((u - mx) ** 2 + (yy - my) ** 2)
        inside = dist < mr
        groove = 0.55 + 0.45 * np.cos(dist * 1.35)
        moon = np.where(inside, np.where(dist < 15, 0.05, np.where(dist < 22, 0.95, 0.35 + 0.5 * groove)), 1.0)
        field = np.where(inside, 0.25 + 0.75 * moon * 0.9, field)
        field = np.where(yy < top, 0.0, field)
        width = 0.70 + 1.70 * np.clip(field, 0, 1.2)
        col = np.array(tide_colour(u), np.float32)
        x0 = u * K
        half = width * K / 2
        xs = np.arange(max(0, int(x0 - 2 * K)), min(w, int(x0 + 2 * K) + 1), dtype=np.float32)
        cover = np.clip(half[:, None] - np.abs(xs[None, :] + 0.5 - x0) + 0.5, 0, 1)
        bright = (0.50 + 0.55 * np.clip(field, 0, 1))[:, None]
        sl = slice(int(xs[0]), int(xs[-1]) + 1)
        a_old = alpha[:, sl]
        a_new = np.maximum(a_old, cover * np.clip(field[:, None] * 2.2, 0, 1))
        rgb[:, sl] = np.where((a_new > a_old)[..., None], col[None, None, :] * bright[..., None], rgb[:, sl])
        alpha[:, sl] = a_new
        _ = d
    base = np.asarray(c.im.convert("RGB"), np.float32)
    out = base * (1 - alpha[..., None]) + rgb * alpha[..., None]
    c.im = Image.fromarray(np.clip(out, 0, 255).astype(np.uint8), "RGB").convert("RGBA")
    c.refresh()


def stencil_word(text, cap_h):
    """TIDEZ in a heavy face with stencil bridges cut in (the gaps a spray stencil needs), as an L mask, cap_h texture
    pixels tall."""
    f = ImageFont.truetype(FONT_ARCHIVO, 400)
    glyphs = []
    for ch in text:
        m = Image.new("L", (600, 700), 0)
        ImageDraw.Draw(m).text((60, 560), ch, font=f, fill=255, anchor="ls")
        bb_ = m.getbbox()
        g = m.crop(bb_)
        # stencil cuts, in the glyph's own box
        d = ImageDraw.Draw(g)
        gw, gh = g.size
        bar = max(6, int(gh * 0.055))
        if ch == "T":
            d.rectangle([int(gw * 0.5 - bar / 2), 0, int(gw * 0.5 + bar / 2), int(gh * 0.30)], fill=0)
        elif ch == "D":
            d.rectangle([int(gw * 0.36), 0, int(gw * 0.36) + bar, gh], fill=0)
        elif ch == "E":
            d.rectangle([int(gw * 0.36), 0, int(gw * 0.36) + bar, gh], fill=0)
        elif ch == "Z":
            d.rectangle([0, int(gh * 0.22), gw, int(gh * 0.22) + bar], fill=0)
            d.rectangle([0, int(gh * 0.78) - bar, gw, int(gh * 0.78)], fill=0)
        glyphs.append(g)
    sv = cap_h / glyphs[0].height
    gap = cap_h * 0.07
    parts = [g.resize((max(1, int(g.width * sv * 0.92)), cap_h), Image.LANCZOS) for g in glyphs]
    total = int(sum(p.width for p in parts) + gap * (len(parts) - 1))
    out = Image.new("L", (total, cap_h), 0)
    x = 0.0
    for p in parts:
        out.paste(ImageChops.lighter(out.crop((int(x), 0, int(x) + p.width, cap_h)), p), (int(x), 0))
        x += p.width + gap
    return out


def wordmark(c):
    cap = int(40 * K)
    m = stencil_word("TIDEZ", cap)
    x = int(G.WORD_C[0] * K - m.width / 2)
    y = int(G.WORD_C[1] * K - cap / 2)
    full = Image.new("L", c.im.size, 0)
    full.paste(m, (x, y))
    halo = full.filter(ImageFilter.MaxFilter(int(3.0 * K) | 1))
    c.paste_mask(halo.filter(ImageFilter.GaussianBlur(0.6 * K)), (0, 0), NAVY, 255)
    edge = full.filter(ImageFilter.MaxFilter(int(1.1 * K) | 1))
    c.paste_mask(edge, (0, 0), PEACH, 200)
    c.paste_mask(full, (0, 0), NAVY_DEEP, 255)


# ----------------------------------------------------------------------------------------------------------------
# Footswitch tabs and lamps
# ----------------------------------------------------------------------------------------------------------------
def tabs(c):
    y0, y1 = 492, 514
    specs = (("Bypass", [("BYPASS", INK)]), ("Trigger", [("TRIGGER", ORANGE)]), ("Tap", [("MARK", None), ("TAP", BLUE)]))
    for name, words in specs:
        u, _ = G.FS[name]
        ws = []
        for wd, col in words:
            ws.append(36.0 if wd == "MARK" else c.width(wd, 14.0, track=0.6))
        total = sum(ws) + 8 * (len(ws) - 1) + 14
        x0 = u - total / 2
        if name == "Bypass":
            x0 = max(10, x0)
        if name == "Tap":
            x0 = min(G.FW - 10 - total, x0)
        c.rrect([x0, y0, x0 + total, y1], 3, fill=NAVY_DEEP)
        x = x0 + 7
        for (wd, col), wv in zip(words, ws):
            if wd == "MARK":
                m = gc_mark.mask(int(wv * K))
                c.paste_mask(m, (x * K, ((y0 + y1) / 2) * K - m.height / 2), PEACH, 235)
            else:
                c.text((x, (y0 + y1) / 2 + 0.4), wd, 14.0, col, track=0.6, anchor="lm")
            x += wv + 8
    for name, (u, v) in G.LAMPS.items():
        bezel(c, u, v, G.LAMP_R)


def footswitch_rings(c):
    return
    for u, v in G.FS.values():
        c.disc(u, v, 31, (6, 16, 40), 120)


PAINT = None


def paint():
    global PAINT
    c = Canvas(ground())
    PAINT = c
    tide(c)
    wordmark(c)
    knob_scales(c)
    knob_labels(c)
    boxes(c)
    footswitch_rings(c)
    tabs(c)
    return c.im.convert("RGB")


if __name__ == "__main__":
    out_dir = os.path.join(HERE, "chassis")
    os.makedirs(out_dir, exist_ok=True)
    im = paint()
    im.save(os.path.join(out_dir, "face.png"), optimize=True)
    print("face_paint: %dx%d -> %s" % (im.width, im.height, os.path.join(out_dir, "face.png")))
