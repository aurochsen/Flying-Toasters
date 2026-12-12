/*
 * Flying Toasters screensaver for Windows.
 *
 * Command line (set by Windows):
 *   /s            run full screen on every monitor
 *   /p <hwnd>     draw into the small preview window of the settings dialog
 *   /c[:<hwnd>]   configuration (there are no settings)
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <ctype.h>
#include <commctrl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "sprites.h"

__asm__(
    ".section .rdata,\"dr\"\n"
    ".balign 16\n"
    ".global toaster_data\n"
    "toaster_data:\n"
    ".incbin \"toaster.rgba\"\n"
    ".balign 16\n"
    ".global toast_data\n"
    "toast_data:\n"
    ".incbin \"toast.rgba\"\n"
    ".balign 16\n"
    ".global moon_data\n"
    "moon_data:\n"
    ".incbin \"moon.rgba\"\n"
    ".balign 16\n"
    ".global cloud_data\n"
    "cloud_data:\n"
    ".incbin \"cloud.rgba\"\n"
    ".balign 16\n"
    ".global storm_data\n"
    "storm_data:\n"
    ".incbin \"stormcloud.rgba\"\n"
    ".balign 16\n"
    ".global toaster_mono_data\n"
    "toaster_mono_data:\n"
    ".incbin \"toaster_mono.rgba\"\n"
    ".balign 16\n"
    ".global toast_mono_data\n"
    "toast_mono_data:\n"
    ".incbin \"toast_mono.rgba\"\n"
    ".balign 16\n"
    ".global fog_data\n"
    "fog_data:\n"
    ".incbin \"fog.rgba\"\n"
    ".text\n"
);
extern const unsigned char toaster_data[];
extern const unsigned char toast_data[];
extern const unsigned char moon_data[];
extern const unsigned char cloud_data[];
extern const unsigned char storm_data[];
extern const unsigned char toaster_mono_data[];
extern const unsigned char toast_mono_data[];
extern const unsigned char fog_data[];

#define REF_HEIGHT 719.0f
#define WING_MS    30
#define MAX_ACTORS 512
#define MAX_SCENES 16
#define MAX_STARS  6000
#define MAX_CLOUDS 64
#define MAX_DROPS  8000
#define MAX_FLAKES 6000
#define MAX_SEGS   320
#define RAIN_SLANT 0.28f

static const float SPEEDS[3] = { 167.0f, 250.0f, 400.0f }; /* px/s at REF_HEIGHT, 45 degrees down-left */

typedef struct {
    int speed;   /* percent of normal speed */
    int density; /* percent of the normal number of toasters */
    int wing;    /* percent of the normal flap rate */
    int toast;   /* 0 light ... 50 as drawn ... 100 burnt */
    int background; /* 0 black, 1 night sky with moon, 2 blue sky with clouds, 3 thunderstorm, 4 classic 1-bit, 5 snow, 6 fog */
    int rain;       /* percent of the normal amount of rain */
    int lightning;  /* percent of the normal strike rate, 0 = none */
    int pattern;    /* 0 classic 45 degree diagonal, 1 random headings */
    int toastpct;   /* percent of the usual number of toast slices */
} Settings;

static const Settings DEFAULTS = { 100, 100, 100, 50, 0, 100, 100, 0, 100 };
static Settings cfg = { 100, 100, 100, 50, 0, 100, 100, 0, 100 };

typedef struct {
    int w, h;
    uint32_t *px; /* premultiplied BGRA */
} Sprite;

typedef struct {
    int x, y, size;
    float base, rate, phase, twinkle;
    int warm;
} Star;

typedef struct {
    int kind, big, front;
    float x, y, speed;
} Cloud;

typedef struct {
    float x, y, vy, drift, phase, sway, alpha;
    int r;
} Flake;

typedef struct {
    float x, y, vy, len;
} Drop;

typedef struct {
    float x0, y0, x1, y1;
    int branch;
} Seg;

typedef struct {
    int kind; /* 0 toaster, 1 toast */
    float x, y, speed, vx, vy;
    int phase;
} Actor;

typedef struct {
    HWND hwnd;
    int w, h;
    float unit;
    HDC memdc;
    HBITMAP dib;
    HGDIOBJ old;
    uint32_t *bits;
    Sprite toaster[TOASTER_FRAMES];
    Sprite toast;
    Sprite toaster_m[TOASTER_FRAMES];
    Sprite toast_m;
    Actor actors[MAX_ACTORS];
    int count;
    int toasters;
    uint32_t *bg;
    Sprite moon;
    Sprite cloud[2][CLOUD_VARIANTS];
    Star stars[MAX_STARS];
    int star_count;
    Cloud clouds[MAX_CLOUDS];
    int cloud_count;
    Sprite fogs[2][2][FOG_VARIANTS];
    Flake flakes[MAX_FLAKES];
    int flake_count;
    Drop drops[MAX_DROPS];
    int drop_count;
    Seg segs[MAX_SEGS];
    int seg_count;
    int bolt_on;
    double bolt_t0, next_strike;
} Scene;

static Scene *scenes[MAX_SCENES];
static int scene_count = 0;
static int preview_mode = 0;
static HWND preview_parent = NULL;
static volatile int quitting = 0;
static uint32_t rng_state = 2463534242u;

