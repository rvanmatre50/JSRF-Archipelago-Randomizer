#!/usr/bin/env python3
"""Archipelago fork: port/rando/rando_aplogo.h, the Archipelago logo as a DXT3 texture for the Mystery Tape
(rando_soul.c), from Archipelago's data/icon.png.

    tools/archipelago/aplogo.py <Archipelago checkout>/data/icon.png port/rando/rando_aplogo.h

The logo is (c) 2022 by Krista Corkos and Christopher Wilson, CC BY-NC 4.0 (see NOTICE).
- A black border goes round the logo's shapes, as wide as the gaps between its circles, which it fills, so the outline
  and the lines between the circles are one thickness (user, 2026-12-27: "lets add a black border around each circle
  in the logo", then "make the logo's black outlines match the thickness of the black lines between each circle").
  The gaps are BORDER pixels across at their narrowest (measured on data/icon.png, 512 x 512); the border is every
  pixel within BORDER of the logo (round, a soft edge).
- The bordered logo is then fitted, centred, into the square with a MARGIN all round, so none of it touches the
  texture's edge ("scale it down to fit within the bounds of the texture").
- It is scaled to 128 x 128 and stored with its mip levels down to 4 x 4 (alpha-weighted box filter), each as DXT3
  (4-bit alpha, colours on their main axis, as rando_graffiti.c encodes), largest first: the layout of the game's own
  textures.
Needs Pillow, numpy and scipy."""
import sys
from PIL import Image

SIZE = 128
BORDER = 28        # the gaps between the circles, at their narrowest, in pixels of the 512 x 512 original
MARGIN = 0.03      # of the square, all round

def to565(c):
    r = min(31, max(0, int(c[0] * 31 / 255 + 0.5))); g = min(63, max(0, int(c[1] * 63 / 255 + 0.5)))
    b = min(31, max(0, int(c[2] * 31 / 255 + 0.5)))
    return r << 11 | g << 5 | b

