"""Bake the picture of a menu layout.

Usage:
    python build_scene.py --out DIR [--layout FILE]...

build.sh runs this for the package. Needs Pillow.

Reads  <layout>.json          the layouts (default: all in assets/layouts); they are the source and never written
       textures/, fonts/      the art, next to this script; and the fonts in menu/assets
Writes <layout>.png           all sprites and characters in one grey picture
       <layout>.sprites.json  where each one is in it

White is drawn, black is not, grey is see-through; the menu gives it the layout's colours.

The menu renders 1920x1080 design units into a 1280x720 framebuffer with nearest
sampling, so everything is rasterised here at framebuffer resolution, at its exact
sub-pixel position, and drawn 1:1. Sprites are coverage only; the menu tints them
with the layout's palette.

Element art is stored relative to its element, so moving an element in the layout
moves its art at once. Run this again afterwards to get exact edges for the new
sub-pixel position, and always after changing a panel's height, an icon, the
download strip of a tile, or a text or text size of an options screen or a dialog
(only the characters they use are baked).
"""

import argparse
import glob
import json
import math
import os
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont, ImageOps

HERE = os.path.dirname(os.path.abspath(__file__))
FB = 2.0 / 3.0       # design -> framebuffer
SS = 9               # supersamples per framebuffer pixel (= 6 per design unit)
SD = 6               # supersamples per design unit

TILE_R = 24          # LHomeBtnIconGame picture radius, design units