static uint32_t rnd(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

static float frand(void) { return (float)(rnd() & 0xFFFFFF) / 16777216.0f; }

/* ---- sprites ------------------------------------------------------------ */

static uint32_t premul(const unsigned char *p)
{
    unsigned a = p[3];
    unsigned r = p[0] * a / 255;
    unsigned g = p[1] * a / 255;
    unsigned b = p[2] * a / 255;
    return (a << 24) | (r << 16) | (g << 8) | b;
}

static int toast_level(int setting)
{
    return (setting * (TOAST_LEVELS - 1) + 50) / 100;
}

static int sprite_nearest = 0; /* set while building 1-bit sprites so the dither stays crisp */

static void make_sprite(Sprite *s, const unsigned char *rgba, int sw, int sh, float scale)
{
    int dw = (int)(sw * scale + 0.5f);
    int dh = (int)(sh * scale + 0.5f);
    int x, y, i;
    uint32_t *src = (uint32_t *)malloc((size_t)sw * sh * 4);
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    for (i = 0; i < sw * sh; i++) src[i] = premul(rgba + i * 4);

    s->w = dw;
    s->h = dh;
    s->px = (uint32_t *)malloc((size_t)dw * dh * 4);

    for (y = 0; y < dh; y++) {
        float fy = (y + 0.5f) / scale - 0.5f;
        int y0 = (int)floorf(fy);
        float ty = fy - y0;
        int y1 = y0 + 1;
        if (y0 < 0) y0 = 0;
        if (y1 < 0) y1 = 0;
        if (y0 > sh - 1) y0 = sh - 1;
        if (y1 > sh - 1) y1 = sh - 1;
        for (x = 0; x < dw; x++) {
            float fx = (x + 0.5f) / scale - 0.5f;
            int x0 = (int)floorf(fx);
            float tx = fx - x0;
            int x1 = x0 + 1;
            uint32_t out = 0;
            int shift;
            if (sprite_nearest) {
                int nx = (int)floorf((x + 0.5f) / scale), ny = (int)floorf((y + 0.5f) / scale);
                if (nx > sw - 1) nx = sw - 1;
                if (ny > sh - 1) ny = sh - 1;
                s->px[y * dw + x] = src[ny * sw + nx];
                continue;
            }
            if (x0 < 0) x0 = 0;
            if (x1 < 0) x1 = 0;
            if (x0 > sw - 1) x0 = sw - 1;
            if (x1 > sw - 1) x1 = sw - 1;
            for (shift = 0; shift < 32; shift += 8) {
                float c00 = (float)((src[y0 * sw + x0] >> shift) & 255);
                float c10 = (float)((src[y0 * sw + x1] >> shift) & 255);
                float c01 = (float)((src[y1 * sw + x0] >> shift) & 255);
                float c11 = (float)((src[y1 * sw + x1] >> shift) & 255);
                float top = c00 + (c10 - c00) * tx;
                float bot = c01 + (c11 - c01) * tx;
                int v = (int)(top + (bot - top) * ty + 0.5f);
                if (v > 255) v = 255;
                out |= (uint32_t)v << shift;
            }
            s->px[y * dw + x] = out;
        }
    }
    free(src);
}

static void blit_buf(uint32_t *buf, int bw, int bh, const Sprite *s, int dx, int dy)
{
    int x0 = dx < 0 ? -dx : 0;
    int y0 = dy < 0 ? -dy : 0;
    int x1 = s->w;
    int y1 = s->h;
    int x, y;
    if (dx + x1 > bw) x1 = bw - dx;
    if (dy + y1 > bh) y1 = bh - dy;
    for (y = y0; y < y1; y++) {
        const uint32_t *sp = s->px + y * s->w;
        uint32_t *dp = buf + (dy + y) * bw + dx;
        for (x = x0; x < x1; x++) {
            uint32_t p = sp[x];
            uint32_t a = p >> 24;
            if (a == 0) continue;
            if (a == 255) {
                dp[x] = p & 0x00FFFFFF;
            } else {
                uint32_t d = dp[x];
                uint32_t ia = 255 - a;
                uint32_t r = ((p >> 16) & 255) + (((d >> 16) & 255) * ia) / 255;
                uint32_t g = ((p >> 8) & 255) + (((d >> 8) & 255) * ia) / 255;
                uint32_t b = (p & 255) + ((d & 255) * ia) / 255;
                dp[x] = (r << 16) | (g << 8) | b;
            }
        }
    }
}

static void blit(Scene *sc, const Sprite *s, int dx, int dy)
{
    blit_buf(sc->bits, sc->w, sc->h, s, dx, dy);
}

/* ---- scene -------------------------------------------------------------- */

static void enter(Scene *sc, Actor *a, int scatter)
{
    const Sprite *s = a->kind == 0 ? &sc->toaster[0] : &sc->toast;
    a->speed = SPEEDS[rnd() % 3] * sc->unit * cfg.speed / 100.0f;
    a->phase = (int)(rnd() % TOASTER_FRAMES);
    if (cfg.pattern == 0) {
        a->vx = -a->speed;
        a->vy = a->speed;
    } else {
        /* any heading from slightly upward to steeply downward, always drifting left */
        float ang = (-25.0f + frand() * 105.0f) * 3.14159265f / 180.0f;
        a->vx = -cosf(ang) * a->speed * 1.41421356f;
        a->vy = sinf(ang) * a->speed * 1.41421356f;
    }
    if (scatter) {
        a->x = frand() * (sc->w + s->w) - s->w * 0.5f;
        a->y = frand() * (sc->h + s->h) - s->h * 0.5f;
    } else if (cfg.pattern == 0) {
        float p = frand() * (sc->w + sc->h);
        if (p <= sc->w) {
            a->x = p - s->w * 0.5f;
            a->y = (float)-s->h;
        } else {
            a->x = (float)sc->w;
            a->y = -(float)s->h + (p - sc->w);
        }
    } else {
        /* trace back from a random point on screen to the edge the actor came in from */
        float tx = frand() * sc->w, ty = frand() * sc->h;
        float tau = (sc->w - tx) / -a->vx;
        float tau_y = a->vy > 0 ? (ty + s->h) / a->vy : (sc->h - ty) / -a->vy;
        if (tau_y < tau) tau = tau_y;
        a->x = tx - a->vx * tau;
        a->y = ty - a->vy * tau;
    }
}

static int by_speed(const void *a, const void *b)
{
    float d = ((const Actor *)a)->speed - ((const Actor *)b)->speed;
    return d < 0 ? -1 : d > 0 ? 1 : 0;
}

static void fill_gradient(uint32_t *buf, int w, int h, int tr, int tg, int tb, int br, int bgc, int bb)
{
    int x, y;
    for (y = 0; y < h; y++) {
        float t = h > 1 ? (float)y / (h - 1) : 0.0f;
        uint32_t r = (uint32_t)(tr + (br - tr) * t);
        uint32_t g = (uint32_t)(tg + (bgc - tg) * t);
        uint32_t b = (uint32_t)(tb + (bb - tb) * t);
        uint32_t px = (r << 16) | (g << 8) | b;
        for (x = 0; x < w; x++) buf[y * w + x] = px;
    }
}

static void plot_star(uint32_t *dst, const uint32_t *under, int w, int h, const Star *st, float alpha)
{
    int x, y;
    int cr = st->warm ? 255 : 225, cg = st->warm ? 238 : 235, cb = st->warm ? 205 : 255;
    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;
    for (y = st->y; y < st->y + st->size && y < h; y++) {
        for (x = st->x; x < st->x + st->size && x < w; x++) {
            uint32_t u = under[y * w + x];
            int r = (int)(((u >> 16) & 255) + (cr - (int)((u >> 16) & 255)) * alpha);
            int g = (int)(((u >> 8) & 255) + (cg - (int)((u >> 8) & 255)) * alpha);
            int b = (int)((u & 255) + (cb - (int)(u & 255)) * alpha);
            dst[y * w + x] = ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
        }
    }
}

static void cloud_enter(Scene *sc, Cloud *c, int scatter)
{
    const Sprite *s = &sc->cloud[c->big][c->kind];
    c->speed = (14.0f + frand() * 26.0f) * sc->unit * (c->big ? 1.3f : 1.0f);
    if (cfg.background == 3) {
        c->speed = (30.0f + frand() * 40.0f) * sc->unit;
        if (scatter) c->x = frand() * (sc->w + s->w) - s->w * 0.5f;
        else c->x = sc->w + frand() * sc->w * 0.2f;
        c->y = -0.15f * sc->h + frand() * 0.55f * sc->h;
        return;
    }
    if (scatter) {
        c->x = frand() * (sc->w + s->w) - s->w * 0.5f;
        c->y = frand() * sc->h - s->h * 0.5f;
    } else {
        c->x = sc->w + frand() * sc->w * 0.3f;
        c->y = -(float)s->h + frand() * sc->h * 0.6f;
    }
}

static void drop_reset(Scene *sc, Drop *d, int scatter)
{
    d->len = (14.0f + frand() * 14.0f) * sc->unit;
    d->vy = (1100.0f + frand() * 600.0f) * sc->unit;
    d->x = frand() * (sc->w + sc->h * 0.3f);
    d->y = scatter ? frand() * sc->h : -d->len;
}

static void make_bolt(Scene *sc, double t)
{
    float u = sc->unit;
    float x = sc->w * (0.08f + frand() * 0.84f), y = -6.0f;
    float end_y = sc->h * (0.55f + frand() * 0.4f);
    int branches = 0;
    sc->seg_count = 0;
    while (y < end_y && sc->seg_count < MAX_SEGS - 10) {
        float nx = x + (frand() - 0.5f) * 60.0f * u;
        float ny = y + (14.0f + frand() * 18.0f) * u;
        Seg *s = &sc->segs[sc->seg_count++];
        s->x0 = x; s->y0 = y; s->x1 = nx; s->y1 = ny; s->branch = 0;
        if (branches < 4 && frand() < 0.22f) {
            int k, steps = 3 + (int)(frand() * 5.0f);
            float dir = frand() < 0.5f ? -1.0f : 1.0f;
            float bx = nx, by = ny;
            branches++;
            for (k = 0; k < steps && sc->seg_count < MAX_SEGS; k++) {
                float bnx = bx + dir * (8.0f + frand() * 18.0f) * u + (frand() - 0.5f) * 8.0f * u;
                float bny = by + (8.0f + frand() * 14.0f) * u;
                Seg *b = &sc->segs[sc->seg_count++];
                b->x0 = bx; b->y0 = by; b->x1 = bnx; b->y1 = bny; b->branch = 1;
                bx = bnx; by = bny;
            }
        }
        x = nx; y = ny;
    }
    sc->bolt_on = 1;
    sc->bolt_t0 = t;
}

static float bolt_intensity(float t)
{
    if (t < 0.07f) return 1.0f;
    if (t < 0.13f) return 0.25f;
    if (t < 0.22f) return 0.95f;
    return 0.9f * expf(-(t - 0.22f) * 5.5f);
}

/* additive tint over the whole frame */
static void flash_tint(uint32_t *buf, int n, int ar, int ag, int ab)
{
    int i;
    for (i = 0; i < n; i++) {
        uint32_t p = buf[i];
        int r = (int)((p >> 16) & 255) + ar, g = (int)((p >> 8) & 255) + ag, b = (int)(p & 255) + ab;
        if (r > 255) r = 255;
        if (g > 255) g = 255;
        if (b > 255) b = 255;
        buf[i] = ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
    }
}

/* additive line of a given half-width, colour scaled by strength (0..1) */
static void add_line(uint32_t *buf, int w, int h, float x0, float y0, float x1, float y1,
                     float rad, int cr, int cg, int cb, float strength)
{
    float dx = x1 - x0, dy = y1 - y0;
    float len = sqrtf(dx * dx + dy * dy);
    int steps = (int)(len / (rad > 1.0f ? rad * 0.5f : 0.5f)) + 1, i;
    int ir = (int)(rad + 1.0f);
    int ar = (int)(cr * strength), ag = (int)(cg * strength), ab = (int)(cb * strength);
    for (i = 0; i <= steps; i++) {
        float t = (float)i / steps;
        int px = (int)(x0 + dx * t), py = (int)(y0 + dy * t), ox, oy;
        for (oy = -ir; oy <= ir; oy++) {
            int yy = py + oy;
            if (yy < 0 || yy >= h) continue;
            for (ox = -ir; ox <= ir; ox++) {
                int xx = px + ox;
                uint32_t p;
                int r, g, b;
                if (xx < 0 || xx >= w || ox * ox + oy * oy > rad * rad + 0.5f) continue;
                p = buf[yy * w + xx];
                r = (int)((p >> 16) & 255) + ar;
                g = (int)((p >> 8) & 255) + ag;
                b = (int)(p & 255) + ab;
                if (r > 255) r = 255;
                if (g > 255) g = 255;
                if (b > 255) b = 255;
                buf[yy * w + xx] = ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
            }
        }
    }
}

static void draw_rain(Scene *sc, float dt)
{
    int i;
    for (i = 0; i < sc->drop_count; i++) {
        Drop *d = &sc->drops[i];
        float ex, ey, dx, dy, len;
        int steps, k;
        d->x -= RAIN_SLANT * d->vy * dt;
        d->y += d->vy * dt;
        if (d->y > sc->h || d->x < -40.0f) {
            drop_reset(sc, d, 0);
            continue;
        }
        ex = d->x - RAIN_SLANT * d->len;
        ey = d->y + d->len;
        dx = ex - d->x;
        dy = ey - d->y;
        len = sqrtf(dx * dx + dy * dy);
        steps = (int)len + 1;
        for (k = 0; k <= steps; k++) {
            float t = (float)k / steps;
            int px = (int)(d->x + dx * t), py = (int)(d->y + dy * t);
            uint32_t p;
            int r, g, b;
            if (px < 0 || px >= sc->w || py < 0 || py >= sc->h) continue;
            p = sc->bits[py * sc->w + px];
            r = (int)((p >> 16) & 255); g = (int)((p >> 8) & 255); b = (int)(p & 255);
            r += (175 - r) * 3 / 10;
            g += (195 - g) * 3 / 10;
            b += (225 - b) * 3 / 10;
            sc->bits[py * sc->w + px] = ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
        }
    }
}

static void flake_reset(Scene *sc, Flake *f, int scatter)
{
    f->r = 1 + (int)(frand() * 2.4f * (sc->unit > 1.0f ? sc->unit : 1.0f));
    f->x = frand() * (sc->w + sc->h * 0.3f);
    f->y = scatter ? frand() * sc->h : -(float)(f->r * 2);
    f->vy = (35.0f + frand() * 70.0f) * sc->unit * (0.6f + f->r / 3.2f * 0.6f);
    f->drift = (8.0f + frand() * 18.0f) * sc->unit;
    f->phase = frand() * 6.28f;
    f->sway = 0.6f + frand() * 1.4f;
    f->alpha = 0.55f + frand() * 0.4f;
}

static void draw_flakes(Scene *sc, float dt, float t)
{
    int i;
    for (i = 0; i < sc->flake_count; i++) {
        Flake *f = &sc->flakes[i];
        int x, y, r;
        f->y += f->vy * dt;
        f->x -= (f->drift + sinf(t * f->sway + f->phase) * 14.0f * sc->unit) * dt;
        if (f->y > sc->h + 4 || f->x < -10.0f) {
            flake_reset(sc, f, 0);
            continue;
        }
        r = f->r;
        for (y = -r; y <= r; y++) {
            int yy = (int)f->y + y;
            if (yy < 0 || yy >= sc->h) continue;
            for (x = -r; x <= r; x++) {
                int xx = (int)f->x + x;
                uint32_t p;
                int pr, pg, pb;
                float a;
                if (xx < 0 || xx >= sc->w || x * x + y * y > r * r + 1) continue;
                a = f->alpha;
                p = sc->bits[yy * sc->w + xx];
                pr = (int)((p >> 16) & 255); pg = (int)((p >> 8) & 255); pb = (int)(p & 255);
                pr += (int)((255 - pr) * a); pg += (int)((255 - pg) * a); pb += (int)((255 - pb) * a);
                sc->bits[yy * sc->w + xx] = ((uint32_t)pr << 16) | ((uint32_t)pg << 8) | (uint32_t)pb;
            }
        }
    }
}

static void fog_enter(Scene *sc, Cloud *c, int scatter)
{
    const Sprite *s = &sc->fogs[c->front][c->big][c->kind];
    c->speed = (8.0f + frand() * 16.0f) * sc->unit * (c->front ? 0.5f : 1.0f);
    c->x = scatter ? frand() * (sc->w + s->w) - s->w * 0.5f : sc->w + frand() * sc->w * 0.1f;
    c->y = (0.05f + frand() * 0.9f) * sc->h - s->h * 0.5f;
}

static void build_background(Scene *sc)
{
    int i, n = sc->w * sc->h;
    sc->bg = (uint32_t *)malloc((size_t)n * 4);
    if (cfg.background == 1) {
        fill_gradient(sc->bg, sc->w, sc->h, 4, 6, 18, 14, 22, 54);
        sc->star_count = n / 4500;
        if (sc->star_count > MAX_STARS) sc->star_count = MAX_STARS;
        for (i = 0; i < sc->star_count; i++) {
            Star *st = &sc->stars[i];
            st->x = (int)(frand() * sc->w);
            st->y = (int)(frand() * sc->h);
            st->size = (frand() < 0.12f ? 2 : 1) + (sc->unit > 1.6f ? 1 : 0);
            st->base = 0.35f + frand() * 0.65f;
            st->rate = 0.6f + frand() * 2.2f;
            st->phase = frand() * 6.28f;
            st->twinkle = frand() < 0.3f ? 0.5f : 0.0f;
            st->warm = frand() < 0.2f;
            plot_star(sc->bg, sc->bg, sc->w, sc->h, st, st->base);
        }
        {
            Sprite moon;
            float k = sc->unit < 0.8f ? 0.8f : sc->unit;
            make_sprite(&moon, moon_data, MOON_W, MOON_H, k * 0.9f);
            blit_buf(sc->bg, sc->w, sc->h, &moon, (int)(sc->w * 0.82f - moon.w / 2), (int)(sc->h * 0.2f - moon.h / 2));
            free(moon.px);
        }
    } else if (cfg.background == 2) {
        int v;
        fill_gradient(sc->bg, sc->w, sc->h, 59, 130, 214, 191, 224, 246);
        for (v = 0; v < CLOUD_VARIANTS; v++) {
            make_sprite(&sc->cloud[0][v], cloud_data + (size_t)v * CLOUD_W * CLOUD_H * 4, CLOUD_W, CLOUD_H, sc->unit * 0.9f);
            make_sprite(&sc->cloud[1][v], cloud_data + (size_t)v * CLOUD_W * CLOUD_H * 4, CLOUD_W, CLOUD_H, sc->unit * 1.5f);
        }
        sc->cloud_count = (int)(((float)sc->w * sc->h) / (170000.0f * sc->unit * sc->unit) + 0.5f);
        if (sc->cloud_count < 4) sc->cloud_count = 4;
        if (sc->cloud_count > MAX_CLOUDS) sc->cloud_count = MAX_CLOUDS;
        for (i = 0; i < sc->cloud_count; i++) {
            sc->clouds[i].kind = i % CLOUD_VARIANTS;
            sc->clouds[i].big = (i / CLOUD_VARIANTS) % 2;
            cloud_enter(sc, &sc->clouds[i], 1);
        }
    } else if (cfg.background == 5) {
        fill_gradient(sc->bg, sc->w, sc->h, 28, 34, 48, 70, 82, 106);
        sc->flake_count = (int)((float)n / 5000.0f * cfg.rain / 100.0f);
        if (sc->flake_count > MAX_FLAKES) sc->flake_count = MAX_FLAKES;
        for (i = 0; i < sc->flake_count; i++) flake_reset(sc, &sc->flakes[i], 1);
    } else if (cfg.background == 6) {
        int v, fr, bg2;
        fill_gradient(sc->bg, sc->w, sc->h, 66, 74, 88, 122, 131, 148);
        for (fr = 0; fr < 2; fr++) {
            for (bg2 = 0; bg2 < 2; bg2++) {
                for (v = 0; v < FOG_VARIANTS; v++) {
                    Sprite *s = &sc->fogs[fr][bg2][v];
                    int k;
                    make_sprite(s, fog_data + (size_t)v * FOG_W * FOG_H * 4, FOG_W, FOG_H, sc->unit * (bg2 ? 2.6f : 1.6f));
                    if (fr) {
                        for (k = 0; k < s->w * s->h; k++) {
                            uint32_t p = s->px[k];
                            uint32_t a = ((p >> 24) * 7) / 10;
                            uint32_t r = (((p >> 16) & 255) * 7) / 10, g = (((p >> 8) & 255) * 7) / 10, b = ((p & 255) * 7) / 10;
                            s->px[k] = (a << 24) | (r << 16) | (g << 8) | b;
                        }
                    }
                }
            }
        }
        sc->cloud_count = (int)(((float)n) / (100000.0f * sc->unit * sc->unit) + 0.5f);
        if (sc->cloud_count < 4) sc->cloud_count = 4;
        if (sc->cloud_count > MAX_CLOUDS) sc->cloud_count = MAX_CLOUDS;
        for (i = 0; i < sc->cloud_count; i++) {
            sc->clouds[i].kind = i % FOG_VARIANTS;
            sc->clouds[i].big = (i / FOG_VARIANTS) % 2;
            sc->clouds[i].front = i % 2;
            fog_enter(sc, &sc->clouds[i], 1);
        }
    } else if (cfg.background == 3) {
        int v;
        fill_gradient(sc->bg, sc->w, sc->h, 18, 22, 32, 52, 62, 82);
        for (v = 0; v < CLOUD_VARIANTS; v++) {
            make_sprite(&sc->cloud[0][v], storm_data + (size_t)v * CLOUD_W * CLOUD_H * 4, CLOUD_W, CLOUD_H, sc->unit * 1.8f);
            make_sprite(&sc->cloud[1][v], storm_data + (size_t)v * CLOUD_W * CLOUD_H * 4, CLOUD_W, CLOUD_H, sc->unit * 2.6f);
        }
        sc->cloud_count = (int)(((float)sc->w * sc->h) / (120000.0f * sc->unit * sc->unit) + 0.5f);
        if (sc->cloud_count < 5) sc->cloud_count = 5;
        if (sc->cloud_count > MAX_CLOUDS) sc->cloud_count = MAX_CLOUDS;
        for (i = 0; i < sc->cloud_count; i++) {
            sc->clouds[i].kind = i % CLOUD_VARIANTS;
            sc->clouds[i].big = (i / CLOUD_VARIANTS) % 2;
            cloud_enter(sc, &sc->clouds[i], 1);
        }
        sc->drop_count = (int)((float)n / 2200.0f * cfg.rain / 100.0f);
        if (sc->drop_count > MAX_DROPS) sc->drop_count = MAX_DROPS;
        for (i = 0; i < sc->drop_count; i++) drop_reset(sc, &sc->drops[i], 1);
        sc->bolt_on = 0;
        sc->next_strike = 0.0;
    } else {
        for (i = 0; i < n; i++) sc->bg[i] = cfg.background == 4 ? 0x00000000u : 0x00111111u;
    }
}

static Scene *scene_create(HWND hwnd, int w, int h)
{
    Scene *sc = (Scene *)calloc(1, sizeof(Scene));
    BITMAPINFO bi;
    HDC wdc;
    int i, toasts;
    sc->hwnd = hwnd;
    sc->w = w;
    sc->h = h;
    sc->unit = (float)h / REF_HEIGHT;

    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    wdc = GetDC(hwnd);
    sc->memdc = CreateCompatibleDC(wdc);
    sc->dib = CreateDIBSection(wdc, &bi, DIB_RGB_COLORS, (void **)&sc->bits, NULL, 0);
    ReleaseDC(hwnd, wdc);
    sc->old = SelectObject(sc->memdc, sc->dib);

    for (i = 0; i < TOASTER_FRAMES; i++) {
        make_sprite(&sc->toaster[i], toaster_data + (size_t)i * TOASTER_W * TOASTER_H * 4,
                    TOASTER_W, TOASTER_H, sc->unit);
    }
    make_sprite(&sc->toast, toast_data + (size_t)toast_level(cfg.toast) * TOAST_W * TOAST_H * 4,
                TOAST_W, TOAST_H, sc->unit);

    sprite_nearest = 1;
    for (i = 0; i < TOASTER_FRAMES; i++) {
        make_sprite(&sc->toaster_m[i], toaster_mono_data + (size_t)i * TOASTER_W * TOASTER_H * 4,
                    TOASTER_W, TOASTER_H, sc->unit);
    }
    make_sprite(&sc->toast_m, toast_mono_data + (size_t)toast_level(cfg.toast) * TOAST_W * TOAST_H * 4,
                TOAST_W, TOAST_H, sc->unit);
    sprite_nearest = 0;

    sc->toasters = (int)(((float)w * h) / (100000.0f * sc->unit * sc->unit) * cfg.density / 100.0f + 0.5f);
    if (sc->toasters < 1) sc->toasters = 1;
    toasts = (int)(sc->toasters * 0.25f * cfg.toastpct / 100.0f + 0.5f);
    if (toasts < 1 && cfg.toastpct > 0) toasts = 1;
    if (sc->toasters + toasts > MAX_ACTORS) {
        sc->toasters = MAX_ACTORS * 4 / 5;
        toasts = MAX_ACTORS - sc->toasters;
    }
    sc->count = sc->toasters + toasts;
    for (i = 0; i < sc->count; i++) {
        sc->actors[i].kind = i < sc->toasters ? 0 : 1;
        enter(sc, &sc->actors[i], 1);
    }
    qsort(sc->actors, sc->count, sizeof(Actor), by_speed);
    build_background(sc);
    return sc;
}

static void scene_render(Scene *sc, double now_ms, float dt)
{
    int i;
    int tick = (int)(now_ms * cfg.wing / 100.0 / WING_MS);
    int n = sc->w * sc->h;
    memcpy(sc->bits, sc->bg, (size_t)n * 4);

    if (cfg.background == 1) {
        float t = (float)(now_ms / 1000.0);
        for (i = 0; i < sc->star_count; i++) {
            const Star *st = &sc->stars[i];
            if (st->twinkle > 0.0f) {
                float a = st->base * (1.0f - st->twinkle + st->twinkle * sinf(t * st->rate + st->phase));
                plot_star(sc->bits, sc->bg, sc->w, sc->h, st, a);
            }
        }
    } else if (cfg.background == 6) {
        for (i = 0; i < sc->cloud_count; i++) {
            Cloud *c = &sc->clouds[i];
            const Sprite *fs = &sc->fogs[c->front][c->big][c->kind];
            c->x -= c->speed * dt;
            if (c->x < -fs->w) {
                fog_enter(sc, c, 0);
                continue;
            }
            if (!c->front) blit(sc, fs, (int)floorf(c->x), (int)floorf(c->y));
        }
    } else if (cfg.background == 3) {
        double t = now_ms / 1000.0;
        for (i = 0; i < sc->cloud_count; i++) {
            Cloud *c = &sc->clouds[i];
            const Sprite *cs = &sc->cloud[c->big][c->kind];
            c->x -= c->speed * dt;
            if (c->x < -cs->w) {
                cloud_enter(sc, c, 0);
                continue;
            }
            blit(sc, cs, (int)floorf(c->x), (int)floorf(c->y));
        }
        if (cfg.lightning > 0 && !sc->bolt_on && t >= sc->next_strike) {
            make_bolt(sc, t);
            sc->next_strike = cfg.lightning > 0 ? t + (2.5 + frand() * 6.0) * 100.0 / cfg.lightning : 1e18;
        }
        if (sc->bolt_on) {
            float age = (float)(t - sc->bolt_t0);
            if (age > 0.95f) {
                sc->bolt_on = 0;
            } else {
                float k = bolt_intensity(age);
                int s;
                flash_tint(sc->bits, n, (int)(48 * k), (int)(52 * k), (int)(64 * k));
                for (s = 0; s < sc->seg_count; s++) {
                    const Seg *g = &sc->segs[s];
                    float f = g->branch ? 0.55f : 1.0f;
                    add_line(sc->bits, sc->w, sc->h, g->x0, g->y0, g->x1, g->y1, 3.5f * sc->unit * f + 1.0f, 60, 90, 150, 0.45f * k);
                    add_line(sc->bits, sc->w, sc->h, g->x0, g->y0, g->x1, g->y1, 1.7f * sc->unit * f + 0.5f, 150, 175, 235, 0.7f * k);
                    add_line(sc->bits, sc->w, sc->h, g->x0, g->y0, g->x1, g->y1, 0.8f * sc->unit * f + 0.3f, 255, 255, 255, k);
                }
            }
        }
    } else if (cfg.background == 2) {
        for (i = 0; i < sc->cloud_count; i++) {
            Cloud *c = &sc->clouds[i];
            const Sprite *cs = &sc->cloud[c->big][c->kind];
            float d = c->speed * dt;
            c->x -= d;
            c->y += d * 0.5f;
            if (c->x < -cs->w || c->y > sc->h) {
                cloud_enter(sc, c, 0);
                continue;
            }
            blit(sc, cs, (int)floorf(c->x), (int)floorf(c->y));
        }
    }

    for (i = 0; i < sc->count; i++) {
        Actor *a = &sc->actors[i];
        const Sprite *s;
        const Sprite *toaster_set = cfg.background == 4 ? sc->toaster_m : sc->toaster;
        a->x += a->vx * dt;
        a->y += a->vy * dt;
        s = a->kind == 0 ? &toaster_set[(tick + a->phase) % TOASTER_FRAMES] : (cfg.background == 4 ? &sc->toast_m : &sc->toast);
        if (a->x < -s->w || (a->vy > 0 && a->y > sc->h) || (a->vy < 0 && a->y < -s->h)) {
            enter(sc, a, 0);
            continue;
        }
        blit(sc, s, (int)floorf(a->x), (int)floorf(a->y));
    }

    if (cfg.background == 3) draw_rain(sc, dt);
    if (cfg.background == 5) draw_flakes(sc, dt, (float)(now_ms / 1000.0));
    if (cfg.background == 6) {
        for (i = 0; i < sc->cloud_count; i++) {
            const Cloud *c = &sc->clouds[i];
            if (c->front) blit(sc, &sc->fogs[1][c->big][c->kind], (int)floorf(c->x), (int)floorf(c->y));
        }
    }

    {
        HDC dc = GetDC(sc->hwnd);
        BitBlt(dc, 0, 0, sc->w, sc->h, sc->memdc, 0, 0, SRCCOPY);
        ReleaseDC(sc->hwnd, dc);
    }
}

/* ---- window ------------------------------------------------------------- */

static POINT first_mouse;
static int have_first_mouse = 0;

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_SETCURSOR:
        if (!preview_mode) { SetCursor(NULL); return TRUE; }
        break;
    case WM_MOUSEMOVE:
        if (!preview_mode) {
            POINT p;
            GetCursorPos(&p);
            if (!have_first_mouse) {
                first_mouse = p;
                have_first_mouse = 1;
            } else if (abs(p.x - first_mouse.x) > 4 || abs(p.y - first_mouse.y) > 4) {
                quitting = 1;
            }
        }
        return 0;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (!preview_mode) quitting = 1;
        return 0;
    case WM_ACTIVATE:
        if (!preview_mode && LOWORD(wp) == WA_INACTIVE) quitting = 1;
        return 0;
    case WM_SYSCOMMAND:
        if (!preview_mode && (wp == SC_SCREENSAVE || wp == SC_CLOSE)) return 0;
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_DESTROY:
        quitting = 1;
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static BOOL CALLBACK monitor_proc(HMONITOR mon, HDC dc, LPRECT r, LPARAM lp)
{
    HWND hwnd;
    HINSTANCE inst = (HINSTANCE)lp;
    int w = r->right - r->left;
    int h = r->bottom - r->top;
    (void)mon; (void)dc;
    if (scene_count >= MAX_SCENES) return FALSE;
    hwnd = CreateWindowExA(WS_EX_TOPMOST, "FlyingToastersWnd", "Flying Toasters",
                           WS_POPUP | WS_VISIBLE, r->left, r->top, w, h,
                           NULL, NULL, inst, NULL);
    if (hwnd) scenes[scene_count++] = scene_create(hwnd, w, h);
    return TRUE;
}

static double now_ms(void)
{
    static LARGE_INTEGER freq;
    LARGE_INTEGER t;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1000.0 / (double)freq.QuadPart;
}

static void run(void)
{
    MSG msg;
    double last = now_ms();
    double start = last;
    while (!quitting) {
        double t, elapsed;
        int i;
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) quitting = 1;
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (quitting) break;
        if (preview_mode && preview_parent && !IsWindow(preview_parent)) break;
        t = now_ms();
        for (i = 0; i < scene_count; i++) {
            float dt = (float)((t - last) / 1000.0);
            if (dt > 0.05f) dt = 0.05f;
            scene_render(scenes[i], t - start, dt);
        }
        last = t;
        elapsed = now_ms() - t;
        if (elapsed < 15.0) Sleep((DWORD)(15.0 - elapsed));
    }
}

