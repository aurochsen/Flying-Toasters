/*
 * Flying Toasters screensaver for macOS.
 */
#import <ScreenSaver/ScreenSaver.h>
#import <QuartzCore/QuartzCore.h>
#import <ImageIO/ImageIO.h>

#define WING_FRAMES 10
#define TOAST_LEVELS 21
#define WING_MS 30.0
#define REF_HEIGHT 719.0
#define MAX_ACTORS 512
#define MAX_STARS 6000
#define MAX_CLOUDS 64
#define MAX_DROPS 6000
#define MAX_FLAKES 6000
#define FOG_VARIANTS 4
#define MAX_SEGS 320
#define RAIN_SLANT 0.28
#define CLOUD_VARIANTS 4

static const double kSpeeds[3] = { 167.0, 250.0, 400.0 }; /* points per second at REF_HEIGHT, 45 degrees down-left */

static NSString *const kSpeedKey = @"Speed";
static NSString *const kDensityKey = @"Density";
static NSString *const kWingsKey = @"Wings";
static NSString *const kToastKey = @"Toast";
static NSString *const kBackgroundKey = @"Background";
static NSString *const kRainKey = @"Rain";
static NSString *const kLightningKey = @"Lightning";
static NSString *const kPatternKey = @"Pattern";
static NSString *const kToastCountKey = @"ToastCount";

typedef struct {
    double x, y;   /* y measured from the top edge */
    double size, base, rate, phase, twinkle;
    int warm;
} Star;

typedef struct {
    int kind, big, front;
    double x, y, speed;
} Cloud;

typedef struct {
    double x, y, r, vy, drift, phase, sway, alpha;
} Flake;

typedef struct {
    double x, y, vy, len;
} Drop;

typedef struct {
    double x0, y0, x1, y1;
    int branch;
} Seg;

typedef struct {
    int kind;      /* 0 toaster, 1 toast */
    double x, y;   /* y measured from the top edge */
    double speed, vx, vy;
    int phase;
} Actor;

static int ClampInt(NSInteger v, int lo, int hi)
{
    return (int)(v < lo ? lo : v > hi ? hi : v);
}

static NSString *ToastName(int v)
{
    return v <= 15 ? @"Light" : v <= 40 ? @"Golden" : v <= 60 ? @"Medium" : v <= 85 ? @"Dark" : @"Burnt";
}

static int ToastLevel(int setting)
{
    return (setting * (TOAST_LEVELS - 1) + 50) / 100;
}

static CGImageRef LoadImage(NSString *name)
{
    NSBundle *bundle = [NSBundle bundleForClass:NSClassFromString(@"ToastersView")];
    NSURL *url = [bundle URLForResource:name withExtension:@"png"];
    if (!url) return NULL;
    CGImageSourceRef src = CGImageSourceCreateWithURL((__bridge CFURLRef)url, NULL);
    if (!src) return NULL;
    CGImageRef img = CGImageSourceCreateImageAtIndex(src, 0, NULL);
    CFRelease(src);
    return img;
}

@interface ToastersView : ScreenSaverView {
    CGImageRef toasterFrames[WING_FRAMES];
    CGImageRef toastImage;
    CGImageRef toastSheet;
    CGImageRef toasterMono[WING_FRAMES];
    CGImageRef toastMonoImage;
    CGImageRef toastMonoSheet;
    size_t toasterW, toasterH, toastW, toastH;
    Actor actors[MAX_ACTORS];
    int actorCount;
    double unit;
    CFTimeInterval startTime, lastTime;
    int speedSetting, densitySetting, wingSetting, toastSetting, backgroundSetting, rainSetting, lightningSetting, patternSetting, toastCountSetting;
    CGImageRef moonImage;
    CGImageRef cloudFrames[CLOUD_VARIANTS];
    CGImageRef stormFrames[CLOUD_VARIANTS];
    CGImageRef fogFrames[FOG_VARIANTS];
    size_t fogW, fogH;
    Flake flakes[MAX_FLAKES];
    int flakeCount;
    size_t moonW, moonH, cloudW, cloudH;
    Star stars[MAX_STARS];
    int starCount;
    Cloud clouds[MAX_CLOUDS];
    int cloudCount;
    Drop drops[MAX_DROPS];
    int dropCount;
    Seg segs[MAX_SEGS];
    int segCount;
    BOOL boltOn;
    double boltStart, nextStrike;
}
@property (strong) NSWindow *sheet;
@property (strong) NSArray<NSSlider *> *sliders;
@property (strong) NSArray<NSTextField *> *valueLabels;
@property (strong) NSImageView *toastPreview;
@property (strong) NSPopUpButton *backgroundPopup;
@property (strong) NSPopUpButton *patternPopup;
@end

@implementation ToastersView

