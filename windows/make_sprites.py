#!/usr/bin/env python3
"""Convert the PNG sprites in ../assets into the raw RGBA blobs embedded in the screensaver."""
import os
import sys
from PIL import Image

here = os.path.dirname(os.path.abspath(__file__))
assets = os.path.join(here, '..', 'assets')
FRAMES = 10
LEVELS = 21
CLOUDS = 4

sheet = Image.open(os.path.join(assets, 'toaster.png')).convert('RGBA')
fw = sheet.width // FRAMES
with open(os.path.join(here, 'toaster.rgba'), 'wb') as f:
    for i in range(FRAMES):
        f.write(sheet.crop((i * fw, 0, (i + 1) * fw, sheet.height)).tobytes())

toast = Image.open(os.path.join(assets, 'toast.png')).convert('RGBA')
tw = toast.width // LEVELS
with open(os.path.join(here, 'toast.rgba'), 'wb') as f:
    for i in range(LEVELS):
        f.write(toast.crop((i * tw, 0, (i + 1) * tw, toast.height)).tobytes())

moon = Image.open(os.path.join(assets, 'moon.png')).convert('RGBA')
with open(os.path.join(here, 'moon.rgba'), 'wb') as f:
    f.write(moon.tobytes())

clouds = Image.open(os.path.join(assets, 'cloud.png')).convert('RGBA')
cw = clouds.width // CLOUDS
with open(os.path.join(here, 'cloud.rgba'), 'wb') as f:
    for i in range(CLOUDS):
        f.write(clouds.crop((i * cw, 0, (i + 1) * cw, clouds.height)).tobytes())

storm = Image.open(os.path.join(assets, 'stormcloud.png')).convert('RGBA')
sw = storm.width // CLOUDS
with open(os.path.join(here, 'stormcloud.rgba'), 'wb') as f:
    for i in range(CLOUDS):
        f.write(storm.crop((i * sw, 0, (i + 1) * sw, storm.height)).tobytes())

sheet_m = Image.open(os.path.join(assets, 'toaster_mono.png')).convert('RGBA')
with open(os.path.join(here, 'toaster_mono.rgba'), 'wb') as f:
    for i in range(FRAMES):
        f.write(sheet_m.crop((i * fw, 0, (i + 1) * fw, sheet_m.height)).tobytes())
toast_m = Image.open(os.path.join(assets, 'toast_mono.png')).convert('RGBA')
with open(os.path.join(here, 'toast_mono.rgba'), 'wb') as f:
    for i in range(LEVELS):
        f.write(toast_m.crop((i * tw, 0, (i + 1) * tw, toast_m.height)).tobytes())

fog = Image.open(os.path.join(assets, 'fog.png')).convert('RGBA')
FOGS = 4
fgw = fog.width // FOGS
with open(os.path.join(here, 'fog.rgba'), 'wb') as f:
    for i in range(FOGS):
        f.write(fog.crop((i * fgw, 0, (i + 1) * fgw, fog.height)).tobytes())

with open(os.path.join(here, 'sprites.h'), 'w') as f:
    f.write('#define TOASTER_FRAMES %d\n#define TOASTER_W %d\n#define TOASTER_H %d\n' % (FRAMES, fw, sheet.height))
    f.write('#define MOON_W %d\n#define MOON_H %d\n' % (moon.width, moon.height))
    f.write('#define CLOUD_VARIANTS %d\n#define CLOUD_W %d\n#define CLOUD_H %d\n' % (CLOUDS, cw, clouds.height))
    f.write('#define FOG_VARIANTS %d\n#define FOG_W %d\n#define FOG_H %d\n' % (FOGS, fgw, fog.height))
    f.write('#define TOAST_LEVELS %d\n#define TOAST_W %d\n#define TOAST_H %d\n' % (LEVELS, tw, toast.height))
print('ok', fw, sheet.height, tw, toast.height)