/* ---- settings storage and dialog ---------------------------------------- */

#define REG_KEY "Software\\FlyingToasters"

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static int reg_get(HKEY key, const char *name, int def)
{
    DWORD v = 0, size = sizeof(v), type = 0;
    if (RegQueryValueExA(key, name, NULL, &type, (LPBYTE)&v, &size) == ERROR_SUCCESS && type == REG_DWORD)
        return (int)v;
    return def;
}

static void clamp_settings(Settings *c)
{
    c->speed = clampi(c->speed, 10, 300);
    c->density = clampi(c->density, 25, 300);
    c->wing = clampi(c->wing, 25, 300);
    c->toast = clampi(c->toast, 0, 100);
    c->background = clampi(c->background, 0, 6);
    c->pattern = clampi(c->pattern, 0, 1);
    c->toastpct = clampi(c->toastpct, 0, 300);
    c->rain = clampi(c->rain, 0, 200);
    c->lightning = clampi(c->lightning, 0, 200);
}

static void load_settings(void)
{
    HKEY key;
    cfg = DEFAULTS;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, REG_KEY, 0, KEY_READ, &key) == ERROR_SUCCESS) {
        cfg.speed = reg_get(key, "Speed", DEFAULTS.speed);
        cfg.density = reg_get(key, "Density", DEFAULTS.density);
        cfg.wing = reg_get(key, "Wings", DEFAULTS.wing);
        cfg.toast = reg_get(key, "Toast", DEFAULTS.toast);
        cfg.background = reg_get(key, "Background", DEFAULTS.background);
        cfg.rain = reg_get(key, "Rain", DEFAULTS.rain);
        cfg.lightning = reg_get(key, "Lightning", DEFAULTS.lightning);
        cfg.pattern = reg_get(key, "Pattern", DEFAULTS.pattern);
        cfg.toastpct = reg_get(key, "ToastCount", DEFAULTS.toastpct);
        RegCloseKey(key);
    }
    clamp_settings(&cfg);
}