- (ScreenSaverDefaults *)defaults
{
    NSString *module = [[NSBundle bundleForClass:[self class]] bundleIdentifier];
    ScreenSaverDefaults *d = [ScreenSaverDefaults defaultsForModuleWithName:module];
    [d registerDefaults:@{ kSpeedKey: @100, kDensityKey: @100, kWingsKey: @100, kToastKey: @50, kBackgroundKey: @0, kRainKey: @100, kLightningKey: @100, kPatternKey: @0, kToastCountKey: @100 }];
    return d;
}

- (void)loadSettings
{
    ScreenSaverDefaults *d = [self defaults];
    speedSetting = ClampInt([d integerForKey:kSpeedKey], 10, 300);
    densitySetting = ClampInt([d integerForKey:kDensityKey], 25, 300);
    wingSetting = ClampInt([d integerForKey:kWingsKey], 25, 300);
    toastSetting = ClampInt([d integerForKey:kToastKey], 0, 100);
    backgroundSetting = ClampInt([d integerForKey:kBackgroundKey], 0, 6);
    toastCountSetting = ClampInt([d integerForKey:kToastCountKey], 0, 300);
    patternSetting = ClampInt([d integerForKey:kPatternKey], 0, 1);
    rainSetting = ClampInt([d integerForKey:kRainKey], 0, 200);
    lightningSetting = ClampInt([d integerForKey:kLightningKey], 0, 200);
}

- (void)loadArtwork
{
    CGImageRef sheet = LoadImage(@"toaster");
    if (sheet) {
        size_t fw = CGImageGetWidth(sheet) / WING_FRAMES;
        size_t fh = CGImageGetHeight(sheet);
        toasterW = fw;
        toasterH = fh;
        for (int i = 0; i < WING_FRAMES; i++) {
            toasterFrames[i] = CGImageCreateWithImageInRect(sheet, CGRectMake(i * fw, 0, fw, fh));
        }
        CGImageRelease(sheet);
    }
    moonImage = LoadImage(@"moon");
    if (moonImage) {
        moonW = CGImageGetWidth(moonImage);
        moonH = CGImageGetHeight(moonImage);
    }
    CGImageRef cloudSheet = LoadImage(@"cloud");
    if (cloudSheet) {
        cloudW = CGImageGetWidth(cloudSheet) / CLOUD_VARIANTS;
        cloudH = CGImageGetHeight(cloudSheet);
        for (int i = 0; i < CLOUD_VARIANTS; i++) {
            cloudFrames[i] = CGImageCreateWithImageInRect(cloudSheet, CGRectMake(i * cloudW, 0, cloudW, cloudH));
        }
        CGImageRelease(cloudSheet);
    }
    CGImageRef fog = LoadImage(@"fog");
    if (fog) {
        fogW = CGImageGetWidth(fog) / FOG_VARIANTS;
        fogH = CGImageGetHeight(fog);
        for (int i = 0; i < FOG_VARIANTS; i++) {
            fogFrames[i] = CGImageCreateWithImageInRect(fog, CGRectMake(i * fogW, 0, fogW, fogH));
        }
        CGImageRelease(fog);
    }
    CGImageRef storm = LoadImage(@"stormcloud");
    if (storm) {
        size_t sw = CGImageGetWidth(storm) / CLOUD_VARIANTS;
        for (int i = 0; i < CLOUD_VARIANTS; i++) {
            stormFrames[i] = CGImageCreateWithImageInRect(storm, CGRectMake(i * sw, 0, sw, CGImageGetHeight(storm)));
        }
        CGImageRelease(storm);
    }
    CGImageRef monoSheet = LoadImage(@"toaster_mono");
    if (monoSheet) {
        size_t mw = CGImageGetWidth(monoSheet) / WING_FRAMES;
        for (int i = 0; i < WING_FRAMES; i++) {
            toasterMono[i] = CGImageCreateWithImageInRect(monoSheet, CGRectMake(i * mw, 0, mw, CGImageGetHeight(monoSheet)));
        }
        CGImageRelease(monoSheet);
    }
    toastMonoSheet = LoadImage(@"toast_mono");
    toastSheet = LoadImage(@"toast");
    if (toastSheet) {
        toastW = CGImageGetWidth(toastSheet) / TOAST_LEVELS;
        toastH = CGImageGetHeight(toastSheet);
    }
}

- (void)selectToast
{
    if (toastMonoImage) { CGImageRelease(toastMonoImage); toastMonoImage = NULL; }
    if (toastMonoSheet) {
        toastMonoImage = CGImageCreateWithImageInRect(toastMonoSheet,
            CGRectMake(ToastLevel(toastSetting) * toastW, 0, toastW, toastH));
    }
    if (toastImage) { CGImageRelease(toastImage); toastImage = NULL; }
    if (toastSheet) {
        toastImage = CGImageCreateWithImageInRect(toastSheet,
            CGRectMake(ToastLevel(toastSetting) * toastW, 0, toastW, toastH));
    }
}

- (instancetype)initWithFrame:(NSRect)frame isPreview:(BOOL)isPreview
{
    self = [super initWithFrame:frame isPreview:isPreview];
    if (self) {
        [self setAnimationTimeInterval:1.0 / 60.0];
        [self loadSettings];
        [self loadArtwork];
        [self selectToast];
        startTime = lastTime = CACurrentMediaTime();
        [self rebuildScene];
    }
    return self;
}

