// The control center (START), drawn on top of whatever screen is showing, and the cards
// about a game that slide up when you move down on the home screen. Included by main.c,
// whose helpers they use.
#include "cc_icons.h"

// ---------------------------------------------------------------- control center

enum { CC_HOME, CC_NOTES, CC_SOUND, CC_LIGHT, CC_SETTINGS, CC_PROFILE, CC_POWER, CC_COUNT };
enum { CC_STAY, CC_GO_HOME, CC_GO_NOTES, CC_GO_SETTINGS, CC_GO_PROFILE };

#define CC_X(i)   (264 + (i) * 72)
#define CC_Y      482
#define VOL_MAX   30
#define LIGHT_MIN 21
#define LIGHT_MAX 65536

static struct {
    int open, sel, card;        // card: the chosen icon's slider or menu is open
    int row;                    // in the power menu
    int volume, light;          // -1 if it can't be read
    int light_changed;          // and not yet saved
    float in;                   // 0 to 1 as it appears
    vita2d_texture *icon[CC_COUNT];
} cc;

static void cc_open(void) {
    for (int i = 0; i < CC_COUNT; i++) {
        if (cc.icon[i])
            continue;
        cc.icon[i] = vita2d_create_empty_texture(CC_ICON_SIZE, CC_ICON_SIZE);
        if (!cc.icon[i])
            continue;
        uint32_t *px = vita2d_texture_get_datap(cc.icon[i]);
        int stride = vita2d_texture_get_stride(cc.icon[i]) / 4;
        for (int y = 0; y < CC_ICON_SIZE; y++)
            for (int x = 0; x < CC_ICON_SIZE; x++)
                px[y * stride + x] = RGBA8(255, 255, 255, cc_icon_alpha[i][y * CC_ICON_SIZE + x]);
        vita2d_texture_set_filters(cc.icon[i], SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
    }
    notes_load();
    cc.open = 1;
    cc.sel = CC_SOUND;
    cc.card = 0;
    cc.in = 0;
    if (sceAVConfigGetSystemVol(&cc.volume) < 0)
        cc.volume = -1;
    if (sceRegMgrGetKeyInt("/CONFIG/DISPLAY", "brightness", &cc.light) < 0)
        cc.light = -1;
}

static void cc_set_volume(int v) {
    cc.volume = v < 0 ? 0 : v > VOL_MAX ? VOL_MAX : v;
    sceAVConfigSetSystemVol(cc.volume);
}

static void cc_set_light(int v) {
    cc.light = v < LIGHT_MIN ? LIGHT_MIN : v > LIGHT_MAX ? LIGHT_MAX : v;
    sceAVConfigSetDisplayBrightness(cc.light);
    cc.light_changed = 1;
}

// Where the chosen icon's card goes.
static void cc_card_box(int *x, int *y, int *w, int *h) {
    *w = 300;
    *h = cc.sel == CC_POWER ? 168 : 96;
    *x = CC_X(cc.sel) - *w / 2;
    if (*x + *w > 940)
        *x = 940 - *w;
    *y = 436 - *h;
}

static int cc_handle(unsigned pressed, const Touch *t) {
    int x, y, w, h;
    cc_card_box(&x, &y, &w, &h);
    if (t->tap) {
        if (cc.card && touch_in(t, x, y, w, h)) {
            if (cc.sel == CC_POWER) {
                cc.row = (t->y - y - 12) / 48;
                cc.row = cc.row < 0 ? 0 : cc.row > 2 ? 2 : cc.row;
                pressed |= SCE_CTRL_CROSS;
            } else {
                float at = (t->x - (x + 24)) / (float)(w - 48);
                at = at < 0 ? 0 : at > 1 ? 1 : at;
                if (cc.sel == CC_SOUND)
                    cc_set_volume((int)(at * VOL_MAX + 0.5f));
                else
                    cc_set_light(LIGHT_MIN + (int)(at * (LIGHT_MAX - LIGHT_MIN)));
            }
        } else {
            int hit = -1;
            for (int i = 0; i < CC_COUNT; i++)
                if (touch_in(t, CC_X(i) - 34, CC_Y - 34, 68, 68))
                    hit = i;
            if (hit < 0)
                pressed |= SCE_CTRL_CIRCLE;             // tapped outside
            else {
                cc.sel = hit;
                cc.card = 0;
                pressed |= SCE_CTRL_CROSS;
            }
        }
    }
    if (pressed & SCE_CTRL_START) {
        cc.open = 0;
        sound_play(&snd_back);
        return CC_STAY;
    }
    if (pressed & SCE_CTRL_CIRCLE) {
        if (cc.card)
            cc.card = 0;
        else
            cc.open = 0;
        sound_play(&snd_back);
        return CC_STAY;
    }
    if (cc.card && cc.sel == CC_POWER) {
        if ((pressed & SCE_CTRL_UP) && cc.row > 0) {
            cc.row--;
            sound_play(&snd_move);
        }
        if ((pressed & SCE_CTRL_DOWN) && cc.row < 2) {
            cc.row++;
            sound_play(&snd_move);
        }
        if (pressed & SCE_CTRL_CROSS) {
            sound_play(&snd_enter);
            cc.open = 0;
            if (cc.row == 0)
                scePowerRequestSuspend();
            else if (cc.row == 1)
                scePowerRequestColdReset();
            else
                scePowerRequestStandby();
        }
        return CC_STAY;
    }
    if (cc.card) {                      // a slider
        int step = (pressed & SCE_CTRL_RIGHT) ? 1 : (pressed & SCE_CTRL_LEFT) ? -1 : 0;
        if (step && cc.sel == CC_SOUND)
            cc_set_volume(cc.volume + 2 * step);
        else if (step)
            cc_set_light(cc.light + step * (LIGHT_MAX / 12));
        if (step)
            sound_play(&snd_move);
        if (pressed & SCE_CTRL_CROSS) {
            cc.card = 0;
            sound_play(&snd_enter);
        }
        return CC_STAY;
    }
    if ((pressed & SCE_CTRL_LEFT) && cc.sel > 0) {
        cc.sel--;
        sound_play(&snd_move);
    }
    if ((pressed & SCE_CTRL_RIGHT) && cc.sel < CC_COUNT - 1) {
        cc.sel++;
        sound_play(&snd_move);
    }
    if (!(pressed & SCE_CTRL_CROSS))
        return CC_STAY;
    sound_play(&snd_enter);
    if (cc.sel == CC_SOUND || cc.sel == CC_LIGHT) {
        cc.card = (cc.sel == CC_SOUND ? cc.volume : cc.light) >= 0;
        return CC_STAY;
    }
    if (cc.sel == CC_POWER) {
        cc.card = 1;
        cc.row = 0;
        return CC_STAY;
    }
    cc.open = 0;
    return cc.sel == CC_HOME ? CC_GO_HOME : cc.sel == CC_NOTES ? CC_GO_NOTES
         : cc.sel == CC_SETTINGS ? CC_GO_SETTINGS : CC_GO_PROFILE;
}

// Returns where to go, or CC_STAY.
static int cc_input(unsigned pressed, const Touch *t) {
    int go = cc_handle(pressed, t);
    // Changing the brightness only changes the screen: it has to be saved as the Vita's
    // setting too. Done once, on leaving the slider.
    if (cc.light_changed && (!cc.open || !cc.card || cc.sel != CC_LIGHT)) {
        sceRegMgrSetKeyInt("/CONFIG/DISPLAY", "brightness", cc.light);
        cc.light_changed = 0;
    }
    return go;
}

static void cc_draw(void) {
    static const char *names[CC_COUNT] = { "Home", "Notifications", "Sound", "Brightness",
                                           "Settings", "Profile", "Power" };
    cc.in += (1 - cc.in) * ease(0.3f);
    // dim the screen, darker towards the bottom
    vita2d_draw_rectangle(0, 0, 960, 250, RGBA8(0, 0, 0, (int)(120 * cc.in)));
    for (int i = 0; i < 21; i++)
        vita2d_draw_rectangle(0, 250 + i * 14, 960, 14, RGBA8(0, 0, 0, (int)((120 + 6 * i) * cc.in)));
    float down = (1 - cc.in) * 60;          // the icons slide up
    for (int i = 0; i < CC_COUNT; i++) {
        float x = CC_X(i), y = CC_Y + down;
        if (i == cc.sel)
            draw_disc(x, y, 27, RGBA8(255, 255, 255, 255));
        if (cc.icon[i])
            vita2d_draw_texture_tint(cc.icon[i], x - CC_ICON_SIZE / 2, y - CC_ICON_SIZE / 2,
                                     i == cc.sel ? RGBA8(20, 22, 28, 255) : RGBA8(200, 204, 212, 255));
        if (i == CC_NOTES && note_count && strcmp(notes[0].time, note_seen) > 0)
            draw_disc(x + 12, y - 12, 5, RGBA8(235, 70, 70, 255));
    }
    const char *name = tr(names[cc.sel]);
    int wide = font ? vita2d_font_text_width(font_for(15), 15, name) : 0;
    text(CC_X(cc.sel) - wide / 2, 531 + (int)down, WHITE, 15, name);
    if (!cc.card)
        return;
    int x, y, w, h;
    cc_card_box(&x, &y, &w, &h);
    unsigned card = RGBA8(48, 52, 62, 245);
    vita2d_draw_rectangle(x + 12, y, w - 24, h, card);
    vita2d_draw_rectangle(x, y + 12, 12, h - 24, card);
    vita2d_draw_rectangle(x + w - 12, y + 12, 12, h - 24, card);
    draw_disc(x + 12, y + 12, 12, card);
    draw_disc(x + w - 12, y + 12, 12, card);
    draw_disc(x + 12, y + h - 12, 12, card);
    draw_disc(x + w - 12, y + h - 12, 12, card);
    if (cc.sel == CC_POWER) {
        static const char *rows[3] = { "Sleep", "Restart", "Power off" };
        for (int i = 0; i < 3; i++) {
            if (i == cc.row)
                vita2d_draw_rectangle(x + 10, y + 12 + i * 48, w - 20, 46, RGBA8(255, 255, 255, 40));
            text(x + 28, y + 42 + i * 48, i == cc.row ? WHITE : GREY, 20, tr(rows[i]));
        }
        return;
    }
    float at = cc.sel == CC_SOUND ? cc.volume / (float)VOL_MAX
                                  : (cc.light - LIGHT_MIN) / (float)(LIGHT_MAX - LIGHT_MIN);
    text(x + 24, y + 36, WHITE, 19, tr(cc.sel == CC_SOUND ? "Volume" : "Brightness"));
    vita2d_draw_rectangle(x + 24, y + 60, w - 48, 6, RGBA8(255, 255, 255, 60));
    vita2d_draw_rectangle(x + 24, y + 60, (w - 48) * at, 6, WHITE);
    draw_disc(x + 24 + (w - 48) * at, y + 63, 10, RGBA8(255, 255, 255, 255));
}

// ---------------------------------------------------------------- game details

static struct {
    const Game *game;           // whose size has been asked for, or NULL
} details;

// Sizes are measured one at a time by a thread of their own, and remembered. Nothing
// ever waits for it: counting a big game's files can take a while.
#define SIZES 64
static struct {
    char id[10];
    unsigned long long bytes;
    volatile int ready;
} sizes[SIZES];

static char size_wanted[10];
static volatile int size_asked;         // goes up each time something else is wanted
static SceUID size_wake = -1;

static int size_known(const char *id, unsigned long long *bytes) {
    for (int i = 0; i < SIZES; i++)
        if (sizes[i].ready && strcmp(sizes[i].id, id) == 0) {
            *bytes = sizes[i].bytes;
            return 1;
        }
    return 0;
}

// Gives up as soon as something else is wanted.
static unsigned long long folder_size(const char *path, int depth, int asked) {
    unsigned long long total = 0;
    SceUID dir = sceIoDopen(path);
    if (dir < 0)
        return 0;
    SceIoDirent entry;
    while (asked == size_asked && depth < 12) {
        memset(&entry, 0, sizeof(entry));
        if (sceIoDread(dir, &entry) <= 0)
            break;
        if (SCE_S_ISDIR(entry.d_stat.st_mode)) {
            char inner[400];
            snprintf(inner, sizeof(inner), "%s/%s", path, entry.d_name);
            total += folder_size(inner, depth + 1, asked);
        } else {
            total += entry.d_stat.st_size;
        }
    }
    sceIoDclose(dir);
    return total;
}

static int size_thread(SceSize args, void *argp) {
    static const char *places[] = { "ux0:app", "ux0:patch", "ux0:addcont" };
    static int next;
    while (1) {
        sceKernelWaitSema(size_wake, 1, NULL);
        int asked = size_asked;
        char id[10];
        memcpy(id, size_wanted, sizeof(id));
        id[9] = 0;
        unsigned long long total = 0;
        if (!id[0] || size_known(id, &total))
            continue;
        for (int i = 0; i < 3; i++) {
            char path[64];
            snprintf(path, sizeof(path), "%s/%s", places[i], id);
            total += folder_size(path, 0, asked);
        }
        if (asked != size_asked)
            continue;                   // cut short, so the total is no good
        sizes[next].ready = 0;
        __sync_synchronize();
        memcpy(sizes[next].id, id, sizeof(id));
        sizes[next].bytes = total;
        __sync_synchronize();
        sizes[next].ready = 1;
        next = (next + 1) % SIZES;
    }
    return 0;
}

#define CARD_X(i)  (70 + (i) * 278)
#define CARD_Y     190
#define CARD_W     264
#define CARD_H     210
// and small, beside the PLAY button
#define SMALL_X(i) (413 + (i) * 176)
#define SMALL_Y    430
#define SMALL_W    164
#define SMALL_H    90

static struct {
    int open;           // in full view
    int sel;            // the highlighted card
    float peek;         // 0 to 1 as the small ones appear
    float in;           // 0 to 1 as they grow into full view
} cards;

// Starts finding out about a game, ready for its cards. NULL: no game.
static void cards_load(const Game *g) {
    if (details.game == g)
        return;
    details.game = g;
    if (size_wake < 0) {
        size_wake = sceKernelCreateSema("game_size", 0, 0, 1000, NULL);
        SceUID thread = sceKernelCreateThread("game_size", size_thread, 0x10000100 + 20, 0x10000, 0, 0, NULL);
        if (thread >= 0)
            sceKernelStartThread(thread, 0, NULL);
    }
    memset(size_wanted, 0, sizeof(size_wanted));
    if (g)
        snprintf(size_wanted, sizeof(size_wanted), "%.9s", g->id);
    __sync_synchronize();
    size_asked++;
    sceKernelSignalSema(size_wake, 1);
}

static void cards_open(const Game *g) {
    cards_load(g);
    cards.open = 1;
    cards.sel = 0;
}

static void cards_close(void) {
    cards.open = 0;
    cards_load(NULL);
}

// Takes the buttons while the cards are in full view. Returns what is left for the home
// screen, which is only X, to start the game.
static unsigned cards_input(unsigned pressed, const Touch *t) {
    if (t->step_y > 0 || (pressed & (SCE_CTRL_UP | SCE_CTRL_CIRCLE)) ||
        ((pressed & SCE_CTRL_LEFT) && cards.sel == 0)) {
        cards.open = 0;
        sound_play(&snd_move);
        return 0;
    }
    if ((pressed & SCE_CTRL_LEFT) && cards.sel > 0) {
        cards.sel--;
        sound_play(&snd_move);
    }
    if ((pressed & SCE_CTRL_RIGHT) && cards.sel < 2) {
        cards.sel++;
        sound_play(&snd_move);
    }
    if (t->tap) {
        for (int i = 0; i < 3; i++)
            if (touch_in(t, CARD_X(i), CARD_Y, CARD_W, CARD_H))
                cards.sel = i;
        if (touch_in(t, 70, 70, 80, 80))                // the game's picture
            pressed |= SCE_CTRL_CROSS;
    }
    return pressed & SCE_CTRL_CROSS;
}

static int mix(int from, int to, float t) {
    return from + (int)((to - from) * t);
}

static float play_lift;         // 0 to 1: how far PLAY and the cards have risen, being selected

// Small beside the PLAY button, or grown into full view over the home screen.
// g is the selected game, or NULL if it has no cards.
static void cards_draw(const Game *g) {
    float a = cards.in, seen = cards.peek > a ? cards.peek : a;
    if (seen <= 0 || !g)
        return;
    if (a > 0) {
        int down = (int)((1 - a) * 40);
        vita2d_draw_rectangle(0, 0, 960, 544, RGBA8(0, 0, 0, (int)(165 * a)));
        if (g->cover)
            draw_scaled(g->cover, 70, 70 + down, 80, 80, (unsigned)(255 * a));
        fitted_text(170, 120 + down, faded(WHITE, a), 30, 700, g->title);
        text(70, 448 + down, faded(GREY, a), 17, g->id);
        hint_line(70, 524 + down, faded(GREY, a), 18, tr("X: play     O: back"), tex_btn_x, tex_btn_o);
    }

    char value[3][48];
    unsigned minutes = play_seconds(g->id) / 60;
    if (minutes < 60)
        snprintf(value[0], sizeof(value[0]), "%u min", minutes);
    else
        snprintf(value[0], sizeof(value[0]), "%u h %u min", minutes / 60, minutes % 60);

    unsigned day = last_played_day(g->id);
    if (!day)
        snprintf(value[1], sizeof(value[1]), "-");
    else if (day == today())
        snprintf(value[1], sizeof(value[1]), "%s", tr("Today"));
    else
        snprintf(value[1], sizeof(value[1]), "%02u/%02u/%u", day % 100, day / 100 % 100, day / 10000);

    unsigned long long bytes = 0;
    int done = size_known(g->id, &bytes);
    unsigned long long mb = bytes / (1024 * 1024);
    if (!done)
        snprintf(value[2], sizeof(value[2]), "...");
    else if (!bytes)
        snprintf(value[2], sizeof(value[2]), "-");
    else if (mb < 1024)
        snprintf(value[2], sizeof(value[2]), "%u MB", mb ? (unsigned)mb : 1);
    else
        snprintf(value[2], sizeof(value[2]), "%u.%u GB", (unsigned)(mb / 1024), (unsigned)(mb % 1024 * 10 / 1024));

    static const char *label[3] = { "Time played", "Last played", "Size" };
    int big = a > 0.5f;
    for (int i = 0; i < 3; i++) {
        // one after the other, so it reads as a movement
        float lift = play_lift * 1.5f - i * 0.25f;
        lift = lift < 0 ? 0 : lift > 1 ? 1 : lift;
        int x = mix(SMALL_X(i), CARD_X(i), a), y = mix(SMALL_Y - (int)(12 * lift), CARD_Y, a);
        int w = mix(SMALL_W, CARD_W, a), h = mix(SMALL_H, CARD_H, a);
        if (cards.open && i == cards.sel)       // a white frame around the highlighted one
            vita2d_draw_rectangle(x - 3, y - 3, w + 6, h + 6, RGBA8(255, 255, 255, (int)(255 * a)));
        vita2d_draw_rectangle(x, y, w, h, RGBA8(40, 44, 54, (int)((215 + 40 * a) * seen)));
        int pad = big ? 22 : 12;
        fitted_text(x + pad, y + mix(28, 40, a), faded(GREY, seen), big ? 19 : 15, w - 2 * pad, tr(label[i]));
        fitted_text(x + pad, y + mix(65, 135, a), faded(WHITE, seen), big ? 34 : 21, w - 2 * pad, value[i]);
    }
}

static void panels_draw(void) {
    if (cc.open)
        cc_draw();
}
