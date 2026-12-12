#!/usr/bin/env python3
"""
Generates the sprite sheets in ../assets from scratch with simple vector-style drawing.

  assets/toaster.png   10 wing frames side by side
  assets/toast.png     21 toast doneness levels side by side (0 pale ... 20 charred)
  assets/moon.png      moon with a soft glow
  assets/cloud.png     4 cloud shapes side by side
  assets/stormcloud.png  4 dark cloud shapes side by side

Requires Pillow and NumPy.
"""
import math
import os
import random

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

SS = 4                      # supersampling factor
C30 = math.cos(math.radians(30))
FRAMES = 10
LEVELS = 21

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', 'assets')


def hexc(h, a=255):
    h = h.lstrip('#')
    return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16), a)


def mix(c0, c1, t):
    return tuple(int(round(c0[i] + (c1[i] - c0[i]) * t)) for i in range(len(c0)))


def shade(c, k):
    return tuple(max(0, min(255, int(round(c[i] * k)))) for i in range(3)) + (c[3] if len(c) > 3 else 255,)


class Canvas:
    def __init__(self, w, h, ox, oy):
        self.w, self.h = w * SS, h * SS
        self.ox, self.oy = ox, oy
        self.img = Image.new('RGBA', (self.w, self.h), (0, 0, 0, 0))

    # isometric projection of model space onto the canvas (in supersampled pixels)
    def P(self, X, Y, Z, lift=0.0):
        sx = (X - Y) * C30
        sy = (X + Y) * 0.5 - (Z + lift)
        return ((sx + self.ox) * SS, (sy + self.oy) * SS)

    def poly(self, pts, fill, width=0, outline=None):
        xs = [p[0] for p in pts]
        ys = [p[1] for p in pts]
        x0, y0 = max(0, int(min(xs)) - 2), max(0, int(min(ys)) - 2)
        x1, y1 = min(self.w, int(max(xs)) + 3), min(self.h, int(max(ys)) + 3)
        if x1 <= x0 or y1 <= y0:
            return
        mask = Image.new('L', (x1 - x0, y1 - y0), 0)
        ImageDraw.Draw(mask).polygon([(p[0] - x0, p[1] - y0) for p in pts], fill=255)
        if callable(fill):
            layer = fill(x0, y0, x1 - x0, y1 - y0)
        else:
            layer = Image.new('RGBA', (x1 - x0, y1 - y0), fill)
        a = np.array(layer.getchannel('A'), dtype=np.float32) * (np.array(mask, dtype=np.float32) / 255.0)
        layer.putalpha(Image.fromarray(a.astype(np.uint8)))
        tmp = Image.new('RGBA', self.img.size, (0, 0, 0, 0))
        tmp.paste(layer, (x0, y0))
        self.img = Image.alpha_composite(self.img, tmp)
        if outline is not None and width > 0:
            self.line(pts + [pts[0]], outline, width)

    def line(self, pts, color, width):
        tmp = Image.new('RGBA', self.img.size, (0, 0, 0, 0))
        d = ImageDraw.Draw(tmp)
        d.line(pts, fill=color, width=max(1, int(round(width * SS))), joint='curve')
        r = width * SS / 2.0
        for p in (pts[0], pts[-1]):
            d.ellipse([p[0] - r, p[1] - r, p[0] + r, p[1] + r], fill=color)
        self.img = Image.alpha_composite(self.img, tmp)

    def gradient(self, p0, p1, stops):
        """Linear gradient between two canvas points."""
        def make(x0, y0, w, h):
            gx, gy = np.meshgrid(np.arange(x0, x0 + w), np.arange(y0, y0 + h))
            dx, dy = p1[0] - p0[0], p1[1] - p0[1]
            t = ((gx - p0[0]) * dx + (gy - p0[1]) * dy) / max(1e-6, dx * dx + dy * dy)
            t = np.clip(t, 0, 1)
            out = np.zeros((h, w, 4), np.float32)
            ts = [s[0] for s in stops]
            for ch in range(4):
                vals = [s[1][ch] if len(s[1]) > ch else 255 for s in stops]
                out[..., ch] = np.interp(t, ts, vals)
            return Image.fromarray(out.astype(np.uint8), 'RGBA')
        return make

    def finish(self):
        return self.img.resize((self.w // SS, self.h // SS), Image.LANCZOS)


# ---- toaster ---------------------------------------------------------------

LX, WY, H = 50.0, 62.0, 42.0     # body depth (X), length (Y), height (Z)
BASE = 0.0                       # the body sits directly on its bottom edge
RAD = 15.0                       # rounding of the top edges

BLACK = hexc('#1c1a19')
CHROME_WARM = (240, 225, 190)


def chrome(nx, nz):
    """Colour of polished metal for a surface normal in the X-Z plane (camera at +X +Y +Z)."""
    n = np.array([nx, 0.0, nz])
    v = np.array([1.0, 1.0, 1.0]) / math.sqrt(3)
    r = 2 * np.dot(n, v) * n - v
    rz = r[2]
    if rz > 0.1:
        t = min(1.0, (rz - 0.1) / 0.9) ** 0.8
        col = mix((250, 252, 252), (118, 160, 196), t)
    elif rz > -0.08:
        col = (255, 255, 255)
    else:
        t = min(1.0, (-0.08 - rz) / 0.6)
        col = mix((212, 178, 132), (48, 33, 24), t)
    w = np.array([0.55, 0.45, 0.7])
    w = w / np.linalg.norm(w)
    spec = max(0.0, float(np.dot(r, w))) ** 30
    col = mix(col, (255, 255, 255), min(1.0, spec * 0.9))
    col = mix(col, CHROME_WARM, 0.16)
    return tuple(int(c) for c in col) + (255,)


def profile(x0, x1, z0, z1, rad, steps=9):
    """Outline of a dome-topped section in the X-Z plane, far side to near side, with normals."""
    pts = [(x0, z0, -1.0, 0.0), (x0, z1 - rad, -1.0, 0.0)]
    for i in range(1, steps + 1):
        a = math.pi - (math.pi / 2) * i / steps
        pts.append((x0 + rad + rad * math.cos(a), z1 - rad + rad * math.sin(a), math.cos(a), math.sin(a)))
    pts.append((x1 - rad, z1, 0.0, 1.0))
    for i in range(1, steps + 1):
        a = (math.pi / 2) * (1 - i / steps)
        pts.append((x1 - rad + rad * math.cos(a), z1 - rad + rad * math.sin(a), math.cos(a), math.sin(a)))
    pts.append((x1, z0, 1.0, 0.0))
    return pts


def draw_body(cv, lift):
    P = lambda X, Y, Z: cv.P(X, Y, Z, lift)

    # rounded body: strips along the length, painted from the far side to the near side
    prof = profile(0.0, LX, BASE, H, RAD)
    for (xa, za, nxa, nza), (xb, zb, nxb, nzb) in zip(prof, prof[1:]):
        nx, nz = (nxa + nxb) / 2, (nza + nzb) / 2
        norm = math.hypot(nx, nz) or 1.0
        col = chrome(nx / norm, nz / norm)
        quad = [P(xa, 0, za), P(xa, WY, za), P(xb, WY, zb), P(xb, 0, zb)]
        if nx / norm > 0.9:
            # the flat near side reflects the room: sky above, a bright horizon, a warm floor below
            top_z, bot_z = max(za, zb), min(za, zb)
            cv.poly(quad, cv.gradient(P(xa, 0, top_z), P(xa, 0, bot_z), [
                (0.0, hexc('#eef3f5')), (0.3, hexc('#c9d8e2')), (0.5, hexc('#ffffff')),
                (0.62, hexc('#efe3cc')), (0.85, hexc('#b99a74')), (1.0, hexc('#76593f'))]))
        else:
            cv.poly(quad, cv.gradient(P(xa, 0, za), P(xa, WY, za), [(0, shade(col, 0.92)), (0.6, col), (1, shade(col, 1.04))]))

    # slots on the flat top
    for x0 in (RAD + 1.0, LX - RAD - 7.0):
        pts = []
        y0, y1, w = 8.0, 54.0, 6.0
        for i in range(9):
            a = math.pi + math.pi * i / 8
            pts.append(P(x0 + w / 2 + (w / 2) * math.cos(a), y0 + (w / 2) * math.sin(a) * 0.9 + w * 0.45, H))
        for i in range(9):
            a = math.pi * i / 8
            pts.append(P(x0 + w / 2 + (w / 2) * math.cos(a), y1 + (w / 2) * math.sin(a) * 0.9 - w * 0.45, H))
        cv.poly(pts, hexc('#1b130f'), 0.9, hexc('#fdfdfb', 230))
        inner = [P(x0 + 1.4, y0 + 3, H), P(x0 + w - 1.4, y0 + 3, H), P(x0 + w - 1.4, y1 - 3, H), P(x0 + 1.4, y1 - 3, H)]
        cv.poly(inner, cv.gradient(P(x0, y0, H), P(x0, y1, H), [(0, hexc('#b8431b')), (0.5, hexc('#ff9a3c')), (1, hexc('#a63a18'))]))

    # end face
    outline = profile(0.0, LX, BASE, H, RAD)
    face = [P(x, WY, z) for x, z, _, _ in outline]
    cv.poly(face, cv.gradient(P(0, WY, H), P(LX, WY, BASE), [(0, hexc('#f1ead6')), (0.45, hexc('#cfc8b6')), (1, hexc('#8f8a80'))]),
            1.0, hexc('#7d786e'))
    panel = profile(5.0, LX - 5.0, BASE + 5.0, H - 4.0, RAD - 4.0)
    cv.poly([P(x, WY, z) for x, z, _, _ in panel],
            cv.gradient(P(0, WY, H - 4), P(0, WY, BASE + 5), [(0, hexc('#e9e4d6')), (0.5, hexc('#bdb7a8')), (1, hexc('#d6b98c'))]),
            0.9, hexc('#6d685f'))
    # lever slot and bakelite knob
    cv.poly([P(LX / 2 - 1.3, WY, 17), P(LX / 2 + 1.3, WY, 17), P(LX / 2 + 1.3, WY, 28), P(LX / 2 - 1.3, WY, 28)], hexc('#15110f'))
    kz = 20.0
    knob = [P(LX / 2 + 5.2 * math.cos(a), WY + 1.5, kz + 3.6 * math.sin(a)) for a in np.linspace(0, 2 * math.pi, 24)]
    cv.poly(knob, cv.gradient(P(LX / 2, WY, kz + 4), P(LX / 2, WY, kz - 4), [(0, hexc('#5d5651')), (0.45, hexc('#26211e')), (1, BLACK)]),
            0.7, hexc('#0d0b0a'))
    cv.poly([P(LX / 2 - 2.6 + 1.5 * math.cos(a), WY + 1.6, kz + 1.8 + 0.9 * math.sin(a)) for a in np.linspace(0, 2 * math.pi, 12)],
            (255, 255, 255, 150))
    # polished edge of the end face
    cv.line([P(x, WY, z) for x, z, _, _ in outline[1:-1]], hexc('#ffffff', 220), 1.1)


FEATHER_LEN = [30, 38, 44, 48, 50, 47, 42, 36, 29]
FEATHER_TINT = [0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8]


def draw_wing(cv, near, phi, lift):
    P = lambda X, Y, Z: cv.P(X, Y, Z, lift)
    dirx = 1.0 if near else -1.0
    x0 = LX - 3.0 if near else 3.0
    yc, zc = WY * 0.48, BASE + (H - BASE) * 0.58
    cphi, sphi = math.cos(phi), math.sin(phi)

    def to3(t, y):
        return P(x0 + dirx * cphi * t, y, zc + sphi * t)

    n = len(FEATHER_LEN)
    dark = 0.9 if not near else 1.0
    delta = 0.42
    ex, ey = math.cos(delta), -math.sin(delta)     # unit direction in (t, y)
    nx, ny = math.sin(delta), math.cos(delta)
    for i in reversed(range(n)):
        u = 13.0 - 26.0 * i / (n - 1)
        l = FEATHER_LEN[i]
        w = 10.0
        rx, ry = 0.0, yc + u

        def pt(a, b):
            return to3(rx + ex * l * a + nx * w * b, ry + ey * l * a + ny * w * b)

        outline = [pt(0, -0.35), pt(0.25, -0.46), pt(0.6, -0.5), pt(0.88, -0.3), pt(1.0, 0.0),
                   pt(0.88, 0.3), pt(0.6, 0.5), pt(0.25, 0.46), pt(0, 0.35)]
        base = hexc('#fffaf0')
        tip = mix(hexc('#cfe8e2'), hexc('#9ccfc3'), FEATHER_TINT[i])
        p_root, p_tip = pt(0, 0), pt(1.0, 0)
        cv.poly(outline, cv.gradient(p_root, p_tip, [(0, shade(base, dark)), (0.55, shade(base, dark * 0.98)), (1, shade(tip, dark))]),
                0.7, shade(hexc('#9fadb4'), dark))
        cv.line([pt(0.05, 0), pt(0.95, 0)], shade(hexc('#c7d1d6'), dark), 0.6)
    # covert patch at the shoulder
    cover = []
    for a in np.linspace(0, 2 * math.pi, 26):
        t = 4.0 + 6.0 * math.cos(a)
        y = yc + 9.0 * math.sin(a)
        cover.append(to3(max(0.0, t), y))
    cv.poly(cover, cv.gradient(to3(0, yc), to3(18, yc), [(0, shade(hexc('#f2ece0'), dark)), (1, shade(hexc('#fffdf6'), dark))]),
            0.7, shade(hexc('#b4c0c6'), dark))


# Wing angles per frame. The values skip +-45 degrees, where a wing is edge-on to the camera.
PHI_DEG = [8, 28, 62, 66, 60, 28, 4, -26, -62, -58]


def toaster_frame(k):
    ang = 2 * math.pi * k / FRAMES
    phi = math.radians(PHI_DEG[k])
    lift = 1.8 * math.sin(ang + math.pi)      # body rises a little on the down stroke
    cv = Canvas(260, 230, 135, 150)
    draw_wing(cv, False, phi, lift)
    draw_body(cv, lift)
    draw_wing(cv, True, phi, lift)
    return cv.finish()


def build_toaster():
    frames = [toaster_frame(k) for k in range(FRAMES)]
    boxes = [f.getchannel('A').point(lambda v: 255 if v > 8 else 0).getbbox() for f in frames]
    x0 = min(b[0] for b in boxes); y0 = min(b[1] for b in boxes)
    x1 = max(b[2] for b in boxes); y1 = max(b[3] for b in boxes)
    w, h = x1 - x0, y1 - y0
    sheet = Image.new('RGBA', (w * FRAMES, h), (0, 0, 0, 0))
    for i, f in enumerate(frames):
        sheet.paste(f.crop((x0, y0, x1, y1)), (i * w, 0))
    return sheet


# ---- toast -----------------------------------------------------------------

def bread_outline():
    ctrl = [(-1, -0.85), (-0.82, -1), (0.82, -1), (1, -0.85), (1, 0.55), (1.12, 0.75), (1.0, 0.98),
            (0.55, 1.12), (0, 1.0), (-0.55, 1.12), (-1.0, 0.98), (-1.12, 0.75), (-1, 0.55)]
    pts = ctrl
    for _ in range(3):
        nxt = []
        for i in range(len(pts)):
            a, b = pts[i], pts[(i + 1) % len(pts)]
            nxt.append((0.75 * a[0] + 0.25 * b[0], 0.75 * a[1] + 0.25 * b[1]))
            nxt.append((0.25 * a[0] + 0.75 * b[0], 0.25 * a[1] + 0.75 * b[1]))
        pts = nxt
    return pts


CRUMB_STOPS = [(0.0, (251, 241, 214)), (0.25, (240, 206, 134)), (0.5, (214, 152, 66)),
               (0.75, (148, 86, 36)), (1.0, (46, 34, 28))]


def crumb_color(d):
    for (t0, c0), (t1, c1) in zip(CRUMB_STOPS, CRUMB_STOPS[1:]):
        if d <= t1:
            return mix(c0, c1, (d - t0) / (t1 - t0))
    return CRUMB_STOPS[-1][1]


def toast_frame(level, rng_seed=11):
    d = level / (LEVELS - 1)
    crumb = crumb_color(d)
    crust = mix(shade(crumb + (255,), 0.74)[:3], (206, 148, 78), 0.4 * (1 - d))
    crust = tuple(max(c, m) for c, m in zip(crust, (40, 30, 24)))
    cv = Canvas(130, 100, 62, 38)
    outline = bread_outline()
    size, T = 27.0, 4.5

    def world(u, v, z):
        return cv.P(30 + u * size, 30 + v * size, z)

    # sides: stack the outline from the bottom up
    steps = int(T * SS)
    for s in range(steps):
        z = T * s / steps
        col = mix(shade(crust + (255,), 0.62)[:3], shade(crust + (255,), 0.9)[:3], s / max(1, steps - 1)) + (255,)
        cv.poly([world(u, v, z) for u, v in outline], col)
    top = [world(u, v, T) for u, v in outline]
    cv.poly(top, crust + (255,))
    # crumb face with light texture
    inset = [(u * 0.84, v * 0.84 + 0.02) for u, v in outline]
    pts = [world(u, v, T) for u, v in inset]
    rng = np.random.RandomState(rng_seed)

    def tex(x0, y0, w, h):
        noise = rng.normal(0, 1, (h, w)).astype(np.float32)
        k = 3
        pad = np.pad(noise, k, mode='edge')
        sm = sum(pad[i:i + h, j:j + w] for i in range(2 * k + 1) for j in range(2 * k + 1)) / ((2 * k + 1) ** 2)
        gx, gy = np.meshgrid(np.arange(x0, x0 + w), np.arange(y0, y0 + h))
        light = 1.0 + 0.07 * (1.0 - (gx / cv.w + gy / cv.h))
        out = np.zeros((h, w, 4), np.float32)
        factor = (light + sm * 0.22 + noise * 0.025)
        for c in range(3):
            out[..., c] = np.clip(crumb[c] * factor, 0, 255)
        out[..., 3] = 255
        return Image.fromarray(out.astype(np.uint8), 'RGBA')

    cv.poly(pts, tex)
    # pores
    for _ in range(46):
        u, v = rng.uniform(-0.7, 0.7), rng.uniform(-0.65, 0.7)
        x, y = world(u, v, T)
        r = rng.uniform(0.5, 1.1) * SS
        cv.poly([(x + r * math.cos(a), y + r * 0.55 * math.sin(a)) for a in np.linspace(0, 2 * math.pi, 8)],
                shade(crumb + (255,), 0.82)[:3] + (150,))
    return cv.finish()


def build_toast():
    frames = [toast_frame(i) for i in range(LEVELS)]
    boxes = [f.getchannel('A').point(lambda v: 255 if v > 8 else 0).getbbox() for f in frames]
    x0 = min(b[0] for b in boxes); y0 = min(b[1] for b in boxes)
    x1 = max(b[2] for b in boxes); y1 = max(b[3] for b in boxes)
    w, h = x1 - x0, y1 - y0
    sheet = Image.new('RGBA', (w * LEVELS, h), (0, 0, 0, 0))
    for i, f in enumerate(frames):
        sheet.paste(f.crop((x0, y0, x1, y1)), (i * w, 0))
    return sheet


# ---- backgrounds -----------------------------------------------------------

MOON_SIZE = 220
CLOUD_W, CLOUD_H, CLOUD_VARIANTS = 300, 140, 4


def build_moon():
    n = MOON_SIZE * SS
    c = n / 2.0
    yy, xx = np.mgrid[0:n, 0:n].astype(np.float32)
    dist = np.sqrt((xx - c) ** 2 + (yy - c) ** 2)
    r_moon = 58.0 * SS
    out = np.zeros((n, n, 4), np.float32)

    # soft halo
    halo = np.clip(1.0 - (dist - r_moon) / (c - r_moon), 0, 1) ** 2.2
    out[..., 0], out[..., 1], out[..., 2] = 225, 232, 255
    out[..., 3] = halo * 120

    # disc with light from the upper left
    lx, ly = c - 0.35 * r_moon, c - 0.4 * r_moon
    k = np.clip(np.sqrt((xx - lx) ** 2 + (yy - ly) ** 2) / (1.6 * r_moon), 0, 1)
    disc = np.zeros((n, n, 3), np.float32)
    for ch, (a, b) in enumerate(((253, 208), (251, 202), (238, 178))):
        disc[..., ch] = a + (b - a) * k
    inside = np.clip((r_moon - dist) / (1.5 * SS), 0, 1)

    # maria and craters
    rng = random.Random(5)
    layer = Image.new('L', (n, n), 0)
    d = ImageDraw.Draw(layer)
    for _ in range(9):
        a = rng.uniform(0, 2 * math.pi)
        rr = rng.uniform(0, 0.62) * r_moon
        px, py = c + rr * math.cos(a), c + rr * math.sin(a)
        w, h = rng.uniform(8, 20) * SS, rng.uniform(6, 15) * SS
        d.ellipse([px - w, py - h, px + w, py + h], fill=rng.randint(40, 70))
    layer = layer.filter(ImageFilter.GaussianBlur(5 * SS))
    mare = np.array(layer, np.float32) / 255.0
    for ch, tint in enumerate((150, 150, 148)):
        disc[..., ch] = disc[..., ch] * (1 - mare) + tint * mare

    crat = Image.new('L', (n, n), 0)
    d = ImageDraw.Draw(crat)
    rim = Image.new('L', (n, n), 0)
    dr = ImageDraw.Draw(rim)
    for _ in range(11):
        a = rng.uniform(0, 2 * math.pi)
        rr = rng.uniform(0.05, 0.8) * r_moon
        px, py = c + rr * math.cos(a), c + rr * math.sin(a)
        s = rng.uniform(2.5, 6.5) * SS
        d.ellipse([px - s, py - s, px + s, py + s], fill=90)
        dr.ellipse([px - s + 0.8 * SS, py - s + 0.8 * SS, px + s + 0.8 * SS, py + s + 0.8 * SS], fill=70)
    crat = np.array(crat.filter(ImageFilter.GaussianBlur(1.2 * SS)), np.float32) / 255.0
    rim = np.array(rim.filter(ImageFilter.GaussianBlur(1.2 * SS)), np.float32) / 255.0
    for ch in range(3):
        disc[..., ch] = disc[..., ch] * (1 - 0.5 * crat) + 255 * 0.25 * np.clip(rim - crat, 0, 1)
        disc[..., ch] = np.clip(disc[..., ch], 0, 255)

    for ch in range(3):
        out[..., ch] = out[..., ch] * (1 - inside) + disc[..., ch] * inside
    out[..., 3] = np.maximum(out[..., 3], inside * 255)
    img = Image.fromarray(np.clip(out, 0, 255).astype(np.uint8), 'RGBA')
    return img.resize((MOON_SIZE, MOON_SIZE), Image.LANCZOS)


def cloud_variant(seed, top_rgb=(255, 255, 255), bottom_rgb=(190, 210, 236)):
    W, H = CLOUD_W * SS, CLOUD_H * SS
    rng = random.Random(seed)
    mask = Image.new('L', (W, H), 0)
    d = ImageDraw.Draw(mask)
    base_y = CLOUD_H * 0.74
    count = rng.randint(7, 10)
    for i in range(count):
        t = i / (count - 1)
        cx = (0.14 + 0.72 * t) * CLOUD_W + rng.uniform(-6, 6)
        r = (20 + 30 * (1 - abs(t - 0.5) * 2) ** 0.8) * rng.uniform(0.85, 1.15)
        cy = base_y - r * rng.uniform(0.5, 0.95)
        d.ellipse([(cx - r) * SS, (cy - r) * SS, (cx + r) * SS, (cy + r) * SS], fill=255)
    for i in range(6):
        cx = (0.16 + 0.68 * i / 5) * CLOUD_W
        r = 17 * rng.uniform(0.9, 1.1)
        d.ellipse([(cx - r) * SS, (base_y - r * 0.9) * SS, (cx + r) * SS, (base_y + r * 0.7) * SS], fill=255)
    mask = mask.filter(ImageFilter.GaussianBlur(2.2 * SS))
    m = np.array(mask, np.float32) / 255.0
    ys = np.nonzero(m.max(axis=1) > 0.05)[0]
    top, bottom = ys.min(), ys.max()
    t = np.clip((np.arange(H, dtype=np.float32) - top) / max(1, bottom - top), 0, 1)[:, None]
    t = t * t * (3 - 2 * t)
    rgb = np.zeros((H, W, 3), np.float32)
    for ch in range(3):
        rgb[..., ch] = top_rgb[ch] + (bottom_rgb[ch] - top_rgb[ch]) * t
    # a soft darker underside
    out = np.dstack([rgb, m * 245])
    img = Image.fromarray(np.clip(out, 0, 255).astype(np.uint8), 'RGBA')
    return img.resize((CLOUD_W, CLOUD_H), Image.LANCZOS)


def build_clouds(top_rgb=(255, 255, 255), bottom_rgb=(190, 210, 236), seed=21):
    sheet = Image.new('RGBA', (CLOUD_W * CLOUD_VARIANTS, CLOUD_H), (0, 0, 0, 0))
    for i in range(CLOUD_VARIANTS):
        sheet.paste(cloud_variant(seed + i * 7, top_rgb, bottom_rgb), (i * CLOUD_W, 0))
    return sheet


FOG_W, FOG_H, FOG_VARIANTS = 480, 200, 4


def fog_variant(seed):
    """A soft, wide bank of fog: overlapping blurred ellipses with a little noise."""
    rnd = random.Random(seed)
    yy, xx = np.mgrid[0:FOG_H, 0:FOG_W].astype(np.float32)
    a = np.zeros((FOG_H, FOG_W), dtype=np.float32)
    for _ in range(7):
        cx = rnd.uniform(0.15, 0.85) * FOG_W
        cy = rnd.uniform(0.35, 0.65) * FOG_H
        rx = rnd.uniform(0.18, 0.34) * FOG_W
        ry = rnd.uniform(0.12, 0.26) * FOG_H
        d = ((xx - cx) / rx) ** 2 + ((yy - cy) / ry) ** 2
        a += np.exp(-d * 1.6) * rnd.uniform(0.3, 0.6)
    a = 1.0 - np.exp(-a * 1.4)
    noise = np.array(Image.effect_noise((FOG_W, FOG_H), 40).filter(ImageFilter.GaussianBlur(18)), dtype=np.float32) / 255.0
    env = np.clip(np.sin(np.pi * xx / (FOG_W - 1)), 0, 1) ** 0.8 * np.clip(np.sin(np.pi * yy / (FOG_H - 1)), 0, 1) ** 0.8
    a = np.clip(a * (0.75 + 0.5 * noise) * env, 0, 1) * 0.9
    img = np.zeros((FOG_H, FOG_W, 4), dtype=np.uint8)
    img[..., 0], img[..., 1], img[..., 2] = 205, 213, 224
    img[..., 3] = (a * 255).astype(np.uint8)
    return Image.fromarray(img, 'RGBA')


def build_fog():
    sheet = Image.new('RGBA', (FOG_W * FOG_VARIANTS, FOG_H), (0, 0, 0, 0))
    for i in range(FOG_VARIANTS):
        sheet.paste(fog_variant(91 + i), (i * FOG_W, 0))
    return sheet


BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]], dtype=np.float32) / 16.0