- (void)dealloc
{
    for (int i = 0; i < WING_FRAMES; i++) {
        if (toasterFrames[i]) CGImageRelease(toasterFrames[i]);
    }
    if (toastImage) CGImageRelease(toastImage);
    if (toastMonoImage) CGImageRelease(toastMonoImage);
    if (toastMonoSheet) CGImageRelease(toastMonoSheet);
    for (int i = 0; i < WING_FRAMES; i++) {
        if (toasterMono[i]) CGImageRelease(toasterMono[i]);
    }
    for (int i = 0; i < FOG_VARIANTS; i++) {
        if (fogFrames[i]) CGImageRelease(fogFrames[i]);
    }
    if (toastSheet) CGImageRelease(toastSheet);
    if (moonImage) CGImageRelease(moonImage);
    for (int i = 0; i < CLOUD_VARIANTS; i++) {
        if (cloudFrames[i]) CGImageRelease(cloudFrames[i]);
        if (stormFrames[i]) CGImageRelease(stormFrames[i]);
    }
}

- (void)setFrameSize:(NSSize)newSize
{
    [super setFrameSize:newSize];
    [self rebuildScene];
}

/* ---- scene ---- */

- (void)spawn:(Actor *)a scatter:(BOOL)scatter
{
    double w = (a->kind == 0 ? toasterW : toastW) * unit;
    double h = (a->kind == 0 ? toasterH : toastH) * unit;
    double width = self.bounds.size.width, height = self.bounds.size.height;
    a->speed = kSpeeds[arc4random_uniform(3)] * unit * speedSetting / 100.0;
    a->phase = (int)arc4random_uniform(WING_FRAMES);
    if (patternSetting == 0) {
        a->vx = -a->speed;
        a->vy = a->speed;
    } else {
        /* any heading from slightly upward to steeply downward, always drifting left */
        double ang = (-25.0 + drand48() * 105.0) * M_PI / 180.0;
        a->vx = -cos(ang) * a->speed * M_SQRT2;
        a->vy = sin(ang) * a->speed * M_SQRT2;
    }
    if (scatter) {
        a->x = drand48() * (width + w) - w * 0.5;
        a->y = drand48() * (height + h) - h * 0.5;
        return;
    }
    if (patternSetting == 0) {
        double p = drand48() * (width + height);
        if (p <= width) {
            a->x = p - w * 0.5;
            a->y = -h;
        } else {
            a->x = width;
            a->y = -h + (p - width);
        }
        return;
    }
    /* trace back from a random point on screen to the edge the actor came in from */
    double tx = drand48() * width, ty = drand48() * height;
    double tau = (width - tx) / -a->vx;
    double tauY = a->vy > 0 ? (ty + h) / a->vy : (height - ty) / -a->vy;
    if (tauY < tau) tau = tauY;
    a->x = tx - a->vx * tau;
    a->y = ty - a->vy * tau;
}

static int CompareActors(const void *l, const void *r)
{
    double d = ((const Actor *)l)->speed - ((const Actor *)r)->speed;
    return d < 0 ? -1 : d > 0 ? 1 : 0;
}

