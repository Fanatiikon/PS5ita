"""Makes the plain artwork and sounds in basic/, so PS5ita can be built and installed
without supplying anything. Everything here is drawn or synthesised by this script.

    python make_basic_assets.py

The font (DejaVu Sans) and the certificate list (basic/certs/cacert.pem, from
https://curl.se/ca/cacert.pem) are not made here.
"""
import math
import os
import random
import struct
import wave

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

def backgrounds():
    bg = gradient(960, 544, (22, 40, 76), (6, 10, 22))
    glow(bg, 170, 40, 300, (70, 130, 230), 80)
    glow(bg, 840, 520, 260, (60, 80, 190), 60)
    bg.convert('RGB').save(os.path.join(OUT, 'ui', 'startupbg.png'))

    store = gradient(960, 544, (46, 28, 78), (10, 8, 24))
    glow(store, 700, 130, 320, (150, 90, 220), 80)
    store.convert('RGB').save(os.path.join(OUT, 'ui', 'background_store.png'))

    # darkens the left side and the bottom, so text stays readable over a game's picture
    shade = Image.new('RGBA', (960, 544))
    px = shade.load()
    for y in range(544):
        for x in range(960):
            left = max(0.0, 1 - x / 620)
            low = max(0.0, (y - 250) / 294)
            top = max(0.0, 1 - y / 150)
            a = min(1.0, 0.28 + 0.52 * left + 0.45 * low + 0.35 * top)
            px[x, y] = (6, 8, 16, int(255 * a))
    shade.save(os.path.join(OUT, 'ui', 'background_overlay.png'))


# ---------------------------------------------------------------- icons

def magnifier(d, cx, cy, r, color, width):
    d.ellipse(s(cx - r, cy - r, cx + r, cy + r), outline=color, width=width * K)
    a = r * 0.72
    d.line(s(cx + a, cy + a, cx + r * 1.9, cy + r * 1.9), fill=color, width=(width + 1) * K)


def gear(d, cx, cy, r, color):
    points = []
    for i in range(64):
        a = 2 * math.pi * i / 64
        rr = r if i % 8 < 4 else r * 0.74
        points.append(((cx + rr * math.cos(a)) * K, (cy + rr * math.sin(a)) * K))
    d.polygon(points, fill=color)
    h = r * 0.34
    d.ellipse(s(cx - h, cy - h, cx + h, cy + h), fill=CLEAR)


def person(d, cx, cy, size, color):
    h = size * 0.24
    d.ellipse(s(cx - h, cy - size * 0.45, cx + h, cy - size * 0.45 + 2 * h), fill=color)
    d.pieslice(s(cx - size * 0.45, cy + size * 0.08, cx + size * 0.45, cy + size * 0.84), 180, 360, fill=color)


