"""Makes the artwork in basic/, so PS5ita can be built and installed
without supplying anything. Everything here is drawn by this script.

    python make_basic_assets.py

The sounds (see basic/audio/CREDITS.txt), the font (DejaVu Sans) and the certificate list (basic/certs/cacert.pem, from
https://curl.se/ca/cacert.pem) are not made here.
"""
import math
import os
import random

from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, 'basic')
K = 4                                   # draw this many times bigger, then shrink: smooth edges
WHITE = (255, 255, 255, 255)
CLEAR = (0, 0, 0, 0)


def canvas(w, h, color=CLEAR):
    im = Image.new('RGBA', (w * K, h * K), color)
    return im, ImageDraw.Draw(im)


def save(im, name, w, h, folder='ui'):
    os.makedirs(os.path.join(OUT, folder), exist_ok=True)
    im.resize((w, h), Image.LANCZOS).save(os.path.join(OUT, folder, name))


def s(*v):
    return [x * K for x in v]


def gradient(w, h, top, bottom):
    im = Image.new('RGBA', (w, h))
    d = ImageDraw.Draw(im)
    for y in range(h):
        t = y / (h - 1)
        d.line([(0, y), (w, y)], fill=tuple(int(a + (b - a) * t) for a, b in zip(top, bottom)) + (255,))
    return im


def glow(im, x, y, r, color, strength):
    layer = Image.new('RGBA', im.size, color + (0,))
    ImageDraw.Draw(layer).ellipse([x - r, y - r, x + r, y + r], fill=color + (strength,))
    im.alpha_composite(layer.filter(ImageFilter.GaussianBlur(r * 0.5)))


# ---------------------------------------------------------------- backgrounds

def sparks(size, count, area, color):
    """A little dust drifting through the light."""
    layer = Image.new('RGBA', (size[0] * 2, size[1] * 2), color + (0,))
    d = ImageDraw.Draw(layer)
    for _ in range(count):
        x = random.uniform(0, size[0])
        y = random.gauss(area - 90 * x / size[0] + 30 * math.sin(x / size[0] * 5), 55)
        r = random.choice((0.4, 0.5, 0.7, 1.0)) * 2
        d.ellipse([x * 2 - r, y * 2 - r, x * 2 + r, y * 2 + r], fill=color + (random.randint(25, 120),))
    return layer.resize(size, Image.LANCZOS)


def beam(size, points, color, strength, blur):
    layer = Image.new('RGBA', size, color + (0,))
    ImageDraw.Draw(layer).polygon(points, fill=color + (strength,))
    return layer.filter(ImageFilter.GaussianBlur(blur))


def mesh(rows):
    """Smooth colour blending between a few points spread over the screen."""
    small = Image.new('RGB', (len(rows[0]), len(rows)))
    for y, row in enumerate(rows):
        for x, c in enumerate(row):
            small.putpixel((x, y), c)
    return small.resize((960, 544), Image.BICUBIC).convert('RGBA')


def grain(im):
    """A touch of noise stops soft gradients from showing as stripes on the Vita."""
    px = im.load()
    for y in range(544):
        for x in range(960):
            n = random.randint(-1, 1)
            r, g, b, a = px[x, y]
            px[x, y] = (max(0, r + n), max(0, g + n), max(0, b + n), a)
    return im.convert('RGB')