- (void)rebuildScene
{
    double width = self.bounds.size.width, height = self.bounds.size.height;
    if (height < 1 || !toasterW) { actorCount = 0; return; }
    unit = height / REF_HEIGHT;
    int toasters = (int)(width * height / (100000.0 * unit * unit) * densitySetting / 100.0 + 0.5);
    if (toasters < 1) toasters = 1;
    int toasts = (int)(toasters * 0.25 * toastCountSetting / 100.0 + 0.5);
    if (toasts < 1 && toastCountSetting > 0) toasts = 1;
    if (toasters + toasts > MAX_ACTORS) {
        toasters = MAX_ACTORS * 4 / 5;
        toasts = MAX_ACTORS - toasters;
    }
    actorCount = toasters + toasts;
    for (int i = 0; i < actorCount; i++) {
        actors[i].kind = i < toasters ? 0 : 1;
        [self spawn:&actors[i] scatter:YES];
    }
    qsort(actors, actorCount, sizeof(Actor), CompareActors);

    starCount = (int)(width * height / 4500.0);
    if (starCount > MAX_STARS) starCount = MAX_STARS;
    for (int i = 0; i < starCount; i++) {
        Star *st = &stars[i];
        st->x = drand48() * width;
        st->y = drand48() * height;
        st->size = drand48() < 0.12 ? 1.8 : 1.0;
        st->base = 0.35 + drand48() * 0.65;
        st->rate = 0.6 + drand48() * 2.2;
        st->phase = drand48() * 6.28;
        st->twinkle = drand48() < 0.3 ? 0.5 : 0.0;
        st->warm = drand48() < 0.2;
    }

    cloudCount = (int)(width * height / (170000.0 * unit * unit) + 0.5);
    if (cloudCount < 4) cloudCount = 4;
    if (cloudCount > MAX_CLOUDS) cloudCount = MAX_CLOUDS;
    for (int i = 0; i < cloudCount; i++) {
        clouds[i].kind = i % CLOUD_VARIANTS;
        clouds[i].big = (i / CLOUD_VARIANTS) % 2;
        [self spawnCloud:&clouds[i] scatter:YES];
    }

    if (backgroundSetting == 3) {
        cloudCount = (int)(width * height / (120000.0 * unit * unit) + 0.5);
        if (cloudCount < 5) cloudCount = 5;
        if (cloudCount > MAX_CLOUDS) cloudCount = MAX_CLOUDS;
        for (int i = 0; i < cloudCount; i++) {
            clouds[i].kind = i % CLOUD_VARIANTS;
            clouds[i].big = (i / CLOUD_VARIANTS) % 2;
            [self spawnCloud:&clouds[i] scatter:YES];
        }
    }
    if (backgroundSetting == 6) {
        cloudCount = (int)(width * height / (100000.0 * unit * unit) + 0.5);
        if (cloudCount < 4) cloudCount = 4;
        if (cloudCount > MAX_CLOUDS) cloudCount = MAX_CLOUDS;
        for (int i = 0; i < cloudCount; i++) {
            clouds[i].kind = i % FOG_VARIANTS;
            clouds[i].big = (i / FOG_VARIANTS) % 2;
            clouds[i].front = i % 2;
            [self spawnCloud:&clouds[i] scatter:YES];
        }
    }
    flakeCount = (int)(width * height / 5000.0 * rainSetting / 100.0);
    if (flakeCount > MAX_FLAKES) flakeCount = MAX_FLAKES;
    for (int i = 0; i < flakeCount; i++) [self resetFlake:&flakes[i] scatter:YES];
    dropCount = (int)(width * height / 2200.0 * rainSetting / 100.0);
    if (dropCount > MAX_DROPS) dropCount = MAX_DROPS;
    for (int i = 0; i < dropCount; i++) [self resetDrop:&drops[i] scatter:YES];
    boltOn = NO;
    nextStrike = 0;
}

- (void)resetFlake:(Flake *)f scatter:(BOOL)scatter
{
    double width = self.bounds.size.width, height = self.bounds.size.height;
    f->r = (1.0 + drand48() * 2.2) * (unit > 1.0 ? unit : 1.0);
    f->x = drand48() * (width + height * 0.3);
    f->y = scatter ? drand48() * height : -f->r * 2;
    f->vy = (35.0 + drand48() * 70.0) * unit * (0.6 + f->r / 3.2 * 0.6);
    f->drift = (8.0 + drand48() * 18.0) * unit;
    f->phase = drand48() * 6.28;
    f->sway = 0.6 + drand48() * 1.4;
    f->alpha = 0.55 + drand48() * 0.4;
}

- (double)cloudScale:(const Cloud *)c
{
    if (backgroundSetting == 6) return unit * (c->big ? 2.6 : 1.6);
    if (backgroundSetting == 3) return unit * (c->big ? 2.6 : 1.8);
    return unit * (c->big ? 1.5 : 0.9);
}

- (void)resetDrop:(Drop *)d scatter:(BOOL)scatter
{
    double width = self.bounds.size.width, height = self.bounds.size.height;
    d->len = (14.0 + drand48() * 14.0) * unit;
    d->vy = (1100.0 + drand48() * 600.0) * unit;
    d->x = drand48() * (width + height * 0.3);
    d->y = scatter ? drand48() * height : -d->len;
}

- (void)makeBolt
{
    double width = self.bounds.size.width, height = self.bounds.size.height;
    double x = width * (0.08 + drand48() * 0.84), y = -6;
    double endY = height * (0.55 + drand48() * 0.4);
    int branches = 0;
    segCount = 0;
    while (y < endY && segCount < MAX_SEGS - 10) {
        double nx = x + (drand48() - 0.5) * 60 * unit;
        double ny = y + (14 + drand48() * 18) * unit;
        segs[segCount++] = (Seg){ x, y, nx, ny, 0 };
        if (branches < 4 && drand48() < 0.22) {
            branches++;
            double dir = drand48() < 0.5 ? -1 : 1;
            double bx = nx, by = ny;
            int steps = 3 + (int)(drand48() * 5);
            for (int k = 0; k < steps && segCount < MAX_SEGS; k++) {
                double bnx = bx + dir * (8 + drand48() * 18) * unit + (drand48() - 0.5) * 8 * unit;
                double bny = by + (8 + drand48() * 14) * unit;
                segs[segCount++] = (Seg){ bx, by, bnx, bny, 1 };
                bx = bnx; by = bny;
            }
        }
        x = nx; y = ny;
    }
    boltOn = YES;
    boltStart = CACurrentMediaTime();
}

static double BoltIntensity(double t)
{
    if (t < 0.07) return 1.0;
    if (t < 0.13) return 0.25;
    if (t < 0.22) return 0.95;
    return 0.9 * exp(-(t - 0.22) * 5.5);
}