def icons():
    im, d = canvas(27, 27)
    magnifier(d, 11, 11, 8, WHITE, 3)
    save(im, 'search.png', 27, 27)
    im, d = canvas(27, 27)
    gear(d, 13.5, 13.5, 13, WHITE)
    save(im, 'settings.png', 27, 27)
    for name in ('search_selected.png', 'settings_selected.png'):    # a ring behind the icon
        im, d = canvas(50, 50)
        d.ellipse(s(1, 1, 49, 49), fill=(255, 255, 255, 55), outline=WHITE, width=2 * K)
        save(im, name, 50, 50)

    im, d = canvas(32, 32)
    person(d, 16, 17, 30, WHITE)
    save(im, 'settings_credits.png', 32, 32)
    im, d = canvas(32, 32)
    for i, h in enumerate((22, 26, 24, 20)):
        d.rounded_rectangle(s(3 + i * 7, 29 - h, 8 + i * 7, 29), radius=2 * K, fill=WHITE)
    save(im, 'settings_library.png', 32, 32)
    im, d = canvas(32, 32)
    d.rounded_rectangle(s(3, 5, 29, 27), radius=4 * K, outline=WHITE, width=2 * K)
    d.ellipse(s(8, 9, 13, 14), fill=WHITE)
    d.polygon(s(6, 24, 14, 16, 18, 20, 22, 15, 27, 24), fill=WHITE)
    save(im, 'settings_artwork.png', 32, 32)
    im, d = canvas(32, 32)
    d.rounded_rectangle(s(2, 9, 30, 24), radius=7 * K, fill=WHITE)
    d.line(s(8, 16.5, 14, 16.5), fill=CLEAR, width=2 * K)
    d.line(s(11, 13.5, 11, 19.5), fill=CLEAR, width=2 * K)
    d.ellipse(s(19, 15, 22, 18), fill=CLEAR)
    d.ellipse(s(23, 12.5, 26, 15.5), fill=CLEAR)
    save(im, 'settings_controls.png', 32, 32)
    im, d = canvas(32, 32)
    d.ellipse(s(3, 3, 29, 29), outline=WHITE, width=2 * K)
    d.ellipse(s(10, 3, 22, 29), outline=WHITE, width=2 * K)
    d.line(s(4, 16, 28, 16), fill=WHITE, width=2 * K)
    save(im, 'settings_language.png', 32, 32)

    im, d = canvas(32, 32)                                  # updates: an arrow dropping onto a line
    ink = (45, 50, 62, 255)
    d.ellipse(s(0, 0, 32, 32), outline=(178, 176, 182, 255), width=int(1.5 * K))
    d.ellipse(s(3, 3, 29, 29), fill=WHITE)
    d.rounded_rectangle(s(14.25, 8, 17.75, 17), radius=int(1.7 * K), fill=ink)
    d.polygon(s(10.5, 14.5, 21.5, 14.5, 16, 20.5), fill=ink)
    d.rounded_rectangle(s(10.5, 21.8, 21.5, 24.2), radius=int(1.2 * K), fill=ink)
    save(im, 'settings_update.png', 32, 32)

    for name in ('button_x.png', 'button_o.png'):
        im, d = canvas(32, 32)
        d.ellipse(s(1, 1, 31, 31), fill=(205, 208, 216, 255))
        ink = (50, 54, 64, 255)
        if name == 'button_x.png':
            d.line(s(10, 10, 22, 22), fill=ink, width=3 * K)
            d.line(s(22, 10, 10, 22), fill=ink, width=3 * K)
        else:
            d.ellipse(s(9, 9, 23, 23), outline=ink, width=3 * K)
        save(im, name, 32, 32)

    im, d = canvas(54, 54)
    d.ellipse(s(0, 0, 54, 54), fill=(255, 255, 255, 35))
    d.arc(s(15, 16, 39, 40), -60, 240, fill=WHITE, width=3 * K)
    d.line(s(27, 12, 27, 27), fill=WHITE, width=3 * K)
    save(im, 'button_power.png', 54, 54)

    im, d = canvas(20, 19)
    d.ellipse(s(1, 1, 11, 11), fill=WHITE)
    d.ellipse(s(9, 1, 19, 11), fill=WHITE)
    d.polygon(s(1.7, 8.5, 18.3, 8.5, 10, 18), fill=WHITE)
    save(im, 'Heart_Unselected.png', 20, 19)


# ---------------------------------------------------------------- tiles, buttons, menus