static void reg_put(HKEY key, const char *name, int v)
{
    DWORD d = (DWORD)v;
    RegSetValueExA(key, name, 0, REG_DWORD, (const BYTE *)&d, sizeof(d));
}

static void save_settings(const Settings *c)
{
    HKEY key;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, REG_KEY, 0, NULL, 0, KEY_WRITE, NULL, &key, NULL) == ERROR_SUCCESS) {
        reg_put(key, "Speed", c->speed);
        reg_put(key, "Density", c->density);
        reg_put(key, "Wings", c->wing);
        reg_put(key, "Toast", c->toast);
        reg_put(key, "Background", c->background);
        reg_put(key, "Rain", c->rain);
        reg_put(key, "Lightning", c->lightning);
        reg_put(key, "Pattern", c->pattern);
        reg_put(key, "ToastCount", c->toastpct);
        RegCloseKey(key);
    }
}

#define NROWS     7
#define ID_SLIDER 100 /* 100..106 */
#define ID_VALUE  110 /* 110..116 */
#define ID_RESET  120
#define ID_BG     130
#define ID_PATTERN 131

static const char *row_label[NROWS] = { "Speed", "Number of toasters", "Wing flapping", "Toast doneness", "Rain / snow", "Lightning (storm)", "Toast slices" };
static const int row_min[NROWS] = { 10, 25, 25, 0, 0, 0, 0 };
static const int row_max[NROWS] = { 300, 300, 300, 100, 200, 200, 300 };
static HWND dlg_slider[NROWS], dlg_value[NROWS], dlg_bg, dlg_pattern;
static int dlg_done = 0;