- (void)spawnCloud:(Cloud *)c scatter:(BOOL)scatter
{
    double scale = [self cloudScale:c];
    double w = cloudW * scale, h = cloudH * scale;
    double width = self.bounds.size.width, height = self.bounds.size.height;
    if (backgroundSetting == 6) {
        w = fogW * scale;
        h = fogH * scale;
        c->speed = (8.0 + drand48() * 16.0) * unit * (c->front ? 0.5 : 1.0);
        c->x = scatter ? drand48() * (width + w) - w * 0.5 : width + drand48() * width * 0.1;
        c->y = (0.05 + drand48() * 0.9) * height - h * 0.5;
        return;
    }
    if (backgroundSetting == 3) {
        c->speed = (30.0 + drand48() * 40.0) * unit;
        c->x = scatter ? drand48() * (width + w) - w * 0.5 : width + drand48() * width * 0.2;
        c->y = -0.15 * height + drand48() * 0.55 * height;
        return;
    }
    c->speed = (14.0 + drand48() * 26.0) * unit * (c->big ? 1.3 : 1.0);
    if (scatter) {
        c->x = drand48() * (width + w) - w * 0.5;
        c->y = drand48() * height - h * 0.5;
    } else {
        c->x = width + drand48() * width * 0.3;
        c->y = -h + drand48() * height * 0.6;
    }
}

- (void)animateOneFrame
{
    CFTimeInterval now = CACurrentMediaTime();
    double dt = now - lastTime;
    lastTime = now;
    if (dt > 0.05) dt = 0.05;
    double height = self.bounds.size.height;
    for (int i = 0; i < actorCount; i++) {
        Actor *a = &actors[i];
        a->x += a->vx * dt;
        a->y += a->vy * dt;
        double w = (a->kind == 0 ? toasterW : toastW) * unit;
        double h = (a->kind == 0 ? toasterH : toastH) * unit;
        if (a->x < -w || (a->vy > 0 && a->y > height) || (a->vy < 0 && a->y < -h)) [self spawn:a scatter:NO];
    }
    if (backgroundSetting == 5) {
        double t = CACurrentMediaTime() - startTime;
        for (int i = 0; i < flakeCount; i++) {
            Flake *f = &flakes[i];
            f->y += f->vy * dt;
            f->x -= (f->drift + sin(t * f->sway + f->phase) * 14.0 * unit) * dt;
            if (f->y > height + 4 || f->x < -10) [self resetFlake:f scatter:NO];
        }
    }
    if (backgroundSetting == 6) {
        for (int i = 0; i < cloudCount; i++) {
            Cloud *c = &clouds[i];
            c->x -= c->speed * dt;
            if (c->x < -(double)fogW * [self cloudScale:c]) [self spawnCloud:c scatter:NO];
        }
    }
    if (backgroundSetting == 3) {
        for (int i = 0; i < cloudCount; i++) {
            Cloud *c = &clouds[i];
            c->x -= c->speed * dt;
            if (c->x < -(double)cloudW * [self cloudScale:c]) [self spawnCloud:c scatter:NO];
        }
        for (int i = 0; i < dropCount; i++) {
            Drop *d = &drops[i];
            d->x -= RAIN_SLANT * d->vy * dt;
            d->y += d->vy * dt;
            if (d->y > height || d->x < -40) [self resetDrop:d scatter:NO];
        }
        double t = CACurrentMediaTime();
        if (boltOn && t - boltStart > 0.95) boltOn = NO;
        if (lightningSetting > 0 && !boltOn && t - startTime >= nextStrike) {
            [self makeBolt];
            nextStrike = (t - startTime) + (2.5 + drand48() * 6.0) * 100.0 / lightningSetting;
        }
    }
    if (backgroundSetting == 2) {
        for (int i = 0; i < cloudCount; i++) {
            Cloud *c = &clouds[i];
            double d = c->speed * dt;
            c->x -= d;
            c->y += d * 0.5;
            double scale = [self cloudScale:c];
            if (c->x < -(double)cloudW * scale || c->y > height) [self spawnCloud:c scatter:NO];
        }
    }
    [self setNeedsDisplay:YES];
}

- (void)fillGradient:(CGContextRef)ctx top:(const CGFloat *)top bottom:(const CGFloat *)bottom
{
    CGFloat comps[8] = { top[0], top[1], top[2], 1.0, bottom[0], bottom[1], bottom[2], 1.0 };
    CGFloat locs[2] = { 0.0, 1.0 };
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGGradientRef g = CGGradientCreateWithColorComponents(space, comps, locs, 2);
    double height = self.bounds.size.height;
    CGContextDrawLinearGradient(ctx, g, CGPointMake(0, height), CGPointMake(0, 0), 0);
    CGGradientRelease(g);
    CGColorSpaceRelease(space);
}