def backgrounds():
    size = (960, 544)
    im = mesh([[(34, 33, 38), (62, 54, 58), (34, 33, 40), (24, 24, 33), (18, 19, 30), (18, 18, 30)],
               [(38, 37, 43), (66, 58, 61), (42, 40, 47), (29, 29, 38), (21, 22, 33), (19, 19, 30)],
               [(50, 49, 54), (57, 56, 61), (42, 42, 49), (31, 31, 40), (24, 24, 35), (21, 21, 33)],
               [(68, 65, 71), (78, 76, 83), (54, 53, 60), (41, 41, 49), (30, 30, 40), (23, 24, 35)]])
    im.alpha_composite(beam(size, [(92, -70), (168, -70), (265, 270), (95, 270)], (148, 124, 122), 125, 38))
    im.alpha_composite(beam(size, [(108, -70), (140, -70), (172, 130), (104, 130)], (172, 150, 147), 120, 17))
    glow(im, 128, -12, 52, (180, 160, 158), 130)
    haze = Image.new('RGBA', size, (92, 94, 103, 0))
    ImageDraw.Draw(haze).ellipse([-180, 435, 560, 500], fill=(92, 94, 103, 110))
    im.alpha_composite(haze.filter(ImageFilter.GaussianBlur(24)))
    grain(im).save(os.path.join(OUT, 'ui', 'startupbg.png'))

    store = mesh([[(6, 5, 7), (8, 6, 8), (11, 8, 9)],
                  [(13, 10, 11), (21, 16, 17), (25, 19, 19)],
                  [(14, 11, 12), (28, 21, 21), (40, 29, 28)]])
    grain(store).save(os.path.join(OUT, 'ui', 'background_store.png'))

    # a light shade over a game's picture, so the text stays readable
    shade = Image.new('RGBA', (960, 544))
    px = shade.load()
    for y in range(544):
        for x in range(960):
            left = max(0.0, 1 - x / 560)
            low = max(0.0, (y - 300) / 244)
            top = max(0.0, 1 - y / 170)
            a = min(0.72, 0.26 * left + 0.26 * max(low, top) + 0.2 * left * low)
            px[x, y] = (0, 0, 0, int(255 * a))
    shade.save(os.path.join(OUT, 'ui', 'background_overlay.png'))


# ---------------------------------------------------------------- icons: thin white lines

def line(d, points, color=WHITE, width=2.0):
    """A line with round ends. Coordinates are in final pixels."""
    pts = [(x * K, y * K) for x, y in points]
    w = int(width * K)
    d.line(pts, fill=color, width=w, joint='curve')
    for x, y in (pts[0], pts[-1]):
        d.ellipse([x - w / 2, y - w / 2, x + w / 2, y + w / 2], fill=color)


def ring(d, cx, cy, r, color=WHITE, width=2.0):
    d.ellipse(s(cx - r, cy - r, cx + r, cy + r), outline=color, width=int(width * K))


def box(d, x0, y0, x1, y1, r, color=WHITE, width=2.0, fill=None):
    d.rounded_rectangle(s(x0, y0, x1, y1), radius=int(r * K), outline=color, width=int(width * K), fill=fill)


def magnifier(d, cx, cy, r, color=WHITE, width=2.0):
    ring(d, cx, cy, r, color, width)
    a = r * 0.72
    line(d, [(cx + a, cy + a), (cx + r * 1.75, cy + r * 1.75)], color, width)


def gear(d, cx, cy, r, color=WHITE, width=2.0):
    points = []
    teeth = 8
    for i in range(teeth):
        base = 2 * math.pi * i / teeth
        for turn, radius in ((-0.30, 0.76), (-0.17, 1.0), (0.17, 1.0), (0.30, 0.76)):
            a = base + turn * 2 * math.pi / teeth * 1.25
            points.append((cx + radius * r * math.cos(a), cy + radius * r * math.sin(a)))
    line(d, points + points[:2], color, width)
    ring(d, cx, cy, r * 0.34, color, width)


def solid_gear(d, cx, cy, r, color):
    points = []
    teeth = 8
    for i in range(teeth):
        base = 2 * math.pi * i / teeth
        for turn, radius in ((-0.34, 0.74), (-0.19, 1.0), (0.19, 1.0), (0.34, 0.74)):
            a = base + turn * 2 * math.pi / teeth * 1.2
            points.append(((cx + radius * r * math.cos(a)) * K, (cy + radius * r * math.sin(a)) * K))
    d.polygon(points, fill=color)
    h = r * 0.36
    d.ellipse(s(cx - h, cy - h, cx + h, cy + h), fill=CLEAR)