#define PREVIEW_X 16
#define PREVIEW_Y 372

static int *cfg_field(Settings *c, int row)
{
    return row == 0 ? &c->speed : row == 1 ? &c->density : row == 2 ? &c->wing : row == 3 ? &c->toast
         : row == 4 ? &c->rain : row == 5 ? &c->lightning : &c->toastpct;
}

static void dlg_show_value(int row)
{
    char text[32];
    int v = (int)SendMessageA(dlg_slider[row], TBM_GETPOS, 0, 0);
    if ((row == 4 || row == 5 || row == 6) && v == 0) {
        lstrcpyA(text, "Off");
    } else if (row != 3) {
        wsprintfA(text, "%d%%", v);
    } else {
        const char *name = v <= 15 ? "Light" : v <= 40 ? "Golden" : v <= 60 ? "Medium" : v <= 85 ? "Dark" : "Burnt";
        lstrcpyA(text, name);
    }
    SetWindowTextA(dlg_value[row], text);
}

static void dlg_set_all(const Settings *c)
{
    Settings tmp = *c;
    int i;
    for (i = 0; i < NROWS; i++) {
        SendMessageA(dlg_slider[i], TBM_SETPOS, TRUE, *cfg_field(&tmp, i));
        dlg_show_value(i);
    }
    SendMessageA(dlg_bg, CB_SETCURSEL, (WPARAM)tmp.background, 0);
    SendMessageA(dlg_pattern, CB_SETCURSEL, (WPARAM)tmp.pattern, 0);
}

