// Front touch screen turned into taps, long presses and swipe steps, in screen pixels.
#include <vitasdk.h>
#include <stdlib.h>
#include <string.h>

#define TAP_SLOP     20     // a finger that moves further than this is swiping
#define LONG_PRESS   35     // frames
#define SWIPE_X      90     // finger travel for one step sideways
#define SWIPE_Y      50     // and up or down

typedef struct {
    int tap, hold;          // a short touch just ended / the finger has rested long enough
    int x, y;               // where the touch started
    int step_x, step_y;     // swipe steps this frame; +1 means the finger moved right / down
} Touch;

static void touch_start(void) {
    sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
}

static Touch touch_read(void) {
    static int down, sx, sy, anchor_x, anchor_y, moved, held;
    Touch t;
    memset(&t, 0, sizeof(t));
    SceTouchData data;
    memset(&data, 0, sizeof(data));
    sceTouchPeek(SCE_TOUCH_PORT_FRONT, &data, 1);
    if (data.reportNum > 0) {
        int x = data.report[0].x / 2, y = data.report[0].y / 2;     // the panel has twice the resolution
        if (!down) {
            down = 1;
            sx = anchor_x = x;
            sy = anchor_y = y;
            moved = held = 0;
        }
        if (abs(x - sx) > TAP_SLOP || abs(y - sy) > TAP_SLOP)
            moved = 1;
        if (moved) {
            t.step_x = (x - anchor_x) / SWIPE_X;
            t.step_y = (y - anchor_y) / SWIPE_Y;
            anchor_x += t.step_x * SWIPE_X;
            anchor_y += t.step_y * SWIPE_Y;
        } else if (++held == LONG_PRESS) {
            t.hold = 1;
        }
    } else if (down) {
        down = 0;
        t.tap = !moved && held < LONG_PRESS;
    }
    t.x = sx;
    t.y = sy;
    return t;
}

static int touch_in(const Touch *t, int x, int y, int w, int h) {
    return t->x >= x && t->x < x + w && t->y >= y && t->y < y + h;
}