def mono_cell(cell):
    """1-bit black and white rendering of one sprite: ordered dither plus a white rim."""
    a = np.asarray(cell.convert('RGBA'), dtype=np.float32)
    lum = (0.30 * a[..., 0] + 0.59 * a[..., 1] + 0.11 * a[..., 2]) / 255.0
    mask = a[..., 3] >= 128
    h, w = lum.shape
    thr = np.tile(BAYER, (h // 4 + 1, w // 4 + 1))[:h, :w]
    white = (lum * 1.1 > thr) & mask
    pad = np.pad(mask, 1)
    edge = mask & ~(pad[:-2, 1:-1] & pad[2:, 1:-1] & pad[1:-1, :-2] & pad[1:-1, 2:])
    white |= edge
    out = np.zeros((h, w, 4), dtype=np.uint8)
    out[..., :3] = np.where(white, 255, 0)[..., None]
    out[..., 3] = np.where(mask, 255, 0)
    return Image.fromarray(out, 'RGBA')


def mono_sheet(sheet, cells):
    cw = sheet.width // cells
    res = Image.new('RGBA', sheet.size, (0, 0, 0, 0))
    for i in range(cells):
        res.paste(mono_cell(sheet.crop((i * cw, 0, (i + 1) * cw, sheet.height))), (i * cw, 0))
    return res


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    t = build_toaster()
    t.save(os.path.join(OUT, 'toaster.png'), optimize=True)
    print('toaster', t.width // FRAMES, t.height)
    b = build_toast()
    b.save(os.path.join(OUT, 'toast.png'), optimize=True)
    print('toast', b.width // LEVELS, b.height)
    build_moon().save(os.path.join(OUT, 'moon.png'), optimize=True)
    build_clouds().save(os.path.join(OUT, 'cloud.png'), optimize=True)
    build_clouds((118, 128, 148), (46, 52, 68), seed=63).save(os.path.join(OUT, 'stormcloud.png'), optimize=True)
    print('moon and clouds written')
    mono_sheet(t, FRAMES).save(os.path.join(OUT, 'toaster_mono.png'), optimize=True)
    mono_sheet(b, LEVELS).save(os.path.join(OUT, 'toast_mono.png'), optimize=True)
    print('classic sprites written')
    build_fog().save(os.path.join(OUT, 'fog.png'), optimize=True)
    print('fog written')
