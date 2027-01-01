#!/usr/bin/env python3
"""Tidez skin: writes Plugin Skins (TUI.json, Q-Links.json, every PNG) from code, plus screen previews.

The pedal is a 3D object (handbook references/pedal-3d-process.md, the route of Chirpz / Howlz / Junkz 0.2.0):
tools/chassis/pedal.png is a path-traced plate of our own model (tools/render_pedal.py, Blender; the print is
tools/face_paint.py) and anchors.json says where every part landed on the screen. Live on the pedal:
- the seven knob pointers (film strips drawn in the plate's own perspective from the anchors);
- every lamp: the three under TREM RATE / DEPTH / EXP OUT (the knob is morphing between A and B), A and B (the flow:
  they pulse as the LFO moves, stay lit when held), the four between them (the flow's dot, or the sequencer step),
  PRESET 1-4, TRIGGER MODE, TAP SYNC, the BYPASS lamp and the TAP lamp (the beat);
- touch: A, B, CLEAR, the PRESET button, the PRESET and TRIGGER MODE rows (tap = Q-Link, double tap = the list), the two
  TAP SYNC lamps, and the three footswitches (BYPASS, TRIGGER, TAP).
The CONTROL DECK on the right holds the Q-Link columns (vertical, the house rule), per page:
  PEDAL (F1)  TREM Shape / Rate / Depth / Volume, FLOW LFO Shape / LFO Rate / Exp Out / Trig Mode,
              SWITCHES Trem Sync / LFO Sync / Trigger / Bypass
  FLOW (F2)   A Rate / Depth / Exp / Save A, B Rate / Depth / Exp / Save B, ENDPOINTS Endpoint / Swap / Preset / Store
  SEQ (F3)    two sub pages, steps 1-4 and 5-8: a column per step (Shape / Rate / Depth / Exp), STEPS in the header
  MORE (F4)   STEREO Phase / Input / Type / Smooth, EXP + CLOCK Exp Dest / Exp Src / Clock / Tap BPM, and a notes card
  BENT (F5)   tools/bent_board.py + tools/bent_spec.py (the family's shared board)
0.1.1: every page but BENT lies on the butcher-block desk (tools/chassis/desk.png, tools/desk_wood.py) with wood showing
round the deck; the pedal is at 95 %.

No maker name, logo, product name or copied artwork anywhere.

Usage:  make_skin.py <build/params.json> <out skins dir> [--preview <dir>]
"""

import argparse
import json
import math
import os
import shutil
import sys
import tempfile

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.environ.get("MPC_SDK") or os.path.join(HERE, "..", "..", ".."), "tools"))
from gen_ui import (Obj, obj, dump_json, entry, component_definition, action, knob_filmstrip_data,  # noqa: E402
                    button_data, knob_overlay_data, menu_overlay_data, overlay_component)
import bent_board  # noqa: E402  the BENT page, shared look across the GreasyCratez family
import bent_spec   # noqa: E402  (registers Tidez's tide mascot)

FONT_SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
FONT_MED = os.path.join(HERE, "fonts", "BarlowSemiCondensed-Medium.ttf")
FONT_ARCHIVO = os.path.join(HERE, "fonts", "ArchivoBlack-Regular.ttf")


def _font_shim():
    """bent_board.py draws its board text in Windows' Bahnschrift and Consolas. Away from Windows those are missing, so
    point the board at stand-ins from tools/fonts and the system; on Windows nothing changes."""
    if os.path.isfile(os.path.join(bent_board.SYS_FONTS, "bahnschrift.ttf")):
        return
    mono = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"
    monob = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf"
    sub = {"bahnschrift.ttf": FONT_SEMI, "consola.ttf": mono if os.path.isfile(mono) else FONT_MED,
           "consolab.ttf": monob if os.path.isfile(monob) else FONT_SEMI}
    d = tempfile.mkdtemp(prefix="tidez_fonts_")
    for name, src in sub.items():
        shutil.copyfile(src, os.path.join(d, name))
    bent_board.SYS_FONTS = d


_font_shim()

# ------------------------------------------------------------------------------------------------------------------
# Parameters: a mirror of src/tidez_params.h (checked against build/params.json)
# ------------------------------------------------------------------------------------------------------------------
PARAMS = ["Volume", "Trem Shape", "Trem Rate", "Trem Depth", "Exp Out", "LFO Shape", "LFO Rate", "Endpoint", "Trig Mode",
          "Trem Sync", "LFO Sync", "Engage", "Trigger", "Tap", "A", "B", "Clear", "Preset", "Preset Key", "Store", "Phase",
          "Exp Src", "Rate A", "Depth A", "Exp A", "Rate B", "Depth B", "Exp B", "Save A", "Save B", "Swap", "Steps"]
for _s in range(1, 9):
    PARAMS += ["S%d Shape" % _s, "S%d Rate" % _s, "S%d Depth" % _s, "S%d Exp" % _s]
PARAMS += ["Input", "Type", "Smooth", "Exp Dest", "Clock", "Tap BPM", "Flow Lamps", "Step Lamps", "Beat Lamp", "Morph Lamps",
           "Xtal", "Bleed", "Bit Rot", "Starve", "X-FM", "Glitch", "Core", "Bend"]
P = {n: i for i, n in enumerate(PARAMS)}
MENU_PARAMS = ["Trem Shape", "LFO Shape", "Endpoint", "Trig Mode", "Preset", "Exp Src", "Input", "Type", "Exp Dest", "Clock",
               "Core"] + ["S%d Shape" % s for s in range(1, 9)]
CHOICES = {}
BOOLS = ["Trem Sync", "LFO Sync", "Engage", "Trigger", "Bend"]
KEYS = ["Tap", "A", "B", "Clear", "Preset Key", "Store", "Save A", "Save B", "Swap"]
DEFAULTS = {}                  # normalised defaults from params.json (the previews)
DISPLAYS = {}


def H(name):
    return "Parameter %d" % P[name]


def font(path, size):
    return ImageFont.truetype(path, int(round(size)))


def rgba(rgb, a=255):
    return tuple(int(v) for v in rgb) + (a,)


def argb(rgb, a=255):
    return "%02x%02x%02x%02x" % (a, rgb[0], rgb[1], rgb[2])


def mix(c1, c2, t):
    return tuple(int(round(c1[i] + (c2[i] - c1[i]) * t)) for i in range(3))


def tracked(d, xy, text, fnt, fill, track=1.5, anchor="mm"):
    widths = [d.textlength(ch, font=fnt) for ch in text]
    total = sum(widths) + track * (len(text) - 1)
    x = xy[0] - total / 2 if anchor[0] == "m" else (xy[0] - total if anchor[0] == "r" else xy[0])
    asc, desc = fnt.getmetrics()
    y = xy[1] - (asc + desc) / 2 + desc * 0.35 if anchor[1] == "m" else xy[1]
    for ch, w_ in zip(text, widths):
        d.text((x, y), ch, font=fnt, fill=fill)
        x += w_ + track
    return total


def downsample(im, w, h):
    return im.resize((w, h), Image.LANCZOS)


def grid(w, h):
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    return xx + 0.5, yy + 0.5


def to_img(rgb, alpha=None):
    a = np.clip(rgb, 0, 255).astype(np.uint8)
    if alpha is None:
        return Image.fromarray(a, "RGB")
    return Image.fromarray(np.dstack([a, (np.clip(alpha, 0, 1) * 255).astype(np.uint8)]), "RGBA")