# --- raster helpers ----------------------------------------------------------
def reduce_ss(im):
    return im.resize((im.width // SS, im.height // SS), Image.BOX)


def rrect_mask(size_ss, x, y, w, h, r, r_top=None):
    """Rounded rect coverage in supersampled pixels (all arguments supersampled)."""
    im = Image.new('L', size_ss, 0)
    d = ImageDraw.Draw(im)
    if r_top is None:
        d.rounded_rectangle((x, y, x + w - 1, y + h - 1), radius=r, fill=255)
    else:
        mid = y + h // 2
        d.rounded_rectangle((x, y, x + w - 1, y + h - 1), radius=r, fill=255, corners=(False, False, True, True))
        d.rectangle((x, y, x + w - 1, mid), fill=0)
        d.rounded_rectangle((x, y, x + w - 1, mid), radius=r_top, fill=255, corners=(True, True, False, False))
    return im


def corner_mask(n, inset, radii):
    """Square of n supersampled pixels, inset on every side; radii: top left, top right, bottom right, bottom left."""
    im = Image.new('L', (n, n), 0)
    half = n // 2 + 1
    for r, x, y in zip(radii, (0, n - half, n - half, 0), (0, 0, n - half, n - half)):
        corner = rrect_mask((n, n), inset, inset, n - 2 * inset, n - 2 * inset, r)
        im.paste(corner.crop((x, y, x + half, y + half)), (x, y))
    return im


class Atlas:
    def __init__(self, width=512):
        self.width = width
        self.sprites = []   # name, image, ox, oy
        self.glyphs = []    # font, phase, cp, image, ox, oy, adv

    def sprite(self, name, im, ox=0, oy=0, trim=False):
        if trim:
            box = im.getbbox()
            im = im.crop(box)
            ox += box[0]
            oy += box[1]
        self.sprites.append((name, im, ox, oy))

    def write(self, path, table):
        self.glyphs.sort(key=lambda g: (g[0], g[2], g[1]))   # the menu searches by font, code point, phase
        if len(self.sprites) > 160 or len(self.glyphs) > 4096:   # S2Kit: kMaxSprites, kMaxGlyphs
            sys.exit('%s: too much art for the menu (%d sprites, %d glyphs)' % (path, len(self.sprites), len(self.glyphs)))
        ims = [s[1] for s in self.sprites] + [g[3] for g in self.glyphs]
        order = sorted(range(len(ims)), key=lambda i: -ims[i].height)
        pos = [None] * len(ims)
        # Each image goes where it ends up highest; art beside a tall sprite keeps the picture (and the
        # memory the menu needs for it) small.
        top = [0] * self.width      # first free row of every column
        seen = {}                   # identical pictures share one place
        for i in order:
            key = (ims[i].size, ims[i].tobytes())
            if key in seen:
                pos[i] = seen[key]
                continue
            w, h = ims[i].width + 1, ims[i].height + 1
            starts = [x for x in range(self.width - w + 1) if x == 0 or top[x] != top[x - 1]]
            y, x = min((max(top[x:x + w]), x) for x in starts)
            pos[i] = seen[key] = (x, y)
            top[x:x + w] = [y + h] * w
        height = (max(top) - 1 + 7) & ~7
        if height > 1536:    # S2Kit: LoadImage
            sys.exit('%s: the picture is %d high, the menu takes 1536' % (path, height))
        sheet = Image.new('L', (self.width, height), 0)
        for im, p in zip(ims, pos):
            sheet.paste(im, p)
        sheet.save(path, optimize=True)

        rows = ['  %s: %s' % (json.dumps(name), json.dumps([*p, im.width, im.height, ox, oy]))
                for (name, im, ox, oy), p in zip(self.sprites, pos)]
        fonts = {}
        for (font, phase, cp, im, ox, oy, adv), p in zip(self.glyphs, pos[len(self.sprites):]):
            row = [cp, phase, *p, im.width, im.height, ox, oy, float("%.9g" % adv)]
            fonts.setdefault(font, []).append('   ' + json.dumps(row))
        with open(table, 'w', encoding='utf-8', newline='\n') as f:
            f.write('{\n "about": "Made by build_scene.py. Pixels of the picture and of the 1280x720 screen.",\n'
                    ' "spriteColumns": ["x", "y", "w", "h", "offsetX", "offsetY"],\n'
                    ' "sprites": {\n' + ',\n'.join(rows) + '\n },\n'
                    ' "fontColumns": ["character", "third of a pixel", "x", "y", "w", "h", "offsetX", "offsetY", "advance"],\n'
                    ' "fonts": {\n' + ',\n'.join('  "%d": [\n%s\n  ]' % (k, ',\n'.join(v)) for k, v in fonts.items())
                    + '\n }\n}\n')
        return height


# --- sprites -----------------------------------------------------------------
def nine_shapes(at, screen):
    """Corner sprites of size 2c+1 with a stretchable middle row and column."""
    def full(c, margin, r, inset=0.0, top=None):
        n = (2 * c + 1) * SS
        m = margin * SS + inset * SS
        return rrect_mask((n, n), m, m, n - 2 * m, n - 2 * m, r * SS, None if top is None else top * SS)

    def nine(name, c, **kw):
        at.sprite(name, reduce_ss(full(c, 0, **kw)))

    def line(name, r, top=None, inner=None):
        # LCmnBtnPartsCursorLine: a 6 unit (4 px) line; r is its outer radius, top that of its upper corners.
        c = math.ceil(r)
        hole = full(c, 4, r - 4) if inner is None else full(c, 4, inner[0], top=inner[1])
        at.sprite(name, reduce_ss(ImageChops.subtract(full(c, 0, r, top=top), hole)))

    def shadow(name, r, margin, sigma, dy, opacity, top=None):
        c = int(math.ceil(r)) + margin
        solid = full(c, margin, r, top=top)
        blur = ImageChops.offset(solid, 0, int(dy * SD)).filter(ImageFilter.GaussianBlur(sigma * SD))
        im = ImageChops.multiply(blur.point(lambda v: int(v * opacity * 4)), ImageChops.invert(solid))
        at.sprite(name, reduce_ss(im))   # stored at 4x opacity to keep 8-bit precision

    if screen == 'dialogs':
        # CmnDlgBase radius 16. The buttons along its bottom follow its corners (LCmnBtnParts* BtnType): all of it
        # (frame 6), the left half (7), the right half (8), or none, for the rows above them.
        nine('dlg', 11, r=16 * FB)
        for name, left, right in (('dlg_btn', 16, 16), ('dlg_btnl', 16, 0), ('dlg_btnr', 0, 16)):
            at.sprite(name, reduce_ss(corner_mask(23 * SS, 0, [r * SD for r in (0, 0, right, left)])))
        for name, left, right in (('dlg_line', 20, 20), ('dlg_linel', 20, 6), ('dlg_liner', 6, 20), ('dlg_linem', 6, 6)):
            outer = (6, 6, right, left)
            c = math.ceil(20 * FB)
            n = (2 * c + 1) * SS
            ring = ImageChops.subtract(corner_mask(n, 0, [r * SD for r in outer]),
                                       corner_mask(n, 4 * SS, [(r - 4) * SD for r in outer]))
            at.sprite(name, reduce_ss(ring))
            m = 12
            solid = corner_mask(n + 2 * m * SS, m * SS, [r * SD for r in outer])
            blur = ImageChops.offset(solid, 0, SD).filter(ImageFilter.GaussianBlur(5 * SD))
            soft = ImageChops.multiply(blur.point(lambda v: int(v * 0.06 * 4)), ImageChops.invert(solid))
            at.sprite(name + '_sh', reduce_ss(soft))
        # LCmnDlgBtnEx: radius 10 with an outline 2 wide, the usual cursor around it.
        nine('dlg_ex', 7, r=10 * FB)
        rim = ImageChops.subtract(full(7, 0, r=10 * FB), full(7, 0, r=8 * FB, inset=2 * FB))
        at.sprite('dlg_exrim', reduce_ss(rim))
        line('dlg_lineex', 16 * FB)
        shadow('dlg_lineex_sh', 16 * FB, 12, 5.0, 1.0, 0.06)
        # LCmnBtnPartsCheck: radius 6, its outline 2 wide.
        nine('chk', 5, r=6 * FB)
        rim = ImageChops.subtract(full(5, 0, r=6 * FB), full(5, 0, r=4 * FB, inset=2 * FB))
        at.sprite('chk_rim', reduce_ss(rim))
        return
    if screen in ('home', 'users'):
        # The footer hints under a finger; the pages' buttons have their own below.
        nine('btn_base', 7, r=10 * FB)
    if screen == 'users':
        # ActSelectPlayer: the picture is a circle of 180, LCmnBtnPartsCursor around the picture,
        # a ring of 204 that leaves a gap of 6.
        nine('pic_base', 60, r=60)
        nine('lit_card', 64, r=64)
        nine('lit_add', 30, r=30)
        shadow('pic_sh', 60, 9, 3.0, 1.5, 0.13)
        line('sel_line', 102 * FB)
        shadow('sel_line_sh', 102 * FB, 12, 5.0, 1.0, 0.06)
        # LCmnBtnAdd: a round island of 84 with the cursor around it.
        nine('add_base', 28, r=42 * FB)
        line('add_line', 48 * FB)
        shadow('add_line_sh', 48 * FB, 12, 5.0, 1.0, 0.06)
        # LCmnBtnIslandNormalM: a pill with the cursor around it.
        nine('skip', 27, r=40 * FB)
        line('skip_line', 46 * FB)
        shadow('skip_line_sh', 46 * FB, 12, 5.0, 1.0, 0.06)
        return
    if screen in ('options', 'settings'):
        # LCmnBtnPartsBaseFill radius 10, LCmnBtnPartsCursor around it, BgDialogPlate radius 16.
        nine('btn_base', 7, r=10 * FB)
        line('btn_line', 16 * FB)
        shadow('btn_line_sh', 16 * FB, 12, 5.0, 1.0, 0.06)
        nine('card', 11, r=16 * FB)
        if screen == 'settings':
            # CmnPopupMenu P_Base: radius 24, a rim of 1, and a shadow of blur 8 at 0.16, 2 down.
            nine('pop', 17, r=24 * FB)
            rim = ImageChops.subtract(full(17, 0, r=24 * FB), full(17, 0, r=23 * FB, inset=FB))
            at.sprite('pop_rim', reduce_ss(rim))
            shadow('pop_sh', 24 * FB, 8, 4.0, 2.0, 0.16)
            # LSetKeyMeter: P_Base, a disc 210 across.
            nine('disc', 70, r=105 * FB)
        # P_MeterBase of the storage meters: an outline 2 wide, radius 4.
        at.sprite('meter', reduce_ss(ImageChops.subtract(full(3, 0, r=4 * FB), full(3, 0, r=2 * FB, inset=2 * FB))))
        if screen == 'settings':
            # The bars themselves (LSetMeterDataMng, LCmnMeterDataMngSide): their materials round the corners all
            # the way, on 16 high the ends are half circles. The fill is the inside of the 2 wide outline.
            # Measured on a capture: the bar is 478 by 22, an outline 3 wide, 2 clear all round, then the
            # fill. In framebuffer pixels on a bar 14 high: 2, 1 and 8.
            at.sprite('bar_rim', reduce_ss(ImageChops.subtract(full(7, 0, r=7), full(7, 0, r=5, inset=2))))
            nine('bar_fill', 4, r=4)
            # LCmnBtnPartsBaseFillAccent, the Move button of DtmMoveApp: btn_base's radius of 10, and a shadow
            # of blur 12, 2 down.
            shadow('fill_sh', 10 * FB, 10, 6.0, 2.0, 0.16)
        return
    nine('tile', 17, r=16)
    nine('tile_in', 17, r=(TILE_R - 5) * FB, inset=5 * FB)
    shadow('tile_sh', 16, 9, 3.0, 1.5, 0.13)
    # Game tile: LCmnBtnPartsCursorInnerCursor, margin 6, fill radius 29, line around it.
    nine('tile_fill', 20, r=29 * FB)
    line('tile_line', 24)
    shadow('tile_line_sh', 24, 12, 5.0, 1.0, 0.06)
    # Applet button: LCmnBtnPartsBasePlane 114 and LCmnBtnPartsCursor (margin 0).
    nine('applet_base', 38, r=38)
    nine('lit_applet', 40, r=40)
    nine('lit_tile', 17, r=23 * FB)
    line('applet_line', 42)
    shadow('applet_line_sh', 42, 12, 5.0, 1.0, 0.06)
    # My Page button: LCmnBtnPartsBaseFill 90 and LCmnBtnPartsCursor (margin 0).
    nine('user_base', 30, r=30)
    line('user_line', 34)
    shadow('user_line_sh', 34, 12, 5.0, 1.0, 0.06)


def origin_of(e):
    """Element position on the framebuffer grid, rounded as the menu does."""
    return math.floor(e['x'] * FB + 0.5), math.floor(e['y'] * FB + 0.5)


def placed(at, name, bbox, paint, origin=(0, 0)):
    """Rasterise paint(draw canvas) covering the design bbox; offsets are framebuffer px from origin."""
    x0, y0 = math.floor(bbox[0] * FB), math.floor(bbox[1] * FB)
    x1, y1 = math.ceil(bbox[2] * FB), math.ceil(bbox[3] * FB)
    canvas = Image.new('L', ((x1 - x0) * SS, (y1 - y0) * SS), 0)
    paint(canvas, lambda v: v * SD - x0 * SS, lambda v: v * SD - y0 * SS)
    at.sprite(name, reduce_ss(canvas), x0 - origin[0], y0 - origin[1], trim=True)


def tex_paint(im, cx, cy, size, height=None):
    height = height or size

    def paint(canvas, sx, sy):
        n = (int(round(size * SD)), int(round(height * SD)))
        canvas.paste(im.resize(n, Image.BICUBIC), (int(round(sx(cx - size / 2))), int(round(sy(cy - height / 2)))))
    return paint


def shape_paint(kind, box, r=0):
    def paint(canvas, sx, sy):
        b = (sx(box[0]), sy(box[1]), sx(box[2]) - 1, sy(box[3]) - 1)
        d = ImageDraw.Draw(canvas)
        if kind == 'ellipse':
            d.ellipse(b, fill=255)
        else:
            d.rounded_rectangle(b, radius=r * SD, fill=255)
    return paint


CARD_INKS = (((40, 40, 40), 'shell'), ((0, 0, 0), 'slot'), ((230, 0, 18), 'red'), ((224, 224, 224), 'label'),
             ((255, 255, 255), 'arrow'))


def channels(tex, name):
    return Image.open(os.path.join(tex, name + '.png')).convert('RGBA').split()


def centred(cx, cy, size):
    return (cx - size / 2, cy - size / 2, cx + size / 2, cy + size / 2)


def of_type(layout, kind):
    return [e for e in layout['elements'] if e['type'] == kind]


def footer_sprites(at, layout):
    # Joy-Con pair of the footer. The stock texture is not in the qlaunch rip (only the FF-00 fallback
    # is), so this is drawn from the shapes measured in a stock screenshot, in framebuffer pixels.
    def joycons(canvas, sx, sy):
        d = ImageDraw.Draw(canvas)
        def disc(x, y, r):
            d.ellipse((sx((x - r) / FB), sy((y - r) / FB), sx((x + r) / FB) - 1, sy((y + r) / FB) - 1), fill=0)
        for left, stick, keys, right_side in ((67, (75.5, 669.5), (75.5, 682.7), False),
                                              (92, (100.0, 684.8), (100.0, 671.5), True)):
            # Pillow caps the radius at half the width, so round a double-wide box and keep one half.
            x0, y0, x1, y1 = (int(sx(left / FB)), int(sy(658 / FB)), int(sx((left + 16.8) / FB)), int(sy(702 / FB)))
            w, h = x1 - x0, y1 - y0
            whole = rrect_mask((2 * w, h), 0, 0, 2 * w, h, 14 * SS)
            canvas.paste(whole.crop((w, 0, 2 * w, h) if right_side else (0, 0, w, h)), (x0, y0))
            disc(*stick, 3.7)
            for dx, dy in ((0, -4.1), (4.1, 0), (0, 4.1), (-4.1, 0)):
                disc(keys[0] + dx, keys[1] + dy, 1.75)
    for e in of_type(layout, 'controller'):
        dx, dy = e['x'] - 88 / FB, e['y'] - 680 / FB     # measured with the icon's centre at 88, 680
        placed(at, 'joycons', (66 / FB + dx, 657 / FB + dy, 110 / FB + dx, 703 / FB + dy),
               lambda canvas, sx, sy: joycons(canvas, lambda v: sx(v + dx), lambda v: sy(v + dy)), origin_of(e))

    # Player LEDs (LCmnCtrlIndicatorS: pitch 16, 10 px off / 12 px on, stood upright).
    lights = (of_type(layout, 'playerLights') or [{'x': 0, 'y': 0}])[0]
    cx, org = lights['x'], origin_of(lights)
    for i in range(4):
        ly = lights['y'] - 24 + 16 * i
        placed(at, 'led_off%d' % i, centred(cx, ly, 10), shape_paint('rect', centred(cx, ly, 10)), org)
        placed(at, 'led_on%d' % i, centred(cx, ly, 10), shape_paint('rect', centred(cx, ly, 10)), org)
        placed(at, 'led_glow%d' % i, centred(cx, ly, 12), shape_paint('rect', centred(cx, ly, 12)), org)


def dialogs_sprites(at, tex, layout):
    # LCmnLoadingIcon and LCmnLoadingIconS: a ring times a conical gradient that turns clockwise. The ring is
    # symmetric, so half a turn is enough; the menu draws the other half upside down.
    e, = of_type(layout, 'dialog')
    frames = e['loading']['turnFrames']
    for prefix, art, size in (('load', 'LoadingIcon_A', e['loading']['size']),
                              ('loads', 'LoadingIconS_A', e['progress']['iconSize'])):
        n = int(round(size * SD))
        ring = channels(tex, art)[0].resize((n, n), Image.BICUBIC)
        grad = channels(tex, 'LoadingIconGrd_A')[0].resize((n, n), Image.BICUBIC)
        side = math.ceil(size * FB / 2) * 2
        for k in range(frames // 2):
            cell = Image.new('L', (side * SS, side * SS), 0)
            m = (side * SS - n) // 2
            cell.paste(ImageChops.multiply(ring, grad.rotate(-360 * k / frames, Image.BICUBIC)), (m, m))
            at.sprite('%s_%02d' % (prefix, k), reduce_ss(cell))
    # NetDlgCntTest: the three stations and the check or cross over the dots.
    n, = of_type(layout, 'network')
    for name, art, channel, size in (('net_console', 'Icon256SwitchFill_A', 0, n['console']['size']),
                                     ('net_ap', 'Icon128Wifi03', 1, n['ap']['size']),
                                     ('net_internet', 'Icon128Array_A', 0, n['internet']['size']),
                                     ('net_check', 'Icon128Check_A', 0, n['markSize']),
                                     ('net_ng', 'Icon128X_A', 0, n['markSize'])):
        px = int(round(size * SD))
        side = math.ceil(size * FB / 2) * 2
        cell = Image.new('L', (side * SS, side * SS), 0)
        cell.paste(channels(tex, art)[channel].resize((px, px), Image.LANCZOS), ((side * SS - px) // 2,) * 2)
        at.sprite(name, reduce_ss(cell))
    # The moving dots are round, and baked at the largest size they reach.
    px = int(round(n['dots']['size'] * max(k[1] for k in n['animations']['dotScale']) * SD))
    side = math.ceil(px / SS / 2) * 2
    cell = Image.new('L', (side * SS, side * SS), 0)
    m = (side * SS - px) // 2
    ImageDraw.Draw(cell).ellipse((m, m, m + px - 1, m + px - 1), fill=255)
    at.sprite('net_dot', reduce_ss(cell))
    # LCmnProgressBar: a pill.
    r = e['progress']['h'] * FB / 2
    n = (2 * math.ceil(r) + 1) * SS
    at.sprite('dlg_bar', reduce_ss(rrect_mask((n, n), 0, 0, n, n, r * SS)))
    # LCmnBtnPartsCheck: the mark is 0.76 of the box.
    size = e['check']['size']
    side = int(round(size * FB))
    for name, art in (('chk_mark', 'CheckBold_48'), ('chk_shade', 'CheckBoldDropShadow_48')):
        n = int(round(size * 0.76 * SD))
        cell = Image.new('L', (side * SS, side * SS), 0)
        cell.paste(channels(tex, art)[1].resize((n, n), Image.BICUBIC), ((side * SS - n) // 2,) * 2)
        at.sprite(name, reduce_ss(cell))


def download_sprites(at, tex, e):
    # LHomeIconDl: Stripe_L (half off, half on) across the strip at UV scale 30 and rotation -0.1047, moving
    # 4 periods to the right in 60 frames. The UVs span the pane, so the stripes lean 45 degrees.
    o = e['download']
    w, h, period, frames = e['size'], o['h'], o['stripePeriod'], o['stripeFrames']
    corners = rrect_mask((int(w * SD), int(2 * h * SD)), 0, 0, int(w * SD), int(2 * h * SD), TILE_R * SD)
    corners = corners.crop((0, int(h * SD), int(w * SD), int(2 * h * SD)))
    at.sprite('dl_strip', reduce_ss(corners))
    for k in range(frames):
        im = Image.new('L', corners.size, 0)
        d = ImageDraw.Draw(im)
        for i in range(-int(h / period) - 2, int((w + h) / period) + 2):
            x = (i + 0.5 + k / frames) * period     # left edge at the top; the stripe leans to the left below it
            pts = ((x + h, 0), (x + h + period / 2, 0), (x + period / 2, h), (x, h))
            d.polygon([((px - h / 2) * SD, py * SD) for px, py in pts], fill=255)
        at.sprite('dl_%02d' % k, reduce_ss(ImageChops.multiply(im, corners)))
    c = 2
    n = (2 * c + 1) * SS
    at.sprite('dl_bar', reduce_ss(rrect_mask((n, n), 0, 0, n, n, 3 * SD)))


def software_sprites(at, tex, e):
    # P_EffectDecide: the texture is the top left quarter of a soft square, so a nine-slice of it is enough.
    size = e['glowSize'] * FB
    quarter = channels(tex, 'EffectLaunch_A')[0].resize((int(size / 2 * SS),) * 2, Image.BICUBIC)
    c = 52                              # it is full 45 of 128 texels in
    corner = quarter.crop((0, 0, c * SS, c * SS)).resize((c, c), Image.BOX)
    glow = Image.new('L', (2 * c + 1,) * 2, 255)
    for k in range(4):
        glow.paste(corner.rotate(-90 * k), ((0, 0), (c + 1, 0), (c + 1, c + 1), (0, c + 1))[k])
        edge = corner.crop((c - 1, 0, c, c)) if k % 2 == 0 else corner.crop((0, c - 1, c, c))
        edge = edge.rotate(180) if k in (1, 2) else edge
        glow.paste(edge, ((c, 0), (c + 1, c), (c, c + 1), (0, c))[k])
    at.sprite('glow', glow)
    # P_Suspend is a pill; its nine-slice has the full height.
    if 'playing' in e:
        c = int(round(e['playing']['h'] * FB / 2))
        n = (2 * c + 1) * SS
        at.sprite('play', reduce_ss(rrect_mask((n, n), 0, 0, n, n, c * SS)))
        n = int(round(e['playing']['iconSize'] * FB)) * SS
        at.sprite('play_user', reduce_ss(rrect_mask((n, n), 0, 0, n, n, n // 2)))


def users_sprites(at, tex, layout):
    # LCmnBtnAdd P_Icon (Icon64BtnAdd_A), centred on a cell the menu places.
    e, = of_type(layout, 'userSelect')
    size = e['add']['icon']
    side = int(round(size * FB / 2)) * 2
    cell = Image.new('L', (side * SS,) * 2, 0)
    n = int(round(size * SD))
    cell.paste(channels(tex, 'Icon64BtnAdd_A')[0].resize((n, n), Image.BICUBIC), ((side * SS - n) // 2,) * 2)
    at.sprite('add_icon', reduce_ss(cell))


def options_sprites(at, tex, layout):
    for e in of_type(layout, 'navDelimiter'):
        x, y, w, h, ramp = e['x'], e['y'], e['w'], e['h'], e.get('ramp')
        if ramp is None:
            grad = channels(tex, 'NavDelimiterLineGrd_A')[0]
            placed(at, 'nav_line', (x, y, x + w, y + h), tex_paint(grad, x + w / 2, y + h / 2, w, h), origin_of(e))
            continue
        # One framebuffer column holding stock's one design unit, faded in and out at both ends.

        def level(d):
            for (d0, a0), (d1, a1) in zip(ramp, ramp[1:]):
                if d <= d1:
                    return a0 + (a1 - a0) * max(0.0, d - d0) / (d1 - d0)
            return ramp[-1][1]

        top, bottom = math.floor(y * FB), math.ceil((y + h) * FB)
        line = Image.new('L', (1, bottom - top), 0)
        for row in range(top, bottom):
            at_y = (row + 0.5) / FB
            line.putpixel((0, row - top), int(round(255 * FB * level(min(at_y - y, y + h - at_y)))))
        ox, oy = origin_of(e)
        at.sprite('nav_line', line, math.floor((x + 0.5) * FB) - ox, top - oy)
    for e in of_type(layout, 'titleHeader'):
        size = e['iconSize']
        cx, cy = e['x'] + size / 2, e['y'] + size / 2
        placed(at, 'no_icon', centred(cx, cy, size), tex_paint(channels(tex, 'Icon128ErrorGameIcon_L')[0], cx, cy, size),
               origin_of(e))


def move_pictures(tex, out):
    """IconDataMoveTo{Sd,Nand} of DtmMoveApp, each a picture of its own: the settings atlas has no room for them.
    The coverage is in green; the menu tints them."""
    for name, texture in (('move_sd', 'IconDataMoveToSd'), ('move_sd_arw', 'IconDataMoveToSdArw'),
                          ('move_nand', 'IconDataMoveToNand'), ('move_nand_arw', 'IconDataMoveToNandArw')):
        mask = Image.open(os.path.join(tex, texture + '.png')).convert('RGBA').getchannel('G')
        mask = mask.resize((int(round(154 * FB)), int(round(106 * FB))), Image.LANCZOS)
        im = Image.new('RGBA', mask.size, (255, 255, 255, 0))
        im.putalpha(mask)
        im.save(os.path.join(out, name + '.png'), optimize=True)
    # P_Arw, 80 across: Icon128ArwFill_A points up and its coverage is in red. "TypeArrow" turns it over.
    mask = Image.open(os.path.join(tex, 'Icon128ArwFill_A.png')).convert('RGBA').getchannel('R')
    mask = mask.resize((int(round(80 * FB)),) * 2, Image.LANCZOS)
    for name, turned in (('move_up', mask), ('move_down', mask.rotate(180))):
        im = Image.new('RGBA', mask.size, (255, 255, 255, 0))
        im.putalpha(turned)
        im.save(os.path.join(out, name + '.png'), optimize=True)


def illustration(path, out, name):
    """A stock explanation render: red is its shading, between stock's IllustToBlack and IllustToRed2, and
    blue its outline, which the menu tints (IllustToBlue2 differs with the theme)."""
    im = Image.open(path).convert('RGBA')
    im = im.resize((int(round(im.width * FB)), int(round(im.height * FB))), Image.LANCZOS)
    red, _, blue, alpha = im.split()
    shade = red.point(lambda v: 0x05 + (0xfd - 0x05) * v // 255)
    Image.merge('RGBA', (shade, shade, shade, alpha)).save(os.path.join(out, name + '.png'), optimize=True)
    edge = Image.new('RGBA', im.size, (255, 255, 255, 0))
    edge.putalpha(ImageChops.multiply(alpha, blue))
    edge.save(os.path.join(out, name + '_edge.png'), optimize=True)


def calibration_pictures(tex, out):
    """The pictures of the calibration screens (assets/art/textures/Cal_*: coverage in grey, from stock's
    textures), each a file of its own that the menu tints."""
    for name in sorted(os.listdir(tex)):
        if name.startswith('Illust_'):
            illustration(os.path.join(tex, name), out, name[:-4].lower())
        if not name.startswith('Cal_'):
            continue
        mask = Image.open(os.path.join(tex, name)).convert('L')
        mask = mask.resize((int(round(mask.width * FB)), int(round(mask.height * FB))), Image.LANCZOS)
        im = Image.new('RGBA', mask.size, (255, 255, 255, 0))
        im.putalpha(mask)
        im.save(os.path.join(out, name.lower()), optimize=True)


def settings_sprites(at, tex, layout):
    options_sprites(at, tex, layout)    # the delimiter beside the categories
    # The gear beside "System Settings", and the two storage symbols at the sizes stock shows them.
    gear = channels(tex, 'Icon80Set_A')[0].resize((44 * SS, 44 * SS), Image.BICUBIC)
    at.sprite('title_gear', reduce_ss(gear))
    symbols = ImageFont.truetype(os.path.join(HERE, 'fonts', 'nintendo_private_ext.ttf'), 600,
                                 layout_engine=ImageFont.Layout.BASIC)
    for name, cp, w, h in (('ic_nand', 0xE202, 44, 21), ('ic_sd', 0xE203, 16, 25)):
        big = Image.new('L', (1600, 1200))
        ImageDraw.Draw(big).text((100, 900), chr(cp), font=symbols, fill=255, anchor='ls')
        size = (int(round(w * FB)) * SS, int(round(h * FB)) * SS)
        at.sprite(name, reduce_ss(big.crop(big.getbbox()).resize(size, Image.LANCZOS)))
    content, = of_type(layout, 'content')

    def round_sprite(name, size, paint=None):
        side = int(round(size * FB / 2)) * 2
        n = side * SS
        im = Image.new('L', (n, n), 0)
        d = ImageDraw.Draw(im)
        if paint is None:
            d.ellipse((0, 0, n - 1, n - 1), fill=255)
        else:
            paint(d, n)
        at.sprite(name, reduce_ss(im))

    # LCmnBtnPartsToggle: a 70x36 pill with a 34 knob.
    toggle = content['toggle']
    w, h = int(round(toggle['w'] * FB)), int(round(toggle['h'] * FB))
    at.sprite('toggle_base', reduce_ss(rrect_mask((w * SS, h * SS), 0, 0, w * SS, h * SS, h * SS // 2)))
    round_sprite('toggle_knob', toggle['knob'])
    # LCmnLoadingIcon for the Bluetooth pairing page: half a turn, as in the dialogs.
    ring_turn = next((d.get('turnFrames', 80) for d in content.get('documents', []) if d.get('kind') == 'btpair'), 0)
    for prefix, art, size in (('load', 'LoadingIcon_A', 80), ('loads', 'LoadingIconS_A', 48)) if ring_turn else ():
        n = int(round(size * SD))
        ring = channels(tex, art)[0].resize((n, n), Image.BICUBIC)
        grad = channels(tex, 'LoadingIconGrd_A')[0].resize((n, n), Image.BICUBIC)
        side = math.ceil(size * FB / 2) * 2
        for k in range(ring_turn // 2):
            cell = Image.new('L', (side * SS, side * SS), 0)
            m = (side * SS - n) // 2
            cell.paste(ImageChops.multiply(ring, grad.rotate(-360 * k / ring_turn, Image.BICUBIC)), (m, m))
            at.sprite('%s_%02d' % (prefix, k), reduce_ss(cell))
    # The mark of a connected device (LCmnBtnNavLCntCheck).
    side, n = int(round(48 * FB)), int(round(40 * SD))
    cell = Image.new('L', (side * SS, side * SS), 0)
    cell.paste(channels(tex, 'CheckBold_48')[1].resize((n, n), Image.BICUBIC), ((side * SS - n) // 2,) * 2)
    at.sprite('check_mark', reduce_ss(cell))
    for name, points in (('spin_up', ((0, 1), (0.5, 0), (1, 1))), ('spin_down', ((0, 0), (0.5, 1), (1, 0)))):
        w, h = int(round(36 * FB * SS)), int(round(20 * FB * SS))
        arrow = Image.new('L', (w, h), 0)
        ImageDraw.Draw(arrow).polygon([(x * (w - 1), y * (h - 1)) for x, y in points], fill=255)
        at.sprite(name, reduce_ss(arrow))
    # LCmnBtnPartsRadio: 48, the dot 16.
    round_sprite('radio', 48, lambda d, n: (d.ellipse((0, 0, n - 1, n - 1), fill=255),
                                             d.ellipse((n / 16, n / 16, n - 1 - n / 16, n - 1 - n / 16), fill=0)))
    round_sprite('radio_on', 48)
    round_sprite('radio_dot', 16)
    # LCmnUrlHelp and the logo of SetCntMii: stock art, one mask for each of its colours.
    def mask_sprite(name, mask, size):
        cell = mask.resize((size[0] * SS * 2 // 3, size[1] * SS * 2 // 3), Image.BICUBIC)
        at.sprite(name, reduce_ss(cell.crop((0, 0, cell.width // SS * SS, cell.height // SS * SS))))

    logo = Image.open(os.path.join(tex, 'MiiLogo.png')).convert('RGBA')
    alpha = logo.getchannel('A')
    face = logo.convert('L').point(lambda v: max(0, min(255, (v - 100) * 255 // 155)))
    mask_sprite('mii_edge', alpha, (206, 114))
    mask_sprite('mii_face', ImageChops.multiply(face, alpha), (206, 114))
    # _CrIllust_IllustSupport: two textures that stock's material combines. Tex1 has the flat colours, and in its
    # alpha half is ink and full is a pale fill; Tex0 has the cloth, which takes a palette colour, in its red.
    cloth = Image.open(os.path.join(tex, 'IllustSupport_Tex0.png')).convert('RGBA')
    flat = Image.open(os.path.join(tex, 'IllustSupport_Tex1.png')).convert('RGBA')
    red, _, blue, alpha1 = flat.split()
    clip = lambda v: max(0, min(255, int(round(v))))
    shape = ImageChops.lighter(cloth.getchannel('A'), alpha1).point(lambda v: clip(v * 255 / 127))
    ink = alpha1.point(lambda v: clip(255 - (v - 128) * 255 / 127))
    hair = red.point(lambda v: clip((250 - v) * 255 / 199))
    skin = ImageChops.multiply(blue.point(lambda v: clip((255 - v) * 255 / 65)), ImageOps.invert(hair))
    garment = cloth.getchannel('R')
    bare = ImageOps.invert(ImageChops.lighter(hair, garment))
    layers = [shape,                                                       # white
              ImageChops.multiply(shape, skin),
              ImageChops.multiply(shape, ImageChops.multiply(hair, ink)),   # its highlights stay white
              ImageChops.multiply(shape, garment),
              ImageChops.multiply(shape, ImageChops.multiply(ink, bare))]   # outlines and the face
    for k, mask in enumerate(layers):
        mask_sprite('help_%d' % k, mask, (210, 180))
    # The logo of SetCntAmiibo: the wordmark (its coverage is in green) between three dashes of their own colours
    # each side. The pieces behind it are a halo in the background's own colour, so they are left out.
    mask_sprite('amiibo_text', Image.open(os.path.join(tex, 'AmiiboLogo_Text.png')).convert('RGBA').getchannel('G'),
                (330, 130))
    for side, name in enumerate(('AmiiboLogo_L', 'AmiiboLogo_R')):
        alpha = Image.open(os.path.join(tex, name + '.png')).convert('RGBA').getchannel('A')
        for k, (top, bottom) in enumerate(((0, 58), (58, 84), (84, 130))):
            dash = Image.new('L', alpha.size)
            dash.paste(alpha.crop((0, top, 40, bottom)), (0, top))
            mask_sprite('amiibo_%d' % (side * 3 + k), dash, (40, 130))
    code = Image.open(os.path.join(tex, 'QrSupport.png')).convert('L')
    side = int(round(196 * FB / 2)) * 2
    module = (side - 8) // code.width
    cell = Image.new('L', (side, side), 0)
    cell.paste(ImageOps.invert(code).resize((code.width * module,) * 2, Image.NEAREST), ((side - code.width * module) // 2,) * 2)
    at.sprite('qr', cell)

    # LNetBtnListIconAP: the signal (R&G = lit, G without R = unlit, as the status icons), the lock and the wire.
    for bars in range(4):
        r, g, _, _ = channels(tex, 'Icon64Wifi0%d' % bars)
        for tag, im in (('a', ImageChops.darker(r, g)), ('i', ImageChops.darker(g, ImageChops.invert(r)))):
            side = int(round(48 * FB))
            at.sprite('net_wifi%d_%s' % (bars, tag), im.resize((side, side), Image.LANCZOS))
    for name, texture, size in (('net_lock', 'Icon128Lock_A', 60), ('net_wire', 'Icon48WireLine_A', 48)):
        side = int(round(size * FB))
        at.sprite(name, channels(tex, texture)[0].resize((side, side), Image.LANCZOS))

    # LCmnSliderBtn: 48.
    round_sprite('slider_knob', content['slider']['knob'])

    # LCmnSliderBtn: its base with a rim, and the cursor ring around it; the icon of the brightness slider.
    def from_texture(name, texture, size):
        im = Image.open(os.path.join(tex, texture + '.png')).convert('RGBA').getchannel('R')
        side = int(round(size * FB))
        at.sprite(name, im.resize((side, side), Image.LANCZOS))

    from_texture('bright', 'Icon64BrightH_A', 64)

    def ring(name, outer, inner):
        side = int(math.ceil(outer * FB)) | 1
        n = side * SS
        im = Image.new('L', (n, n), 0)
        d = ImageDraw.Draw(im)
        for diameter, fill in ((outer, 255), (inner, 0)):
            r = diameter * SD / 2
            d.ellipse((n / 2 - r, n / 2 - r, n / 2 + r, n / 2 + r), fill=fill)
        at.sprite(name, reduce_ss(im))

    ring('knob_rim', 52, 44)
    ring('knob_cursor', 64, 56)

def hermite(keys, frame):
    """A curve of the layout file, as the menu's Eval reads it."""
    frame = max(frame, keys[0][0])
    for (fa, va, sa), (fb, vb, sb) in zip(keys, keys[1:]):
        if frame < fb:
            span = fb - fa
            t = (frame - fa) / span
            return va + t * t * (3 - 2 * t) * (vb - va) + span * t * (t - 1) * ((t - 1) * sa + t * sb)
    return keys[-1][1]


def gear_sprites(at, icon, anim, e):
    """LHomeBtnAppletSet's KeyDecide, one sprite a frame: the button grows the icon while LCmnBtnPartsAppletSet
    turns it. In frames 1 to 7 stock swaps the flat icon for a ring (P_Gear) whose size carries eight 9x5 teeth
    (P_Teeth*) outward, centred 3.5 past its edge."""
    cx, cy, org = e['x'], e['y'], origin_of(e)
    for frame in range(int(anim['zoom'][-1][0]) + 1):
        zoom, angle = hermite(anim['zoom'], frame), hermite(anim['angle'], frame)
        box = centred(cx, cy, 80 * zoom)
        if 1 <= frame < anim['ring'][-1][0]:
            ring = hermite(anim['ring'], frame)

            def paint(canvas, sx, sy, zoom=zoom, angle=angle, ring=ring):
                d = ImageDraw.Draw(canvas)

                def disc(x, y, r, fill=255):
                    d.ellipse((sx(cx + x * zoom - r * zoom), sy(cy + y * zoom - r * zoom),
                               sx(cx + x * zoom + r * zoom) - 1, sy(cy + y * zoom + r * zoom) - 1), fill=fill)

                disc(0, 0, ring / 2)
                disc(0, 0, ring / 2 - 5, 0)
                for k in range(8):
                    a = math.radians(angle + 45 * k)
                    ux, uy = math.cos(a), -math.sin(a)
                    ends = [(ux * r, uy * r) for r in (ring / 2 + 1.5, ring / 2 + 5.5)]
                    d.line([(sx(cx + x * zoom), sy(cy + y * zoom)) for x, y in ends], fill=255,
                           width=int(round(5 * zoom * SD)))
                    for x, y in ends:
                        disc(x, y, 2.5)
        else:
            paint = tex_paint(icon.rotate(angle, Image.BICUBIC), cx, cy, 80 * zoom)
        placed(at, 'gear%02d' % frame, box, paint, org)


def home_sprites(at, tex, layout):
    def all_of(kind):
        return of_type(layout, kind)

    def chan(name):
        return channels(tex, name)

    for e in all_of('panel'):
        y, h = e['y'], e['h']
        c = 48
        top, bot = math.floor(y * FB), math.ceil((y + h) * FB)
        im = rrect_mask(((2 * c + 1) * SS, (bot - top) * SS), 0, int(y * SD - top * SS), (2 * c + 1) * SS, int(h * SD),
                        int(h * SD // 2))
        at.sprite('pn_' + e['name'][:16], reduce_ss(im), 0, top - origin_of(e)[1])

    for e in all_of('gameRow'):
        if 'download' in e:
            download_sprites(at, tex, e)
        if 'glowSize' in e:
            software_sprites(at, tex, e)

    done = set()
    for e in all_of('button'):
        cx, cy, org = e['x'], e['y'], origin_of(e)
        if 'discColor' in e and 'disc' not in done:
            done.add('disc')
            placed(at, 'disc', centred(cx, cy, 96), shape_paint('ellipse', centred(cx, cy, 96)), org)
        if e['icon'] not in done:
            done.add(e['icon'])
            placed(at, 'ap_' + e['icon'], centred(cx, cy, 80), tex_paint(chan('Icon80%s_A' % e['icon'])[0], cx, cy, 80), org)

    for e in all_of('button'):
        if e.get('spin'):
            gear_sprites(at, chan('Icon80%s_A' % e['icon'])[0], layout['animations']['gear'], e)

    # Avatar soft shadow.
    user = (all_of('userRow') or [{'x': 0, 'y': 0}])[0]
    cx, cy, org = user['x'], user['y'], origin_of(user)

    def av_shadow(canvas, sx, sy):
        shape_paint('ellipse', centred(cx, cy, 90))(canvas, sx, sy)
        solid = canvas.copy()
        blur = ImageChops.offset(solid, 0, SD).filter(ImageFilter.GaussianBlur(4 * SD))
        canvas.paste(ImageChops.multiply(blur.point(lambda v: int(v * 0.06 * 4)), ImageChops.invert(solid)))
    placed(at, 'av_sh', centred(cx, cy, 126), av_shadow, org)

    # Game card beside the title: flat-colour art, split into one coverage layer per colour.
    for tag, name in (('in', 'HomeBalloonCard01In'), ('out', 'HomeBalloonCard01Out')):
        card = Image.open(os.path.join(tex, name + '.png')).convert('RGBA')
        size = 72 * 0.7                         # N_PCard01 scale
        at_x = 14                               # origin: 14 left of the card centre (its left edge)
        alpha = card.getchannel('A')
        inks = [c for c, _ in CARD_INKS]
        px = [min(range(len(inks)), key=lambda k: sum((a - b) ** 2 for a, b in zip(p[:3], inks[k]))) if p[3] else 0
              for p in zip(*(c.tobytes() for c in card.split()))]
        if tag == 'out':
            # Drawn see-through (AlphaLevelOut05), so the layers must not overlap.
            cut = Image.new('L', card.size)
            cut.putdata([0 if v else a for v, a in zip(px, alpha.tobytes())])
            alpha = cut
        placed(at, 'card_%s0' % tag, centred(at_x, 0, size), tex_paint(alpha, at_x, 0, size))
        for k in range(1, len(inks)):
            layer = Image.new('L', card.size)
            layer.putdata([255 if v == k else 0 for v in px])
            placed(at, 'card_%s%d' % (tag, k), centred(at_x, 0, size), tex_paint(layer, at_x, 0, size))
    # P_PCard01InOutline / OutOutline / Dashline: two-channel textures, coverage in green.
    for sprite, name in (('card_in_line', 'HomeBalloonCardInOutline'), ('card_out_line', 'HomeBalloonCardOutOutline'),
                         ('card_dash', 'HomeBalloonCardDashline')):
        placed(at, sprite, centred(at_x, 0, size), tex_paint(chan(name)[1], at_x, 0, size))

    # Status icons. FillEdge art: R&G = active ink, G without R = inactive ink, neither = knock-out edge.
    net = (all_of('network') or [{'x': 0, 'y': 0}])[0]
    cx, cy, org = net['x'], net['y'], origin_of(net)
    for bars in ('00', '01', '02', '03', 'Unset'):
        r, g, _, _ = chan('Icon64Wifi' + bars)
        on, off = ImageChops.darker(r, g), ImageChops.darker(g, ImageChops.invert(r))
        for tag, im in (('a', on), ('i', off)):
            if im.point(lambda v: 255 * (v > 40)).getbbox():
                placed(at, 'wifi%s_%s' % (bars, tag), centred(cx, cy - 1, 48), tex_paint(im, cx, cy - 1, 48), org)
    placed(at, 'plane', centred(cx, cy, 48), tex_paint(chan('Icon128Plane_A')[0], cx, cy, 48), org)
    placed(at, 'wire', centred(cx, cy, 48), tex_paint(chan('Icon48WireLine_A')[0], cx, cy, 48), org)
    battery = (all_of('battery') or [{'x': 0, 'y': 0}])[0]
    cx, cy, org = battery['x'], battery['y'], origin_of(battery)
    placed(at, 'batt', centred(cx, cy, 64), tex_paint(chan('Icon64Batt_A')[0], cx, cy, 64), org)
    r, g, _, _ = chan('Icon64ChargingFillEdge')
    placed(at, 'chg_edge', centred(cx, cy, 44), tex_paint(ImageChops.invert(r), cx, cy, 44), org)
    placed(at, 'chg_ink', centred(cx, cy, 44), tex_paint(ImageChops.darker(r, g), cx, cy, 44), org)


# --- glyphs ------------------------------------------------------------------
FONT_BTN, FONT_PAD, FONT_HUD, FONT_PLAYING = 1, 2, 3, 4    # UI text of size N (design units) is font N
FONT_NARROW = 200                                          # + the category it was baked for
# Stock's font carries the registered mark as a small raised one; ours has it full height. In ems:
# its size against the font's glyph, how far it is lifted, and the pen advance.
RAISED = {0xAE: (0.585, 0.44, 0.54)}


def add_font(at, index, path, em, chars, *, xscale=1.0, yfrac=0.0, phases=1, space=None):
    size = int(round(em * SD))
    font = ImageFont.truetype(path, size, layout_engine=ImageFont.Layout.BASIC)
    for cp in chars:
        ch = chr(cp)
        adv = space * SD if cp in (0x20, 0xA0) and space else font.getlength(ch) * xscale
        draw_font, lift = font, 0
        if cp in RAISED:
            scale, up, step = RAISED[cp]
            draw_font = ImageFont.truetype(path, int(round(size * scale)), layout_engine=ImageFont.Layout.BASIC)
            lift, adv = int(round(size * up)), size * step
        wide = int(font.getlength(ch)) + 2 * size
        for phase in range(phases):
            shift = int(round(phase * SS / phases))
            hi = Image.new('L', (wide, 3 * size))
            ImageDraw.Draw(hi).text((size // 2, 2 * size - lift), ch, font=draw_font, fill=255, anchor='ls')
            box = hi.getbbox()
            if box is None:
                at.glyphs.append((index, phase, cp, Image.new('L', (1, 1), 0), 0, 0, adv / SS))
                continue
            ink = hi.crop(box)
            x0 = (box[0] - size // 2) * xscale + shift
            y0 = box[1] - 2 * size + yfrac * SS
            if xscale != 1.0:
                ink = ink.resize((max(1, int(round(ink.width * xscale))), ink.height), Image.LANCZOS)
            fx, fy = math.floor(x0 / SS), math.floor(y0 / SS)
            cw = math.ceil((x0 + ink.width) / SS) - fx
            chh = math.ceil((y0 + ink.height) / SS) - fy
            cell = Image.new('L', (cw * SS, chh * SS))
            cell.paste(ink, (int(round(x0 - fx * SS)), int(round(y0 - fy * SS))))
            at.glyphs.append((index, phase, cp, reduce_ss(cell), fx, fy, adv / SS))


# Symbols that switch_icons.ttf (nintendo_ext_003) does not have yet: stock uses nintendo_ext_004, whose
# file cannot be decrypted so far. The same symbol is on a HOME button, so its art is used instead.
SYMBOL_ART = {0xE13D: 'Icon80Vgc_A'}


def add_symbols(at, size, ext, private, tex, chars):
    probe = ImageFont.truetype(ext, 64, layout_engine=ImageFont.Layout.BASIC)
    missing = bytes(probe.getmask('\uE12F'))
    more = ImageFont.truetype(private, 64, layout_engine=ImageFont.Layout.BASIC)
    for cp in chars:
        if bytes(probe.getmask(chr(cp))) != missing:
            add_font(at, size, ext, size, [cp], phases=3)
        elif more.getmask(chr(cp)).getbbox():
            add_font(at, size, private, size, [cp], phases=3)
        elif cp not in SYMBOL_ART:
            sys.exit('no glyph for U+%04X' % cp)
        else:
            # Symbols are 1 em wide, their ink 975/1024 em high around 389/1024 em above the baseline.
            art = channels(tex, SYMBOL_ART[cp])[0]
            art = art.crop(art.getbbox())
            h = size * 975 / 1024
            w = h * art.width / art.height
            cy = -size * 389 / 1024
            for phase in range(3):
                cx = size / 2 + phase / 3 / FB
                cell = Atlas()
                placed(cell, '', (cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2), tex_paint(art, cx, cy, w, h))
                _, im, ox, oy = cell.sprites[0]
                at.glyphs.append((size, phase, cp, im, ox, oy, size * FB))


def ui_texts(layout):
    """Text sizes of the layout: {size: set of characters, or None for any title or name}."""
    rows = of_type(layout, 'gameRow')
    if rows:
        marks = rows[0].get('marks', {})
        return {32: None, marks.get('size', 33): {c for v in marks.values() if isinstance(v, str) for c in v if c >= '\ue000'}}
    sizes = {}

    def add(size, text):
        if sizes.get(size, '') is not None:
            sizes[size] = None if text is None else sizes.get(size, set()) | set(text)

    for e in of_type(layout, 'userSelect'):
        add(e['nameSize'], None)                        # nicknames
        add(e['headerSize'], e['header'])
        add(e['skipSize'], e['skip'])
        for hints in of_type(layout, 'hints'):
            add(32, ''.join(hints['text'].values()))
        return sizes

    if of_type(layout, 'screenTitle'):
        return settings_texts(layout)

    for e in of_type(layout, 'dialog'):
        for dialog in layout['dialogs']:
            add(e['textSize'], dialog['text'].replace('\n', ''))
            add(e['asideSize'], dialog.get('aside', '').replace('\n', ''))
            if dialog.get('dynamic'):               # text that is only known on the console
                add(e['textSize'], None)
            for button in dialog['buttons']:
                part = {'ex': e['exButton'], 'check': e['check']}.get(button['kind'])
                add(part['textSize'] if part else e['buttonSize'], button['text'])
        for n in of_type(layout, 'network'):          # the connecting dialog's labels and results
            add(n['labelSize'], n['console']['text'] + n['ap']['text'] + n['internet']['text'])
            for name, text in n['texts'].items():
                add(e['buttonSize'] if name == 'done' else e['textSize'], text.replace('\n', ''))
        progress = e['progress']
        add(progress['textSize'], '0123456789' + ''.join(progress['texts'].values()))
        return sizes
    header, nav, content = (of_type(layout, k)[0] for k in ('titleHeader', 'nav', 'content'))
    add(header['titleSize'], None)
    add(header['infoSize'], None)
    for e in of_type(layout, 'hints'):
        add(32, ''.join(e['text'].values()))
    size_of = {'button': content['buttonSize'], 'aside': content['asideSize'], 'text': content['textSize'],
               'card': content['textSize']}
    for entry in nav['items']:
        add(nav['textSize'], entry['text'])
        for item in entry['page']:
            add(size_of[item['type']], ''.join(item.get(k, '') for k in ('title', 'text', 'switch', 'switch2')))
    return sizes


# Characters fixed strings need at a size that is otherwise baked for values only known on the console.
FIXED_CHARS = {}


def settings_texts(layout):
    title, nav, content = (of_type(layout, k)[0] for k in ('screenTitle', 'nav', 'content'))
    # the one dropdown every screen opens
    with open(os.path.join(HERE, '..', 'layouts', 'common.json'), encoding='utf-8') as f:
        popup = json.load(f)['popup']
    sizes = {content['rowSize']: None}      # rows carry values that are only known on the console

    def add(size, text):
        if sizes.get(size, '') is not None:
            sizes[size] = sizes.get(size, set()) | set(text)

    add(title['size'], title['text'])
    sizes[content['textSize']] = None       # also the size of read only values
    # The status table's addresses and names; anything past ASCII in a name falls to the console's font.
    add(content['infoSize'], ''.join(map(chr, range(0x20, 0x7F))))
    size_of = {'aside': content['asideSize'], 'text': content['textSize'], 'header': content['headerSize'],
               'info': content['infoSize'], 'infoHead': content['textSize']}
    for doc in content.get('documents', []):     # what they show is only known on the console
        add(title['size'], doc['title'])
        for key in ('size', 'labelSize', 'captionSize', 'valueSize'):
            if key in doc:
                sizes[doc[key]] = None
        for key in ('searchingText', 'selectText'):
            add(content['rowSize'], doc.get(key, ''))
        if doc.get('kind') in ('net', 'nettest'):    # names and addresses
            for size in (28, 32, 40, title['size']):
                sizes[size] = None
        if doc.get('kind') == 'calibration':
            # each string at the size S2Calibrate draws it
            for size, keys in ((25, ('checkText',)),
                               (29, ('check', 'checkKey', 'circle', 'toward')),
                               (32, ('tilt', 'turn', 'release', 'holdText', 'place', 'flat')),
                               (28, ('holdKey',))):
                for key in keys:
                    add(size, doc.get(key, ''))
            add(38, '\ue21d\ue21e')
            add(92, doc.get('minusKey', '') + doc.get('plusKey', ''))
            FIXED_CHARS.setdefault(25, set()).update(doc.get('checkText', '').replace('\n', ''))
        if doc.get('kind') == 'disconnect':
            for key in ('textSize', 'asideSize', 'countSize'):
                sizes[doc[key]] = None
            add(doc['holdSize'], doc['hold'])
            add(doc['keySize'], '\ue0e2')
        if 'searchingText' in doc:
            add(29, doc['searchingText'])
            add(28, doc['selectText'])
            sizes[32] = None        # device names
        if 'smallSize' in doc:      # the side meter's breakdown and "Not inserted"
            add(doc['smallSize'], 'Software Update Data Downloadable Content Not inserted 0123456789.GMB')
        for key, chars in (('totalSize', '0123456789.'), ('unitSize', 'GMB'), ('breakSize', '0123456789.- GMB'),
                           ('legendSize', 'Software Data Save Data Album Data Other')):
            if key in doc:
                add(doc[key], chars)
        if 'titleSize' in doc:      # a title's name in the header
            sizes[doc['titleSize']] = None
        if 'numberSize' in doc:     # a size and its unit, nothing else
            add(doc['numberSize'], '0123456789. GMB')
        if 'digitSize' in doc:
            add(doc['digitSize'], '0123456789/:apm.')
    for entry in nav['items']:
        if any(i['type'] == 'aside' and i.get('key') for i in entry['page']):
            sizes[content['asideSize']] = None      # values that are only known on the console
        add(nav['textSize'], entry['text'])
        for item in entry['page']:
            add(size_of.get(item['type'], content['rowSize']), item.get('text', ''))
            if item['type'] == 'select':
                add(popup['textSize'], ''.join(o[0] for o in item['options']))
    for e in of_type(layout, 'hints'):
        add(32, ''.join(e['text'].values()))
    return sizes


def fonts(at, layout, tex, udsg, ext, private, hud):
    ascii_ = list(range(0x20, 0x7F))
    more = list(range(0xA0, 0x180)) + [0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x2122, 0x21D2, 0x25C6]
    # Drop codepoints the font does not have (they all render as the same .notdef box).
    probe = ImageFont.truetype(udsg, 64, layout_engine=ImageFont.Layout.BASIC)
    missing = bytes(probe.getmask('\uFDD0'))
    more = [c for c in more if bytes(probe.getmask(chr(c))) != missing]
    # Three phases: stock snaps pens to whole design units, which are thirds of a framebuffer pixel.
    # Stock takes the space from nintendo_private_ext, first in the DefaultFont chain: 0.25 em.
    icons = {ord(c) for c in json.dumps(layout, ensure_ascii=False) if '\ue000' <= c <= '\uf8ff'}
    FIXED_CHARS.clear()
    texts = ui_texts(layout)
    special = {ord(c) for chars in texts.values() if chars for c in chars}
    special -= {0xE0E2}  # X is drawn large on its own and also sits inside running text
    # A large figure looks the same at any third of a pixel; one copy of it keeps the picture in bounds.
    figures = {d['numberSize'] for c in of_type(layout, 'content') for d in c.get('documents', []) if 'numberSize' in d}
    for size, chars in sorted(texts.items()):
        used = ascii_ if chars is None else sorted(ord(c) for c in chars if ord(c) not in icons)
        add_font(at, size, udsg, size, used, phases=1 if size in figures or size >= 40 else 3, space=size / 4)
        if chars is None:
            add_font(at, size, udsg, size, more)
            extra = FIXED_CHARS.get(size, set())
            add_font(at, size, udsg, size, sorted(ord(c) for c in extra
                                                 if ord(c) > 0x7F and ord(c) not in icons and ord(c) not in more), phases=3)
        add_symbols(at, size, ext, private, tex, sorted(icons - special if chars is None else icons & {ord(c) for c in chars}))
        if chars is None:
            add_symbols(at, size, ext, private, tex, sorted(icons & special & {ord(c) for c in FIXED_CHARS.get(size, ())}))
    buttons = {'options': 0xE0EF, 'ok': 0xE0E0, 'back': 0xE0E1, 'close': 0xE0E2, 'search': 0xE0E2, 'view': 0xE0E3}
    hints = {k for e in of_type(layout, 'hints') for k in e['text']}
    # The network list searches with Y where Bluetooth pairing uses X.
    add_font(at, FONT_BTN, ext, 36, sorted({buttons[k] for k in hints} | ({0xE0E3} if 'search' in hints else set())))
    if of_type(layout, 'controller'):
        add_font(at, FONT_PAD, ext, 90, [0xE121], yfrac=0.6)     # handheld: also takes the player light's room
        add_font(at, FONT_PAD, ext, 68.5, list(range(0xE122, 0xE12D)), yfrac=0.6)
    for e in of_type(layout, 'gameRow'):
        if 'playing' in e:
            size = 32 * 0.96            # P_Suspend's text at the scale of A_AccountAndText
            add_font(at, FONT_PLAYING, udsg, size, sorted({ord(c) for c in e['playing']['text']}), phases=3, space=size / 4)
    for e in of_type(layout, 'nav'):
        if 'textWidth' not in e:
            continue
        size = e['textSize']
        face = ImageFont.truetype(udsg, int(round(size * SD)), layout_engine=ImageFont.Layout.BASIC)
        for i, item in enumerate(e['items']):
            wide = sum(size / 4 if c == ' ' else face.getlength(c) / SD for c in item['text'])
            if wide > e['textWidth']:
                k = e['textWidth'] / wide
                add_font(at, FONT_NARROW + i, udsg, size, sorted({ord(c) for c in item['text']}), xscale=k,
                         phases=3, space=size / 4 * k)
    if of_type(layout, 'clock'):
        # LCmnHudTime: jet_hud 26 in every cell, baseline 124 = 82 2/3 px.
        add_font(at, FONT_HUD, hud, 26, [ord(c) for c in '0123456789:.,APM%'], yfrac=2 / 3, phases=3)


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', required=True, help='folder for the pictures and their tables')
    ap.add_argument('--layout', action='append', help='may be repeated; default: every layout of the menu')
    args = ap.parse_args(argv)
    tex = os.path.join(HERE, 'textures')
    hud = os.path.join(HERE, 'fonts', 'jet_hud.ttf')
    private = os.path.join(HERE, 'fonts', 'nintendo_private_ext.ttf')
    menu_fonts = os.path.join(HERE, '..', '..', '..', 'assets')
    os.makedirs(args.out, exist_ok=True)

    layouts = glob.glob(os.path.join(HERE, '..', 'layouts', '*.json'))
    for path in args.layout or sorted(p for p in layouts if not p.endswith('.sprites.json')):
        with open(path, encoding='utf-8') as f:
            layout = json.load(f)
        # common.json holds what the screens share and draws nothing of its own
        if layout.get('format') == 'qlaunch-common':
            continue
        if layout.get('format') != 'qlaunch-layout' or layout.get('version') != 1:
            ap.error('not a version 1 qlaunch-layout: ' + path)
        screen = ('dialogs' if of_type(layout, 'dialog') else 'users' if of_type(layout, 'userSelect')
                  else 'settings' if of_type(layout, 'screenTitle') else 'options' if of_type(layout, 'nav') else 'home')
        at = Atlas(1024 if screen in ('settings', 'home') else 512)
        nine_shapes(at, screen)
        at.sprite('white', Image.new('L', (4, 4), 255))
        {'dialogs': dialogs_sprites, 'options': options_sprites, 'home': home_sprites,
         'users': users_sprites, 'settings': settings_sprites}[screen](at, tex, layout)
        if screen != 'dialogs':
            footer_sprites(at, layout)
        fonts(at, layout, tex, os.path.join(menu_fonts, 'font.otf'), os.path.join(menu_fonts, 'switch_icons.ttf'),
              private, hud)
        height = at.write(os.path.join(args.out, layout['image']), os.path.join(args.out, layout['sprites']))
        if screen == 'settings':
            move_pictures(tex, args.out)
            calibration_pictures(tex, args.out)
        print('%s %dx%d, %d sprites, %d glyphs' % (layout['image'], at.width, height, len(at.sprites), len(at.glyphs)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