- (void)drawFog:(CGContextRef)ctx front:(BOOL)front
{
    double height = self.bounds.size.height;
    CGContextSaveGState(ctx);
    CGContextSetAlpha(ctx, front ? 0.7 : 1.0);
    for (int i = 0; i < cloudCount; i++) {
        const Cloud *c = &clouds[i];
        if ((c->front != 0) != front || !fogFrames[c->kind]) continue;
        double scale = [self cloudScale:c];
        double w = fogW * scale, h = fogH * scale;
        CGContextDrawImage(ctx, CGRectMake(c->x, height - c->y - h, w, h), fogFrames[c->kind]);
    }
    CGContextRestoreGState(ctx);
}

- (void)drawBackground:(CGContextRef)ctx
{
    double width = self.bounds.size.width, height = self.bounds.size.height;
    if (backgroundSetting == 1) {
        const CGFloat top[3] = { 4 / 255.0, 6 / 255.0, 18 / 255.0 };
        const CGFloat bottom[3] = { 14 / 255.0, 22 / 255.0, 54 / 255.0 };
        [self fillGradient:ctx top:top bottom:bottom];
        double t = CACurrentMediaTime() - startTime;
        for (int i = 0; i < starCount; i++) {
            const Star *st = &stars[i];
            double a = st->base * (1.0 - st->twinkle + st->twinkle * sin(t * st->rate + st->phase));
            if (st->warm) CGContextSetRGBFillColor(ctx, 1.0, 238 / 255.0, 205 / 255.0, a);
            else CGContextSetRGBFillColor(ctx, 225 / 255.0, 235 / 255.0, 1.0, a);
            CGContextFillRect(ctx, CGRectMake(st->x, height - st->y - st->size, st->size, st->size));
        }
        if (moonImage) {
            double ms = 200.0 * (unit < 0.8 ? 0.8 : unit);
            CGContextDrawImage(ctx, CGRectMake(width * 0.82 - ms / 2, height * 0.8 - ms / 2, ms, ms), moonImage);
        }
    } else if (backgroundSetting == 2) {
        const CGFloat top[3] = { 59 / 255.0, 130 / 255.0, 214 / 255.0 };
        const CGFloat bottom[3] = { 191 / 255.0, 224 / 255.0, 246 / 255.0 };
        [self fillGradient:ctx top:top bottom:bottom];
        for (int i = 0; i < cloudCount; i++) {
            const Cloud *c = &clouds[i];
            double scale = unit * (c->big ? 1.5 : 0.9);
            double w = cloudW * scale, h = cloudH * scale;
            if (cloudFrames[c->kind]) {
                CGContextDrawImage(ctx, CGRectMake(c->x, height - c->y - h, w, h), cloudFrames[c->kind]);
            }
        }
    } else if (backgroundSetting == 5) {
        const CGFloat top[3] = { 28 / 255.0, 34 / 255.0, 48 / 255.0 };
        const CGFloat bottom[3] = { 70 / 255.0, 82 / 255.0, 106 / 255.0 };
        [self fillGradient:ctx top:top bottom:bottom];
    } else if (backgroundSetting == 6) {
        const CGFloat top[3] = { 66 / 255.0, 74 / 255.0, 88 / 255.0 };
        const CGFloat bottom[3] = { 122 / 255.0, 131 / 255.0, 148 / 255.0 };
        [self fillGradient:ctx top:top bottom:bottom];
        [self drawFog:ctx front:NO];
    } else if (backgroundSetting == 3) {
        const CGFloat top[3] = { 18 / 255.0, 22 / 255.0, 32 / 255.0 };
        const CGFloat bottom[3] = { 52 / 255.0, 62 / 255.0, 82 / 255.0 };
        [self fillGradient:ctx top:top bottom:bottom];
        for (int i = 0; i < cloudCount; i++) {
            const Cloud *c = &clouds[i];
            double scale = [self cloudScale:c];
            double w = cloudW * scale, h = cloudH * scale;
            if (stormFrames[c->kind]) {
                CGContextDrawImage(ctx, CGRectMake(c->x, height - c->y - h, w, h), stormFrames[c->kind]);
            }
        }
        if (boltOn) {
            double k = BoltIntensity(CACurrentMediaTime() - boltStart);
            CGContextSetRGBFillColor(ctx, 190 / 255.0, 205 / 255.0, 1.0, 0.24 * k);
            CGContextFillRect(ctx, self.bounds);
            CGContextSetLineCap(ctx, kCGLineCapRound);
            CGContextSetLineJoin(ctx, kCGLineJoinRound);
            const double widths[3] = { 7.0, 3.5, 1.6 };
            const double alphas[3] = { 0.14, 0.35, 1.0 };
            const CGFloat cols[3][3] = { { 126 / 255.0, 164 / 255.0, 1.0 }, { 188 / 255.0, 208 / 255.0, 1.0 }, { 1.0, 1.0, 1.0 } };
            for (int p = 0; p < 3; p++) {
                for (int level = 0; level < 2; level++) {
                    CGContextBeginPath(ctx);
                    for (int s = 0; s < segCount; s++) {
                        if (segs[s].branch != level) continue;
                        CGContextMoveToPoint(ctx, segs[s].x0, height - segs[s].y0);
                        CGContextAddLineToPoint(ctx, segs[s].x1, height - segs[s].y1);
                    }
                    CGContextSetLineWidth(ctx, widths[p] * unit * (level ? 0.55 : 1.0));
                    CGContextSetRGBStrokeColor(ctx, cols[p][0], cols[p][1], cols[p][2], alphas[p] * k);
                    CGContextStrokePath(ctx);
                }
            }
        }
    } else {
        CGFloat v = backgroundSetting == 4 ? 0.0 : 17.0 / 255;
        CGContextSetRGBFillColor(ctx, v, v, v, 1.0);
        CGContextFillRect(ctx, self.bounds);
    }
}

