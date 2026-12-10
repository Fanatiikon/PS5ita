# Draws the shimmer around the selected game: shimmer/ro00-11.png (the frame, as a
# shadow spreads round it from the top right) and shimmer/rs00-11.png (a soft shine
# crossing the cover). Needs Pillow and numpy; only needed if you change the look.
# Usage: python make_shimmer.py
import os
import numpy as np
from PIL import Image

FRAMES = 12
RING, RING_RADIUS, RING_WIDTH = 203, 34.0, 2.7
SHINE, SHINE_RADIUS, SHINE_ALPHA = 190, 29.0, 35.0

BOTTOM_LEFT = np.array([232.0, 206.0, 216.0])    # a warm pink ...
TOP_RIGHT = np.array([188.0, 204.0, 224.0])      # ... turning to a cool blue


def grid(size):
    at = np.arange(size) + 0.5
    return np.meshgrid(at, at)


def distance_outside(size, radius):
    """How far each pixel is outside a rounded square that fills the picture."""
    x, y = grid(size)
    half = size / 2
    qx = np.abs(x - half) - (half - radius)
    qy = np.abs(y - half) - (half - radius)
    return np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - radius


def smooth(t):
    t = np.clip(t, 0, 1)
    return t * t * (3 - 2 * t)


def save(path, rgb, alpha):
    pixels = np.dstack([rgb, alpha]).round().clip(0, 255).astype(np.uint8)
    Image.fromarray(pixels, 'RGBA').save(path, optimize=True)


def ring(i):
    x, y = grid(RING)
    d = distance_outside(RING, RING_RADIUS)
    line = np.clip(0.5 - d, 0, 1) * np.clip(d + RING_WIDTH + 0.5, 0, 1)

    mix = np.clip((x + (RING - y)) / (2 * RING), 0, 1)[..., None]
    colour = BOTTOM_LEFT + (TOP_RIGHT - BOTTOM_LEFT) * mix

    # How far round the frame each pixel is from the top right corner: 0 there, 1 opposite.
    angle = np.arctan2(y - RING / 2, x - RING / 2) + np.pi / 4
    away = np.abs(np.angle(np.exp(1j * angle))) / np.pi

    front = -0.12 + 1.24 * min(i / 9.0, 1.0)         # where the shadow has got to
    shadow = smooth((front - away) / 0.14 + 0.5)
    strength = 1.0 - 0.58 * shadow
    # a bright glint rides on the edge of the shadow
    glint = np.exp(-((away - front - 0.05) / 0.045) ** 2) if 0 < i < 10 else 0 * away
    colour = colour + (255 - colour) * (0.85 * glint)[..., None]
    strength = np.maximum(strength, glint)
    # the colour fades a little in the shadow
    grey = np.array([190.0, 192.0, 210.0])
    colour = colour + (grey - colour) * (0.6 * shadow * (1 - glint))[..., None]
    return colour, 255 * line * strength


def shine(i):
    x, y = grid(SHINE)
    inside = np.clip(0.5 - distance_outside(SHINE, SHINE_RADIUS), 0, 1)
    along = (x + y) / (2 * SHINE)                    # 0 at the top left, 1 at the bottom right
    # bow the band a little, so it looks like light on glass
    along = along + 0.10 * ((x - y) / SHINE) ** 2
    centre = -0.32 + 0.172 * i
    band = smooth((0.30 - np.abs(along - centre)) / 0.17)
    return np.full((SHINE, SHINE, 3), 255.0), SHINE_ALPHA * band * inside


out = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'shimmer')
os.makedirs(out, exist_ok=True)
for i in range(FRAMES):
    save(os.path.join(out, 'ro%02d.png' % i), *ring(i))
    save(os.path.join(out, 'rs%02d.png' % i), *shine(i))
print('drew', 2 * FRAMES, 'pictures into', out)
