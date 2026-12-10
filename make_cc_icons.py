# Makes src/cc_icons.h, the control center's icons. They are built into the program, so that
# people who update from inside the app get them too.
import math
from PIL import Image, ImageDraw

S, K = 40, 8        # icon size, and how much bigger it is drawn for smooth edges


def icon(i):
    im = Image.new('L', (S * K, S * K), 0)
    d = ImageDraw.Draw(im)
    x = y = S / 2
    w = int(2.6 * K)

    def P(*v):
        return [a * K for a in v]

    if i == 0:      # home
        d.polygon(P(x-14, y-1, x, y-14, x+14, y-1, x+10, y-1, x+10, y+13, x+3, y+13, x+3, y+4,
                    x-3, y+4, x-3, y+13, x-10, y+13, x-10, y-1), fill=255)
    elif i == 1:    # bell
        d.pieslice(P(x-10, y-14, x+10, y+8), 180, 360, fill=255)
        d.rectangle(P(x-10, y-3, x+10, y+6), fill=255)
        d.rectangle(P(x-14, y+6, x+14, y+9), fill=255)
        d.ellipse(P(x-4, y+9, x+4, y+15), fill=255)
    elif i == 2:    # sound
        d.polygon(P(x-14, y-5, x-7, y-5, x+1, y-13, x+1, y+13, x-7, y+5, x-14, y+5), fill=255)
        for r in (8, 14):
            d.arc(P(x+1-r, y-r, x+1+r, y+r), -45, 45, fill=255, width=w)
    elif i == 3:    # brightness
        d.ellipse(P(x-6, y-6, x+6, y+6), fill=255)
        for a in range(8):
            t = a * math.pi / 4
            d.line(P(x+10*math.cos(t), y+10*math.sin(t), x+15*math.cos(t), y+15*math.sin(t)), fill=255, width=w)
    elif i == 4:    # settings
        for a in range(8):
            t = a * math.pi / 4
            d.line(P(x+7*math.cos(t), y+7*math.sin(t), x+14*math.cos(t), y+14*math.sin(t)), fill=255, width=6*K)
        d.ellipse(P(x-10, y-10, x+10, y+10), fill=255)
        d.ellipse(P(x-4, y-4, x+4, y+4), fill=0)
    elif i == 5:    # profile
        d.ellipse(P(x-6, y-14, x+6, y-2), fill=255)
        d.pieslice(P(x-13, y+1, x+13, y+27), 180, 360, fill=255)
    else:           # power
        d.arc(P(x-12, y-11, x+12, y+13), -55, 235, fill=255, width=w)
        d.line(P(x, y-15, x, y), fill=255, width=w)
    return im.resize((S, S), Image.LANCZOS).tobytes()


out = ['// Made by make_cc_icons.py.', '#pragma once', '', '#define CC_ICON_SIZE %d' % S, '',
       'static const unsigned char cc_icon_alpha[7][CC_ICON_SIZE * CC_ICON_SIZE] = {']
for i in range(7):
    data = icon(i)
    out.append('    {')
    for a in range(0, len(data), 25):
        out.append('        ' + ''.join('%d,' % v for v in data[a:a + 25]))
    out.append('    },')
out += ['};', '']
open('src/cc_icons.h', 'w', newline='\n').write('\n'.join(out))