def tiles():
    for name in ('cover_store.png', 'cover_library.png'):
        im = gradient(400 * K, 400 * K, (34, 52, 90), (14, 20, 38))
        d = ImageDraw.Draw(im)
        if name == 'cover_store.png':
            d.arc(s(150, 85, 250, 215), 180, 360, fill=WHITE, width=14 * K)
            d.polygon(s(112, 150, 288, 150, 305, 315, 95, 315), fill=(70, 150, 245, 255))
            d.polygon(s(182, 195, 182, 270, 240, 232), fill=WHITE)
        else:
            for row in range(3):
                for col in range(3):
                    x, y = 92 + col * 76, 92 + row * 76
                    d.rounded_rectangle(s(x, y, x + 62, y + 62), radius=12 * K, fill=WHITE)
        save(im, name, 400, 400)

    im, d = canvas(203, 203)
    d.rounded_rectangle(s(2, 2, 201, 201), radius=33 * K, outline=(225, 230, 245, 230), width=2 * K)
    save(im, 'cover_selected_outline.png', 203, 203)
    im, d = canvas(188, 188)
    d.ellipse(s(1, 1, 187, 187), outline=(230, 235, 245, 230), width=2 * K)
    save(im, 'Outline_avatar.png', 188, 188)

    im, d = canvas(276, 55)
    d.rounded_rectangle(s(0, 0, 276, 55), radius=27 * K, fill=(255, 255, 255, 40))
    save(im, 'install_unselected.png', 276, 55)
    im, d = canvas(289, 67)
    d.rounded_rectangle(s(0, 0, 289, 67), radius=33 * K, fill=WHITE)
    save(im, 'install_selected.png', 289, 67)

    im, d = canvas(387, 262)
    d.rectangle(s(0, 0, 387, 262), fill=(32, 36, 46, 255))
    im.resize((387, 262), Image.LANCZOS).convert('RGB').save(os.path.join(OUT, 'ui', 'context_menu_bg.png'))
    im, d = canvas(387, 59)
    d.rounded_rectangle(s(8, 1, 379, 58), radius=6 * K, fill=(255, 255, 255, 30),
                        outline=(255, 255, 255, 150), width=2 * K)
    save(im, 'context_menu_selection.png', 387, 59)

    im, d = canvas(135, 42)
    d.rounded_rectangle(s(0, 0, 135, 42), radius=7 * K, fill=WHITE)
    font = ImageFont.truetype(os.path.join(OUT, 'fonts', 'sst_medium.ttf'), 24 * K)
    d.text((67.5 * K, 21 * K), 'VITA', font=font, fill=(20, 22, 28, 255), anchor='mm')
    save(im, 'catpsvita.png', 135, 42)


def avatars():
    colours = {'Blue': ((70, 140, 240), (30, 60, 150)), 'Red': ((235, 90, 90), (130, 30, 50)),
               'Green': ((80, 200, 130), (20, 100, 80)), 'Purple': ((165, 110, 235), (70, 40, 130)),
               'Orange': ((250, 165, 70), (170, 75, 20)), 'Teal': ((70, 205, 215), (20, 95, 120))}
    for name, (top, bottom) in colours.items():
        im = gradient(240 * K, 240 * K, top, bottom)
        person(ImageDraw.Draw(im), 120, 130, 170, (255, 255, 255, 235))
        save(im, name + '.png', 240, 240, 'avatar')


# ---------------------------------------------------------------- sounds

RATE = 44100


def tone(freq, start, length, volume, slide=0.0):
    """A soft note: quick to start, fading away."""
    out = {}
    first = int(start * RATE)
    phase = 0.0
    for i in range(int(length * RATE)):
        t = i / RATE
        phase += 2 * math.pi * (freq + slide * t / length) / RATE
        envelope = min(1.0, t / 0.006) * math.exp(-t * 6 / length)
        out[first + i] = volume * envelope * (math.sin(phase) + 0.2 * math.sin(2 * phase))
    return out


def write_sound(name, *parts):
    length = max(max(p) for p in parts) + 1
    samples = [0.0] * length
    for p in parts:
        for i, v in p.items():
            samples[i] += v
    os.makedirs(os.path.join(OUT, 'audio'), exist_ok=True)
    with wave.open(os.path.join(OUT, 'audio', name), 'wb') as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(RATE)
        frames = bytearray()
        for v in samples:
            n = int(max(-1.0, min(1.0, v)) * 32000)
            frames += struct.pack('<hh', n, n)
        w.writeframes(bytes(frames))


def sounds():
    write_sound('carousel.wav', tone(880, 0, 0.07, 0.16))
    write_sound('enter.wav', tone(660, 0, 0.14, 0.2), tone(990, 0.07, 0.25, 0.2))
    write_sound('cancel.wav', tone(660, 0, 0.12, 0.18), tone(440, 0.07, 0.2, 0.18))
    write_sound('tab.wav', tone(520, 0, 0.16, 0.16, slide=380))


if __name__ == '__main__':
    random.seed(1)
    os.makedirs(os.path.join(OUT, 'ui'), exist_ok=True)
    backgrounds()
    icons()
    tiles()
    avatars()
    sounds()
    print('wrote', OUT)