def value_noise(w, h, cell, rng):
    small = rng.random((h // cell + 3, w // cell + 3)).astype(np.float32)
    im = Image.fromarray((small * 255).astype(np.uint8), "L").resize((w + 2 * cell, h + 2 * cell), Image.BICUBIC)
    return np.asarray(im.crop((cell, cell, cell + w, cell + h)), np.float32) / 255.0


def hex_points(cx, cy, r, rot=0.0):
    return [(cx + r * math.cos(math.radians(60 * k + rot)), cy + r * math.sin(math.radians(60 * k + rot))) for k in range(6)]


def metal(big, cx, cy, r, base=168, amp=70, lobes=2, rot=-35.0, spin=True, seed=1, tint=(1.0, 1.0, 1.02)):
    """Polished or spun metal disc (RGBA, big x big)."""
    yy, xx = np.mgrid[0:big, 0:big].astype(np.float32)
    dx, dy = xx - cx, yy - cy
    rr = np.sqrt(dx * dx + dy * dy)
    ang = np.arctan2(dy, dx)
    b = base + amp * np.cos(lobes * (ang - math.radians(rot)))
    b += 22 * np.cos(ang - math.radians(-135))
    if spin:
        rng = np.random.default_rng(seed)
        rings = rng.normal(0, 1, 4096).astype(np.float32)
        idx = np.clip((rr / max(r, 1) * 4000).astype(np.int32), 0, 4095)
        b += 7 * rings[idx]
    b = np.clip(b, 0, 255)
    rgb = np.stack([b * tint[0], b * tint[1], b * tint[2]], -1)
    a = np.clip((r - rr) * 1.5, 0, 1) * 255
    return Image.fromarray(np.concatenate([np.clip(rgb, 0, 255), a[..., None]], -1).astype(np.uint8), "RGBA")


def glaze(im, shape, box_or_pts, fill, width=0):
    ov = Image.new("RGBA", im.size, (0, 0, 0, 0))
    od = ImageDraw.Draw(ov)
    if shape == "ellipse":
        od.ellipse(box_or_pts, fill=fill)
    elif shape == "line":
        od.line(box_or_pts, fill=fill, width=width)
    else:
        od.polygon(box_or_pts, fill=fill)
    return Image.alpha_composite(im, ov)


# ------------------------------------------------------------------------------------------------------------------
# Palette: the pedal's own (navy enamel, pale ink, orange and pale blue boxes)
# ------------------------------------------------------------------------------------------------------------------
W, HT = 1280, 628
SS = 4
PS = 3
NAVY = (16, 46, 92)
NAVY_DEEP = (8, 22, 52)
INK = (214, 222, 234)
INK_DIM = (150, 166, 194)
ORANGE = (246, 152, 100)
ORANGE_DEEP = (206, 98, 54)
BLUE = (156, 204, 230)
VALUE = (240, 244, 250)
CARD = (232, 226, 214)
LED_RED = (255, 74, 40)
LED_ORANGE = (255, 120, 56)
LAMP_RED = (255, 52, 40)

CHASSIS = os.path.join(HERE, "chassis")
with open(os.path.join(CHASSIS, "anchors.json"), encoding="utf-8") as _f:
    ANCH = json.load(_f)

# the deck
MARGIN = 26                    # wood showing round the deck
GAP = 22                       # wood between the pedal and the deck


def _pedal_right():
    """The pedal's right-most solid pixel on the screen, read off the plate."""
    a = np.asarray(Image.open(os.path.join(CHASSIS, "pedal.png")).convert("RGBA"))[..., 3]
    return int(np.where((a > 200).any(axis=0))[0].max())


PX, PY = _pedal_right() + GAP, MARGIN
PW, PH = W - MARGIN - PX, HT - 2 * MARGIN
DX0, DX1 = PX + 14, PX + PW - 14            # usable width inside the frame
QPAD = 6
VAL_H = 28


class Print:
    """Everything printed on the deck, drawn at 3x and reduced."""

    def __init__(self, w, h):
        self.w, self.h = w, h
        self.im = Image.new("RGBA", (w * PS, h * PS), (255, 255, 255, 0))
        self.d = ImageDraw.Draw(self.im)

    def text(self, xy, s, size, fill=INK, track=1.0, anchor="mm", path=FONT_SEMI):
        return tracked(self.d, (xy[0] * PS, xy[1] * PS), s, font(path, size * PS), rgba(fill), track * PS, anchor) / PS

    def line(self, pts, width=2.0, fill=INK):
        self.d.line([(x * PS, y * PS) for x, y in pts], fill=rgba(fill), width=max(1, int(round(width * PS))))

    def rect(self, box, fill=INK, radius=0.0, outline=None, width=1.0):
        b = [v * PS for v in box]
        if outline is not None:
            self.d.rounded_rectangle(b, radius=radius * PS, outline=rgba(outline), width=max(1, int(round(width * PS))))
        else:
            self.d.rounded_rectangle(b, radius=radius * PS, fill=rgba(fill))

    def flat(self):
        return downsample(self.im, self.w, self.h)


def deck_panel(w, h, seed=9):
    """The deck: navy enamel like the pedal, a faint peel, an orange hairline frame and a pale blue inner line."""
    rng = np.random.default_rng(seed)
    v = np.linspace(0, 1, h, dtype=np.float32)[:, None]
    lum = 1.0 + 0.05 * (value_noise(w, h, 2, rng) - 0.5) + 0.06 * (value_noise(w, h, 60, rng) - 0.5) - 0.30 * v
    base = np.array(NAVY, np.float32) * 0.62
    col = base[None, None, :] * lum[..., None]
    m = Image.new("L", (w, h), 0)
    ImageDraw.Draw(m).rounded_rectangle([0, 0, w - 1, h - 1], radius=16, fill=255)
    im = to_img(col).convert("RGBA")
    im.putalpha(m)
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([1, 1, w - 2, h - 2], radius=15, outline=(70, 88, 124, 255), width=2)
    d.rounded_rectangle([9, 9, w - 10, h - 10], radius=11, outline=rgba(ORANGE_DEEP, 200), width=2)
    d.rounded_rectangle([14, 14, w - 15, h - 15], radius=8, outline=rgba(BLUE, 50), width=1)
    return im


def screw(size):
    big = size * SS
    c = big / 2
    im = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    im = Image.alpha_composite(im, metal(big, c, c, big * 0.46, base=150, amp=60, lobes=1, rot=-135, spin=False))
    d = ImageDraw.Draw(im)
    d.ellipse([c - big * 0.46, c - big * 0.46, c + big * 0.46, c + big * 0.46], outline=(40, 40, 44, 255), width=SS)
    for a in (35, 125):
        t = math.radians(a)
        d.line([(c - math.cos(t) * big * 0.30, c - math.sin(t) * big * 0.30), (c + math.cos(t) * big * 0.30, c + math.sin(t) * big * 0.30)],
               fill=(36, 36, 40, 255), width=int(big * 0.09))
    return downsample(im, size, size)


def notes_card(w, h, seed=31):
    """The notes card: warm paper with a fine grain and an ink hairline frame."""
    rng = np.random.default_rng(seed)
    v = np.linspace(0, 1, h, dtype=np.float32)[:, None]
    lum = 1.0 + 0.05 * (value_noise(w, h, 1, rng) - 0.5) + 0.04 * (value_noise(w, h, 50, rng) - 0.5) - 0.05 * v
    col = np.array(CARD, np.float32)[None, None, :] * lum[..., None]
    m = Image.new("L", (w, h), 0)
    ImageDraw.Draw(m).rounded_rectangle([0, 0, w - 1, h - 1], radius=8, fill=255)
    im = to_img(col).convert("RGBA")
    im.putalpha(m)
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([6, 6, w - 7, h - 7], radius=5, outline=rgba(NAVY_DEEP, 200), width=2)
    return im


def value_slot(w, h):
    big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    d.rounded_rectangle([0, 0, w * SS - 1, h * SS - 1], radius=5 * SS, fill=(4, 8, 18, 255), outline=(84, 100, 134, 255), width=SS)
    d.line([(6 * SS, h * SS - 2 * SS), (w * SS - 6 * SS, h * SS - 2 * SS)], fill=(150, 170, 200, 110), width=SS)
    d.line([(6 * SS, 2 * SS), (w * SS - 6 * SS, 2 * SS)], fill=(0, 0, 0, 200), width=SS * 2)
    return downsample(big, w, h)


# ------------------------------------------------------------------------------------------------------------------
# Deck hardware: the Blender parts (render_deck.py) and a few drawn ones
# ------------------------------------------------------------------------------------------------------------------
DECK_RES = 300
DECK_PPI = DECK_RES / (0.2574 * 2 * 1.42)         # render_deck.py's knob shot: pixels per inch
DECK_CAP_R = 0.2059 * DECK_PPI                     # the cap's radius in the shot
DECK_CAP_CY = DECK_RES / 2 - 0.52 * math.sin(math.radians(12)) * DECK_PPI
POINTER = (30, 44, 76)


def clean_render(path):
    """A Blender part on a transparent film: its soft shadow fades out before the frame's edge, so no square shows
    (the route of Bugz's pack_chassis.py)."""
    im = np.asarray(Image.open(path).convert("RGBA"), dtype=np.float32)
    al = im[..., 3:4]
    h, w = al.shape[:2]
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    ramp = lambda d, k: np.clip(d / k, 0.0, 1.0)
    win = ramp(xx, w * 0.12) * ramp(yy, h * 0.12) * ramp(w - 1 - xx, w * 0.16) * ramp(h - 1 - yy, h * 0.18)
    win = (win * win * (3 - 2 * win))[..., None]
    solid = np.clip((al - 150.0) / 80.0, 0.0, 1.0)
    al = np.maximum(al - 6.0, 0.0) * (1.0 - (1.0 - win) * (1.0 - solid))
    return Image.fromarray(np.clip(np.concatenate([im[..., :3], al], axis=2), 0, 255).astype(np.uint8), "RGBA")


def deck_knob_strip(size, frames=127, sweep=300.0):
    """The deck's knob: the rendered white cap on its black skirt, a navy pointer line turned on the cap's top."""
    base = clean_render(os.path.join(CHASSIS, "deck_knob.png"))
    k = SS * size / DECK_RES
    big = base.resize((size * SS, size * SS), Image.LANCZOS)
    cx, cy, R = DECK_RES / 2 * k, DECK_CAP_CY * k, DECK_CAP_R * k
    sy = math.cos(math.radians(12))
    strip = Image.new("RGBA", (size, size * frames), (0, 0, 0, 0))
    for fi in range(frames):
        a = math.radians(-sweep / 2 + sweep * fi / (frames - 1))
        im = big.copy()
        d = ImageDraw.Draw(im)
        ux, uy = math.sin(a), -math.cos(a) * sy
        w_ = max(2, int(R * 0.12))
        p0 = (cx + ux * R * 0.10, cy + uy * R * 0.10)
        p1 = (cx + ux * R * 0.80, cy + uy * R * 0.80)
        d.line([p0, p1], fill=rgba(POINTER), width=w_)
        for q in (p0, p1):
            d.ellipse([q[0] - w_ / 2, q[1] - w_ / 2, q[0] + w_ / 2, q[1] + w_ / 2], fill=rgba(POINTER))
        strip.paste(downsample(im, size, size), (0, fi * size))
    return strip


def stomp_img(size, black, pressed):
    im = clean_render(os.path.join(CHASSIS, "deck_stomp_%s_%d.png" % ("black" if black else "satin", 1 if pressed else 0)))
    return im.resize((size, size), Image.LANCZOS)


def key_button(size, lit=False):
    """A round grey button in a dark bezel, like the pedal's small buttons, from above."""
    big = size * SS
    c = big / 2
    im = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    sh = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    ImageDraw.Draw(sh).ellipse([c - big * 0.44 + SS * 2, c - big * 0.44 + SS * 4, c + big * 0.44 + SS * 2, c + big * 0.44 + SS * 4],
                               fill=(0, 0, 0, 120))
    im = Image.alpha_composite(im, sh.filter(ImageFilter.GaussianBlur(SS * 3)))
    d = ImageDraw.Draw(im)
    d.ellipse([c - big * 0.44, c - big * 0.44, c + big * 0.44, c + big * 0.44], fill=(10, 14, 24, 255), outline=(70, 86, 120, 255), width=SS)
    dome = metal(big, c, c, big * 0.36, base=176, amp=18, lobes=1, rot=-135, spin=False, tint=(1.0, 1.01, 1.03))
    im = Image.alpha_composite(im, dome)
    if lit:
        im = glaze(im, "ellipse", [c - big * 0.36, c - big * 0.36, c + big * 0.36, c + big * 0.36], rgba(LED_ORANGE, 150))
    im = glaze(im, "ellipse", [c - big * 0.24, c - big * 0.28, c - big * 0.02, c - big * 0.10], (255, 255, 255, 150))
    return downsample(im, size, size)


def toggle_disc(big, c, pos, vertical=True):
    """Mini toggle from above: knurled ring nut, hex nut, bushing, chrome bat (pos -1 / 1; vertical: +1 = up)."""
    cy = c
    im = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    sh = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    ImageDraw.Draw(sh).ellipse([c - big * 0.44 + SS * 2, cy - big * 0.44 + SS * 4, c + big * 0.44 + SS * 2, cy + big * 0.44 + SS * 4],
                               fill=(0, 0, 0, 110))
    im = Image.alpha_composite(im, sh.filter(ImageFilter.GaussianBlur(SS * 3)))
    ring_r = big * 0.44
    im = Image.alpha_composite(im, metal(big, c, cy, ring_r, base=150, amp=45, lobes=1, rot=-135, spin=False))
    d = ImageDraw.Draw(im)
    for k in range(64):
        a = 2 * math.pi * k / 64
        lit = math.cos(a + math.radians(135))
        col = (255, 255, 255, int(50 + 70 * max(0.0, lit))) if k % 2 == 0 else (30, 30, 34, int(80 + 60 * max(0.0, -lit)))
        d.line([(c + math.cos(a) * ring_r * 0.78, cy + math.sin(a) * ring_r * 0.78),
                (c + math.cos(a) * ring_r * 0.99, cy + math.sin(a) * ring_r * 0.99)], fill=col, width=max(1, int(SS * 0.9)))
    d.ellipse([c - ring_r, cy - ring_r, c + ring_r, cy + ring_r], outline=(40, 40, 44, 220), width=SS)
    hx = hex_points(c, cy, big * 0.34, 0)
    m = Image.new("L", (big, big), 0)
    ImageDraw.Draw(m).polygon(hx, fill=255)
    nut = metal(big, c, cy, big * 0.34, base=180, amp=55, lobes=1, rot=-135, spin=False)
    nut.putalpha(ImageChops.multiply(nut.getchannel("A"), m))
    im = Image.alpha_composite(im, nut)
    d = ImageDraw.Draw(im)
    d.polygon(hx, outline=(70, 70, 76, 255))
    im = Image.alpha_composite(im, metal(big, c, cy, big * 0.20, base=170, amp=60, lobes=1, rot=-135, spin=False))
    d = ImageDraw.Draw(im)
    d.ellipse([c - big * 0.12, cy - big * 0.12, c + big * 0.12, cy + big * 0.12], fill=(34, 32, 36, 255))
    tip = (c, cy - pos * big * 0.27) if vertical else (c + pos * big * 0.27, cy)
    for k in range(16, 0, -1):
        t = k / 16
        w_ = big * (0.06 + 0.035 * (1 - t))
        px_ = c + (tip[0] - c) * t
        py_ = cy + (tip[1] - cy) * t
        col = mix((252, 252, 252), (120, 120, 128), 0.2 + 0.55 * (1 - t))
        d.ellipse([px_ - w_, py_ - w_, px_ + w_, py_ + w_], fill=rgba(col))
    im = Image.alpha_composite(im, metal(big, tip[0], tip[1], big * 0.095, base=200, amp=50, lobes=1, rot=-135, spin=False))
    return glaze(im, "ellipse", [tip[0] - big * 0.05, tip[1] - big * 0.065, tip[0] + big * 0.0, tip[1] - big * 0.02], (255, 255, 255, 210))


# ------------------------------------------------------------------------------------------------------------------
# Live parts on the rendered pedal (positions from tools/chassis/anchors.json)
# ------------------------------------------------------------------------------------------------------------------
FACE_KNOBS = {"TremShape": "Trem Shape", "TremRate": "Trem Rate", "TremDepth": "Trem Depth", "ExpOut": "Exp Out",
              "Volume": "Volume", "LfoShape": "LFO Shape", "LfoRate": "LFO Rate"}
FACE_S = 60
FACE_UP = 26


def face_origin(name):
    c = ANCH["knobs"][name]["c"]
    return int(round(c[0] - FACE_S / 2.0)), int(round(c[1] - FACE_UP))


def face_pointer_strip(name, frames=127, sweep=300.0):
    """The navy line on a rendered white cap: along the top, then down the side where that side faces the camera."""
    a_ = ANCH["knobs"][name]
    c = np.array(a_["c"])
    ex, ey, ez = np.array(a_["ex"]) - c, np.array(a_["ey"]) - c, np.array(a_["ez"]) - c
    ox, oy = face_origin(name)
    strip = Image.new("RGBA", (FACE_S, FACE_S * frames), (0, 0, 0, 0))
    ink = rgba(POINTER)

    def px(rho, ang, drop=0.0):
        v = c + ex * (rho * math.sin(ang)) + ey * (rho * math.cos(ang)) + ez * drop
        return ((v[0] - ox) * SS, (v[1] - oy) * SS)

    wd = 2.6 * SS
    for fi in range(frames):
        ang = math.radians(-sweep / 2 + sweep * fi / (frames - 1))
        im = Image.new("RGBA", (FACE_S * SS, FACE_S * SS), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        top = [px(0.14, ang), px(0.80, ang)]
        d.line(top, fill=ink, width=int(wd))
        for q in top:
            d.ellipse([q[0] - wd / 2, q[1] - wd / 2, q[0] + wd / 2, q[1] + wd / 2], fill=ink)
        facing = -math.cos(ang)
        if facing > 0.02:
            al = int(235 * min(1.0, facing / 0.30))
            side = [px(0.90, ang, 0.06), px(0.97, ang, 0.30), px(0.98, ang, 0.80)]
            lay = Image.new("RGBA", im.size, (0, 0, 0, 0))
            ImageDraw.Draw(lay).line(side, fill=rgba(POINTER, al), width=int(wd * 0.9), joint="curve")
            im.alpha_composite(lay)
        strip.paste(downsample(im, FACE_S, FACE_S), (0, fi * FACE_S))
    return strip


def lens(name, kind="leds"):
    L = ANCH[kind][name]
    r = math.hypot(L["ex"][0] - L["c"][0], L["ex"][1] - L["c"][1])
    ry = math.hypot(L["ey"][0] - L["c"][0], L["ey"][1] - L["c"][1])
    return L["c"][0], L["c"][1], r, ry


def group_box(names, kind="leds", pad=10):
    xs, ys = [], []
    for n in names:
        x, y, r, _ = lens(n, kind)
        xs += [x - r, x + r]
        ys += [y - r, y + r]
    x0, y0 = int(math.floor(min(xs) - pad)), int(math.floor(min(ys) - pad))
    x1, y1 = int(math.ceil(max(xs) + pad)), int(math.ceil(max(ys) + pad))
    return x0, y0, x1 - x0, y1 - y0


def draw_lit(d, x, y, r, ry, col, level, halo=True):
    """A lit LED dome (drawn at SS): a coloured lens, a hot centre, a highlight, a soft halo round it."""
    if level <= 0.01:
        return
    a = int(255 * min(1.0, level))
    if halo:
        for k in range(6, 0, -1):
            rr = r * (1.0 + 0.32 * k)
            d.ellipse([x - rr, y - rr * ry / r, x + rr, y + rr * ry / r], fill=rgba(col, int(a * 0.05)))
    d.ellipse([x - r * 1.03, y - ry * 1.03, x + r * 1.03, y + ry * 1.03], fill=rgba(col, a))
    hot = mix(col, (255, 255, 255), 0.55)
    d.ellipse([x - r * 0.58, y - ry * 0.58, x + r * 0.58, y + ry * 0.58], fill=rgba(hot, a))
    d.ellipse([x - r * 0.55, y - ry * 0.75, x - r * 0.05, y - ry * 0.28], fill=(255, 255, 255, int(170 * min(1.0, level))))


def group_strip(names, frames, levels_of, col, kind="leds", pad=10, halo=True):
    """One film strip for a group of lamps: frame f lights each lamp at levels_of(f)[i]."""
    x0, y0, w, h = group_box(names, kind, pad)
    strip = Image.new("RGBA", (w, h * frames), (0, 0, 0, 0))
    for f in range(frames):
        big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
        d = ImageDraw.Draw(big)
        for n, lv in zip(names, levels_of(f)):
            x, y, r, ry = lens(n, kind)
            draw_lit(d, (x - x0) * SS, (y - y0) * SS, r * SS, ry * SS, col, lv, halo)
        strip.paste(downsample(big.filter(ImageFilter.GaussianBlur(SS * 0.4)), w, h), (0, f * h))
    return strip, (x0, y0, w, h)


def single_led_strip(name, col):
    """A single status LED for led_glow.py: dark (nothing: the plate's own dome shows), lit (the lens glows)."""
    x, y, r, ry = lens(name)
    n = int(math.ceil(r * 2.0)) + 6
    x0, y0 = int(round(x - n / 2.0)), int(round(y - n / 2.0))
    big = Image.new("RGBA", (n * SS, n * SS), (0, 0, 0, 0))
    draw_lit(ImageDraw.Draw(big), (x - x0) * SS, (y - y0) * SS, r * SS, ry * SS, col, 1.0, halo=False)
    strip = Image.new("RGBA", (n, n * 2), (0, 0, 0, 0))
    strip.paste(downsample(big, n, n), (0, n))
    return strip, (x0, y0, n, n)


def fs_box(name):
    f = ANCH["footswitch"][name]
    x0, x1 = int(f["left"][0]) - 2, int(f["right"][0]) + 3
    y0, y1 = int(f["top"][1]) - 2, int(f["bottom"][1]) + 3
    return x0, y0, x1 - x0, y1 - y0


def touch_box(cx, cy, w=48, h=48):
    return int(round(cx - w / 2)), int(round(cy - h / 2)), w, h


# lamp levels per frame
def flow_levels(f):                 # A, B from Flow Lamps (0..20)
    if f <= 16:
        q = f / 16.0
        return [0.25 + 0.75 * (1 - q), 0.25 + 0.75 * q]
    return {17: [1, 0], 18: [0, 1], 19: [1, 1], 20: [0, 0]}[f]


def step_levels(f):                 # the four lamps from Step Lamps (0..12)
    if f == 0:
        return [0, 0, 0, 0]
    if f <= 4:
        return [1 if i == f - 1 else 0 for i in range(4)]
    if f <= 8:
        return [0 if i == f - 5 else 1 for i in range(4)]
    return [1 if i == f - 9 else 0 for i in range(4)]


def morph_levels(bit):
    return lambda f: [1 if (f >> bit) & 1 else 0]


# ------------------------------------------------------------------------------------------------------------------
# Layout: every live control, shared by TUI.json and the previews
# ------------------------------------------------------------------------------------------------------------------
STATE = {"Trem Sync": ("SYNC", "FREE"), "LFO Sync": ("SYNC", "FREE"), "Engage": ("ENGAGED", "BYPASSED"),
         "Trigger": ("PRESS", "PRESS")}
STOMPS = ("Engage", "Trigger")
NAMES = {"Trem Shape": "SHAPE", "Trem Rate": "RATE", "Trem Depth": "DEPTH", "Volume": "VOLUME", "LFO Shape": "LFO SHAPE",
         "LFO Rate": "LFO RATE", "Exp Out": "EXP OUT", "Trig Mode": "TRIG MODE", "Trem Sync": "TREM SYNC",
         "LFO Sync": "LFO SYNC", "Trigger": "TRIGGER", "Engage": "BYPASS", "Rate A": "RATE", "Depth A": "DEPTH",
         "Exp A": "EXP", "Save A": "SAVE A", "Rate B": "RATE", "Depth B": "DEPTH", "Exp B": "EXP", "Save B": "SAVE B",
         "Endpoint": "ENDPOINT", "Swap": "SWAP A/B", "Preset": "PRESET", "Store": "STORE", "Phase": "PHASE",
         "Input": "INPUT", "Type": "TYPE", "Smooth": "SMOOTH", "Exp Dest": "EXP DEST", "Exp Src": "EXP SOURCE",
         "Clock": "CLOCK", "Tap BPM": "TAP BPM", "Steps": "STEPS"}
for _s in range(1, 9):
    NAMES.update({"S%d Shape" % _s: "SHAPE", "S%d Rate" % _s: "RATE", "S%d Depth" % _s: "DEPTH", "S%d Exp" % _s: "EXP"})

PAGE_COLS = {
    "PEDAL": [("TREM", ORANGE, ["Trem Shape", "Trem Rate", "Trem Depth", "Volume"]),
              ("FLOW", ORANGE, ["LFO Shape", "LFO Rate", "Exp Out", "Trig Mode"]),
              ("SWITCHES", BLUE, ["Trem Sync", "LFO Sync", "Trigger", "Engage"])],
    "FLOW": [("ENDPOINT A", ORANGE, ["Rate A", "Depth A", "Exp A", "Save A"]),
             ("ENDPOINT B", ORANGE, ["Rate B", "Depth B", "Exp B", "Save B"]),
             ("SLOTS", BLUE, ["Endpoint", "Swap", "Preset", "Store"])],
    "SEQ1": [("STEP %d" % s, ORANGE if s % 2 else BLUE, ["S%d Shape" % s, "S%d Rate" % s, "S%d Depth" % s, "S%d Exp" % s])
             for s in (1, 2, 3, 4)],
    "SEQ2": [("STEP %d" % s, ORANGE if s % 2 else BLUE, ["S%d Shape" % s, "S%d Rate" % s, "S%d Depth" % s, "S%d Exp" % s])
             for s in (5, 6, 7, 8)],
    "MORE": [("STEREO", ORANGE, ["Phase", "Input", "Type", "Smooth"]),
             ("EXP + CLOCK", BLUE, ["Exp Dest", "Exp Src", "Clock", "Tap BPM"])],
}
PAGES = [("PEDAL", 0, 0, "PEDAL"), ("FLOW", 1, 0, "FLOW"), ("SEQ 1-4", 2, 0, "SEQ1"), ("SEQ 5-8", 2, 1, "SEQ2"),
         ("MORE", 3, 0, "MORE")]


def geometry(key):
    """Cell width, column x list, row tops, cell height, knob size, name y, value y (all relative to the cell)."""
    cols = PAGE_COLS[key]
    if key.startswith("SEQ"):
        cw, pitch = 138, 150                  # the outer rectangles stay clear of the corner screws
        x0 = DX0 + (DX1 - DX0 - (pitch * 3 + cw)) // 2
        return cw, [x0 + i * pitch for i in range(len(cols))], tuple(MARGIN + 79 + 119 * i for i in range(4)), 117, 58, 74, 88
    if key == "MORE":
        cw = 150
        return cw, [DX0 + 20, DX0 + 20 + 186], tuple(MARGIN + 42 + 128 * i for i in range(4)), 126, 66, 84, 98
    cw, pitch = 150, 204
    x0 = DX0 + (DX1 - DX0 - (pitch * 2 + cw)) // 2
    return cw, [x0 + i * pitch for i in range(len(cols))], tuple(MARGIN + 42 + 128 * i for i in range(4)), 126, 66, 84, 98


def deck_widgets(key):
    cw, xs, rows, ch, ks, name_y, val_y = geometry(key)
    wg = []
    for c, (_, _, params) in enumerate(PAGE_COLS[key]):
        for r, p in enumerate(params):
            x, y = xs[c], rows[r]
            base = dict(param=p, x=x, y=y, cw=cw, ch=ch, col=c, name_y=name_y, val_y=val_y, size=ks)
            if p in STATE:
                base.update(kind="button", tag="deck", on="deck_%s_on.png" % slug(p), off="deck_%s_off.png" % slug(p))
            elif p in KEYS:
                base.update(kind="button", tag="key", on="key_%d.png" % ch, off="key_%d.png" % ch)
            else:
                base.update(kind="knob", kx=(cw - ks) // 2, ky=2, strip="knob_deck_%d.png" % ks)
            wg.append(base)
    if key.startswith("SEQ"):
        wg.append(dict(kind="mini", param="Steps", x=DX1 - 230, y=PY + 18, cw=214, ch=50, size=48, col=-1))
    return wg


def slug(p):
    return p.lower().replace(" ", "_").replace("/", "")


def face_widgets():
    """The live parts on the rendered pedal, in drawing order (images first, touch areas last)."""
    wg = []
    for k, p in FACE_KNOBS.items():
        x, y = face_origin(k)
        wg.append(dict(kind="face", param=p, x=x, y=y, cw=FACE_S, ch=FACE_S, strip="face_%s.png" % k.lower(), frames=127))
    # lamps bound to parameters
    for bit, k in enumerate(("Rate", "Depth", "Exp")):
        _, box = single_led_strip("k_" + k, LED_ORANGE)
        wg.append(dict(kind="lamp", param="Morph Lamps", x=box[0], y=box[1], cw=box[2], ch=box[3],
                       strip="led_morph_%s.png" % k.lower(), frames=8))
    for nm, (p, kind_, names, frames) in GROUPS.items():
        box = group_box(names, kind_, GROUP_PAD.get(nm, 10))
        wg.append(dict(kind="lamp", param=p, x=box[0], y=box[1], cw=box[2], ch=box[3], strip="grp_%s.png" % nm, frames=frames))
    for led, p in (("sync_Trem", "Trem Sync"), ("sync_Lfo", "LFO Sync"), ("lamp_Bypass", "Engage"), ("lamp_Tap", "Beat Lamp")):
        _, box = single_led_strip(led, LAMP_RED if led.startswith("lamp") else LED_RED)
        wg.append(dict(kind="lamp", param=p, x=box[0], y=box[1], cw=box[2], ch=box[3], strip="led_%s.png" % led.lower(), frames=2))
    # touch: rows that open a list, buttons, footswitches
    for nm, p in (("preset", "Preset"), ("trig", "Trig Mode")):
        x, y, w, h = row_box(nm)
        wg.append(dict(kind="row", param=p, x=x, y=y, cw=w, ch=h, strip="grp_%s.png" % nm, frames=5, img_off=ROW_IMG_OFF[nm]))
    for k, p in (("A", "A"), ("B", "B"), ("Clear", "Clear"), ("Preset", "Preset Key")):
        x, y, _, _ = lens(k, "buttons")
        bx, by, bw, bh = touch_box(x - 3 if k == "Preset" else x, y, 48, 48)      # the PRESET row starts just right of it
        wg.append(dict(kind="button", param=p, x=bx, y=by, cw=bw, ch=bh, on="clear_%dx%d.png" % (bw, bh),
                       off="clear_%dx%d.png" % (bw, bh), tag="pedal key"))
    for led, p in (("sync_Trem", "Trem Sync"), ("sync_Lfo", "LFO Sync")):
        x, y, _, _ = lens(led)
        x += -2 if led == "sync_Trem" else 2        # the two lamps are 42 px apart: keep the touch boxes' overlap under 4
        bx, by, bw, bh = touch_box(x, y + 10, 48, 56)
        wg.append(dict(kind="button", param=p, x=bx, y=by, cw=bw, ch=bh, on="clear_%dx%d.png" % (bw, bh),
                       off="clear_%dx%d.png" % (bw, bh), tag="pedal toggle"))
    for k, p in (("Bypass", "Engage"), ("Trigger", "Trigger"), ("Tap", "Tap")):
        x, y, w, h = fs_box(k)
        wg.append(dict(kind="button", param=p, x=x, y=y, cw=w, ch=h, on="clear_%dx%d.png" % (w, h), off="clear_%dx%d.png" % (w, h),
                       tag="footswitch"))
    return wg


GROUPS = {"flow": ("Flow Lamps", "buttons", ["A", "B"], 21),
          "steps": ("Step Lamps", "leds", ["flow_0", "flow_1", "flow_2", "flow_3"], 13)}
GROUP_PAD = {"flow": 8, "steps": 7}
ROW_IMG_OFF = {}


def row_box(nm):
    """The PRESET / TRIGGER MODE touch row: from just right of its button (PRESET; the button is its own key) or from its
    button (TRIGGER MODE: the button is part of the row) to the last lamp, lamps and their words."""
    leds = ["%s_%d" % (nm, i) for i in range(4)]
    x0, y0, w, h = group_box(leds, "leds", 10)
    bx, by, br, _ = lens("Preset" if nm == "preset" else "TrigMode", "buttons")
    if nm == "preset":
        left = int(round(bx + 18))            # clear of the key's 48 px box; the first lamp's faint halo is trimmed
    else:
        left = min(int(round(bx - br - 8)), x0)
    top = int(round(by - 22))
    right = x0 + w + 2
    bottom = top + 54
    ROW_IMG_OFF[nm] = (x0 - left, y0 - top, w, h)
    return left, top, right - left, bottom - top


def row_strip(nm):
    """The row's lamps as a film strip the size of the row: frame k lights lamp k-1 (PRESET: 0 = Live) or lamp k
    (TRIGGER MODE: 4 = Moment, none lit)."""
    left, top, w, h = row_box(nm)
    ox, oy, gw, gh = ROW_IMG_OFF[nm]
    leds = ["%s_%d" % (nm, i) for i in range(4)]
    if nm == "preset":
        lv = lambda f: [1 if i == f - 1 else 0 for i in range(4)]
    else:
        lv = lambda f: [1 if i == f else 0 for i in range(4)]
    g, (gx, gy, _, _) = group_strip(leds, 5, lv, LED_ORANGE, "leds", 10)
    strip = Image.new("RGBA", (w, h * 5), (0, 0, 0, 0))
    for f in range(5):
        strip.alpha_composite(g.crop((max(0, -ox), f * gh, gw, (f + 1) * gh)), (max(0, ox), f * h + oy))
    return strip


# ------------------------------------------------------------------------------------------------------------------
# The pages
# ------------------------------------------------------------------------------------------------------------------
MORE_CARD = [("H", "TIDEZ"),
             ("T", "Stereo tremolo; an LFO flows"),
             ("T", "its knobs between two ends."),
             ("G", ""),
             ("H2", "ON THE PEDAL"),
             ("R", ("A / B", "tap: hear that end")),
             ("R", ("CLEAR", "A = B = what you hear")),
             ("R", ("TRIGGER", "start / stop the flow")),
             ("R", ("TAP", "tempo (Clock: Tap)")),
             ("R", ("LAMPS", "lit = that knob flows")),
             ("G", ""),
             ("H2", "SAVE AN END"),
             ("T", "Set the knobs, FLOW page:"),
             ("T", "SAVE A, change, SAVE B."),
             ("G", ""),
             ("H2", "THIS PAGE"),
             ("R", ("PHASE", "180 = ping pong")),
             ("R", ("TYPE", "VCA, opto, harmonic")),
             ("R", ("EXP DEST", "where EXP OUT goes")),
             ("R", ("CLOCK", "MPC tempo or TAP"))]
CARD_BOX = (PX + PW - 264, PY + 12, 252, PH - 24)


def card_print(p, lines):
    x0, y0, cw, ch = CARD_BOX
    y = y0 + 30
    for kind, t in lines:
        if kind == "H":
            p.text((x0 + 18, y), t, 22, NAVY_DEEP, track=2.0, anchor="lm", path=FONT_ARCHIVO)
            y += 30
        elif kind == "H2":
            p.text((x0 + 18, y), t, 15, ORANGE_DEEP, track=1.6, anchor="lm", path=FONT_ARCHIVO)
            y += 25
        elif kind == "R":
            a, b = t
            p.text((x0 + 18, y), a, 15, NAVY_DEEP, track=0.5, anchor="lm", path=FONT_SEMI)
            p.text((x0 + 92, y), b, 15, NAVY_DEEP, track=0.2, anchor="lm", path=FONT_MED)
            y += 22
        elif kind == "T":
            p.text((x0 + 18, y), t, 15, NAVY_DEEP, track=0.2, anchor="lm", path=FONT_MED)
            y += 22
        else:
            y += 8


def desk():
    """Behind everything: the butcher-block desk, lit like the pedal (render_pedal.py --desk)."""
    im = Image.open(os.path.join(CHASSIS, "desk.png")).convert("RGBA")
    if im.size != (W, HT):
        raise ValueError("tools/chassis/desk.png must be %dx%d" % (W, HT))
    return im


def lay_panel(im, pan, x, y):
    """Lay the deck on the desk: a tight contact shadow and a wider soft one, thrown right and down like the pedal's."""
    a = pan.getchannel("A")
    for dx, dy, blur, alpha in ((2, 3, 2.5, 150), (7, 10, 13, 115)):
        sh = Image.new("RGBA", im.size, (0, 0, 0, 0))
        sh.paste((18, 10, 4, alpha), (x + dx, y + dy), a)
        im.alpha_composite(sh.filter(ImageFilter.GaussianBlur(blur)))
    im.alpha_composite(pan, (x, y))


def draw_page(key):
    plate = Image.open(os.path.join(CHASSIS, "pedal.png")).convert("RGBA")
    if plate.size != (W, HT):
        raise ValueError("tools/chassis/pedal.png must be %dx%d" % (W, HT))
    im = desk()
    im.alpha_composite(plate)                    # before the deck: its shadow must not dim the deck's labels
    lay_panel(im, deck_panel(PW, PH), PX, PY)
    sc = screw(14)
    for sx, sy in ((PX + 20, PY + 20), (PX + PW - 20, PY + 20), (PX + 20, PY + PH - 20), (PX + PW - 20, PY + PH - 20)):
        im.alpha_composite(sc, (sx - 7, sy - 7))
    deck = deck_widgets(key)
    p = Print(W, HT)
    for wd in deck:
        if wd["kind"] == "knob":
            vw = wd["cw"] - 12
            im.alpha_composite(value_slot(vw, VAL_H), (wd["x"] + 6, wd["y"] + wd["val_y"]))
        if wd["kind"] == "mini":
            im.alpha_composite(value_slot(96, VAL_H), (wd["x"] + 118, wd["y"] + 11))
            p.text((wd["x"] + 30, wd["y"] + 25), "STEPS", 14, INK, track=1.4, path=FONT_ARCHIVO)
            continue
        p.text((wd["x"] + wd["cw"] / 2, wd["y"] + wd["name_y"]), NAMES[wd["param"]], 15 if key.startswith("SEQ") else 16, INK,
               track=1.4, path=FONT_ARCHIVO)
    cw, xs, rows, ch, ks, name_y, val_y = geometry(key)
    ty = PY + 26 if not key.startswith("SEQ") else PY + 65
    for c, (title, col, _) in enumerate(PAGE_COLS[key]):
        p.text((xs[c] + cw / 2, ty), title, 15, col, track=1.8, path=FONT_SEMI)
    if key.startswith("SEQ"):
        first = 1 if key == "SEQ1" else 5
        p.text((DX0 + 24, PY + 29), "SEQUENCE", 24, INK, track=2.4, anchor="lm", path=FONT_ARCHIVO)
        p.text((DX0 + 26, PY + 48), "STEPS %d-%d   (LFO SHAPE: SEQ)" % (first, first + 3), 13, INK_DIM, track=1.2, anchor="lm")
    if key == "MORE":
        x0, y0, cwc, chc = CARD_BOX
        shc = Image.new("RGBA", (W, HT), (0, 0, 0, 0))
        ImageDraw.Draw(shc).rounded_rectangle([x0 + 3, y0 + 6, x0 + cwc + 3, y0 + chc + 6], radius=10, fill=(0, 0, 0, 150))
        im.alpha_composite(shc.filter(ImageFilter.GaussianBlur(5)))
        im.alpha_composite(notes_card(cwc, chc), (x0, y0))
        card_print(p, MORE_CARD)
    im.alpha_composite(p.flat())
    return im


def switch_img(param, on, cw, ch, val_y):
    """A deck switch cell: a footswitch or a mini toggle from above, its state in a value slot."""
    im = Image.new("RGBA", (cw, ch), (0, 0, 0, 0))
    if param in STOMPS:
        s = 78
        im.alpha_composite(stomp_img(s, param == "Trigger", on and param != "Trigger"), ((cw - s) // 2, 0))
    else:
        big = 64 * SS
        im.alpha_composite(downsample(toggle_disc(big, big / 2, 1 if on else -1), 64, 64), ((cw - 64) // 2, 6))
    vw = cw - 12
    im.alpha_composite(value_slot(vw, VAL_H), (6, val_y))
    p = Print(cw, ch)
    word = STATE[param][0 if on else 1]
    col = (LAMP_RED if param == "Engage" else ORANGE) if on and param != "Trigger" else INK_DIM
    p.text((cw / 2, val_y + VAL_H / 2), word, 17, col, track=1.4, path=FONT_SEMI)
    im.alpha_composite(p.flat())
    return im


def key_img(cw, ch, val_y):
    """A key cell (any press = the action): a grey button, the word PRESS in its slot."""
    im = Image.new("RGBA", (cw, ch), (0, 0, 0, 0))
    s = 60
    im.alpha_composite(key_button(s), ((cw - s) // 2, 6))
    im.alpha_composite(value_slot(cw - 12, VAL_H), (6, val_y))
    p = Print(cw, ch)
    p.text((cw / 2, val_y + VAL_H / 2), "PRESS", 17, INK_DIM, track=1.4, path=FONT_SEMI)
    im.alpha_composite(p.flat())
    return im


# ------------------------------------------------------------------------------------------------------------------
# TUI
# ------------------------------------------------------------------------------------------------------------------
FONT_NAME = "Titillium Web"


def label(kind, colour, height, just="horizontallyCentred verticallyCentred", style="SemiBold", text=None, handle="Data"):
    pairs = [("version", 1),
             ("textStyle", obj(("version", 1),
                               ("font", obj(("version", 1), ("name", FONT_NAME), ("style", style), ("height", float(height)))),
                               ("colour", colour), ("justification", just), ("case", "Original"))),
             ("type", kind), ("handleName", handle)]
    if text is not None:
        pairs.append(("text", text))
    return Obj(pairs)


def focus_child(w, h, accent=(255, 255, 255)):
    return entry("focus", "Focus", obj(("version", 1), ("backgroundColour", "18ffffff"), ("outlineColour", argb(accent)),
                                       ("backgroundInset", 2.0), ("outlineThickness", 1.0)),
                 "0 0 %d %d" % (w, h), "No", "Show", "WhenFocussed")


def acts(overlay, qlink=True, double_click=True):
    a = []
    if qlink:
        a.append(action("Mouse Down", "Q-Link", "Data", ""))
    if double_click:
        a.append(action("Double Click", "Show Overlay", "Data", overlay))
    a.append(action("Enter Pressed", "Show Overlay", "Data", overlay))
    return a


def overlay_of(p):
    return "menu overlay" if p in CHOICES else "knob overlay"


def cell_name(wd):
    k = wd["kind"]
    if k == "face":
        return "face_" + wd["strip"].split(".")[0]
    if k == "row":
        return "row_" + wd["strip"].split(".")[0]
    if k == "mini":
        return "mini_steps"
    return "deck_%s_%d_%d_%d" % (wd["strip"].split(".")[0], wd["cw"], wd["ch"], wd["val_y"])


def cell_def(wd):
    w, h = wd["cw"], wd["ch"]
    k = wd["kind"]
    if k == "face":
        children = [focus_child(w, h), entry("knob", "Knob", knob_filmstrip_data(wd["strip"], 127), "0 0 %d %d" % (w, h), "No", "Show", "Always")]
    elif k == "row":
        children = [focus_child(w, h), entry("lamps", "Knob", knob_filmstrip_data(wd["strip"], wd["frames"]), "0 0 %d %d" % (w, h),
                                             "No", "Show", "Always")]
    elif k == "mini":
        children = [focus_child(w, h),
                    entry("knob", "Knob", knob_filmstrip_data("knob_deck_48.png", 127), "64 1 48 48", "No", "Show", "Always"),
                    entry("value", "Label", label("Value", argb(VALUE), 22.0), "118 11 96 %d" % VAL_H, "No", "Show", "Always")]
    else:
        vw = w - 12
        children = [focus_child(w, h),
                    entry("knob", "Knob", knob_filmstrip_data(wd["strip"], 127), "%d %d %d %d" % (wd["kx"], wd["ky"], wd["size"], wd["size"]),
                          "No", "Show", "Always"),
                    entry("value", "Label", label("Value", argb(VALUE), 22.0), "6 %d %d %d" % (wd["val_y"] - 1, vw, VAL_H),
                          "No", "Show", "Always")]
    return component_definition(acts(overlay_of(wd["param"])), children, "00000000")


def lamp_data(wd):
    return obj(("version", 2), ("imageType", "FilmStrip"), ("colour", "0"), ("image", wd["strip"]),
               ("numFrames", wd["frames"]), ("handleName", "Data"))


def children_for(widgets, cell_defs):
    ch = []
    for wd in widgets:
        p = wd["param"]
        remap = [("Data", H(p))]
        bounds = "%d %d %d %d" % (wd["x"], wd["y"], wd["cw"], wd["ch"])
        k = wd["kind"]
        if k == "button":
            ch.append(entry("%s %s" % (p, wd["tag"]), "Button", button_data(wd["on"], wd["off"], 1, 1), bounds, "No", "Hide", "Always",
                            remap=remap))
        elif k == "lamp":
            ch.append(entry("%s %s" % (p, wd["strip"].split(".")[0]), "Image", lamp_data(wd), bounds, "No", "Hide", "Always", remap=remap))
        else:
            name = cell_name(wd)
            if name not in cell_defs:
                cell_defs[name] = cell_def(wd)
            ch.append(entry(p + (" pedal" if k in ("face", "row") else ""), name, obj(("version", 1), ("handleName", "Data")),
                            bounds, "Yes", "Hide", "Always", remap=remap))
    return ch


def column_rects(deck):
    rects = []
    for c in sorted({wd["col"] for wd in deck if wd["col"] >= 0}):
        boxes = [(wd["x"], wd["y"], wd["cw"], wd["ch"]) for wd in deck if wd["col"] == c]
        l = min(b[0] for b in boxes) - QPAD
        t = min(b[1] for b in boxes) - QPAD
        r = max(b[0] + b[2] for b in boxes) + QPAD
        btm = max(b[1] + b[3] for b in boxes) + QPAD
        rects.append("%d %d %d %d" % (l, t, r - l, btm - t))
    return rects


def build_tui():
    cell_defs = {}
    bgc = "ff0a1630"
    tabs = []
    fw = face_widgets()
    for name, fk, sub, key in PAGES:
        deck = deck_widgets(key)
        ch = children_for(fw + deck, cell_defs)
        tabs.append(obj(("version", 1), ("tabName", name), ("fnKeyIndex", fk), ("fnKeySubIndex", sub),
                        ("componentDefinition", component_definition([], ch, "ff5e4330", bg_image="bg_%s.png" % key.lower())),
                        ("qlinkBoundsData", column_rects(deck))))
    defs = list(cell_defs.items())
    defs.append(("knob overlay", overlay_component("KnobOverlay", knob_overlay_data(False), bgc)))
    defs.append(("menu overlay", overlay_component("MenuOverlay", menu_overlay_data(), bgc)))
    bdefs, bchildren, brects = bent_board.tui_page(bent_spec.SPEC, H)
    defs.extend(bdefs.items())
    tabs.append(obj(("version", 1), ("tabName", "BENT"), ("fnKeyIndex", 4), ("fnKeySubIndex", 0),
                    ("componentDefinition", component_definition([], bchildren, bgc, bg_image="bg_bent.png")),
                    ("qlinkBoundsData", brects)))
    replacements = []
    for n, chs in CHOICES.items():
        replacements.append(obj(("key", H(n)), ("value", list(chs))))
    for n in BOOLS:
        if n not in CHOICES:
            replacements.append(obj(("key", H(n)), ("value", ["Off", "On"])))
    page = obj(("version", 1),
               ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                            ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs]))),
               ("replacementStrings", replacements),
               ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("tabs", tabs))
    return obj(("pageData", page))


def build_qlinks():
    def qmap_cols(cols):
        """Column c of the 4 x 4 grid, read top to bottom (Q-Links 13, 9, 5, 1 for the first)."""
        m = {}
        for c, params in enumerate(cols):
            for r, p in enumerate(params):
                m[13 + c - 4 * r] = P[p]
        return Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17))

    entries = []
    for _, fk, sub, key in PAGES:
        entries.append(obj(("Tab", fk + 1), ("SubTab", sub + 1), ("Bank Direction", "Column"),
                           ("Q-Links", qmap_cols([c for _, _, c in PAGE_COLS[key]]))))
    entries.append(obj(("Tab", 5), ("SubTab", 1), ("Bank Direction", "Column"),
                       ("Q-Links", qmap_cols(bent_spec.qlink_columns(bent_spec.SPEC)))))
    prog = qmap_cols([["Trem Shape", "Trem Rate", "Trem Depth", "Volume"], ["LFO Shape", "LFO Rate", "Exp Out", "Trig Mode"],
                      ["Rate A", "Depth A", "Rate B", "Depth B"], ["Trigger", "Engage", "Phase", "Type"]])
    return obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("Screen Mode Q-Links", obj(("version", 4), ("map", entries))),
               ("Program Mode Q-Links", prog))


def check_params(params_json):
    with open(params_json, encoding="utf-8") as f:
        params = json.load(f)["params"]
    names = [p["name"] for p in params]
    if names != PARAMS:
        for i, (a, b) in enumerate(zip(names, PARAMS)):
            if a != b:
                sys.exit('make_skin: parameter %d is "%s", the skin expects "%s"' % (i, a, b))
        sys.exit("make_skin: the plugin has %d parameters, the skin expects %d" % (len(names), len(PARAMS)))
    for p in params:
        DEFAULTS[p["name"]] = float(p.get("default") or 0.0)
        DISPLAYS[p["name"]] = p.get("display", "")
        if p["name"] in MENU_PARAMS:
            if not p.get("choices"):
                sys.exit('make_skin: "%s" should list its choices in params.json' % p["name"])
            CHOICES[p["name"]] = list(p["choices"])


# ------------------------------------------------------------------------------------------------------------------
# Previews: the defaults the plugin reports (plus a lit demo of the flow)
# ------------------------------------------------------------------------------------------------------------------
DEMO_PLAIN = {"Flow Lamps": 7, "Step Lamps": 10, "Beat Lamp": 1, "Morph Lamps": 3, "Trem Sync": 1}


def frame(img, k, frames):
    hh = img.height // frames
    return img.crop((0, k * hh, img.width, (k + 1) * hh))


def norm_of(p, demo=True):
    if demo and p in DEMO_PLAIN:
        mx = {"Flow Lamps": 20, "Step Lamps": 12, "Beat Lamp": 1, "Morph Lamps": 7, "Trem Sync": 1}[p]
        return DEMO_PLAIN[p] / mx
    return DEFAULTS.get(p, 0.0)


def frame_of(p, frames, demo=True):
    return int(round(norm_of(p, demo) * (frames - 1)))


def render_preview(bg, widgets, assets, qrects=(), demo=True):
    im = bg.copy()
    d = ImageDraw.Draw(im, "RGBA")
    vf = font(FONT_SEMI, 22)
    for wd in widgets:
        p, k = wd["param"], wd["kind"]
        if k in ("face", "row", "lamp"):
            im.alpha_composite(frame(assets[wd["strip"]], frame_of(p, wd["frames"], demo), wd["frames"]), (wd["x"], wd["y"]))
        elif k in ("knob", "mini"):
            if k == "knob":
                im.alpha_composite(frame(assets[wd["strip"]], frame_of(p, 127), 127), (wd["x"] + wd["kx"], wd["y"] + wd["ky"]))
                cx, cy = wd["x"] + wd["cw"] / 2.0, wd["y"] + wd["val_y"] + VAL_H / 2.0
            else:
                im.alpha_composite(frame(assets["knob_deck_48.png"], frame_of(p, 127), 127), (wd["x"] + 64, wd["y"] + 1))
                cx, cy = wd["x"] + 118 + 48, wd["y"] + 11 + VAL_H / 2.0
            txt = DISPLAYS.get(p, "")
            tracked(d, (cx, cy), txt, vf, rgba(VALUE), track=0.3)
        else:
            im.alpha_composite(assets[wd["on"] if norm_of(p, demo) >= 0.5 else wd["off"]], (wd["x"], wd["y"]))
    for qr in qrects:
        x, y, w, h = map(int, qr.split())
        d.rounded_rectangle([x, y, x + w, y + h], radius=10, outline=(255, 162, 26, 255), width=3)
    return im


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("params")
    ap.add_argument("out")
    ap.add_argument("--preview")
    a = ap.parse_args()
    check_params(a.params)
    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    os.makedirs(a.out)
    assets = {}

    def save(name, im):
        assets[name] = im
        im.save(os.path.join(a.out, name), optimize=True)

    # the pedal
    for k in FACE_KNOBS:
        save("face_%s.png" % k.lower(), face_pointer_strip(k))
    for bit, k in enumerate(("Rate", "Depth", "Exp")):
        x, y, r, ry = lens("k_" + k)
        st, box = single_led_strip("k_" + k, LED_ORANGE)
        lit = st.crop((0, box[3], box[2], 2 * box[3]))
        strip = Image.new("RGBA", (box[2], box[3] * 8), (0, 0, 0, 0))
        for f in range(8):
            if (f >> bit) & 1:
                strip.paste(lit, (0, f * box[3]))
        save("led_morph_%s.png" % k.lower(), strip)
    save("grp_flow.png", group_strip(["A", "B"], 21, flow_levels, LED_ORANGE, "buttons", GROUP_PAD["flow"])[0])
    save("grp_steps.png", group_strip(["flow_0", "flow_1", "flow_2", "flow_3"], 13, step_levels, LED_RED, "leds", GROUP_PAD["steps"])[0])
    for nm in ("preset", "trig"):
        save("grp_%s.png" % nm, row_strip(nm))
    for led in ("sync_Trem", "sync_Lfo", "lamp_Bypass", "lamp_Tap"):
        save("led_%s.png" % led.lower(), single_led_strip(led, LAMP_RED if led.startswith("lamp") else LED_RED)[0])
    for wd in face_widgets():
        if wd["kind"] == "button" and wd["on"] not in assets:
            save(wd["on"], Image.new("RGBA", (wd["cw"], wd["ch"]), (0, 0, 0, 0)))
    # the deck
    for size in (66, 58, 48):
        save("knob_deck_%d.png" % size, deck_knob_strip(size))
    for key in PAGE_COLS:
        for wd in deck_widgets(key):
            if wd["kind"] != "button":
                continue
            if wd["tag"] == "key":
                if wd["on"] not in assets:
                    save(wd["on"], key_img(wd["cw"], wd["ch"], wd["val_y"]))
            elif ("deck_%s_on.png" % slug(wd["param"])) not in assets:
                save(wd["on"], switch_img(wd["param"], True, wd["cw"], wd["ch"], wd["val_y"]))
                save(wd["off"], switch_img(wd["param"], False, wd["cw"], wd["ch"], wd["val_y"]))
    bgs = {}
    for name, fk, sub, key in PAGES:
        bgs[key] = draw_page(key)
        bgs[key].convert("RGB").save(os.path.join(a.out, "bg_%s.png" % key.lower()), optimize=True)
    bg_bent = bent_board.render_page(bent_spec.SPEC)
    bg_bent.save(os.path.join(a.out, "bg_bent.png"), optimize=True)
    for n, im in bent_board.make_assets(bent_spec.SPEC).items():
        save(n, im)
    with open(os.path.join(a.out, "TUI.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(build_tui()) + "\n")
    with open(os.path.join(a.out, "Q-Links.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(build_qlinks()) + "\n")
    if a.preview:
        os.makedirs(a.preview, exist_ok=True)
        fw = face_widgets()
        for name, fk, sub, key in PAGES:
            deck = deck_widgets(key)
            render_preview(bgs[key], fw + deck, assets, column_rects(deck)).convert("RGB").save(
                os.path.join(a.preview, "Tidez - %s.png" % name))
        render_preview(bgs["PEDAL"], fw + deck_widgets("PEDAL"), assets, demo=False).convert("RGB").save(
            os.path.join(a.preview, "Tidez - PEDAL (clean).png"))
        bent_board.page_with_widgets(bg_bent, bent_spec.SPEC, assets, bent_spec.DEMO).convert("RGB").save(
            os.path.join(a.preview, "Tidez - BENT.png"))
    total = sum(os.path.getsize(os.path.join(a.out, n)) for n in os.listdir(a.out))
    print("make_skin: %d files, %.1f KB" % (len(os.listdir(a.out)), total / 1024))


if __name__ == "__main__":
    main()