static void dlg_paint_preview(HDC dc, int level)
{
    BITMAPINFO bi;
    uint32_t *out = (uint32_t *)malloc((size_t)TOAST_W * TOAST_H * 4);
    const unsigned char *src = toast_data + (size_t)toast_level(level) * TOAST_W * TOAST_H * 4;
    DWORD face = GetSysColor(COLOR_3DFACE);
    unsigned fr = face & 255, fg = (face >> 8) & 255, fb = (face >> 16) & 255;
    int i;
    for (i = 0; i < TOAST_W * TOAST_H; i++) {
        unsigned a = src[i * 4 + 3];
        unsigned r = (src[i * 4] * a + fr * (255 - a)) / 255;
        unsigned g = (src[i * 4 + 1] * a + fg * (255 - a)) / 255;
        unsigned b = (src[i * 4 + 2] * a + fb * (255 - a)) / 255;
        out[i] = (r << 16) | (g << 8) | b;
    }
    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = TOAST_W;
    bi.bmiHeader.biHeight = -TOAST_H;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    SetDIBitsToDevice(dc, PREVIEW_X + 160, PREVIEW_Y + 10, TOAST_W, TOAST_H, 0, 0, 0, TOAST_H, out, &bi, DIB_RGB_COLORS);
    free(out);
}