- (BOOL)isOpaque { return YES; }

- (void)drawRect:(NSRect)rect
{
    CGContextRef ctx = [[NSGraphicsContext currentContext] CGContext];
    double height = self.bounds.size.height;
    CGContextSetInterpolationQuality(ctx, backgroundSetting == 4 ? kCGInterpolationNone : kCGInterpolationHigh);
    [self drawBackground:ctx];

    int tick = (int)((CACurrentMediaTime() - startTime) * 1000.0 * wingSetting / 100.0 / WING_MS);
    for (int i = 0; i < actorCount; i++) {
        Actor *a = &actors[i];
        CGImageRef img;
        double w, h;
        if (a->kind == 0) {
            img = (backgroundSetting == 4 && toasterMono[0] ? toasterMono : toasterFrames)[(tick + a->phase) % WING_FRAMES];
            w = toasterW * unit;
            h = toasterH * unit;
        } else {
            img = (backgroundSetting == 4 && toastMonoImage) ? toastMonoImage : toastImage;
            w = toastW * unit;
            h = toastH * unit;
        }
        if (!img) continue;
        CGContextDrawImage(ctx, CGRectMake(a->x, height - a->y - h, w, h), img);
    }

    if (backgroundSetting == 5) {
        CGContextSetRGBFillColor(ctx, 1, 1, 1, 1);
        for (int i = 0; i < flakeCount; i++) {
            const Flake *f = &flakes[i];
            CGContextSetAlpha(ctx, f->alpha);
            CGContextFillEllipseInRect(ctx, CGRectMake(f->x - f->r, height - f->y - f->r, f->r * 2, f->r * 2));
        }
        CGContextSetAlpha(ctx, 1.0);
    }
    if (backgroundSetting == 6) [self drawFog:ctx front:YES];
    if (backgroundSetting == 3) {
        CGContextBeginPath(ctx);
        for (int i = 0; i < dropCount; i++) {
            const Drop *d = &drops[i];
            CGContextMoveToPoint(ctx, d->x, height - d->y);
            CGContextAddLineToPoint(ctx, d->x - RAIN_SLANT * d->len, height - (d->y + d->len));
        }
        CGContextSetLineWidth(ctx, unit > 1.0 ? unit : 1.0);
        CGContextSetRGBStrokeColor(ctx, 175 / 255.0, 195 / 255.0, 225 / 255.0, 0.3);
        CGContextStrokePath(ctx);
    }
}

/* ---- settings sheet ---- */

- (BOOL)hasConfigureSheet { return YES; }

- (NSString *)labelForRow:(NSInteger)row value:(int)v
{
    if (row == 3) return ToastName(v);
    if (row >= 4 && v == 0) return @"Off";
    return [NSString stringWithFormat:@"%d%%", v];
}

- (void)refreshSheetLabels
{
    for (NSInteger i = 0; i < 7; i++) {
        int v = (int)self.sliders[i].integerValue;
        self.valueLabels[i].stringValue = [self labelForRow:i value:v];
    }
    int level = ToastLevel((int)self.sliders[3].integerValue);
    if (toastSheet) {
        CGImageRef one = CGImageCreateWithImageInRect(toastSheet, CGRectMake(level * toastW, 0, toastW, toastH));
        if (one) {
            self.toastPreview.image = [[NSImage alloc] initWithCGImage:one size:NSMakeSize(toastW, toastH)];
            CGImageRelease(one);
        }
    }
}

- (void)sliderMoved:(id)sender { [self refreshSheetLabels]; }

- (void)resetDefaults:(id)sender
{
    int values[7] = { 100, 100, 100, 50, 100, 100, 100 };
    for (NSInteger i = 0; i < 7; i++) self.sliders[i].integerValue = values[i];
    [self.backgroundPopup selectItemAtIndex:0];
    [self.patternPopup selectItemAtIndex:0];
    [self refreshSheetLabels];
}

