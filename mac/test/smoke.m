// Loads the built .saver, runs every background for a number of frames, renders each to a PNG
// and fails if a frame is blank or the settings sheet cannot be created.
#import <Cocoa/Cocoa.h>
#import <ScreenSaver/ScreenSaver.h>

static NSString *const kModule = @"local.flyingtoasters.saver";

// share of sampled pixels that are close to white (clouds on the blue sky)
static int WhiteSamples(NSBitmapImageRep *rep)
{
    int n = 0;
    for (NSInteger y = 0; y < rep.pixelsHigh; y += 5) {
        for (NSInteger x = 0; x < rep.pixelsWide; x += 5) {
            NSColor *c = [[rep colorAtX:x y:y] colorUsingColorSpace:[NSColorSpace sRGBColorSpace]];
            if (c && c.redComponent > 0.92 && c.greenComponent > 0.92 && c.blueComponent > 0.92) n++;
        }
    }
    return n;
}

static int DistinctSamples(NSBitmapImageRep *rep)
{
    NSMutableSet *seen = [NSMutableSet set];
    NSInteger w = rep.pixelsWide, h = rep.pixelsHigh;
    for (NSInteger y = 0; y < h; y += 7) {
        for (NSInteger x = 0; x < w; x += 7) {
            NSColor *c = [[rep colorAtX:x y:y] colorUsingColorSpace:[NSColorSpace sRGBColorSpace]];
            if (!c) continue;
            [seen addObject:@((int)(c.redComponent * 31) * 1024 + (int)(c.greenComponent * 31) * 32 + (int)(c.blueComponent * 31))];
        }
    }
    return (int)seen.count;
}

int main(int argc, const char *argv[])
{
    @autoreleasepool {
        if (argc < 3) {
            fprintf(stderr, "usage: smoke <saver> <outdir>\n");
            return 2;
        }
        [NSApplication sharedApplication];
        NSBundle *bundle = [NSBundle bundleWithPath:[NSString stringWithUTF8String:argv[1]]];
        if (!bundle || ![bundle load]) {
            fprintf(stderr, "FAIL: could not load bundle\n");
            return 1;
        }
        Class cls = bundle.principalClass;
        if (!cls) {
            fprintf(stderr, "FAIL: no principal class\n");
            return 1;
        }
        NSString *out = [NSString stringWithUTF8String:argv[2]];
        [[NSFileManager defaultManager] createDirectoryAtPath:out withIntermediateDirectories:YES attributes:nil error:nil];

        NSArray *names = @[ @"black", @"night-sky", @"blue-sky", @"thunderstorm", @"classic", @"snow", @"fog" ];
        int failures = 0;
        ScreenSaverDefaults *d = [ScreenSaverDefaults defaultsForModuleWithName:kModule];
        for (NSInteger bg = 0; bg < (NSInteger)names.count; bg++) {
            for (NSInteger pattern = 0; pattern < 2; pattern++) {
                [d setInteger:bg forKey:@"Background"];
                [d setInteger:pattern forKey:@"Pattern"];
                [d setInteger:100 forKey:@"Rain"];
                [d setInteger:200 forKey:@"Lightning"];
                [d synchronize];
                ScreenSaverView *view = [[cls alloc] initWithFrame:NSMakeRect(0, 0, 1280, 720) isPreview:NO];
                if (!view) {
                    fprintf(stderr, "FAIL: view not created (background %ld)\n", (long)bg);
                    failures++;
                    continue;
                }
                for (int i = 0; i < 90; i++) {
                    [view animateOneFrame];
                    [NSThread sleepForTimeInterval:0.02];
                }
                NSRect b = view.bounds;
                NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:b];
                [view cacheDisplayInRect:b toBitmapImageRep:rep];
                int distinct = DistinctSamples(rep);
                NSString *file = [NSString stringWithFormat:@"%@/%@-%@.png", out, names[bg], pattern ? @"random" : @"diagonal"];
                [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:file atomically:YES];
                // the classic mode is strictly black and white, so it only needs both colours present
                if (bg == 2 && WhiteSamples(rep) < 40) {
                    fprintf(stderr, "FAIL: %s has no visible clouds\n", file.UTF8String);
                    failures++;
                }
                if (distinct < (bg == 4 ? 2 : 6)) {
                    fprintf(stderr, "FAIL: %s looks blank (%d colours)\n", file.UTF8String, distinct);
                    failures++;
                } else {
                    printf("ok   %s (%d colours)\n", file.UTF8String, distinct);
                }
            }
        }
        ScreenSaverView *view = [[cls alloc] initWithFrame:NSMakeRect(0, 0, 640, 360) isPreview:YES];
        if (![view hasConfigureSheet] || ![view configureSheet]) {
            fprintf(stderr, "FAIL: settings sheet\n");
            failures++;
        } else {
            printf("ok   settings sheet\n");
        }
        [d removeObjectForKey:@"Background"];
        [d removeObjectForKey:@"Pattern"];
        [d synchronize];
        return failures ? 1 : 0;
    }
}