def curve(start, segments, steps=24):
    """A smooth outline: each segment is two guide points and an end point."""
    points = [start]
    for c1, c2, end in segments:
        x0, y0 = points[-1]
        for i in range(1, steps + 1):
            t = i / steps
            u = 1 - t
            points.append((u * u * u * x0 + 3 * u * u * t * c1[0] + 3 * u * t * t * c2[0] + t * t * t * end[0],
                           u * u * u * y0 + 3 * u * u * t * c1[1] + 3 * u * t * t * c2[1] + t * t * t * end[1]))
    return points


def controller(d, cx, cy, width, color, outline=None, grow=0):
    """A game controller: flat top, two grips hanging down."""
    # drawn 100 wide around (50, 36), then scaled
    half = [((62, 8), (66, 8), (70, 8)), ((72, 8), (73, 11), (76, 11)),
            ((88, 12), (92, 24), (95, 38)), ((99, 56), (101, 70), (92, 72)),
            ((83, 74), (78, 62), (70, 53)), ((66, 49), (58, 50), (50, 50))]
    right = curve((50, 8), half)
    points = right + [(100 - x, y) for x, y in reversed(right)]
    k = width / 100
    pts = [((cx + (x - 50) * k) * K, (cy + (y - 40) * k) * K) for x, y in points]
    if grow:
        d.line(pts + pts[:2], fill=color, width=int(2 * grow * K), joint='curve')
    d.polygon(pts, fill=color)


def person(d, cx, cy, size, color=WHITE, width=2.0):
    ring(d, cx, cy - size * 0.19, size * 0.21, color, width)
    d.arc(s(cx - size * 0.38, cy + size * 0.10, cx + size * 0.38, cy + size * 0.78), 180, 360,
          fill=color, width=int(width * K))
    line(d, [(cx - size * 0.38 + width / 2, cy + size * 0.44), (cx + size * 0.38 - width / 2, cy + size * 0.44)],
         color, width)


def icon(name, size, draw):
    im, d = canvas(size, size)
    draw(d)
    save(im, name, size, size)