- (void)acceptSheet:(id)sender
{
    ScreenSaverDefaults *d = [self defaults];
    [d setInteger:self.sliders[0].integerValue forKey:kSpeedKey];
    [d setInteger:self.sliders[1].integerValue forKey:kDensityKey];
    [d setInteger:self.sliders[2].integerValue forKey:kWingsKey];
    [d setInteger:self.sliders[3].integerValue forKey:kToastKey];
    [d setInteger:self.sliders[4].integerValue forKey:kRainKey];
    [d setInteger:self.sliders[5].integerValue forKey:kLightningKey];
    [d setInteger:self.sliders[6].integerValue forKey:kToastCountKey];
    [d setInteger:self.backgroundPopup.indexOfSelectedItem forKey:kBackgroundKey];
    [d setInteger:self.patternPopup.indexOfSelectedItem forKey:kPatternKey];
    [d synchronize];
    [self loadSettings];
    [self selectToast];
    [self rebuildScene];
    [NSApp endSheet:self.sheet];
}

- (void)cancelSheet:(id)sender
{
    [NSApp endSheet:self.sheet];
}

- (NSWindow *)configureSheet
{
    [self loadSettings];
    NSWindow *win = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 460, 566)
                                                styleMask:NSWindowStyleMaskTitled
                                                  backing:NSBackingStoreBuffered
                                                    defer:NO];
    NSView *content = win.contentView;
    NSArray<NSString *> *names = @[ @"Speed", @"Number of toasters", @"Wing flapping", @"Toast doneness", @"Rain / snow", @"Lightning (storm)", @"Toast slices" ];
    double mins[7] = { 10, 25, 25, 0, 0, 0, 0 };
    double maxs[7] = { 300, 300, 300, 100, 200, 200, 300 };
    int values[7] = { speedSetting, densitySetting, wingSetting, toastSetting, rainSetting, lightningSetting, toastCountSetting };
    NSMutableArray<NSSlider *> *sliders = [NSMutableArray array];
    NSMutableArray<NSTextField *> *labels = [NSMutableArray array];

    for (NSInteger i = 0; i < 7; i++) {
        CGFloat y = 516 - i * 44;
        NSTextField *name = [NSTextField labelWithString:names[i]];
        name.frame = NSMakeRect(20, y, 140, 20);
        [content addSubview:name];

        NSSlider *slider = [NSSlider sliderWithValue:values[i] minValue:mins[i] maxValue:maxs[i]
                                              target:self action:@selector(sliderMoved:)];
        slider.frame = NSMakeRect(165, y - 2, 200, 24);
        slider.continuous = YES;
        [content addSubview:slider];
        [sliders addObject:slider];

        NSTextField *value = [NSTextField labelWithString:@""];
        value.frame = NSMakeRect(375, y, 70, 20);
        [content addSubview:value];
        [labels addObject:value];
    }
    self.sliders = sliders;
    self.valueLabels = labels;

    NSTextField *bgName = [NSTextField labelWithString:@"Background"];
    bgName.frame = NSMakeRect(20, 208, 140, 20);
    [content addSubview:bgName];
    self.backgroundPopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(165, 204, 240, 26) pullsDown:NO];
    [self.backgroundPopup addItemsWithTitles:@[ @"Black", @"Night sky with moon", @"Blue sky with clouds", @"Thunderstorm", @"Classic 1980s (black and white)", @"Snow", @"Fog" ]];
    [self.backgroundPopup selectItemAtIndex:backgroundSetting];
    [content addSubview:self.backgroundPopup];

    NSTextField *patternName = [NSTextField labelWithString:@"Flight pattern"];
    patternName.frame = NSMakeRect(20, 164, 140, 20);
    [content addSubview:patternName];
    self.patternPopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(165, 160, 240, 26) pullsDown:NO];
    [self.patternPopup addItemsWithTitles:@[ @"Classic diagonal", @"Random directions" ]];
    [self.patternPopup selectItemAtIndex:patternSetting];
    [content addSubview:self.patternPopup];

    NSTextField *previewName = [NSTextField labelWithString:@"Toast preview"];
    previewName.frame = NSMakeRect(20, 100, 140, 20);
    [content addSubview:previewName];
    self.toastPreview = [[NSImageView alloc] initWithFrame:NSMakeRect(165, 66, 120, 80)];
    self.toastPreview.imageScaling = NSImageScaleProportionallyUpOrDown;
    [content addSubview:self.toastPreview];

    NSButton *defaults = [NSButton buttonWithTitle:@"Defaults" target:self action:@selector(resetDefaults:)];
    defaults.frame = NSMakeRect(20, 16, 90, 30);
    [content addSubview:defaults];
    NSButton *cancel = [NSButton buttonWithTitle:@"Cancel" target:self action:@selector(cancelSheet:)];
    cancel.frame = NSMakeRect(260, 16, 90, 30);
    cancel.keyEquivalent = @"\033";
    [content addSubview:cancel];
    NSButton *ok = [NSButton buttonWithTitle:@"OK" target:self action:@selector(acceptSheet:)];
    ok.frame = NSMakeRect(356, 16, 90, 30);
    ok.keyEquivalent = @"\r";
    [content addSubview:ok];

    [self refreshSheetLabels];
    self.sheet = win;
    return win;
}

@end