static LRESULT CALLBACK cfg_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        HFONT font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        HINSTANCE inst = ((CREATESTRUCTA *)lp)->hInstance;
        HWND h;
        int i;
        for (i = 0; i < NROWS; i++) {
            int y = 18 + i * 40;
            h = CreateWindowExA(0, "STATIC", row_label[i], WS_CHILD | WS_VISIBLE, 16, y + 4, 140, 20, hwnd, NULL, inst, NULL);
            SendMessageA(h, WM_SETFONT, (WPARAM)font, TRUE);
            dlg_slider[i] = CreateWindowExA(0, TRACKBAR_CLASSA, "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_AUTOTICKS,
                                            160, y, 190, 30, hwnd, (HMENU)(UINT_PTR)(ID_SLIDER + i), inst, NULL);
            SendMessageA(dlg_slider[i], TBM_SETRANGE, TRUE, MAKELONG(row_min[i], row_max[i]));
            SendMessageA(dlg_slider[i], TBM_SETTICFREQ, i == 3 ? 25 : 50, 0);
            dlg_value[i] = CreateWindowExA(0, "STATIC", "", WS_CHILD | WS_VISIBLE, 360, y + 4, 70, 20, hwnd,
                                           (HMENU)(UINT_PTR)(ID_VALUE + i), inst, NULL);
            SendMessageA(dlg_value[i], WM_SETFONT, (WPARAM)font, TRUE);
        }
        h = CreateWindowExA(0, "STATIC", "Background", WS_CHILD | WS_VISIBLE, 16, 18 + NROWS * 40 + 4, 140, 20, hwnd, NULL, inst, NULL);
        SendMessageA(h, WM_SETFONT, (WPARAM)font, TRUE);
        dlg_bg = CreateWindowExA(0, "COMBOBOX", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
                                 160, 18 + NROWS * 40, 240, 120, hwnd, (HMENU)(UINT_PTR)ID_BG, inst, NULL);
        SendMessageA(dlg_bg, WM_SETFONT, (WPARAM)font, TRUE);
        SendMessageA(dlg_bg, CB_ADDSTRING, 0, (LPARAM)"Black");
        SendMessageA(dlg_bg, CB_ADDSTRING, 0, (LPARAM)"Night sky with moon");
        SendMessageA(dlg_bg, CB_ADDSTRING, 0, (LPARAM)"Blue sky with clouds");
        SendMessageA(dlg_bg, CB_ADDSTRING, 0, (LPARAM)"Thunderstorm");
        SendMessageA(dlg_bg, CB_ADDSTRING, 0, (LPARAM)"Classic 1980s (black and white)");
        SendMessageA(dlg_bg, CB_ADDSTRING, 0, (LPARAM)"Snow");
        SendMessageA(dlg_bg, CB_ADDSTRING, 0, (LPARAM)"Fog");
        h = CreateWindowExA(0, "STATIC", "Flight pattern", WS_CHILD | WS_VISIBLE, 16, 18 + NROWS * 40 + 44, 140, 20, hwnd, NULL, inst, NULL);
        SendMessageA(h, WM_SETFONT, (WPARAM)font, TRUE);
        dlg_pattern = CreateWindowExA(0, "COMBOBOX", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
                                      160, 18 + NROWS * 40 + 40, 240, 80, hwnd, (HMENU)(UINT_PTR)ID_PATTERN, inst, NULL);
        SendMessageA(dlg_pattern, WM_SETFONT, (WPARAM)font, TRUE);
        SendMessageA(dlg_pattern, CB_ADDSTRING, 0, (LPARAM)"Classic diagonal");
        SendMessageA(dlg_pattern, CB_ADDSTRING, 0, (LPARAM)"Random directions");
        h = CreateWindowExA(0, "STATIC", "Toast preview", WS_CHILD | WS_VISIBLE, PREVIEW_X, PREVIEW_Y + 30, 140, 20, hwnd, NULL, inst, NULL);
        SendMessageA(h, WM_SETFONT, (WPARAM)font, TRUE);
        h = CreateWindowExA(0, "BUTTON", "Defaults", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 16, 472, 80, 26, hwnd, (HMENU)(UINT_PTR)ID_RESET, inst, NULL);
        SendMessageA(h, WM_SETFONT, (WPARAM)font, TRUE);
        h = CreateWindowExA(0, "BUTTON", "OK", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 266, 472, 80, 26, hwnd, (HMENU)(UINT_PTR)IDOK, inst, NULL);
        SendMessageA(h, WM_SETFONT, (WPARAM)font, TRUE);
        h = CreateWindowExA(0, "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 352, 472, 80, 26, hwnd, (HMENU)(UINT_PTR)IDCANCEL, inst, NULL);
        SendMessageA(h, WM_SETFONT, (WPARAM)font, TRUE);
        dlg_set_all(&cfg);
        return 0;
    }
    case WM_HSCROLL:
        if ((HWND)lp == dlg_slider[0] || (HWND)lp == dlg_slider[1] || (HWND)lp == dlg_slider[2] || (HWND)lp == dlg_slider[3]
            || (HWND)lp == dlg_slider[4] || (HWND)lp == dlg_slider[5] || (HWND)lp == dlg_slider[6]) {
            int i;
            for (i = 0; i < NROWS; i++) dlg_show_value(i);
            InvalidateRect(hwnd, NULL, FALSE);
        }
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_RESET:
            dlg_set_all(&DEFAULTS);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        case IDOK: {
            Settings c;
            int i;
            for (i = 0; i < NROWS; i++) *cfg_field(&c, i) = (int)SendMessageA(dlg_slider[i], TBM_GETPOS, 0, 0);
            c.background = (int)SendMessageA(dlg_bg, CB_GETCURSEL, 0, 0);
            c.pattern = (int)SendMessageA(dlg_pattern, CB_GETCURSEL, 0, 0);
            clamp_settings(&c);
            save_settings(&c);
            DestroyWindow(hwnd);
            return 0;
        }
        case IDCANCEL:
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        dlg_paint_preview(dc, (int)SendMessageA(dlg_slider[3], TBM_GETPOS, 0, 0));
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        dlg_done = 1;
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void show_settings(HINSTANCE inst, HWND owner)
{
    INITCOMMONCONTROLSEX icc;
    WNDCLASSA wc;
    RECT r = { 0, 0, 448, 512 };
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    HWND hwnd;
    MSG msg;
    int x, y;

    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_BAR_CLASSES;
    InitCommonControlsEx(&icc);

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = cfg_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_3DFACE + 1);
    wc.lpszClassName = "FlyingToastersCfg";
    RegisterClassA(&wc);

    load_settings();
    AdjustWindowRectEx(&r, style, FALSE, WS_EX_DLGMODALFRAME);
    x = (GetSystemMetrics(SM_CXSCREEN) - (r.right - r.left)) / 2;
    y = (GetSystemMetrics(SM_CYSCREEN) - (r.bottom - r.top)) / 2;
    if (owner && !IsWindow(owner)) owner = NULL;
    hwnd = CreateWindowExA(WS_EX_DLGMODALFRAME, "FlyingToastersCfg", "Flying Toasters Settings", style,
                           x, y, r.right - r.left, r.bottom - r.top, owner, NULL, inst, NULL);
    if (!hwnd) return;
    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    while (!dlg_done && GetMessageA(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageA(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
    }
    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
}

/* ---- entry -------------------------------------------------------------- */

static const char *skip_space(const char *p)
{
    while (*p == ' ' || *p == '\t') p++;
    return p;
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmdline, int show)
{
    WNDCLASSA wc;
    const char *p = skip_space(cmdline);
    char mode = 'c';
    HWND arg_hwnd = NULL;
    (void)prev; (void)show;

    if (*p == '/' || *p == '-') {
        mode = (char)tolower((unsigned char)p[1]);
        p += 2;
        if (*p == ':' || *p == ' ') p++;
        p = skip_space(p);
        if (*p) arg_hwnd = (HWND)(UINT_PTR)_strtoui64(p, NULL, 10);
    }

    rng_state ^= (uint32_t)GetTickCount();
    if (!rng_state) rng_state = 1;

    if (mode != 's' && mode != 'p') {
        show_settings(inst, arg_hwnd);
        return 0;
    }

    SetProcessDPIAware();
    timeBeginPeriod(1);
    load_settings();

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = inst;
    wc.hCursor = NULL;
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = "FlyingToastersWnd";
    RegisterClassA(&wc);

    if (mode == 'p') {
        RECT r;
        HWND hwnd;
        if (!arg_hwnd) return 0;
        preview_mode = 1;
        preview_parent = arg_hwnd;
        GetClientRect(arg_hwnd, &r);
        hwnd = CreateWindowExA(0, "FlyingToastersWnd", "Flying Toasters", WS_CHILD | WS_VISIBLE,
                               0, 0, r.right, r.bottom, arg_hwnd, NULL, inst, NULL);
        if (!hwnd) return 0;
        scenes[scene_count++] = scene_create(hwnd, r.right, r.bottom);
    } else {
        EnumDisplayMonitors(NULL, NULL, monitor_proc, (LPARAM)inst);
        if (scene_count == 0) return 0;
        ShowCursor(FALSE);
        SetForegroundWindow(scenes[0]->hwnd);
    }

    run();
    return 0;
}