def icons():
    icon('search.png', 27, lambda d: magnifier(d, 11, 11, 8, width=3.4))
    icon('settings.png', 27, lambda d: solid_gear(d, 13.5, 13.5, 12.6, WHITE))
    grey = (82, 84, 90, 255)
    for name in ('search_selected.png', 'settings_selected.png'):    # drawn over the icon
        im, d = canvas(50, 50)
        ring(d, 25, 25, 24, (205, 205, 210, 235), 1.6)
        d.ellipse(s(4.5, 4.5, 45.5, 45.5), fill=WHITE)
        if name.startswith('search'):
            magnifier(d, 22.5, 22.5, 7.8, grey, 3.8)
        else:
            solid_gear(d, 25, 25, 12.8, grey)
        save(im, name, 50, 50)

    def face(d):
        d.ellipse(s(3, 3, 29, 29), fill=WHITE)
        for x in (11, 21):
            d.ellipse(s(x - 2.2, 10.8, x + 2.2, 15.2), fill=CLEAR)
        d.chord(s(9, 12, 23, 24.5), 15, 165, fill=CLEAR)
    icon('settings_credits.png', 32, face)

    def library(d):
        for x, top in ((5, 7), (11.5, 4), (18, 4), (24.5, 7)):
            d.rounded_rectangle(s(x - 2.2, top, x + 2.2, 28), radius=int(1.2 * K), fill=WHITE)
    icon('settings_library.png', 32, library)

    def picture(d):
        box(d, 3, 7, 29, 25, 3.5, WHITE, 3.2)
    icon('settings_artwork.png', 32, picture)

    def pad(d):
        controller(d, 16, 16.5, 29, WHITE)
        line(d, [(8.5, 13.5), (13.5, 13.5)], CLEAR, 1.7)
        line(d, [(11, 11), (11, 16)], CLEAR, 1.7)
        d.ellipse(s(19, 13.4, 21.6, 16), fill=CLEAR)
        d.ellipse(s(22.2, 10.8, 24.8, 13.4), fill=CLEAR)
    icon('settings_controls.png', 32, pad)

    def globe(d):
        ring(d, 16, 16, 12.8, width=2.2)
        d.ellipse(s(10.5, 3.5, 21.5, 28.5), outline=WHITE, width=int(2 * K))
        line(d, [(4.5, 16), (27.5, 16)], width=2)
    icon('settings_language.png', 32, globe)

    def update(d):                                  # an arrow dropping into a tray, in a circle
        ring(d, 16, 16, 15, (255, 255, 255, 150), 1.3)
        line(d, [(16, 7.5), (16, 18.5)], width=2)
        line(d, [(11.5, 14.5), (16, 19), (20.5, 14.5)], width=2)
        line(d, [(10.5, 23.5), (21.5, 23.5)], width=2)
    icon('settings_update.png', 32, update)

    ink = (58, 59, 64, 255)

    def cross(d):
        d.ellipse(s(2, 2, 30, 30), fill=(196, 197, 202, 255))
        line(d, [(11.5, 11.5), (20.5, 20.5)], ink, 3)
        line(d, [(20.5, 11.5), (11.5, 20.5)], ink, 3)
    icon('button_x.png', 32, cross)

    def circle(d):
        d.ellipse(s(2, 2, 30, 30), fill=(196, 197, 202, 255))
        ring(d, 16, 16, 7.5, ink, 3)
    icon('button_o.png', 32, circle)

    def square(d):
        d.ellipse(s(2, 2, 30, 30), fill=(196, 197, 202, 255))
        box(d, 9.5, 9.5, 22.5, 22.5, 1, ink, 3)
    icon('button_square.png', 32, square)

    def triangle(d):
        d.ellipse(s(2, 2, 30, 30), fill=(196, 197, 202, 255))
        line(d, [(16, 8.5), (23, 21), (9, 21), (16, 8.5)], ink, 2.8)
    icon('button_triangle.png', 32, triangle)

    def power(d):
        d.ellipse(s(0, 0, 54, 54), fill=(255, 255, 255, 28))
        ring(d, 27, 27, 26, (255, 255, 255, 90), 1)
        d.arc(s(17, 18, 37, 38), -58, 238, fill=WHITE, width=int(2.2 * K))
        line(d, [(27, 14.5), (27, 26)], width=2.2)
    icon('button_power.png', 54, power)

    im, d = canvas(20, 19)
    d.ellipse(s(1, 1.5, 11, 11.5), fill=WHITE)
    d.ellipse(s(9, 1.5, 19, 11.5), fill=WHITE)
    d.polygon(s(1.6, 8.8, 10, 5, 18.4, 8.8, 10, 17.5), fill=WHITE)
    save(im, 'Heart_Unselected.png', 20, 19)


# ---------------------------------------------------------------- tiles, buttons, menus

def halo(im, shape, blur, alpha):
    """Adds a soft white glow around whatever shape(draw) paints."""
    layer = Image.new('RGBA', im.size, (255, 255, 255, 0))
    shape(ImageDraw.Draw(layer), (255, 255, 255, alpha))
    out = layer.filter(ImageFilter.GaussianBlur(blur * K))
    out.alpha_composite(im)
    return out