def from565(v):
    return [((v >> 11) & 31) * 255 // 31, ((v >> 5) & 63) * 255 // 63, (v & 31) * 255 // 31]

def block(px):
    """px: 16 RGBA tuples -> 16 bytes"""
    out = bytearray()
    alpha = 0
    for i, p in enumerate(px): alpha |= ((p[3] * 15 + 127) // 255) << (4 * i)
    out += alpha.to_bytes(8, 'little')
    wts = [1.0 if p[3] else 0.01 for p in px]; ws = sum(wts)
    mean = [sum(w * p[k] for w, p in zip(wts, px)) / ws for k in range(3)]
    d = [[p[k] - mean[k] for k in range(3)] for p in px]
    cov = [sum(w * x[a] * x[b] for w, x in zip(wts, d)) for a, b in ((0, 0), (0, 1), (0, 2), (1, 1), (1, 2), (2, 2))]
    axis = [1.0, 1.0, 1.0]
    for _ in range(8):
        n = [cov[0] * axis[0] + cov[1] * axis[1] + cov[2] * axis[2], cov[1] * axis[0] + cov[3] * axis[1] + cov[4] * axis[2],
             cov[2] * axis[0] + cov[4] * axis[1] + cov[5] * axis[2]]
        l = (n[0] ** 2 + n[1] ** 2 + n[2] ** 2) ** 0.5
        if l < 1e-9: break
        axis = [x / l for x in n]
    ts = [sum((p[k] - mean[k]) * axis[k] for k in range(3)) for p in px if p[3] or ws <= 0.5]
    lo, hi = (min(ts), max(ts)) if ts else (0, 0)
    c0 = to565([mean[k] + axis[k] * hi for k in range(3)]); c1 = to565([mean[k] + axis[k] * lo for k in range(3)])
    if c0 < c1: c0, c1 = c1, c0
    p0, p1 = from565(c0), from565(c1)
    pal = [p0, p1, [(2 * a + b) // 3 for a, b in zip(p0, p1)], [(a + 2 * b) // 3 for a, b in zip(p0, p1)]]
    bits = 0
    for i, p in enumerate(px):
        best = 0 if c0 == c1 else min(range(4), key=lambda j: sum((p[k] - pal[j][k]) ** 2 for k in range(3)))
        bits |= best << (2 * i)
    out += c0.to_bytes(2, 'little') + c1.to_bytes(2, 'little') + bits.to_bytes(4, 'little')
    return bytes(out)

def dxt3(im):
    w, h = im.size; px = im.load(); out = bytearray()
    for by in range(0, h, 4):
        for bx in range(0, w, 4):
            out += block([px[bx + x, by + y] for y in range(4) for x in range(4)])
    return bytes(out)

def half(im):
    """alpha-weighted 2 x 2 box filter"""
    w, h = im.size; src = im.load(); out = Image.new('RGBA', (w // 2, h // 2)); dst = out.load()
    for y in range(h // 2):
        for x in range(w // 2):
            q = [src[2 * x + i, 2 * y + j] for j in (0, 1) for i in (0, 1)]
            a = sum(p[3] for p in q)
            rgb = [sum(p[k] * p[3] for p in q) // a if a else sum(p[k] for p in q) // 4 for k in range(3)]
            dst[x, y] = (rgb[0], rgb[1], rgb[2], (a + 2) // 4)
    return out

def bordered(im):
    """the logo with a black border BORDER pixels wide round its shapes, fitted into a square with a MARGIN"""
    import numpy as np
    from scipy.ndimage import distance_transform_edt
    w, h = im.size
    pad = BORDER + 4
    canvas = Image.new('RGBA', (w + 2 * pad, h + 2 * pad), (0, 0, 0, 0))
    canvas.alpha_composite(im, (pad, pad))
    a = np.asarray(canvas)[:, :, 3] >= 128
    dist = distance_transform_edt(~a)                       # how far each pixel is from the logo
    edge = np.clip(BORDER + 0.5 - dist, 0.0, 1.0)            # within BORDER, with a pixel-wide soft edge
    out = Image.merge('RGBA', (Image.new('L', canvas.size, 0),) * 3 + (Image.fromarray((edge * 255).astype(np.uint8)),))
    out.alpha_composite(canvas)
    box = out.getbbox()
    out = out.crop(box)
    side = int(max(out.size) / (1 - 2 * MARGIN) + 0.5)
    sq = Image.new('RGBA', (side, side), (0, 0, 0, 0))
    sq.alpha_composite(out, ((side - out.size[0]) // 2, (side - out.size[1]) // 2))
    return sq

def main(src, dst):
    im = bordered(Image.open(src).convert('RGBA'))
    # premultiplied resize keeps the transparent border from darkening the circles' edges
    r, g, b, a = im.split()
    pm = Image.merge('RGBA', [Image.composite(c, Image.new('L', im.size, 0), a) for c in (r, g, b)] + [a])
    big = pm.resize((SIZE, SIZE), Image.LANCZOS)
    print('bordered logo: %d x %d (fills %.3f of the square)' % (im.size[0], im.size[1], 1 - 2 * MARGIN))
    p = big.load()
    for y in range(SIZE):
        for x in range(SIZE):
            cr, cg, cb, ca = p[x, y]
            p[x, y] = (min(255, cr * 255 // ca), min(255, cg * 255 // ca), min(255, cb * 255 // ca), ca) if ca else (255, 255, 255, 0)
    data = bytearray(); level = big; levels = 0
    while True:
        data += dxt3(level); levels += 1
        if level.size[0] == 4: break
        level = half(level)
    with open(dst, 'w') as f:
        f.write('/* Made by tools/archipelago/aplogo.py from Archipelago\'s data/icon.png: the Archipelago logo, (c) 2022 by\n'
                ' * Krista Corkos and Christopher Wilson, CC BY-NC 4.0 (see NOTICE), as a %d x %d DXT3 texture with %d levels. */\n'
                % (SIZE, SIZE, levels))
        f.write('#define RANDO_APLOGO_SIZE %d\n#define RANDO_APLOGO_LEVELS %d\n' % (SIZE, levels))
        f.write('static const unsigned char k_rando_aplogo[%d] = {\n' % len(data))
        for i in range(0, len(data), 24):
            f.write('    ' + ', '.join('0x%02X' % x for x in data[i:i + 24]) + ',\n')
        f.write('};\n')
    print('%d levels, %d bytes' % (levels, len(data)))

if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