def tiles():
    for name in ('cover_store.png', 'cover_library.png'):
        im = gradient(400 * K, 400 * K, (5, 10, 16), (11, 20, 27))
        im.putalpha(165)
        art = Image.new('RGBA', im.size, (0, 0, 0, 0))
        d = ImageDraw.Draw(art)
        if name == 'cover_store.png':
            orange = (240, 132, 82, 255)
            for left in (158, 184):             # two handles
                d.arc(s(left, 68, left + 58, 190), 180, 360, fill=orange, width=9 * K)
                line(d, [(left + 4.5, 128), (left + 4.5, 160)], orange, 9)
                line(d, [(left + 53.5, 128), (left + 53.5, 160)], orange, 9)
            blue = gradient(400 * K, 400 * K, (0, 196, 242), (0, 108, 184))
            shape = Image.new('L', im.size, 0)
            ImageDraw.Draw(shape).polygon(s(114, 130, 286, 130, 296, 134, 305, 294, 262, 318, 96, 296), fill=255)
            art.paste(blue, (0, 0), shape)
            d = ImageDraw.Draw(art)
            d.polygon(s(172, 188, 172, 262, 236, 225), fill=WHITE)
        else:                                   # a wall of games with a controller in front
            for row in range(2):
                for col in range(3):
                    x, y = 97 + col * 62, 104 + row * 62
                    d.rectangle(s(x, y, x + 47, y + 47), fill=WHITE)
            controller(d, 235, 253, 142, (0, 0, 0, 0), grow=13)     # a gap around it
            controller(d, 235, 253, 142, WHITE)
        im.alpha_composite(art)
        save(im, name, 400, 400)

    def selection(d, color):
        d.rounded_rectangle(s(5, 5, 198, 198), radius=31 * K, outline=color, width=3 * K)
    im, d = canvas(203, 203)
    selection(d, (255, 255, 255, 255))
    save(halo(im, selection, 2.5, 170), 'cover_selected_outline.png', 203, 203)

    def avatar_ring(d, color):
        d.ellipse(s(4, 4, 184, 184), outline=color, width=2 * K)
    im, d = canvas(188, 188)
    avatar_ring(d, (255, 255, 255, 235))
    save(halo(im, avatar_ring, 2.5, 150), 'Outline_avatar.png', 188, 188)

    im, d = canvas(276, 55)
    box(d, 0.5, 0.5, 275.5, 54.5, 27, (255, 255, 255, 70), 1.2, (255, 255, 255, 30))
    save(im, 'install_unselected.png', 276, 55)

    def pill(d, color):
        d.rounded_rectangle(s(7, 7, 282, 60), radius=26 * K, fill=color)
    im, d = canvas(289, 67)
    pill(d, WHITE)
    box(d, 2, 2, 287, 65, 31, (255, 255, 255, 190), 1.6)
    save(halo(im, pill, 3, 90), 'install_selected.png', 289, 67)

    menu = gradient(387, 262, (27, 29, 35), (45, 48, 53))
    menu.convert('RGB').save(os.path.join(OUT, 'ui', 'context_menu_bg.png'))
    im, d = canvas(387, 59)
    box(d, 8, 2, 379, 57, 12, (255, 255, 255, 215), 1.6, (255, 255, 255, 34))
    save(im, 'context_menu_selection.png', 387, 59)

    im, d = canvas(135, 42)
    d.rounded_rectangle(s(40, 11, 122, 33), radius=4 * K, fill=WHITE)     # small, close to the title
    font = ImageFont.truetype(os.path.join(OUT, 'fonts', 'sst_medium.ttf'), 13 * K)
    d.text((81 * K, 22 * K), 'PS VITA', font=font, fill=(18, 19, 22, 255), anchor='mm')
    save(im, 'catpsvita.png', 135, 42)


def avatars():
    colours = {'Blue': ((55, 120, 235), (16, 30, 90)), 'Red': ((220, 75, 95), (75, 14, 40)),
               'Green': ((55, 180, 125), (8, 60, 55)), 'Purple': ((150, 95, 230), (42, 20, 90)),
               'Orange': ((240, 145, 60), (105, 40, 14)), 'Teal': ((50, 185, 205), (8, 55, 80))}
    for name, (top, bottom) in colours.items():
        im = gradient(240 * K, 240 * K, top, bottom)
        glow(im, 60 * K, 45 * K, 95 * K, (255, 255, 255), 55)
        figure = Image.new('RGBA', im.size, (255, 255, 255, 0))
        d = ImageDraw.Draw(figure)
        d.ellipse(s(85, 55, 155, 125), fill=(255, 255, 255, 235))
        d.pieslice(s(56, 142, 184, 270), 180, 360, fill=(255, 255, 255, 235))
        im.alpha_composite(figure)
        save(im, name + '.png', 240, 240, 'avatar')


if __name__ == '__main__':
    random.seed(1)
    os.makedirs(os.path.join(OUT, 'ui'), exist_ok=True)
    backgrounds()
    icons()
    tiles()
    avatars()
    print('wrote', OUT)
