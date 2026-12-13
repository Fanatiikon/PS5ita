// PS5ita, stage 1: a MyShell-style home screen. Row of games, background art and logo,
// title, clock, battery, and launching. Reads the artwork MyShell has already downloaded.
#include <vitasdk.h>
#include <psp2/promoterutil.h>
#include <psp2/sysmodule.h>
#include <psp2/avconfig.h>
#include <psp2/registrymgr.h>
#include <vita2d.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "cover.h"
#include "valmenu.h"
#include "psbutton.h"
#include "val_setup.h"
#include "sound.h"
#include "touch.h"
#include "artwork.h"
#include "i18n.h"
#include "notif.h"
#include "release.h"
#include "pspiso.h"

// A system app has about 55 MB to spare, for this and for every picture on screen.
// An animated cover alone takes 7 MB of this.
unsigned int _newlib_heap_size_user = 28 * 1024 * 1024;

#define SELF_ID      "PS5ITA001"
#define ART_DIR      "ux0:data/MyShell/cache"
#define BOOT_NOTE    "ux0:data/VitaAutoLauncher/boot/" SELF_ID   // left by Vita Auto Launcher when the Vita starts
#define RETURN_NOTE  "ux0:data/VitaAutoLauncher/return"          // asks it to bring us back
#define PROFILE_CFG  "ux0:data/MyShell/config/startup_profile.cfg"
#define OWN_PROFILE  "ux0:data/PS5ita/profile.cfg"              // avatar file and name, one per line
#define OWN_AVATARS  "ux0:data/PS5ita/avatars"                  // your own PNG pictures
#define LAUNCHED_NOTE "ux0:data/VitaAutoLauncher/launched"   // tells VAL which app we are starting
#define DATA_DIR     "ux0:data/PS5ita"
#define SETTINGS_CFG "ux0:data/PS5ita/settings.cfg"
#define RECENT_LIST  "ux0:data/PS5ita/recent.txt"                  // title IDs, last played first
#define MYSHELL_RECENT "ux0:data/MyShell/config/recent_played.db"     // used until we have our own
#define MAX_RECENT   64
#define FAVORITE_LIST "ux0:data/PS5ita/favorites.txt"              // title IDs, one per line
#define HIDDEN_LIST   "ux0:data/PS5ita/hidden.txt"                 // left off the home row until played
#define KIND_LIST     "ux0:data/PS5ita/categories.txt"             // apps moved to another tab
#define PLAY_TIMES    "ux0:data/PS5ita/playtime.txt"               // title ID, seconds played, day last played
#define MAX_GAMES    256
#define MAX_COVERS   40           // covers kept in memory at once
#define LIB_TILE     MAX_GAMES    // games[] has one extra slot, for the Game Library tile
#define STORE_APP    "vitaforge"  // the Store tile opens the installed app with this name
#define SEL_SIZE     190          // selected tile
#define TILE_SIZE    112          // other tiles
#define SEL_X        156
#define SEL_Y        62
#define TILE_Y       67

#define WHITE        RGBA8(255, 255, 255, 255)
#define GREY         RGBA8(255, 255, 255, 150)

// Animation timing in frames (60 per second), measured from MyShell.
#define INTRO_END    90           // the whole intro
#define ANIM_FRAMES  12
#define ANIM_STEP    3            // each sweep picture is shown this long
#define SWEEP_EVERY  300          // outline light and shine: every 5 seconds
#define SWEEP_FIRST  180          // first one, after the intro
#define FLASH_LEN    18           // bright outline right after a sweep

typedef struct {
    char id[16];
    char title[96];
    vita2d_texture *cover;
    int cover_tried;
    int is_store;            // the Store tile; id is empty if the store app is not installed
    int favorite;
    int anim_asked;          // its animated cover has been asked for since we started
    int is_library;          // the Game Library tile (it is also marked is_store: not a game)
    int deleted;             // removed from the Vita since we started: not shown any more
    int hidden;              // not on the home row until it is played again
    int running;             // it is open right now
    int kind, usual_kind;    // KIND_..., as chosen and as it looked when found
    char iso[128];           // a PSP disc image with no bubble of its own; id is its disc ID
} Game;

// The tabs they can be sorted into
enum { KIND_GAME, KIND_HOMEBREW, KIND_PSP };

static Game games[MAX_GAMES + 1];
static int game_count;

static vita2d_font *font;
static void *font_data;           // the font file, kept for the other sizes
static int font_bytes;
static vita2d_texture *tex_overlay, *tex_outline, *tex_play, *tex_psvita, *tex_search, *tex_settings, *tex_startup;
static vita2d_texture *tex_play_sel;
static vita2d_texture *tex_ring[ANIM_FRAMES], *tex_shine[ANIM_FRAMES];
static Sound snd_move, snd_enter, snd_back, snd_tab;
static vita2d_texture *tex_menu, *tex_menu_sel, *tex_heart, *tex_search_sel;
static vita2d_texture *tex_gear_sel;

// ---------------------------------------------------------------- files

static void *read_file(const char *path, int *size_out) {
    SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0)
        return NULL;
    int size = sceIoLseek32(fd, 0, SCE_SEEK_END);
    sceIoLseek32(fd, 0, SCE_SEEK_SET);
    void *data = size > 0 ? malloc(size) : NULL;
    if (data && sceIoRead(fd, data, size) != size) {
        free(data);
        data = NULL;
    }
    sceIoClose(fd);
    if (data && size_out)
        *size_out = size;
    return data;
}

// A file of your own in ux0:data/PS5ita/ui, audio or fonts is used instead of the
// built-in one with the same name. Returns 0 for files that can't be replaced.
static int own_file(const char *path, char *own, size_t room) {
    if (strncmp(path, "app0:assets/ui/", 15) && strncmp(path, "app0:assets/audio/", 18) &&
        strncmp(path, "app0:assets/fonts/", 18))
        return 0;
    snprintf(own, room, DATA_DIR "/%s", path + strlen("app0:assets/"));
    return 1;
}

static Sound load_sound(const char *path) {
    char own[160];
    int size = 0;
    if (own_file(path, own, sizeof(own))) {
        uint8_t *data = read_file(own, &size);
        Sound s = sound_from_wav(data, size);
        if (s.samples)
            return s;
        free(data);                     // not there, or not a sound we can play
    }
    uint8_t *data = read_file(path, &size);
    return sound_from_wav(data, size);
}

// Fonts are loaded into memory so that drawing new letters never reads the memory card.
static vita2d_font *load_font(const char *path) {
    int size = 0;
    void *data = NULL;
    char own[160];
    if (own_file(path, own, sizeof(own)))
        data = read_file(own, &size);
    if (!data)
        data = read_file(path, &size);
    if (!data)
        return NULL;
    font_data = data;
    font_bytes = size;
    return vita2d_load_font_mem(data, size);
}

// vita2d keeps each letter at the first size it was drawn in and stretches it for the
// others, which lets specks of its neighbour show (the digit 2 had one). So each size
// gets a font of its own, all reading the same file in memory.
static vita2d_font *font_for(int size) {
    static struct {
        int size;
        vita2d_font *font;
    } made[16];
    static int count;
    for (int i = 0; i < count; i++)
        if (made[i].size == size)
            return made[i].font;
    if (count < 16 && font_data) {
        vita2d_font *f = vita2d_load_font_mem(font_data, font_bytes);
        if (f) {
            made[count].size = size;
            made[count++].font = f;
            return f;
        }
    }
    return font;
}

// ---------------------------------------------------------------- pictures

// A picture in memory, RGBA, not yet a texture. Safe to build on the loading thread.
typedef struct {
    uint8_t *file;          // whole file; pixels point into it
    const uint8_t *pixels;
    int w, h;
} Image;

// MyShell's cache format: "MSC1"/"MSD1" header of 56 bytes, then raw RGBA.
static int load_cached(const char *folder, const char *id, Image *img) {
    char path[160];
    int size = 0;
    snprintf(path, sizeof(path), ART_OWN_DIR "/%s/%s.bin", folder, id);    // ours first
    uint8_t *data = read_file(path, &size);
    if (!data) {
        snprintf(path, sizeof(path), ART_DIR "/%s/%s.bin", folder, id);    // then MyShell's
        data = read_file(path, &size);
    }
    if (!data)
        return 0;
    uint32_t w = 0, h = 0, bytes = 0;
    if (size > 56 && data[0] == 'M' && data[1] == 'S') {
        memcpy(&w, data + 40, 4);
        memcpy(&h, data + 44, 4);
        memcpy(&bytes, data + 48, 4);
    }
    if (!w || !h || w > 1024 || h > 1024 || bytes != w * h * 4 || (int)(bytes + 56) > size) {
        free(data);
        return 0;
    }
    img->file = data;
    img->pixels = data + 56;
    img->w = w;
    img->h = h;
    return 1;
}

static vita2d_texture *to_texture(const Image *img) {
    vita2d_texture *tex = vita2d_create_empty_texture(img->w, img->h);
    if (!tex)
        return NULL;
    uint8_t *dst = vita2d_texture_get_datap(tex);
    int stride = vita2d_texture_get_stride(tex);
    for (int y = 0; y < img->h; y++)
        memcpy(dst + y * stride, img->pixels + y * img->w * 4, img->w * 4);
    vita2d_texture_set_filters(tex, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
    return tex;
}

static vita2d_texture *load_png(const char *path) {
    char own[160];
    vita2d_texture *tex = NULL;
    if (own_file(path, own, sizeof(own))) {
        tex = vita2d_load_PNG_file(own);
        // something huge would eat the memory that everything else needs
        if (tex && (vita2d_texture_get_width(tex) > 1024 || vita2d_texture_get_height(tex) > 1024)) {
            vita2d_free_texture(tex);
            tex = NULL;
        }
    }
    if (!tex)
        tex = vita2d_load_PNG_file(path);
    if (tex)
        vita2d_texture_set_filters(tex, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
    return tex;
}

// Cut rounded corners out of a texture (alpha only). roundness is the corner radius as a
// share of the size; 0.5 gives a circle.
static void round_corners(vita2d_texture *tex, float roundness) {
    if (!tex)
        return;
    int w = vita2d_texture_get_width(tex), h = vita2d_texture_get_height(tex);
    int stride = vita2d_texture_get_stride(tex) / 4;
    uint32_t *px = vita2d_texture_get_datap(tex);
    float r = (w < h ? w : h) * roundness;
    int edge = (int)r + 1;
    for (int y = 0; y < h; y++) {
        if (y >= edge && y < h - edge)
            continue;
        for (int x = 0; x < w; x++) {
            if (x >= edge && x < w - edge)
                continue;
            float cx = x < w / 2 ? r : w - r, cy = y < h / 2 ? r : h - r;
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            int outside_x = x < w / 2 ? dx < 0 : dx > 0;
            int outside_y = y < h / 2 ? dy < 0 : dy > 0;
            if (!outside_x || !outside_y)
                continue;
            float cover = r + 0.5f - sqrtf(dx * dx + dy * dy);
            if (cover >= 1.0f)
                continue;
            if (cover < 0.0f)
                cover = 0.0f;
            uint32_t p = px[y * stride + x];
            uint32_t a = (uint32_t)((p >> 24) * cover);
            px[y * stride + x] = (p & 0x00FFFFFF) | (a << 24);
        }
    }
}

static vita2d_texture *make_cover(const char *id, int is_store) {
    vita2d_texture *tex = NULL;
    Image img;
    if (is_store) {
        tex = load_png("app0:assets/ui/cover_store.png");
    } else if (load_cached("covers205", id, &img)) {
        tex = to_texture(&img);
        free(img.file);
    }
    if (!tex && !is_store) {
        char path[160];
        snprintf(path, sizeof(path), "ur0:appmeta/%s/icon0.png", id);
        tex = load_png(path);
        if (!tex) {
            snprintf(path, sizeof(path), "ux0:app/%s/sce_sys/icon0.png", id);
            tex = load_png(path);
        }
        if (!tex) {                     // from a disc image
            snprintf(path, sizeof(path), DATA_DIR "/psp/%s.png", id);
            tex = load_png(path);
        }
    }
    round_corners(tex, 0.15f);
    return tex;
}

// ---------------------------------------------------------------- background art, loaded off the drawing thread

static SceUID art_wake, art_lock;
static volatile int art_wanted = -1;     // game index the drawing thread wants
static volatile int art_request;         // counts requests, so one is never skipped or done twice
static int art_ready_for = -1;           // result waiting to be picked up
static Image art_bg, art_logo;
static int art_has_bg, art_has_logo;
static int art_bg_mixed;                 // the darkening overlay is already part of art_bg
static int anim_ready_for = -1;          // an animated cover waiting to be picked up
static uint8_t *anim_ready;
// All the timing is in 60ths of a second. Each frame moves things on by however many have
// passed, so animations take as long as they should even if a frame is late.
static int ticks = 1;

// How much of the remaining distance to cover, for something that covers "rate" of it per tick.
static float ease(float rate) {
    return 1.0f - powf(1.0f - rate, ticks);
}

static volatile int animations_on = 1;   // the setting

// The background and the darkening overlay on top of it both cover the whole screen, which is
// slow to draw in a system app. So they are combined here, once, when a background is loaded.
static int mix_overlay(Image *img) {
    if (!tex_overlay || img->w != 960 || img->h != 544 || vita2d_texture_get_width(tex_overlay) != 960 ||
        vita2d_texture_get_height(tex_overlay) != 544)
        return 0;
    int stride = vita2d_texture_get_stride(tex_overlay);
    // reading pictures back from uncached memory is slow, so keep a copy of this one
    static uint8_t *over;
    if (!over) {
        over = malloc(stride * 544);
        if (!over)
            return 0;
        memcpy(over, vita2d_texture_get_datap(tex_overlay), stride * 544);
    }
    uint8_t *px = (uint8_t *)img->pixels;
    for (int y = 0; y < img->h; y++) {
        const uint8_t *o = over + y * stride;
        for (int x = 0; x < img->w; x++, px += 4, o += 4) {
            unsigned a = o[3];
            for (int c = 0; c < 3; c++)
                px[c] = (o[c] * a + px[c] * (255 - a) + 127) / 255;
            px[3] = 255;
        }
    }
    return 1;
}

static int art_thread(SceSize args, void *argp) {
    int done = 0;
    while (1) {
        sceKernelWaitSema(art_wake, 1, NULL);
        int request = art_request;
        int want = art_wanted;
        if (request == done || want < 0 || games[want].is_store)
            continue;
        done = request;
        Image bg, logo;
        int has_bg = load_cached("backgrounds960", games[want].id, &bg);
        int has_logo = load_cached("logos_processed", games[want].id, &logo);
        int mixed = has_bg && mix_overlay(&bg);
        sceKernelLockMutex(art_lock, 1, NULL);
        if (art_ready_for >= 0) {        // an older result nobody picked up
            if (art_has_bg)
                free(art_bg.file);
            if (art_has_logo)
                free(art_logo.file);
        }
        art_bg = bg;
        art_logo = logo;
        art_has_bg = has_bg;
        art_bg_mixed = mixed;
        art_has_logo = has_logo;
        art_ready_for = want;
        sceKernelUnlockMutex(art_lock, 1);

        // the animation is much bigger, so it follows once the rest is on screen
        if (!animations_on || art_request != request)
            continue;
        char path[160];
        snprintf(path, sizeof(path), ART_OWN_DIR "/animated/%s.anim", games[want].id);
        int size = 0;
        uint8_t *anim = read_file(path, &size);
        if (!anim)
            continue;
        const AnimHeader *h = (const AnimHeader *)anim;
        if (size < (int)sizeof(*h) || memcmp(h->magic, "HSA1", 4) || h->count < 1 || h->count > ANIM_MAX_FRAMES ||
            size < (int)(sizeof(*h) + h->count * ANIM_SIZE * ANIM_SIZE * 4)) {
            free(anim);
            continue;
        }
        sceKernelLockMutex(art_lock, 1, NULL);
        free(anim_ready);
        anim_ready = anim;
        anim_ready_for = want;
        sceKernelUnlockMutex(art_lock, 1);
    }
    return 0;
}

static void request_art(int index) {
    art_wanted = index;
    art_request++;
    sceKernelSignalSema(art_wake, 1);
}

// ---------------------------------------------------------------- installed games

static int read_sfo_string(const uint8_t *sfo, int size, const char *key, char *out, int out_size) {
    if (size < 20 || memcmp(sfo, "\0PSF", 4) != 0)
        return 0;
    uint32_t keys, values, count;
    memcpy(&keys, sfo + 8, 4);
    memcpy(&values, sfo + 12, 4);
    memcpy(&count, sfo + 16, 4);
    for (uint32_t i = 0; i < count && 20 + (i + 1) * 16 <= (uint32_t)size; i++) {
        const uint8_t *e = sfo + 20 + i * 16;
        uint16_t key_off;
        uint32_t len, data_off;
        memcpy(&key_off, e, 2);
        memcpy(&len, e + 4, 4);
        memcpy(&data_off, e + 12, 4);
        if (keys + key_off >= (uint32_t)size || values + data_off + len > (uint32_t)size)
            continue;
        if (strcmp((const char *)sfo + keys + key_off, key) == 0) {
            snprintf(out, out_size, "%.*s", (int)len, sfo + values + data_off);
            return 1;
        }
    }
    return 0;
}

static int by_title(const void *a, const void *b) {
    return strcasecmp(((const Game *)a)->title, ((const Game *)b)->title);
}

// "Vita Forge", "VitaForge" and "VITAFORGE v2" all count.
static int is_store_app(const char *title) {
    char plain[96];
    int n = 0;
    for (const char *c = title; *c && n < (int)sizeof(plain) - 1; c++)
        if (*c != ' ')
            plain[n++] = *c;
    plain[n] = 0;
    return strncasecmp(plain, STORE_APP, strlen(STORE_APP)) == 0;
}

// Puts the Store tile first, and takes the store app out of the list of games.
static void add_store_tile(void) {
    Game store;
    memset(&store, 0, sizeof(store));
    store.is_store = 1;
    snprintf(store.title, sizeof(store.title), "Store");
    for (int i = 0; i < game_count; i++) {
        if (is_store_app(games[i].title)) {
            memcpy(store.id, games[i].id, sizeof(store.id));
            memmove(&games[i], &games[i + 1], (game_count - i - 1) * sizeof(Game));
            game_count--;
            break;
        }
    }
    memmove(&games[1], &games[0], game_count * sizeof(Game));
    games[0] = store;
    game_count++;
}

// ---- last played

static char recent[MAX_RECENT][10];
static int recent_count;

// One title ID per line. MyShell's file writes them as "V|<id>" for Vita games.
static void load_recent(void) {
    int size = 0;
    char *data = read_file(RECENT_LIST, &size);
    if (!data)
        data = read_file(MYSHELL_RECENT, &size);
    if (!data)
        return;
    for (int at = 0; at < size && recent_count < MAX_RECENT;) {
        int end = at;
        while (end < size && data[end] != '\n' && data[end] != '\r')
            end++;
        int from = at;
        if (end - from > 2 && data[from] == 'V' && data[from + 1] == '|')
            from += 2;
        if (end - from == 9) {
            memcpy(recent[recent_count], data + from, 9);
            recent[recent_count++][9] = 0;
        }
        at = end + 1;
    }
    free(data);
}

// Puts id at the head of the list and saves it.
static void note_played(const char *id) {
    int i = 0;
    while (i < recent_count && strcmp(recent[i], id) != 0)
        i++;
    if (i == recent_count && recent_count < MAX_RECENT)
        recent_count++;
    if (i >= recent_count)
        i = recent_count - 1;           // list is full: the oldest drops off
    memmove(recent[1], recent[0], i * sizeof(recent[0]));
    snprintf(recent[0], sizeof(recent[0]), "%.9s", id);

    sceIoMkdir(DATA_DIR, 0777);
    SceUID fd = sceIoOpen(RECENT_LIST, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0)
        return;
    for (int n = 0; n < recent_count; n++) {
        sceIoWrite(fd, recent[n], 9);
        sceIoWrite(fd, "\n", 1);
    }
    sceIoClose(fd);
}

// Moves games[from] to position to (to <= from), shifting the ones in between right.
static void move_game(int from, int to) {
    Game g = games[from];
    memmove(&games[to + 1], &games[to], (from - to) * sizeof(Game));
    games[to] = g;
}

// Last played first; games never played stay in alphabetical order after them.
static void order_by_recent(void) {
    load_recent();
    for (int r = recent_count - 1; r >= 0; r--) {
        for (int i = 0; i < game_count; i++) {
            if (strcmp(games[i].id, recent[r]) == 0) {
                move_game(i, 0);
                break;
            }
        }
    }
}

// Games from Sony have IDs starting PCS. PSP games made into bubbles say what to boot in a
// file of their own. Everything else is homebrew.
static int kind_of(const char *id) {
    if (strncmp(id, "PCS", 3) == 0)
        return KIND_GAME;
    char path[64];
    SceIoStat st;
    if (strncmp(id, "PSPEMU", 6) == 0)
        return KIND_PSP;
    snprintf(path, sizeof(path), "ux0:app/%.9s/data/boot.bin", id);
    if (sceIoGetstat(path, &st) >= 0)
        return KIND_PSP;
    snprintf(path, sizeof(path), "ux0:app/%.9s/data/boot.inf", id);
    return sceIoGetstat(path, &st) >= 0 ? KIND_PSP : KIND_HOMEBREW;
}

// ---- PSP games without bubbles
//
// The disc images in the ISO folder are listed as games, and all are started through one
// Adrenaline Bubble Manager bubble: before starting one we write its path into the
// bubble's data/boot.bin, and afterwards put back what was there.

#define PSP_ISO_DIR  "ux0:pspemu/ISO"
#define PSP_ICONS    DATA_DIR "/psp"
#define PSP_STATE    DATA_DIR "/psp.txt"           // the bubble, and the disc last started
#define PSP_BACKUP   DATA_DIR "/psp_helper.bin"    // there while the bubble is changed
#define BOOT_SIZE    320
#define BOOT_PATH    0x40

static int psp_direct;           // Settings > Library
static char psp_helper[10];      // the bubble we borrow
static char psp_last[10];        // the disc we last started through it
static int psp_pointed;          // and whether it still points there

static int write_all(const char *path, const void *data, int size) {
    SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0)
        return 0;
    int done = sceIoWrite(fd, data, size);
    sceIoClose(fd);
    return done == size;
}

static void boot_file(const char *id, char *path, int room) {
    snprintf(path, room, "ux0:app/%.9s/data/boot.bin", id);
}

// Reads a bubble's note of what to start. 0 if it isn't a Bubble Manager bubble.
static int read_boot(const char *id, uint8_t *boot) {
    char path[64];
    boot_file(id, path, sizeof(path));
    int size = 0;
    uint8_t *data = read_file(path, &size);
    int ok = data && size == BOOT_SIZE && memcmp(data, "ABB", 4) == 0;
    if (ok) {
        memcpy(boot, data, BOOT_SIZE);
        boot[BOOT_SIZE - 1] = 0;
    }
    free(data);
    return ok;
}

// Only a bubble that starts a disc image will do: others are set up differently.
static int can_borrow(const char *id) {
    uint8_t boot[BOOT_SIZE];
    if (!read_boot(id, boot))
        return 0;
    const char *at = (const char *)boot + BOOT_PATH;
    int n = strlen(at);
    return n > 4 && (strcasecmp(at + n - 4, ".iso") == 0 || strcasecmp(at + n - 4, ".cso") == 0);
}

static void psp_save(void) {
    char line[32];
    int n = snprintf(line, sizeof(line), "%.9s %.9s\n", psp_helper, psp_last[0] ? psp_last : "-");
    sceIoMkdir(DATA_DIR, 0777);
    write_all(PSP_STATE, line, n);
}

static void psp_load(void) {
    int size = 0;
    char *data = read_file(PSP_STATE, &size);
    if (data && size >= 11) {
        memcpy(psp_helper, data, 9);
        if (size >= 19)
            memcpy(psp_last, data + 10, 9);
    }
    free(data);
    SceIoStat st;
    psp_pointed = sceIoGetstat(PSP_BACKUP, &st) >= 0;
}

static int psp_find_helper(void) {
    if (psp_helper[0] && (psp_pointed || can_borrow(psp_helper)))
        return 1;
    psp_helper[0] = 0;
    SceUID dir = sceIoDopen("ux0:app");
    if (dir < 0)
        return 0;
    SceIoDirent entry;
    memset(&entry, 0, sizeof(entry));
    while (sceIoDread(dir, &entry) > 0) {
        if (strlen(entry.d_name) != 9 || !can_borrow(entry.d_name))
            continue;
        // the ones Bubble Manager names itself first, the lowest of them
        int ours = strncmp(entry.d_name, "PSPEMU", 6) == 0, had = strncmp(psp_helper, "PSPEMU", 6) == 0;
        if (!psp_helper[0] || (ours && !had) || (ours == had && strcmp(entry.d_name, psp_helper) < 0))
            snprintf(psp_helper, sizeof(psp_helper), "%.9s", entry.d_name);
    }
    sceIoDclose(dir);
    if (psp_helper[0])
        psp_save();
    return psp_helper[0] != 0;
}

static Game *psp_game(const char *id) {
    for (int i = 0; i < game_count; i++)
        if (games[i].iso[0] && !games[i].deleted && strcmp(games[i].id, id) == 0)
            return &games[i];
    return NULL;
}

// The app that runs for this game: itself, or the borrowed bubble.
static const char *run_id(const char *id) {
    return psp_game(id) ? psp_helper : id;
}

// Points the bubble at a disc.
static int psp_point(const Game *g) {
    uint8_t boot[BOOT_SIZE];
    if (!read_boot(psp_helper, boot))
        return 0;
    if (!psp_pointed) {
        sceIoMkdir(DATA_DIR, 0777);
        if (!write_all(PSP_BACKUP, boot, BOOT_SIZE))
            return 0;                           // never change what we can't put back
        psp_pointed = 1;
    }
    memset(boot + BOOT_PATH, 0, BOOT_SIZE - BOOT_PATH);
    snprintf((char *)boot + BOOT_PATH, BOOT_SIZE - BOOT_PATH, "%s", g->iso);
    char path[64];
    boot_file(psp_helper, path, sizeof(path));
    if (!write_all(path, boot, BOOT_SIZE))
        return 0;
    snprintf(psp_last, sizeof(psp_last), "%.9s", g->id);
    psp_save();
    return 1;
}

// Once the bubble isn't running, it gets its own game back.
static void psp_settle(void) {
    SceUID pid = -1;
    if (!psp_pointed || !psp_helper[0] || sceAppMgrGetIdByName(&pid, psp_helper) >= 0)
        return;
    int size = 0;
    uint8_t *data = read_file(PSP_BACKUP, &size);
    char path[64];
    boot_file(psp_helper, path, sizeof(path));
    if (data && size == BOOT_SIZE && !write_all(path, data, size)) {
        free(data);
        return;                                 // try again another time
    }
    free(data);
    sceIoRemove(PSP_BACKUP);
    psp_pointed = 0;
}

static int has_cover_art(const char *id);

// Lists what is in the ISO folder, or takes it off the list again. Returns whether
// anything changed. announce: ask for artwork for what is new.
static int psp_apply(int announce) {
    int changed = 0, on = psp_direct && psp_find_helper();
    // While the emulator runs, the discs may not be readable: nothing is gone then. (The
    // same as for an open game: its tile mustn't vanish until it is closed.)
    SceUID pid = -1;
    int running = (psp_helper[0] && sceAppMgrGetIdByName(&pid, psp_helper) >= 0) ||
                  sceAppMgrGetIdByName(&pid, "PSPEMUCFW") >= 0;
    for (int i = 0; i < game_count; i++) {
        int gone;
        SceIoStat st;
        char path[64];
        if (games[i].iso[0]) {
            gone = !on || (sceIoGetstat(games[i].iso, &st) < 0 && !running);
        } else if (!games[i].is_store && psp_helper[0] && strcmp(games[i].id, psp_helper) == 0) {
            snprintf(path, sizeof(path), "ux0:app/%.9s/sce_sys/param.sfo", games[i].id);
            gone = on || (sceIoGetstat(path, &st) < 0 && sceAppMgrGetIdByName(&(SceUID){ -1 }, games[i].id) < 0);
        } else {
            continue;
        }
        if (gone != !!games[i].deleted) {
            games[i].deleted = gone;
            changed = 1;
        }
    }
    SceUID dir = on ? sceIoDopen(PSP_ISO_DIR) : -1;
    if (dir < 0)
        return changed;
    sceIoMkdir(DATA_DIR, 0777);
    sceIoMkdir(PSP_ICONS, 0777);
    SceIoDirent entry;
    memset(&entry, 0, sizeof(entry));
    while (sceIoDread(dir, &entry) > 0 && game_count < MAX_GAMES - 1) {
        int n = strlen(entry.d_name);
        char path[128];
        if (n < 5 || (strcasecmp(entry.d_name + n - 4, ".iso") && strcasecmp(entry.d_name + n - 4, ".cso")) ||
            snprintf(path, sizeof(path), PSP_ISO_DIR "/%s", entry.d_name) >= (int)sizeof(path))
            continue;
        int known = 0;
        for (int i = 0; i < game_count && !known; i++) {
            uint8_t boot[BOOT_SIZE];
            if (games[i].iso[0])
                known = !games[i].deleted && strcasecmp(games[i].iso, path) == 0;
            else if (games[i].kind == KIND_PSP && !games[i].deleted && strcmp(games[i].id, psp_helper) &&
                     read_boot(games[i].id, boot))      // it has a bubble of its own
                known = strcasecmp((const char *)boot + BOOT_PATH, path) == 0;
        }
        if (known)
            continue;
        Game g;
        memset(&g, 0, sizeof(g));
        char id[10], icon[64];
        if (!psp_iso_read(path, id, g.title, sizeof(g.title), PSP_ICONS "/new.png"))
            continue;
        snprintf(g.id, sizeof(g.id), "%s", id);
        snprintf(g.iso, sizeof(g.iso), "%s", path);
        g.kind = g.usual_kind = KIND_PSP;
        snprintf(icon, sizeof(icon), PSP_ICONS "/%s.png", id);
        sceIoRemove(icon);
        sceIoRename(PSP_ICONS "/new.png", icon);
        int at = 0;
        while (at < game_count && (games[at].is_store || strcmp(games[at].id, id)))
            at++;
        if (at < game_count) {                  // the same disc again, maybe under a new name
            if (games[at].iso[0] && games[at].deleted) {
                snprintf(games[at].iso, sizeof(games[at].iso), "%s", path);
                games[at].deleted = 0;
                changed = 1;
            }
            continue;
        }
        games[game_count++] = g;
        if (announce && !has_cover_art(g.id))
            artwork_request(g.id, g.title, 0);
        changed = 1;
    }
    sceIoDclose(dir);
    return changed;
}

// Fills in the game installed under this name. 0 if it isn't one we list.
static int read_game(const char *id, Game *g) {
    if (strlen(id) != 9 || strcmp(id, SELF_ID) == 0)
        return 0;
    char path[160];
    snprintf(path, sizeof(path), "ux0:app/%s/sce_sys/param.sfo", id);
    int size = 0;
    uint8_t *sfo = read_file(path, &size);
    if (!sfo)
        return 0;
    memset(g, 0, sizeof(*g));
    snprintf(g->id, sizeof(g->id), "%.9s", id);
    g->kind = g->usual_kind = kind_of(g->id);
    char category[8] = "";
    read_sfo_string(sfo, size, "CATEGORY", category, sizeof(category));
    if (!read_sfo_string(sfo, size, "TITLE", g->title, sizeof(g->title)))
        snprintf(g->title, sizeof(g->title), "%s", g->id);
    free(sfo);
    for (char *c = g->title; *c; c++)
        if (*c == '\n' || *c == '\r')
            *c = ' ';
    return category[0] == 0 || strncmp(category, "gd", 2) == 0;
}

static void find_games(void) {
    SceUID dir = sceIoDopen("ux0:app");
    if (dir < 0)
        return;
    SceIoDirent entry;
    memset(&entry, 0, sizeof(entry));
    while (sceIoDread(dir, &entry) > 0 && game_count < MAX_GAMES - 1)
        if (read_game(entry.d_name, &games[game_count]))
            game_count++;
    sceIoDclose(dir);
    psp_load();
    psp_settle();
    psp_apply(0);
    qsort(games, game_count, sizeof(Game), by_title);
    order_by_recent();
    add_store_tile();
}

static int has_cover_art(const char *id);
static int is_open(const char *id);

// Looks again for games installed or removed since, while we were away. New ones go to
// the front. Returns whether anything changed.
static int refresh_games(void) {
    int changed = 0;
    for (int i = 0; i < game_count; i++) {
        if (games[i].is_store || games[i].iso[0] ||
            (psp_direct && psp_helper[0] && strcmp(games[i].id, psp_helper) == 0))      // psp_apply's
            continue;
        char path[160];
        snprintf(path, sizeof(path), "ux0:app/%s/sce_sys/param.sfo", games[i].id);
        SceIoStat st;
        // A game that is open is not gone, even if its files can't be read while it runs
        // (God of War Collection: the tile vanished until the game was closed).
        int gone = sceIoGetstat(path, &st) < 0 && !is_open(games[i].id);
        if (gone != !!games[i].deleted) {
            games[i].deleted = gone;
            changed = 1;
        }
    }
    SceUID dir = sceIoDopen("ux0:app");
    if (dir < 0)
        return changed;
    SceIoDirent entry;
    memset(&entry, 0, sizeof(entry));
    while (sceIoDread(dir, &entry) > 0 && game_count < MAX_GAMES - 1) {
        int known = 0;
        for (int i = 0; i < game_count && !known; i++)
            known = strcmp(games[i].id, entry.d_name) == 0;
        Game new_game;
        if (known || !read_game(entry.d_name, &new_game))
            continue;
        games[game_count] = new_game;
        game_count++;
        int first = games[0].is_store ? 1 : 0;
        move_game(game_count - 1, first);
        if (!has_cover_art(new_game.id))
            artwork_request(new_game.id, new_game.title, 0);
        changed = 1;
    }
    sceIoDclose(dir);
    changed |= psp_apply(1);
    return changed;
}

// ---------------------------------------------------------------- tabs and favorites

enum { TAB_FAVORITES, TAB_VITA, TAB_GAMES, TAB_HOMEBREW, TAB_PSP, TAB_COUNT };
static const char *TAB_NAMES[TAB_COUNT] = { "Favorites", "PS Vita", "Games", "Homebrew", "PSP" };
static int category_tabs = 0;    // Settings > Library: also Games, Homebrew and PSP

static int view[MAX_GAMES + 1];  // which games the current tab shows, as indexes into games[]
static int view_count;

// How many games the home row holds; the rest are found in the Game Library. 0 means all.
#define LIMIT_CHOICES 3
static const int HOME_LIMITS[LIMIT_CHOICES] = { 6, 10, 0 };
static int home_limit = 1;       // index into HOME_LIMITS

static Game *item(int i) {
    return &games[view[i]];
}

// Which tabs there are, in the order they are shown. Empty ones are left out; PS Vita is
// always there.
static int shown_tabs(int *list) {
    int has[TAB_COUNT] = { 0 };
    has[TAB_VITA] = 1;
    for (int i = 0; i < game_count; i++) {
        if (games[i].deleted)
            continue;
        if (games[i].favorite)
            has[TAB_FAVORITES] = 1;
        if (category_tabs && !games[i].is_store)
            has[TAB_GAMES + games[i].kind - KIND_GAME] = 1;
    }
    int n = 0;
    for (int tab = 0; tab < TAB_COUNT; tab++)
        if (has[tab])
            list[n++] = tab;
    return n;
}

static int tab_shown(int tab) {
    int list[TAB_COUNT], n = shown_tabs(list);
    for (int i = 0; i < n; i++)
        if (list[i] == tab)
            return 1;
    return 0;
}

// The tab to the left (-1) or right (1) of this one, or this one at the end.
static int next_tab(int tab, int way) {
    int list[TAB_COUNT], n = shown_tabs(list);
    for (int i = 0; i < n; i++)
        if (list[i] == tab)
            return i + way >= 0 && i + way < n ? list[i + way] : tab;
    return TAB_VITA;
}

static void build_view(int tab) {
    view_count = 0;
    int limit = HOME_LIMITS[home_limit], shown_games = 0;
    for (int i = 0; i < game_count; i++) {
        if (games[i].deleted)
            continue;
        if (tab == TAB_FAVORITES) {
            if (games[i].favorite)
                view[view_count++] = i;
        } else if (tab != TAB_VITA) {
            if (!games[i].is_store && games[i].kind == tab - TAB_GAMES + KIND_GAME)     // hidden ones too
                view[view_count++] = i;
        } else if (!games[i].hidden && (games[i].is_store || !limit || shown_games++ < limit)) {
            view[view_count++] = i;
        }
    }
    if (tab == TAB_VITA && limit && game_count > 1)
        view[view_count++] = LIB_TILE;
}

static void load_favorites(void) {
    int size = 0;
    char *data = read_file(FAVORITE_LIST, &size);
    for (int at = 0; data && at + 9 <= size; at += 10)
        for (int i = 0; i < game_count; i++)
            if (!games[i].is_store && memcmp(games[i].id, data + at, 9) == 0)
                games[i].favorite = 1;
    free(data);
}

static void save_favorites(void) {
    sceIoMkdir(DATA_DIR, 0777);
    SceUID fd = sceIoOpen(FAVORITE_LIST, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0)
        return;
    for (int i = 0; i < game_count; i++) {
        if (games[i].favorite) {
            sceIoWrite(fd, games[i].id, 9);
            sceIoWrite(fd, "\n", 1);
        }
    }
    sceIoClose(fd);
}

static void load_kinds(void) {
    int size = 0;
    char *data = read_file(KIND_LIST, &size);
    for (int at = 0; data && at + 11 <= size; at += 12)
        for (int i = 0; i < game_count; i++)
            if (!games[i].is_store && memcmp(games[i].id, data + at, 9) == 0 &&
                data[at + 10] >= '0' && data[at + 10] <= '0' + KIND_PSP)
                games[i].kind = data[at + 10] - '0';
    free(data);
}

static void save_kinds(void) {
    sceIoMkdir(DATA_DIR, 0777);
    SceUID fd = sceIoOpen(KIND_LIST, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0)
        return;
    for (int i = 0; i < game_count; i++) {
        if (!games[i].is_store && games[i].kind != games[i].usual_kind) {
            char line[16];
            int n = snprintf(line, sizeof(line), "%.9s %d\n", games[i].id, games[i].kind);
            sceIoWrite(fd, line, n);
        }
    }
    sceIoClose(fd);
}

static void load_hidden(void) {
    int size = 0;
    char *data = read_file(HIDDEN_LIST, &size);
    for (int at = 0; data && at + 9 <= size; at += 10)
        for (int i = 0; i < game_count; i++)
            if (!games[i].is_store && memcmp(games[i].id, data + at, 9) == 0)
                games[i].hidden = 1;
    free(data);
}

// How long each app has been played. Kept apart from the game list, so that nothing is
// forgotten if a game is deleted and installed again.
#define MAX_PLAYED 512
static struct {
    char id[10];
    unsigned seconds;
    unsigned day;               // as 20261231, or 0
} played[MAX_PLAYED];
static int played_count;
static char playing[10];        // the app we started, for as long as it stays open

static unsigned play_seconds(const char *id) {
    for (int i = 0; i < played_count; i++)
        if (strcmp(played[i].id, id) == 0)
            return played[i].seconds;
    return 0;
}

static unsigned last_played_day(const char *id) {
    for (int i = 0; i < played_count; i++)
        if (strcmp(played[i].id, id) == 0)
            return played[i].day;
    return 0;
}

static unsigned today(void) {
    SceDateTime now;
    if (sceRtcGetCurrentClockLocalTime(&now) < 0)
        return 0;
    return now.year * 10000 + now.month * 100 + now.day;
}

static void load_play_times(void) {
    int size = 0;
    char *data = read_file(PLAY_TIMES, &size);
    if (!data)
        return;
    int at = 0;
    while (at + 11 <= size && played_count < MAX_PLAYED) {      // "ABCD12345 123\n"
        memcpy(played[played_count].id, data + at, 9);
        played[played_count].id[9] = 0;
        unsigned seconds = 0;
        for (at += 10; at < size && data[at] >= '0' && data[at] <= '9'; at++)
            seconds = seconds * 10 + (data[at] - '0');
        unsigned day = 0;
        if (at < size && data[at] == ' ')
            for (at++; at < size && data[at] >= '0' && data[at] <= '9'; at++)
                day = day * 10 + (data[at] - '0');
        played[played_count].day = day;
        played[played_count++].seconds = seconds;
        while (at < size && data[at++] != '\n')
            ;
    }
    free(data);
}

static void add_play_time(const char *id, unsigned seconds) {
    int i = 0;
    while (i < played_count && strcmp(played[i].id, id))
        i++;
    if (i == played_count) {
        if (played_count == MAX_PLAYED)
            return;
        snprintf(played[played_count++].id, sizeof(played[0].id), "%s", id);
    }
    played[i].seconds += seconds;
    played[i].day = today();
    sceIoMkdir(DATA_DIR, 0777);
    SceUID fd = sceIoOpen(PLAY_TIMES, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0)
        return;
    for (i = 0; i < played_count; i++) {
        char line[32];
        int n = snprintf(line, sizeof(line), "%s %u %u\n", played[i].id, played[i].seconds, played[i].day);
        sceIoWrite(fd, line, n);
    }
    sceIoClose(fd);
}

// A big game can need so much memory that the Vita closes us while it runs. So we write
// down what is being played and since when, and add it up if we have to start again.
#define PLAYING_NOTE "ux0:data/PS5ita/playing.txt"
static int is_open(const char *id);

// With Vita Auto Launcher, it does the timing instead: it is always running. It leaves
// a mark to say so, and lines of "titleid seconds" for us to pick up.
#define VAL_TIMING "ux0:data/VitaAutoLauncher/timing"
#define VAL_PLAYED "ux0:data/VitaAutoLauncher/played.txt"
#define VAL_TAKEN  "ux0:data/VitaAutoLauncher/played.taken"

static int val_is_timing(void) {
    SceIoStat mark;
    return sceIoGetstat(VAL_TIMING, &mark) >= 0;
}

static void take_val_times(void) {
    int size = 0;
    // renamed first, so that nothing added while we read is lost
    sceIoRename(VAL_PLAYED, VAL_TAKEN);
    char *data = read_file(VAL_TAKEN, &size);
    if (!data)
        return;
    sceIoRemove(VAL_TAKEN);
    char id[10] = "";
    unsigned total = 0;
    for (int at = 0; at + 11 <= size;) {
        char next[10];
        memcpy(next, data + at, 9);
        next[9] = 0;
        unsigned seconds = 0;
        for (at += 10; at < size && data[at] >= '0' && data[at] <= '9'; at++)
            seconds = seconds * 10 + (data[at] - '0');
        while (at < size && data[at++] != '\n')
            ;
        if (strcmp(id, next) != 0) {            // lines for one game come in runs
            if (total)
                add_play_time(psp_last[0] && strcmp(id, psp_helper) == 0 ? psp_last : id, total);
            memcpy(id, next, sizeof(id));
            total = 0;
        }
        total += seconds;
    }
    if (total)
        add_play_time(psp_last[0] && strcmp(id, psp_helper) == 0 ? psp_last : id, total);
    free(data);
}

static void save_playing(void) {
    if (!playing[0]) {
        sceIoRemove(PLAYING_NOTE);
        return;
    }
    char line[40];
    int n = snprintf(line, sizeof(line), "%.9s %llu", playing,
                     (unsigned long long)sceKernelGetSystemTimeWide());
    sceIoMkdir(DATA_DIR, 0777);
    SceUID fd = sceIoOpen(PLAYING_NOTE, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd >= 0) {
        sceIoWrite(fd, line, n);
        sceIoClose(fd);
    }
}

// What was being played when we were closed. rebooted: the Vita has been restarted since,
// so there is no telling how long it was played.
static void load_playing(int rebooted) {
    int size = 0;
    char *data = read_file(PLAYING_NOTE, &size);
    if (!data)
        return;
    unsigned long long since = 0, now = sceKernelGetSystemTimeWide();
    for (int i = 10; i < size && data[i] >= '0' && data[i] <= '9'; i++)
        since = since * 10 + (data[i] - '0');
    // The clock starts from nothing when the Vita does, and stands still while it sleeps.
    if (!rebooted && size > 10 && since && since < now) {
        char id[10];
        memcpy(id, data, 9);
        id[9] = 0;
        unsigned long long seconds = (now - since) / 1000000;
        if (seconds >= 5 && seconds < 12 * 60 * 60 && !val_is_timing())
            add_play_time(id, (unsigned)seconds);
        if (is_open(id))
            memcpy(playing, id, sizeof(playing));
    }
    free(data);
    save_playing();
}

static void save_hidden(void) {
    sceIoMkdir(DATA_DIR, 0777);
    SceUID fd = sceIoOpen(HIDDEN_LIST, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0)
        return;
    for (int i = 0; i < game_count; i++) {
        if (games[i].hidden) {
            sceIoWrite(fd, games[i].id, 9);
            sceIoWrite(fd, "\n", 1);
        }
    }
    sceIoClose(fd);
}

// ---------------------------------------------------------------- animated cover playback

static struct {
    uint8_t *data;           // a whole .anim file
    int game;                // whose it is, or -1
    unsigned frame;
    uint64_t next;           // when to show the following frame, in microseconds
    vita2d_texture *tex;
} anim = { .game = -1 };

static void anim_stop(void) {
    free(anim.data);
    anim.data = NULL;
    anim.game = -1;
}

static void anim_show_frame(void) {
    const AnimHeader *h = (const AnimHeader *)anim.data;
    const uint8_t *src = anim.data + sizeof(*h) + anim.frame * ANIM_SIZE * ANIM_SIZE * 4;
    vita2d_wait_rendering_done();
    uint8_t *dst = vita2d_texture_get_datap(anim.tex);
    int stride = vita2d_texture_get_stride(anim.tex);
    for (int y = 0; y < ANIM_SIZE; y++)
        memcpy(dst + y * stride, src + y * ANIM_SIZE * 4, ANIM_SIZE * 4);
    round_corners(anim.tex, 0.15f);
    int ms = h->delay_ms[anim.frame];
    anim.next = sceKernelGetProcessTimeWide() + (ms < 20 ? 100 : ms) * 1000;
}

// Takes ownership of data.
static void anim_begin(uint8_t *data, int game) {
    anim_stop();
    if (!anim.tex) {
        anim.tex = vita2d_create_empty_texture(ANIM_SIZE, ANIM_SIZE);
        if (!anim.tex) {
            free(data);
            return;
        }
        vita2d_texture_set_filters(anim.tex, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR);
    }
    anim.data = data;
    anim.game = game;
    anim.frame = 0;
    anim_show_frame();
}

// After the games changed places. A wallpaper animation is remembered by its game's place in
// the list, so it would go on playing over whichever game is there now.
static void anim_forget(void) {
    anim_stop();
    sceKernelLockMutex(art_lock, 1, NULL);
    free(anim_ready);
    anim_ready = NULL;
    anim_ready_for = -1;
    sceKernelUnlockMutex(art_lock, 1);
}

static void anim_tick(void) {
    if (anim.data && sceKernelGetProcessTimeWide() >= anim.next) {
        anim.frame = (anim.frame + 1) % ((const AnimHeader *)anim.data)->count;
        anim_show_frame();
    }
}

static int has_animation(const char *id) {
    char path[160];
    SceIoStat st;
    snprintf(path, sizeof(path), ART_OWN_DIR "/animated/%s.anim", id);
    return sceIoGetstat(path, &st) >= 0;
}

// ---------------------------------------------------------------- new artwork

static int has_cover_art(const char *id) {
    char path[160];
    SceIoStat st;
    snprintf(path, sizeof(path), ART_OWN_DIR "/covers205/%s.bin", id);
    if (sceIoGetstat(path, &st) >= 0)
        return 1;
    snprintf(path, sizeof(path), ART_DIR "/covers205/%s.bin", id);
    return sceIoGetstat(path, &st) >= 0;
}

// ---------------------------------------------------------------- drawing

static void draw_scaled(vita2d_texture *tex, float x, float y, float w, float h, unsigned alpha) {
    if (!tex)
        return;
    vita2d_draw_texture_tint_scale(tex, x, y, w / vita2d_texture_get_width(tex), h / vita2d_texture_get_height(tex),
                                   RGBA8(255, 255, 255, alpha));
}

static void text(int x, int y, unsigned color, int size, const char *s) {
    if (font)
        vita2d_font_draw_text(font_for(size), x, y, color, size, s);
}

static unsigned faded(unsigned color, float a) {
    return (color & 0x00FFFFFF) | ((unsigned)((color >> 24) * a) << 24);
}

// ---- button hints, with the buttons drawn as they are in Settings

static vita2d_texture *tex_btn_x, *tex_btn_o, *tex_btn_square, *tex_btn_triangle;

static void draw_scaled(vita2d_texture *t, float x, float y, float w, float h, unsigned alpha);

#define HINT_GAP 24

// A translated line such as "X: play     O: back": the parts are split by three or more
// spaces, and icons[i] stands for what is before the colon in part i (NULL: left as it is).
// Returns how wide it is; draws it only if `draw`.
static int hint_parts(int x, int y, unsigned color, int size, const char *s, vita2d_texture *const *icons,
                      int count, int draw) {
    int at = 0;
    for (int i = 0; font && *s; i++) {
        const char *end = strstr(s, "   ");
        int length = end ? (int)(end - s) : (int)strlen(s);
        char part[128];
        snprintf(part, sizeof(part), "%.*s", length, s);
        const char *label = part;
        vita2d_texture *icon = i < count ? icons[i] : NULL;
        const char *colon = strchr(part, ':');
        if (at)
            at += HINT_GAP;
        if (icon && colon) {
            int side = size + 5;
            if (draw)
                draw_scaled(icon, x + at, y - side + 4, side, side, color >> 24);
            at += side + 7;
            label = colon + 1;
            while (*label == ' ')
                label++;
        }
        if (draw)
            text(x + at, y, color, size, label);
        at += vita2d_font_text_width(font_for(size), size, label);
        s += length;
        while (*s == ' ')
            s++;
    }
    return at;
}

static int hint_line(int x, int y, unsigned color, int size, const char *s, vita2d_texture *a, vita2d_texture *b) {
    vita2d_texture *icons[2] = { a, b };
    return hint_parts(x, y, color, size, s, icons, 2, 1);
}

// The same, around a middle point.
static void hint_middle(int middle, int y, unsigned color, int size, const char *s, vita2d_texture *a, vita2d_texture *b) {
    vita2d_texture *icons[2] = { a, b };
    hint_parts(middle - hint_parts(0, y, color, size, s, icons, 2, 0) / 2, y, color, size, s, icons, 2, 1);
}

// A lightning bolt as one thin zigzag lying along the battery, so the charge shows around it.
static void draw_bolt(float x, float y, unsigned color) {
    static const float P[4][2] = { { 0, 6 }, { 11, 1 }, { 9, 5 }, { 20, 0 } };
    for (int i = 0; i < 3; i++) {
        float dx = P[i + 1][0] - P[i][0], dy = P[i + 1][1] - P[i][1];
        int steps = (int)(fmaxf(fabsf(dx), fabsf(dy)) + 0.5f);
        for (int k = 0; k <= steps; k++)
            vita2d_draw_rectangle(x + P[i][0] + dx * k / steps, y + P[i][1] + dy * k / steps, 1.5f, 1.5f, color);
    }
}

// The charge as a number with a battery next to it, drawn like the Vita's own: the tip on
// the left, green inside, red when low, with a bolt over it while charging.
static void draw_battery(float a) {
    int pct = scePowerGetBatteryLifePercent();
    pct = pct < 0 ? 0 : pct > 100 ? 100 : pct;
    char buf[16];
    snprintf(buf, sizeof(buf), "%d%%", pct);
    text(846, 40, faded(GREY, a), 19, buf);

    int charging = scePowerIsBatteryCharging();
    unsigned edge = faded(GREY, a);
    unsigned fill = faded(pct <= 20 && !charging ? RGBA8(235, 70, 70, 255) : RGBA8(80, 205, 80, 255), a);
    int x = 901, y = 26;                            // the body; the tip sticks out to its left
    vita2d_draw_rectangle(x, y, 30, 2, edge);
    vita2d_draw_rectangle(x, y + 13, 30, 2, edge);
    vita2d_draw_rectangle(x, y + 2, 2, 11, edge);
    vita2d_draw_rectangle(x + 28, y + 2, 2, 11, edge);
    vita2d_draw_rectangle(x - 3, y + 4, 3, 7, edge);
    int w = (22 * pct + 99) / 100;
    if (w > 0)
        vita2d_draw_rectangle(x + 26 - w, y + 4, w, 7, fill);      // empties towards the right
    if (charging) {
        unsigned dark = faded(RGBA8(10, 12, 16, 220), a);
        draw_bolt(x + 5, y + 5, dark);                             // a shadow, so it stands out
        draw_bolt(x + 5, y + 4, faded(WHITE, a));
    }
}

// ---- notifications: read from the Vita's own list, which we never change

#define NOTIF_DB     "ur0:shell/db/app.db"
#define SEEN_NOTE    DATA_DIR "/seen.txt"      // time of the newest one you have looked at

static Notif notes[NOTIF_MAX];
static int note_count;
static char note_seen[24];                     // newer than this: show the red dot
static int plugins_wrong;                      // installed, but not the ones we bring: red dot

// ---- looking for a new PS5ita by itself
#define UPDATE_NOTE  DATA_DIR "/updatecheck.txt"   // when we last looked, and the version found
#define EVERY_CHOICES 5
static const char *EVERY_NAMES[EVERY_CHOICES] = { "Off", "Every day", "Every 3 days", "Every week", "Every month" };
static const int EVERY_DAYS[EVERY_CHOICES] = { 0, 1, 3, 7, 30 };
static int update_every = 3;                   // index into EVERY_NAMES
static long long update_checked;               // seconds, 0 if never
static char update_found[24];                  // the newer version's tag, or ""
static int update_pop;                         // the pop-up about it is waiting to be seen
#define CLEARED_NOTE DATA_DIR "/cleared.txt"   // notifications cleared here; the Vita keeps its own
#define CLEARED_MAX  200
static int repair_pop, repairing;              // files of this version are missing: offered once a start
#define UPDATE_APP   "PS5UPDATE"               // marks our own line in the notification center
#define PLUGINS_APP  "PS5PLUGINS"              // and the one about the plugins
static char plugins_since[24];                 // when we first saw they were wrong, this run

static int update_waiting(void) {
    return update_found[0] && release_newer(update_found, APP_VERSION);
}
static struct {
    int open, first, sel;
    char new_since[24];                        // which rows were new when it was opened
} center;
// The things on the top bar the cursor can go to. The numbers are the values of on_top.
enum { TOP_NONE, TOP_SEARCH, TOP_GEAR, TOP_TAB, TOP_COUNT = TOP_TAB + TAB_COUNT };   // TOP_TAB + TAB_...
static int top_focus;        // which of them has the cursor
static float bar_zoom;       // 0: cursor on the games, 1: on the top bar, which comes down and grows
static struct {
    float x, y, w, h;
} top_hit[TOP_COUNT];        // where each one was last drawn, for touch

static void stamp(char *out, int room, time_t when) {      // as the Vita writes its own times
    struct tm *utc = gmtime(&when);
    if (utc)
        strftime(out, room, "%Y-%m-%d %H:%M:%S.000", utc);
}

// Puts a line of our own among the Vita's, newest first.
static void note_add(const Notif *own) {
    int at = 0;
    while (at < note_count && strcmp(notes[at].time, own->time) > 0)
        at++;
    if (at >= NOTIF_MAX)
        return;
    if (note_count < NOTIF_MAX)
        note_count++;
    memmove(&notes[at + 1], &notes[at], (note_count - 1 - at) * sizeof(Notif));
    notes[at] = *own;
}

// What a notification is remembered by once cleared.
static void note_key(const Notif *n, char *key, int room) {
    snprintf(key, room, "%s %s\n", n->app,
             strcmp(n->app, UPDATE_APP) == 0 ? update_found : strcmp(n->app, PLUGINS_APP) == 0 ? APP_VERSION : n->time);
}

static void notes_drop_cleared(void);

static void notes_load(void) {
    int size = 0;
    uint8_t *db = read_file(NOTIF_DB, &size);
    note_count = 0;
    if (db) {
        note_count = notif_parse(db, size, notes, NOTIF_MAX);
        free(db);
    }
    if (update_waiting()) {
        Notif own = { .app = UPDATE_APP, .title = "PS5ita" };
        stamp(own.time, sizeof(own.time), (time_t)update_checked);
        snprintf(own.text, sizeof(own.text), tr("PS5ita %s is available."), update_found);
        note_add(&own);
    }
    if (plugins_wrong) {
        Notif own = { .app = PLUGINS_APP, .title = "PS5ita" };
        if (!plugins_since[0])
            stamp(plugins_since, sizeof(plugins_since), time(NULL));
        snprintf(own.time, sizeof(own.time), "%s", plugins_since);
        snprintf(own.text, sizeof(own.text), "%s", tr("Update your plugins!"));
        note_add(&own);
    }
    notes_drop_cleared();
}

static void notes_drop_cleared(void) {
    int size = 0;
    char *data = read_file(CLEARED_NOTE, &size);
    if (!data)
        return;
    char *list = malloc(size + 1);
    if (list) {
        memcpy(list, data, size);
        list[size] = 0;
        int kept = 0;
        for (int i = 0; i < note_count; i++) {
            char key[64];
            note_key(&notes[i], key, sizeof(key));
            if (!strstr(list, key))
                notes[kept++] = notes[i];
        }
        note_count = kept;
        free(list);
    }
    free(data);
}

// Adds these to the cleared list, keeping only the newest CLEARED_MAX lines of it.
static void notes_clear(int first, int count) {
    int size = 0;
    char *data = read_file(CLEARED_NOTE, &size);
    char *list = malloc(size + (size_t)count * 64 + 1);
    if (!list) {
        free(data);
        return;
    }
    if (data)
        memcpy(list, data, size);
    int n = data ? size : 0;
    free(data);
    for (int i = first; i < first + count; i++) {
        note_key(&notes[i], list + n, 64);
        n += strlen(list + n);
    }
    int from = n, lines = 0;
    while (from > 0 && !(list[from - 1] == '\n' && ++lines > CLEARED_MAX))
        from--;
    sceIoMkdir(DATA_DIR, 0777);
    SceUID fd = sceIoOpen(CLEARED_NOTE, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd >= 0) {
        sceIoWrite(fd, list + from, n - from);
        sceIoClose(fd);
    }
    free(list);
    memmove(&notes[first], &notes[first + count], (note_count - first - count) * sizeof(Notif));
    note_count -= count;
}

static void notes_start(void) {
    int size = 0;
    char *seen = read_file(SEEN_NOTE, &size);
    if (seen)
        snprintf(note_seen, sizeof(note_seen), "%.*s", size, seen);
    free(seen);
    notes_load();
}

static void center_open(void) {
    notes_load();
    memset(&center, 0, sizeof(center));
    center.open = 1;
    snprintf(center.new_since, sizeof(center.new_since), "%s", note_seen);
    if (!note_count)
        return;
    snprintf(note_seen, sizeof(note_seen), "%s", notes[0].time);
    sceIoMkdir(DATA_DIR, 0777);
    SceUID fd = sceIoOpen(SEEN_NOTE, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd >= 0) {
        sceIoWrite(fd, note_seen, strlen(note_seen));
        sceIoClose(fd);
    }
}

static void draw_disc(float x, float y, float r, unsigned color) {
    for (int row = -(int)r; row < (int)r; row++) {
        float half = sqrtf(r * r - (row + 0.5f) * (row + 0.5f));
        vita2d_draw_rectangle(x - half, y + row, 2 * half, 1, color);
    }
}

static float between(float from, float to, float t) {
    return from + (to - from) * t;
}

static vita2d_texture *bar_avatar;       // your profile picture, shown beside the clock

static void draw_top_bar(float a, int tab) {
    // Normally along the top edge. With the cursor on it, it comes down to the middle,
    // spreads out around the centre of the screen and gets bigger.
    float z = bar_zoom, k = 1 + 0.4f * z;
    int size = z > 0.5f ? 28 : 19;
    int list[TAB_COUNT], count = shown_tabs(list);
    const char *names[TAB_COUNT];
    float big[TAB_COUNT], now_w[TAB_COUNT], all_big = 0;
    for (int i = 0; i < count; i++) {
        names[i] = tr(TAB_NAMES[list[i]]);
        big[i] = 110;
        now_w[i] = 80;
        if (font) {
            big[i] = vita2d_font_text_width(font_for(28), 28, names[i]);
            now_w[i] = vita2d_font_text_width(font_for(size), size, names[i]);
        }
        all_big += big[i];
    }
    // closer together when there are more of them
    const float space = count > 2 ? 40 : 56, group = count > 2 ? 60 : 92, icons = 76;
    float wide = all_big + space * (count - 1) + group;
    float left = 480 - (wide + icons + 20) / 2;
    float first_icon = left + wide;
    float mid_y = between(32.5f, 88, z);

    memset(&top_hit[TOP_TAB], 0, TAB_COUNT * sizeof(top_hit[0]));
    float up_x = 123, down_x = left;
    for (int i = 0; i < count; i++) {
        float x = between(count == 2 && i ? 238 : up_x, down_x, z);
        up_x += (font ? vita2d_font_text_width(font_for(19), 19, names[i]) : 80) + 30;
        down_x += big[i] + space;
        int id = TOP_TAB + list[i], current = tab == list[i];
        unsigned color = current ? WHITE : GREY;
        if (top_focus == id) {                  // a white pill behind it
            float r = size * 0.85f;
            draw_disc(x, mid_y, r, WHITE);
            draw_disc(x + now_w[i], mid_y, r, WHITE);
            vita2d_draw_rectangle(x, mid_y - (int)r, now_w[i], 2 * (int)r, WHITE);
            color = RGBA8(30, 32, 40, 255);
        }
        if (font)
            text(x, mid_y + size * 0.38f, faded(color, a), size, names[i]);
        top_hit[id].x = x - 15;
        top_hit[id].y = mid_y - 28;
        top_hit[id].w = now_w[i] + 30;
        top_hit[id].h = 56;
    }

    float search = between(634.5f, first_icon, z), gear = between(684.5f, first_icon + icons, z);
    if (bar_avatar)             // fades away as the bar comes down
        draw_scaled(bar_avatar, 722, 17, 31, 31, (unsigned)(255 * a * (1 - z)));
    draw_scaled(tex_search, search - 13.5f * k, mid_y - 13.5f * k, 27 * k, 27 * k, (unsigned)(255 * a));
    draw_scaled(tex_settings, gear - 13.5f * k, mid_y - 13.5f * k, 27 * k, 27 * k, (unsigned)(255 * a));
    if (top_focus == TOP_SEARCH)
        draw_scaled(tex_search_sel, search - 25 * k, mid_y - 25 * k, 50 * k, 50 * k, 255);
    if (update_waiting() || plugins_wrong)
        draw_disc(gear + 13 * k, mid_y - 11 * k, 5, faded(RGBA8(235, 70, 70, 255), a));
    if (top_focus == TOP_GEAR)
        draw_scaled(tex_gear_sel, gear - 25 * k, mid_y - 25 * k, 50 * k, 50 * k, 255);
    float at[2] = { search, gear };
    int ids[2] = { TOP_SEARCH, TOP_GEAR };
    for (int i = 0; i < 2; i++) {
        top_hit[ids[i]].x = at[i] - 25 * k;
        top_hit[ids[i]].y = mid_y - 28;
        top_hit[ids[i]].w = 50 * k;
        top_hit[ids[i]].h = 56;
    }

    // the clock and battery stay in the corner
    SceDateTime now;
    sceRtcGetCurrentClockLocalTime(&now);
    char buf[16];
    snprintf(buf, sizeof(buf), "%02d:%02d", now.hour, now.minute);
    text(781, 40, faded(GREY, a), 19, buf);
    draw_battery(a);
}

// 0 before `from`, 1 after `to`, easing out in between.
static float phase(int t, int from, int to) {
    if (t <= from)
        return 0;
    if (t >= to)
        return 1;
    float p = (float)(t - from) / (to - from);
    return 1 - (1 - p) * (1 - p) * (1 - p);
}

// scroll is the (fractional) index of the game under the selection frame.
// intro_t counts up to INTRO_END; tiles fly in from the right, then the selected one grows.
// shrink: 0 the selected tile stands out, 1 all tiles are the same size.
// A little wheel turning in the corner of a picture: that one is open.
static void draw_open_wheel(float right, float top) {
    float x = right - 18, y = top + 18;
    draw_disc(x, y, 13, RGBA8(20, 22, 28, 200));
    int step = (int)(sceKernelGetSystemTimeWide() / 90000 % 8);      // once round in 0.7 s
    for (int i = 0; i < 8; i++) {
        float angle = i * 0.7853982f;
        int behind = (step - i + 8) % 8;                            // 0 is the leading dot
        draw_disc(x + 8 * cosf(angle), y + 8 * sinf(angle), 2, RGBA8(255, 255, 255, 255 - 30 * behind));
    }
}

static void draw_tiles(float scroll, int intro_t, float shrink) {
    float open = phase(intro_t, 40, 60) * (1 - shrink);
    for (int i = 0; i < view_count; i++) {
        float d = i - scroll;
        if (d < -2.0f || d > 7.0f)
            continue;
        float grow = 1.0f - fabsf(d);             // 1 on the selection, 0 one step away
        if (grow < 0)
            grow = 0;
        float size = TILE_SIZE + (SEL_SIZE - TILE_SIZE) * grow * open;
        float x;
        if (d <= -1.0f)
            x = 27 + (d + 1.0f) * 120;
        else if (d < 0.0f)
            x = SEL_X + d * (SEL_X - 27);
        else if (d < 1.0f)
            x = SEL_X + d * (364 - SEL_X);
        else
            x = 364 + (d - 1.0f) * 120;
        float y = TILE_Y + (SEL_Y - TILE_Y) * grow * open + 90 * shrink;
        // before the selected tile opens up, the row is evenly spaced
        x += (1 - open) * (d <= -0.5f ? 39 : d < 0.5f ? 42 : -40);
        float in = 1;
        if (intro_t < INTRO_END) {
            int order = (int)(d + 1.5f);
            if (order < 0)
                order = 0;
            in = phase(intro_t, 3 + order * 4, 27 + order * 4);
            if (in <= 0)
                continue;
            x += (1 - in) * (960 - x) * 0.6f;
            y += size * (1 - in) * 0.25f;
            size *= in;
        }
        if (anim.data && anim.game == view[i] && fabsf(d) < 0.5f)
            draw_scaled(anim.tex, x, y, size, size, (unsigned)(255 * in));
        else if (item(i)->cover)
            draw_scaled(item(i)->cover, x, y, size, size, (unsigned)(255 * in));
        else
            vita2d_draw_rectangle(x, y, size, size, RGBA8(58, 62, 74, (int)(255 * in)));
        if (item(i)->running && in >= 1)
            draw_open_wheel(x + size, y);
    }
}

// The frame around the selected tile. Every few seconds a light runs round it while a shine
// crosses the cover, ending in a short flash.
static void draw_selection(int since_intro) {
    float ox = SEL_X - 6.5f, oy = SEL_Y - 6.5f;
    int t = since_intro >= SWEEP_FIRST ? (since_intro - SWEEP_FIRST) % SWEEP_EVERY : SWEEP_EVERY;
    int sweep_len = ANIM_FRAMES * ANIM_STEP;
    if (t < sweep_len && tex_ring[t / ANIM_STEP]) {
        draw_scaled(tex_shine[t / ANIM_STEP], SEL_X, SEL_Y, SEL_SIZE, SEL_SIZE, 255);
        draw_scaled(tex_ring[t / ANIM_STEP], ox, oy, 203, 203, 255);
        return;
    }
    draw_scaled(tex_outline, ox, oy, 203, 203, 255);
    if (t >= sweep_len && t < sweep_len + FLASH_LEN) {
        int f = t - sweep_len;
        unsigned a = f < 6 ? 255 * (f + 1) / 6 : 255 * (FLASH_LEN - f) / (FLASH_LEN - 6);
        draw_scaled(tex_ring[0], ox, oy, 203, 203, a);
    }
}

// ---------------------------------------------------------------- welcome screen

static struct {
    vita2d_texture *avatar, *ring, *power;
    char file[64];           // the avatar's file name
    char name[48];           // empty until one is chosen
} profile;

// Copies line number `want` (from 0) of a small text file, if it isn't empty.
static void copy_line(const char *text_data, int size, int want, char *out, int out_size) {
    const char *at = text_data, *end = text_data + size;
    for (int line = 0; at < end; line++) {
        const char *stop = memchr(at, '\n', end - at);
        int len = (stop ? stop : end) - at;
        if (line == want) {
            if (len > 0)
                snprintf(out, out_size, "%.*s", len, at);
            return;
        }
        at += len + 1;
    }
}

static void load_avatar(void) {
    if (profile.avatar) {
        vita2d_wait_rendering_done();
        vita2d_free_texture(profile.avatar);
        profile.avatar = NULL;
    }
    static const char *places[] = { OWN_AVATARS, "ux0:data/MyShell/profile", "app0:assets/avatar" };
    for (int i = 0; i < 3 && !profile.avatar; i++) {
        char path[192];
        snprintf(path, sizeof(path), "%s/%s", places[i], profile.file);
        profile.avatar = load_png(path);
    }
    if (!profile.avatar)                            // the plain set's, if the chosen one is gone
        profile.avatar = load_png("app0:assets/avatar/Blue.png");
    round_corners(profile.avatar, 0.5f);
    bar_avatar = profile.avatar;
}

// Ours if one has been saved, otherwise MyShell's ("MSP2", a flag, avatar file, name).
static void load_profile(void) {
    snprintf(profile.file, sizeof(profile.file), "Kratos.png");
    profile.name[0] = 0;
    int size = 0;
    char *cfg = read_file(OWN_PROFILE, &size);
    if (cfg) {
        copy_line(cfg, size, 0, profile.file, sizeof(profile.file));
        copy_line(cfg, size, 1, profile.name, sizeof(profile.name));
    } else {
        cfg = read_file(PROFILE_CFG, &size);
        if (cfg && size > 5 && !memcmp(cfg, "MSP2\n", 5)) {
            copy_line(cfg, size, 2, profile.file, sizeof(profile.file));
            copy_line(cfg, size, 3, profile.name, sizeof(profile.name));
        }
    }
    free(cfg);
    load_avatar();
    profile.ring = load_png("app0:assets/ui/Outline_avatar.png");
    profile.power = load_png("app0:assets/ui/button_power.png");
}

static void save_profile(void) {
    sceIoMkdir(DATA_DIR, 0777);
    SceUID fd = sceIoOpen(OWN_PROFILE, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0)
        return;
    char out[128];
    int n = snprintf(out, sizeof(out), "%s\n%s\n", profile.file, profile.name);
    sceIoWrite(fd, out, n);
    sceIoClose(fd);
}

static const char *shown_name(void) {
    return profile.name[0] ? profile.name : "Player";
}

static void centred_text(int y, unsigned color, int size, const char *s) {
    if (font)
        text(480 - vita2d_font_text_width(font_for(size), size, s) / 2, y, color, size, s);
}

// How far along (0 to 1, easing out) something that starts at tick `start` and takes
// `len` ticks is.
static float welcome_step(int t, int start, int len) {
    float p = (t - start) / (float)len;
    p = p < 0 ? 0 : p > 1 ? 1 : p;
    return 1 - (1 - p) * (1 - p) * (1 - p);
}

// a goes from 1 down to 0 as the screen is left. Everything eases in when it comes up: the
// background first, then the title, the picture, the name and the power button.
static void draw_welcome(int t, int on_power, float a) {
    float e_bg = welcome_step(t, 0, 20), e_title = welcome_step(t, 4, 26);
    float e_pic = welcome_step(t, 10, 26), e_name = welcome_step(t, 18, 26);
    float e_power = welcome_step(t, 30, 24);
    draw_scaled(tex_startup, 0, 0, 960, 544, (unsigned)(255 * e_bg));
    for (int i = 0; i < 40; i++) {        // slowly rising specks
        int x = (i * 233 + 17) % 960 + (int)(6 * sinf(t * 0.02f + i));
        int y = 480 - (i * 97 + t / (2 + i % 3)) % 240;
        vita2d_draw_fill_circle(x, y, 1 + i % 2, RGBA8(205, 170, 135, (int)(a * e_bg * (50 + i % 5 * 22))));
    }
    centred_text(95 + (int)((1 - e_title) * 14), faded(WHITE, a * e_title), 38, tr("Welcome to PS5ita!"));
    unsigned alpha = (unsigned)(255 * a * e_pic);
    float grow = 0.88f + 0.12f * e_pic;   // the picture settles into place
    int pic = (int)(180 * grow), ring = (int)(188 * grow);
    draw_scaled(profile.avatar, 480 - pic / 2, 242 - pic / 2, pic, pic, alpha);
    draw_scaled(profile.ring, 480 - ring / 2, 242 - ring / 2, ring, ring, on_power ? alpha / 3 : alpha);
    centred_text(364 + (int)((1 - e_name) * 10), faded(WHITE, a * e_name), 25, shown_name());
    unsigned power_alpha = (unsigned)(255 * a * e_power);
    if (on_power)
        draw_scaled(profile.ring, 448, 463, 64, 64, power_alpha);
    draw_scaled(profile.power, 453, 468, 54, 54, power_alpha);
}

// ---------------------------------------------------------------- settings

enum { WELCOME_OFF, WELCOME_FIRST_BOOT, WELCOME_ALWAYS, WELCOME_CHOICES };
enum { SEC_PROFILE, SEC_LIBRARY, SEC_ARTWORK, SEC_EXPERIENCE, SEC_LANGUAGE, SEC_VITA, SEC_VAL, SEC_UPDATE, SEC_RESTART, SEC_COUNT };
enum { PICK_NONE, PICK_AVATAR, PICK_WELCOME, PICK_LANGUAGE, PICK_LIMIT, PICK_RESTART, PICK_VAL_INSTALL, PICK_VAL_REMOVE, PICK_VAL_COVER, PICK_VAL_UPDATE, PICK_VAL_WARN };
enum { VAL_IDLE, VAL_INSTALL, VAL_REMOVE, VAL_SWITCH_COVER, VAL_CHECK, VAL_DOWNLOAD };
// The Vita's own apps we can open. The addresses are the ones the Vita itself lists
// (tbl_uri in app.db). The full Settings app and Content Manager have none, and asking
// by title ID is refused (C2-12570-5), even from inside the system.
static const struct {
    const char *name, *about, *uri;
} VITA_APPS[] = {
    { "Vita settings", "Wi-Fi, Bluetooth, screen and more", "settings_dlg:" },
    { "Web browser", "The Vita's own browser", "http://www.google.com" },
    { "Photos", "Your pictures and the camera", "photo:" },
    { "Music", "Your music", "music:" },
    { "Videos", "Your videos", "video:" },
    { "Trophies", "What you have earned", "pstc:" },
    { "Messages", "PlayStation Network messages", "psnmsg:" },
};
#define VITA_APP_COUNT ((int)(sizeof(VITA_APPS) / sizeof(VITA_APPS[0])))

enum { SETTINGS_STAY, SETTINGS_CLOSE, SETTINGS_EDIT_NAME, SETTINGS_VITA, SETTINGS_EDIT_KEY, SETTINGS_UPDATE };

#define MAX_AVATARS  64
#define LIST_Y       108          // first row of a settings page
#define LIST_ROW     47
#define LIST_ROWS    8            // how many fit; a longer page scrolls
#define PICK_Y       136          // first row of a pop-up list
#define PICK_ROW     47
#define PICK_ROWS    6

static const char *WELCOME_NAMES[WELCOME_CHOICES] = { "Off", "First boot", "Every time" };
static const char *WELCOME_EXPLAIN[WELCOME_CHOICES] = {
    "Go straight to your games.",
    "Only after the Vita starts up. Requires the Vita Auto Launcher plugin.",
    "Every time PS5ita opens, including after you close a game.",
};

static const char *LIMIT_NAMES[LIMIT_CHOICES] = { "6", "10", "All" };
static const char *RESTART_NAMES[2] = { "Cancel", "Restart" };
static const char *UPDATE_NAMES[2] = { "Cancel", "Update" };
static const char *REMOVE_NAMES[2] = { "Cancel", "Uninstall" };
static const char *COVER_NAMES[2] = { "Off", "On" };

static int welcome_mode = WELCOME_FIRST_BOOT;
static char avatars[MAX_AVATARS][64];
static char avatar_is_own[MAX_AVATARS];
static int avatar_count;

static struct {
    int section;             // which section is open, or -1 for the list of sections
    int row;                 // cursor on the current page
    int first;               // the row at the top, when the page has scrolled
    int section_row;         // cursor to go back to
    int picker;              // pop-up list on top, if any
    int pick;                // cursor in it
    vita2d_texture *preview; // the avatar under that cursor
    int val, val_cover;      // Vita Auto Launcher: how it is now, and whether to have its black cover
    char val_version[24];
    int val_todo, val_wait;  // installing or removing, once "please wait" is on screen
    const char *val_problem;
} st;

static vita2d_texture *tex_sec[SEC_COUNT];

// Digits, one per line: welcome screen, animated covers, language, games on the home row,
// category tabs.
static void load_settings(void) {
    int size = 0;
    char *cfg = read_file(SETTINGS_CFG, &size);
    if (cfg && size >= 1 && cfg[0] >= '0' && cfg[0] < '0' + WELCOME_CHOICES)
        welcome_mode = cfg[0] - '0';
    if (cfg && size >= 3 && (cfg[2] == '0' || cfg[2] == '1'))
        animations_on = cfg[2] - '0';
    if (cfg && size >= 5 && cfg[4] >= '0' && cfg[4] < '0' + LANG_COUNT)
        language = cfg[4] - '0';
    if (cfg && size >= 7 && cfg[6] >= '0' && cfg[6] < '0' + LIMIT_CHOICES)
        home_limit = cfg[6] - '0';
    if (cfg && size >= 9 && (cfg[8] == '0' || cfg[8] == '1'))
        category_tabs = cfg[8] - '0';
    if (cfg && size >= 11 && cfg[10] >= '0' && cfg[10] < '0' + EVERY_CHOICES)
        update_every = cfg[10] - '0';
    if (cfg && size >= 13 && (cfg[12] == '0' || cfg[12] == '1'))
        psp_direct = cfg[12] - '0';
    free(cfg);
}

static void save_settings(void) {
    sceIoMkdir(DATA_DIR, 0777);
    SceUID fd = sceIoOpen(SETTINGS_CFG, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0)
        return;
    char out[16];
    int n = snprintf(out, sizeof(out), "%d\n%d\n%d\n%d\n%d\n%d\n%d\n", welcome_mode, animations_on, language,
                     home_limit, category_tabs, update_every, psp_direct);
    sceIoWrite(fd, out, n);
    sceIoClose(fd);
}

static void add_avatars(const char *folder, int own) {
    SceUID dir = sceIoDopen(folder);
    if (dir < 0)
        return;
    SceIoDirent entry;
    memset(&entry, 0, sizeof(entry));
    while (sceIoDread(dir, &entry) > 0 && avatar_count < MAX_AVATARS) {
        size_t n = strlen(entry.d_name);
        if (n < 5 || n >= sizeof(avatars[0]) || strcasecmp(entry.d_name + n - 4, ".png"))
            continue;
        int known = 0;
        for (int i = 0; i < avatar_count; i++)
            known |= !strcmp(avatars[i], entry.d_name);
        if (!known) {
            avatar_is_own[avatar_count] = own;
            snprintf(avatars[avatar_count++], sizeof(avatars[0]), "%.63s", entry.d_name);
        }
    }
    sceIoDclose(dir);
}

static void val_look(void) {
    st.val = val_state();
    plugins_wrong = st.val == VAL_OTHER_VERSION;
    st.val_cover = st.val == VAL_NONE || val_has_cover();
    snprintf(st.val_version, sizeof(st.val_version), "%s", st.val == VAL_NONE ? "" : val_version());
}

// What the top row of the Vita Auto Launcher page does.
static const char *val_verb(void) {
    return st.val == VAL_NONE ? "Install" : st.val == VAL_OTHER_VERSION ? "Update" : "Reinstall";
}

static void settings_open(void) {
    avatar_count = 0;
    sceIoMkdir(DATA_DIR, 0777);
    sceIoMkdir(OWN_AVATARS, 0777);
    add_avatars("app0:assets/avatar", 0);
    add_avatars("ux0:data/MyShell/profile", 1);
    add_avatars(OWN_AVATARS, 1);
    st.section = -1;
    st.row = 0;
    st.picker = PICK_NONE;
    val_look();
    st.val_problem = NULL;
    if (!tex_sec[SEC_PROFILE]) {
        tex_sec[SEC_PROFILE] = load_png("app0:assets/ui/settings_credits.png");
        tex_sec[SEC_LIBRARY] = load_png("app0:assets/ui/settings_library.png");
        tex_sec[SEC_ARTWORK] = load_png("app0:assets/ui/settings_artwork.png");
        tex_sec[SEC_EXPERIENCE] = load_png("app0:assets/ui/settings_controls.png");
        tex_sec[SEC_LANGUAGE] = load_png("app0:assets/ui/settings_language.png");
        tex_sec[SEC_UPDATE] = load_png("app0:assets/ui/settings_update.png");
    }
}

static int page_rows(void) {
    if (st.section == SEC_VITA)
        return VITA_APP_COUNT;
    if (st.section == SEC_VAL)
        return 3;
    return st.section < 0 ? SEC_COUNT
           : st.section == SEC_LIBRARY ? 3 : st.section == SEC_PROFILE || st.section == SEC_ARTWORK ? 2 : 1;
}

static int pick_count(void) {
    if (st.picker == PICK_VAL_WARN)
        return 2;
    return st.picker == PICK_AVATAR ? avatar_count : st.picker == PICK_WELCOME ? WELCOME_CHOICES
           : st.picker == PICK_LIMIT ? LIMIT_CHOICES : st.picker >= PICK_RESTART ? 2 : LANG_COUNT;
}

static int current_avatar(void) {
    for (int i = 0; i < avatar_count; i++)
        if (!strcmp(avatars[i], profile.file))
            return i;
    return 0;
}

static void load_preview(void) {
    if (st.preview) {
        vita2d_wait_rendering_done();
        vita2d_free_texture(st.preview);
        st.preview = NULL;
    }
    if (st.picker != PICK_AVATAR || st.pick >= avatar_count)
        return;
    char keep[64];
    snprintf(keep, sizeof(keep), "%s", profile.file);
    snprintf(profile.file, sizeof(profile.file), "%s", avatars[st.pick]);
    vita2d_texture *mine = profile.avatar;
    profile.avatar = NULL;
    load_avatar();
    st.preview = profile.avatar;
    profile.avatar = mine;
    snprintf(profile.file, sizeof(profile.file), "%s", keep);
}

static void open_picker(int which) {
    st.picker = which;
    st.pick = which == PICK_AVATAR ? current_avatar() : which == PICK_WELCOME ? welcome_mode
              : which == PICK_LIMIT ? home_limit : which == PICK_VAL_COVER ? st.val_cover : which >= PICK_RESTART ? 0 : language;      // 0: Cancel
    load_preview();
}

static void close_picker(void) {
    st.picker = PICK_NONE;
    load_preview();                  // frees it
}

static void choose(void) {
    if (st.picker == PICK_AVATAR && st.pick < avatar_count) {
        snprintf(profile.file, sizeof(profile.file), "%s", avatars[st.pick]);
        load_avatar();
        save_profile();
    } else if (st.picker == PICK_WELCOME) {
        welcome_mode = st.pick;
        save_settings();
    } else if (st.picker == PICK_LANGUAGE) {
        language = st.pick;
        save_settings();
    } else if (st.picker == PICK_LIMIT) {
        home_limit = st.pick;
        save_settings();
    } else if (st.picker == PICK_RESTART && st.pick == 1) {
        sceKernelDelayThread(250000);           // let the sound be heard
        scePowerRequestColdReset();
    } else if (st.picker == PICK_VAL_INSTALL && st.pick == 1) {
        st.val_todo = VAL_INSTALL;
    } else if (st.picker == PICK_VAL_WARN && st.pick == 1) {
        st.val_todo = VAL_INSTALL;
    } else if (st.picker == PICK_VAL_REMOVE && st.pick == 1) {
        st.val_todo = VAL_REMOVE;
    } else if (st.picker == PICK_VAL_UPDATE && st.pick == 1) {
        st.val_todo = VAL_DOWNLOAD;
    } else if (st.picker == PICK_VAL_COVER && st.pick != st.val_cover) {
        st.val_cover = st.pick;
        st.val_todo = VAL_SWITCH_COVER;
    }
    if (st.val_todo)
        st.val_problem = NULL;
}

// Installing takes a few seconds, so it happens on a thread of its own while the
// screen shows how far it has got.
static struct {
    int running, what, cover, found;
    volatile int done;
    const char *problem;
    float shown;             // where the bar is, catching up with the real figure
} job;

static int val_thread(SceSize args, void *argp) {
    job.problem = NULL;
    if (job.what == VAL_INSTALL)
        job.problem = val_install(job.cover);
    else if (job.what == VAL_REMOVE)
        job.problem = val_uninstall();
    else if (job.what == VAL_SWITCH_COVER)
        job.problem = val_set_cover(job.cover);
    else if (job.what == VAL_DOWNLOAD)
        job.problem = val_update(job.cover);
    else
        job.found = val_check();
    __sync_synchronize();
    job.done = 1;
    return sceKernelExitDeleteThread(0);
}

static void val_work(void) {
    sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DEFAULT);      // no sleeping half way
    if (!job.running) {
        job.running = 1;
        job.done = 0;
        job.shown = 0;
        job.what = st.val_todo;
        job.cover = st.val_cover;
        SceUID thread = sceKernelCreateThread("val_setup", val_thread, 0x10000100, 0x40000, 0, 0, NULL);
        if (thread < 0 || sceKernelStartThread(thread, 0, NULL) < 0) {
            job.running = 0;
            st.val_todo = VAL_IDLE;
        }
        return;
    }
    job.shown += ((job.done ? 100 : val_progress()) - job.shown) * 0.15f;
    if (!job.done || job.shown < 99)            // let the bar get to the end
        return;
    job.running = 0;
    st.val_todo = VAL_IDLE;
    val_look();
    if (job.what == VAL_CHECK) {
        if (job.found == VAL_FOUND_NEWER)
            open_picker(PICK_VAL_UPDATE);
        else
            st.val_problem = job.found == VAL_UP_TO_DATE ? "You have the newest version."
                             : job.found == VAL_OFFLINE ? "Connect to Wi-Fi first."
                                                        : "Couldn't check. Try again later.";
    } else {
        st.val_problem = job.problem;
        if (!job.problem)
            open_picker(PICK_RESTART);
    }
}

static int picker_first(void) {
    int count = pick_count();
    int first = st.pick - PICK_ROWS / 2;
    if (first > count - PICK_ROWS)
        first = count - PICK_ROWS;
    return first < 0 ? 0 : first;
}

static int settings_update(unsigned pressed, const Touch *t) {
    if (st.val_todo) {
        val_work();
        return SETTINGS_STAY;
    }
    int count = st.picker ? pick_count() : page_rows();
    int *cursor = st.picker ? &st.pick : &st.row;
    int before = *cursor;

    if (t->tap) {
        if (st.picker) {
            int first = picker_first();
            if (!touch_in(t, 235, 52, 490, 432))
                pressed |= SCE_CTRL_CIRCLE;                     // tapped outside
            else if (touch_in(t, 540, 440, 140, 44))
                pressed |= SCE_CTRL_CIRCLE;
            for (int i = 0; i < PICK_ROWS && first + i < count; i++) {
                if (touch_in(t, 248, PICK_Y + i * PICK_ROW, 464, PICK_ROW)) {
                    *cursor = first + i;
                    pressed |= SCE_CTRL_CROSS;
                }
            }
        } else {
            if (touch_in(t, 180, 490, 150, 54))
                pressed |= SCE_CTRL_CIRCLE;
            for (int i = 0; i < LIST_ROWS && st.first + i < count; i++) {
                if (touch_in(t, 70, LIST_Y + i * LIST_ROW, 820, LIST_ROW)) {
                    *cursor = st.first + i;
                    pressed |= SCE_CTRL_CROSS;
                }
            }
        }
    }
    if (t->step_y)                      // dragging
        *cursor -= t->step_y;
    if (pressed & SCE_CTRL_UP)
        (*cursor)--;
    if (pressed & SCE_CTRL_DOWN)
        (*cursor)++;
    if (*cursor >= count)
        *cursor = count - 1;
    if (*cursor < 0)
        *cursor = 0;
    if (*cursor != before) {
        sound_play(&snd_move);
        if (st.picker == PICK_AVATAR)
            load_preview();
    }

    if (pressed & SCE_CTRL_CIRCLE) {
        sound_play(&snd_back);
        if (st.picker) {
            close_picker();
        } else if (st.section >= 0) {
            st.section = -1;
            st.row = st.section_row;
        } else {
            return SETTINGS_CLOSE;
        }
        return SETTINGS_STAY;
    }
    if (!(pressed & SCE_CTRL_CROSS))
        return SETTINGS_STAY;
    sound_play(&snd_enter);
    if (st.picker) {
        choose();
        close_picker();
    } else if (st.section < 0) {
        st.section_row = st.row;
        if (st.row == SEC_UPDATE)
            return SETTINGS_UPDATE;
        if (st.row == SEC_RESTART) {
            open_picker(PICK_RESTART);
        } else if (st.row == SEC_LANGUAGE) {            // only one thing in there: go straight to the list
            open_picker(PICK_LANGUAGE);
        } else {
            st.section = st.row;
            st.row = 0;
        }
    } else if (st.section == SEC_VITA) {
        return SETTINGS_VITA;               // st.row says which one
    } else if (st.section == SEC_PROFILE) {
        if (st.row == 0)
            return SETTINGS_EDIT_NAME;
        open_picker(PICK_AVATAR);
    } else if (st.section == SEC_LIBRARY) {
        st.val_problem = NULL;
        if (st.row == 0) {
            open_picker(PICK_LIMIT);
        } else if (st.row == 2) {
            if (!psp_direct && !psp_find_helper()) {
                st.val_problem = "Make one PSP game bubble with Adrenaline Bubble Manager first.";
            } else {
                psp_direct = !psp_direct;
                save_settings();
                psp_apply(1);
                load_favorites();
                load_hidden();
                load_kinds();
            }
        } else {
            category_tabs = !category_tabs;
            save_settings();
        }
    } else if (st.section == SEC_ARTWORK) {
        if (st.row == 1)
            return SETTINGS_EDIT_KEY;
        animations_on = !animations_on;
        save_settings();
    } else if (st.section == SEC_VAL) {
        if (st.row == 0) {
            if (st.val != VAL_NEWER)            // that would put an older one back
                open_picker(PICK_VAL_INSTALL);
        } else if (st.val == VAL_NONE) {
            // the rest are about something that isn't there yet
        } else if (st.row == 1) {
            open_picker(PICK_VAL_COVER);
        } else {
            open_picker(PICK_VAL_REMOVE);
        }
    } else {
        open_picker(PICK_WELCOME);
    }
    return SETTINGS_STAY;
}

static void right_text(int right, int y, unsigned color, int size, const char *s) {
    if (font)
        text(right - vita2d_font_text_width(font_for(size), size, s), y, color, size, s);
}

// Text broken between words so that no line is wider than `width`.
static void wrapped_text(int x, int y, int width, unsigned color, int size, const char *s) {
    char line[192] = "";
    while (font && *s) {
        int n = strcspn(s, " ");
        char longer[192];
        snprintf(longer, sizeof(longer), "%s%s%.*s", line, line[0] ? " " : "", n, s);
        if (line[0] && vita2d_font_text_width(font_for(size), size, longer) > width) {
            text(x, y, color, size, line);
            y += size + 5;
            snprintf(line, sizeof(line), "%.*s", n, s);
        } else {
            snprintf(line, sizeof(line), "%s", longer);
        }
        s += n;
        while (*s == ' ')
            s++;
    }
    text(x, y, color, size, line);
}

// A thin white frame with rounded corners, around whatever is selected.
static void draw_focus_box(float x, float y, float w, float h) {
    const float r = 10, t = 2;
    vita2d_draw_rectangle(x + r, y + t, w - 2 * r, h - 2 * t, RGBA8(255, 255, 255, 22));
    vita2d_draw_rectangle(x + t, y + r, r - t, h - 2 * r, RGBA8(255, 255, 255, 22));
    vita2d_draw_rectangle(x + w - r, y + r, r - t, h - 2 * r, RGBA8(255, 255, 255, 22));
    vita2d_draw_rectangle(x + r, y, w - 2 * r, t, WHITE);
    vita2d_draw_rectangle(x + r, y + h - t, w - 2 * r, t, WHITE);
    vita2d_draw_rectangle(x, y + r, t, h - 2 * r, WHITE);
    vita2d_draw_rectangle(x + w - t, y + r, t, h - 2 * r, WHITE);
    for (int step = 0; step <= 16; step++) {            // the four corners
        float a = step * 1.5708f / 16;
        float dx = r - (r - t / 2) * cosf(a), dy = r - (r - t / 2) * sinf(a);
        vita2d_draw_rectangle(x + dx - t / 2, y + dy - t / 2, t, t, WHITE);
        vita2d_draw_rectangle(x + w - dx - t / 2, y + dy - t / 2, t, t, WHITE);
        vita2d_draw_rectangle(x + dx - t / 2, y + h - dy - t / 2, t, t, WHITE);
        vita2d_draw_rectangle(x + w - dx - t / 2, y + h - dy - t / 2, t, t, WHITE);
    }
}

static unsigned grey_rows;      // a bit for each row that can't be used

static void settings_row_draw(int i, vita2d_texture *icon, const char *title, const char *sub, const char *value) {
    if (i < st.first || i >= st.first + LIST_ROWS)
        return;
    int y = LIST_Y + (i - st.first) * LIST_ROW;
    if (i == st.row)
        draw_focus_box(76, y + 2, 808, LIST_ROW - 3);
    int grey = grey_rows >> i & 1;
    unsigned color = grey ? RGBA8(255, 255, 255, 80) : WHITE;
    draw_scaled(icon, 93, y + 11, 32, 32, grey ? 80 : 255);
    text(148, y + 23, color, 20, title);
    text(148, y + 43, grey ? color : GREY, 14, sub);
    if (value)
        right_text(868, y + 33, color, 16, value);
    vita2d_draw_rectangle(87, y + LIST_ROW - 1, 786, 1, RGBA8(255, 255, 255, 25));
}

static void draw_picker(void) {
    int count = pick_count(), first = picker_first();
    vita2d_draw_rectangle(0, 0, 960, 544, RGBA8(0, 0, 0, 190));
    vita2d_draw_rectangle(235, 52, 490, 432, RGBA8(36, 39, 46, 255));
    text(260, 95, WHITE, 26, tr(st.picker == PICK_AVATAR ? "Avatar" : st.picker == PICK_WELCOME ? "Profile screen"
                                : st.picker == PICK_LIMIT ? "Games on the home screen"
                                : st.picker == PICK_RESTART ? "Restart the Vita?"
                                : st.picker == PICK_VAL_INSTALL ? (st.val == VAL_NONE ? "Install Auto Launcher?"
                                    : st.val == VAL_OTHER_VERSION ? "Update Auto Launcher?" : "Reinstall Auto Launcher?")
                                : st.picker == PICK_VAL_UPDATE ? "A new version is available."
                                : st.picker == PICK_VAL_WARN ? "Update your plugins!"
                                : st.picker == PICK_VAL_REMOVE ? "Remove Auto Launcher?"
                                : st.picker == PICK_VAL_COVER ? "Black cover" : "Language"));
    if (st.picker == PICK_AVATAR)
        draw_scaled(st.preview, 636, 66, 60, 60, 255);
    int chosen = st.picker == PICK_AVATAR ? current_avatar() : st.picker == PICK_WELCOME ? welcome_mode
                 : st.picker == PICK_LIMIT ? home_limit : st.picker == PICK_VAL_COVER ? st.val_cover : st.picker >= PICK_RESTART ? -1 : language;

    for (int i = 0; i < PICK_ROWS && first + i < count; i++) {
        int n = first + i, y = PICK_Y + i * PICK_ROW;
        if (n == st.pick) {
            vita2d_draw_rectangle(248, y, 464, 44, WHITE);
            vita2d_draw_rectangle(251, y + 3, 458, 38, RGBA8(36, 39, 46, 255));
        }
        char label[128];
        if (st.picker == PICK_AVATAR)
            snprintf(label, sizeof(label), "%s: %.*s", tr(avatar_is_own[n] ? "Yours" : "Built-in"),
                     (int)strlen(avatars[n]) - 4, avatars[n]);
        else
            snprintf(label, sizeof(label), "%s", st.picker == PICK_WELCOME ? tr(WELCOME_NAMES[n])
                     : st.picker == PICK_LIMIT ? tr(LIMIT_NAMES[n])
                     : st.picker == PICK_RESTART ? tr(RESTART_NAMES[n])
                     : st.picker == PICK_VAL_INSTALL ? tr(n ? val_verb() : "Cancel")
                     : st.picker == PICK_VAL_UPDATE ? tr(UPDATE_NAMES[n])
                     : st.picker == PICK_VAL_WARN ? tr(n ? "Update plugins now" : "Not now")
                     : st.picker == PICK_VAL_REMOVE ? tr(REMOVE_NAMES[n])
                     : st.picker == PICK_VAL_COVER ? tr(COVER_NAMES[n]) : language_name(n));
        text(262, y + 29, WHITE, 18, label);
        if (n == chosen) {                      // a tick
            for (int w = 0; w < 2; w++) {
                vita2d_draw_line(672, y + 22 + w, 677, y + 27 + w, WHITE);
                vita2d_draw_line(677, y + 27 + w, 687, y + 17 + w, WHITE);
            }
        }
    }
    if (st.picker == PICK_WELCOME)
        wrapped_text(262, PICK_Y + 3 * PICK_ROW + 34, 436, GREY, 17, tr(WELCOME_EXPLAIN[st.pick]));
    if (st.picker == PICK_VAL_WARN)
        wrapped_text(262, PICK_Y + 2 * PICK_ROW + 34, 436, GREY, 17,
                     tr("Your plugins don't match this version of PS5ita. Without updating you risk crashes and broken features. Restart your Vita afterwards."));
    if (count > PICK_ROWS) {
        char position[32];
        snprintf(position, sizeof(position), "%d-%d / %d", first + 1, first + PICK_ROWS, count);
        text(258, 466, GREY, 15, position);
    }
    draw_scaled(tex_btn_x, 400, 448, 24, 24, 255);
    text(432, 466, WHITE, 15, tr("Select"));
    draw_scaled(tex_btn_o, 560, 448, 24, 24, 255);
    text(592, 466, WHITE, 15, tr("Back"));
}

static void draw_settings(void) {
    static const char *sections[SEC_COUNT] = { "Profile", "Library", "Artwork", "User experience", "Language",
                                               "Vita apps", "PS5ita plugins", "Check for updates", "Restart" };
    // keep the cursor on screen
    if (st.row < st.first)
        st.first = st.row;
    if (st.row >= st.first + LIST_ROWS)
        st.first = st.row - LIST_ROWS + 1;
    if (st.first > page_rows() - LIST_ROWS)
        st.first = page_rows() > LIST_ROWS ? page_rows() - LIST_ROWS : 0;
    draw_scaled(tex_startup, 0, 0, 960, 544, 255);
    text(72, 37, GREY, 13, "PS5ITA");
    text(70, 79, WHITE, 31, tr(st.section < 0 ? "Settings" : sections[st.section]));
    vita2d_draw_rectangle(70, 96, 820, 1, RGBA8(255, 255, 255, 50));

    if (st.section < 0) {
        settings_row_draw(SEC_PROFILE, tex_sec[SEC_PROFILE], tr("Profile"), tr("Your name and avatar"), shown_name());
        settings_row_draw(SEC_LIBRARY, tex_sec[SEC_LIBRARY], tr("Library"), tr("Games on the home screen"),
                          tr(LIMIT_NAMES[home_limit]));
        settings_row_draw(SEC_ARTWORK, tex_sec[SEC_ARTWORK], tr("Artwork"), tr("Game covers and backgrounds"), "SteamGridDB");
        settings_row_draw(SEC_EXPERIENCE, tex_sec[SEC_EXPERIENCE], tr("User experience"), tr("Profile screen"), NULL);
        settings_row_draw(SEC_LANGUAGE, tex_sec[SEC_LANGUAGE], tr("Language"), tr("The language PS5ita uses."),
                          language_name(language));
        settings_row_draw(SEC_VITA, tex_settings, tr("Vita apps"), tr("Settings, browser, photos, music and more"), NULL);
        settings_row_draw(SEC_VAL, tex_sec[SEC_EXPERIENCE], "PS5ita plugins", tr("Start your Vita straight into PS5ita"),
                          tr(st.val == VAL_NONE ? "Not installed" : st.val == VAL_OTHER_VERSION ? "Update" : "Installed"));
        if (plugins_wrong && SEC_VAL >= st.first && SEC_VAL < st.first + LIST_ROWS && font)
            draw_disc(160 + vita2d_font_text_width(font_for(20), 20, "PS5ita plugins"),
                      LIST_Y + (SEC_VAL - st.first) * LIST_ROW + 17, 5, RGBA8(235, 70, 70, 255));
        // an update only replaces the program, so older installs may not have the icon
        settings_row_draw(SEC_UPDATE, tex_sec[SEC_UPDATE] ? tex_sec[SEC_UPDATE] : tex_settings, tr("Check for updates"), tr("Get the newest PS5ita"),
                          update_waiting() ? update_found : "v" APP_VERSION);
        if (update_waiting() && SEC_UPDATE >= st.first && SEC_UPDATE < st.first + LIST_ROWS && font)
            draw_disc(160 + vita2d_font_text_width(font_for(20), 20, tr("Check for updates")),
                      LIST_Y + (SEC_UPDATE - st.first) * LIST_ROW + 17, 5, RGBA8(235, 70, 70, 255));
        settings_row_draw(SEC_RESTART, profile.power, tr("Restart"), tr("Reboot your Vita"), NULL);
    } else if (st.section == SEC_VITA) {
        for (int i = 0; i < VITA_APP_COUNT; i++)
            settings_row_draw(i, tex_settings, tr(VITA_APPS[i].name), tr(VITA_APPS[i].about), NULL);
    } else if (st.section == SEC_PROFILE) {
        settings_row_draw(0, tex_sec[SEC_PROFILE], tr("Name"), tr("Shown on the profile screen"), shown_name());
        settings_row_draw(1, tex_sec[SEC_PROFILE], tr("Avatar"), tr("Your picture on the profile screen"), NULL);
        draw_scaled(profile.avatar, 826, LIST_Y + LIST_ROW + 5, 42, 42, 255);
    } else if (st.section == SEC_LIBRARY) {
        settings_row_draw(0, tex_sec[SEC_LIBRARY], tr("Games on the home screen"),
                          tr("The rest are in the Game Library"), tr(LIMIT_NAMES[home_limit]));
        settings_row_draw(1, tex_sec[SEC_LIBRARY], tr("Category tabs"), tr("Separate games, homebrew and PSP"),
                          tr(category_tabs ? "On" : "Off"));
        settings_row_draw(2, tex_sec[SEC_LIBRARY], tr("PSP games without bubbles"), tr("Every disc in your ISO folder"),
                          tr(psp_direct ? "On" : "Off"));
        if (st.val_problem)
            wrapped_text(93, LIST_Y + 3 * LIST_ROW + 36, 774, WHITE, 18, tr(st.val_problem));
    } else if (st.section == SEC_ARTWORK) {
        settings_row_draw(0, tex_sec[SEC_ARTWORK], tr("Animated covers"), tr("Moving covers for the game you're on"),
                          tr(animations_on ? "On" : "Off"));
        settings_row_draw(1, tex_sec[SEC_ARTWORK], tr("SteamGridDB key"), tr("Needed to download artwork"),
                          tr(artwork_has_key() ? "Added" : "Not set"));
    } else if (st.section == SEC_EXPERIENCE) {
        settings_row_draw(0, tex_sec[SEC_EXPERIENCE], tr("Profile screen"), tr("When to show it"),
                          tr(WELCOME_NAMES[welcome_mode]));
    }
    if (st.section == SEC_VAL) {
        int none = st.val == VAL_NONE;
        char version[48] = "";
        if (st.val_version[0])
            snprintf(version, sizeof(version), "%s %s", tr("Version"), st.val_version);
        grey_rows = none ? 2 | 4 : st.val == VAL_NEWER ? 1 : 0;
        settings_row_draw(0, tex_sec[SEC_EXPERIENCE], tr(val_verb()),
                          tr(none ? "Start your Vita straight into PS5ita"
                             : st.val == VAL_NEWER ? "A newer version is installed" : "PS5ita plugins"),
                          version);
        if (plugins_wrong && st.first == 0 && font)     // on the Update button
            draw_disc(160 + vita2d_font_text_width(font_for(20), 20, tr(val_verb())), LIST_Y + 17, 5,
                      RGBA8(235, 70, 70, 255));
        settings_row_draw(1, tex_sec[SEC_EXPERIENCE], tr("Black cover"), tr("Hide LiveArea between screens"),
                          tr(st.val_cover ? "On" : "Off"));
        settings_row_draw(2, tex_sec[SEC_EXPERIENCE], tr("Uninstall"), tr("Go back to LiveArea"), NULL);
        grey_rows = 0;
        if (st.val_todo) {
            text(93, 335, WHITE, 18, tr(st.val_todo == VAL_CHECK ? "Checking..."
                                        : st.val_todo == VAL_DOWNLOAD ? "Downloading. Keep your Vita on." : "Please wait..."));
            char percent[8];
            snprintf(percent, sizeof(percent), "%d%%", (int)(job.shown + 0.5f));
            right_text(867, 335, GREY, 16, percent);
            vita2d_draw_rectangle(93, 350, 774, 6, RGBA8(255, 255, 255, 45));
            vita2d_draw_rectangle(93, 350, 774 * job.shown / 100, 6, WHITE);
        } else if (st.val_problem)
            wrapped_text(93, 350, 774, WHITE, 18, tr(st.val_problem));
    }

    if (page_rows() > LIST_ROWS) {              // how far down the list
        int track = LIST_ROWS * LIST_ROW;
        vita2d_draw_rectangle(900, LIST_Y, 3, track, RGBA8(255, 255, 255, 30));
        vita2d_draw_rectangle(900, LIST_Y + track * st.first / page_rows(), 3, track * LIST_ROWS / page_rows(),
                              RGBA8(255, 255, 255, 180));
    }
    vita2d_draw_rectangle(70, 487, 820, 1, RGBA8(255, 255, 255, 50));
    draw_scaled(tex_btn_x, 73, 497, 32, 32, 255);
    text(113, 519, WHITE, 16, tr("Select"));
    draw_scaled(tex_btn_o, 205, 497, 32, 32, 255);
    text(245, 519, WHITE, 16, tr("Back"));
    if (st.picker)
        draw_picker();
}

// ---------------------------------------------------------------- the plugin question
// Asked where you are, not in Settings: the same question and the same installing.

static int plugin_ask;

static void ask_plugins(void) {
    val_look();
    st.val_problem = NULL;
    open_picker(PICK_VAL_WARN);
    plugin_ask = 1;
}

static void plugins_input(unsigned pressed, const Touch *t) {
    if (st.val_todo || st.picker) {
        settings_update(pressed, t);        // the question, then installing, then "restart?"
    } else if (!st.val_problem || (pressed & (SCE_CTRL_CROSS | SCE_CTRL_CIRCLE)) || t->tap) {
        plugin_ask = 0;
        st.val_problem = NULL;
        notes_load();                       // its line goes once they are right
    }
}

static void draw_plugins(void) {
    if (st.picker && !st.val_todo) {
        draw_picker();
        return;
    }
    vita2d_draw_rectangle(0, 0, 960, 544, RGBA8(0, 0, 0, 190));
    vita2d_draw_rectangle(235, 160, 490, 224, RGBA8(36, 39, 46, 255));
    text(265, 208, WHITE, 26, "PS5ita plugins");
    if (st.val_todo) {
        text(265, 264, WHITE, 19, tr("Please wait..."));
        vita2d_draw_rectangle(265, 292, 430, 10, RGBA8(255, 255, 255, 45));
        vita2d_draw_rectangle(265, 292, 430 * job.shown / 100, 10, WHITE);
    } else if (st.val_problem) {
        wrapped_text(265, 264, 430, WHITE, 19, tr(st.val_problem));
        hint_line(265, 356, WHITE, 18, tr("O: back"), tex_btn_o, NULL);
    }
}

// ---------------------------------------------------------------- updates

static int update_open;

#define NEWS_LINES 80
static struct {
    char from[2048];                 // the text these lines were made from
    char line[NEWS_LINES][128];
    char head[NEWS_LINES];
    int count, top, rows;
} news;

static void news_add(const char *s, int head) {
    if (news.count >= NEWS_LINES)
        return;
    news.head[news.count] = head;
    snprintf(news.line[news.count++], sizeof(news.line[0]), "%s", s);
}

static void news_wrap(int width) {
    if (!font || strcmp(news.from, update_notes()) == 0)
        return;
    snprintf(news.from, sizeof(news.from), "%s", update_notes());
    news.count = news.top = 0;
    for (const char *s = news.from; *s;) {
        int head = *s == 1;
        s += head;
        const char *end = s + strcspn(s, "\n");
        char line[128] = "";
        while (s < end) {
            int n = strcspn(s, " \n");
            char longer[128];
            snprintf(longer, sizeof(longer), "%s%s%.*s", line, line[0] ? " " : "", n, s);
            if (line[0] && vita2d_font_text_width(font_for(18), 18, longer) > width) {
                news_add(line, head);
                snprintf(line, sizeof(line), "%.*s", n, s);
            } else {
                snprintf(line, sizeof(line), "%s", longer);
            }
            s += n;
            while (*s == ' ')
                s++;
        }
        news_add(line, head);
        s = *end ? end + 1 : end;
    }
}

static void news_scroll(int by) {
    int most = news.count - news.rows;
    int top = news.top + by;
    top = top > most ? most : top;
    top = top < 0 ? 0 : top;
    if (top != news.top)
        sound_play(&snd_move);
    news.top = top;
}

static void draw_news(int x, int y, int width, int rows) {
    news_wrap(width - 20);
    news.rows = rows;
    for (int i = 0; i < rows && news.top + i < news.count; i++) {
        int k = news.top + i;
        text(x, y + i * 25, news.head[k] ? WHITE : GREY, news.head[k] ? 19 : 18, news.line[k]);
    }
    if (news.count > rows) {                    // there is more: a bar to show where you are
        float h = rows * 25.0f;
        vita2d_draw_rectangle(x + width - 4, y - 18, 4, h, RGBA8(255, 255, 255, 35));
        vita2d_draw_rectangle(x + width - 4, y - 18 + h * news.top / news.count, 4, h * rows / news.count, GREY);
    }
}

static void load_update_note(void) {
    int size = 0;
    char *data = read_file(UPDATE_NOTE, &size);
    char text[64];
    if (data) {
        snprintf(text, sizeof(text), "%.*s", size, data);
        sscanf(text, "%lld %23s", &update_checked, update_found);
    }
    free(data);
}

static void save_update_note(void) {
    sceIoMkdir(DATA_DIR, 0777);
    SceUID fd = sceIoOpen(UPDATE_NOTE, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0)
        return;
    char text[64];
    int n = snprintf(text, sizeof(text), "%lld %s\n", update_checked, update_found);
    sceIoWrite(fd, text, n);
    sceIoClose(fd);
}

// Every frame. Looks when it is due, a little after starting, and notes what any look finds
// (the ones from Settings too). Without Wi-Fi it tries again a minute later.
static void auto_update(SceUInt64 now) {
    static SceUInt64 next_try;
    static int was = -1, ours;
    int state = update_state();
    if (!next_try)
        next_try = now + 8000000;
    if (was == UPDATE_CHECKING && state != UPDATE_CHECKING) {
        if (state == UPDATE_CURRENT || state == UPDATE_AVAILABLE || state == UPDATE_NONE_PUBLISHED) {
            update_checked = (long long)time(NULL);
            snprintf(update_found, sizeof(update_found), "%s", state == UPDATE_AVAILABLE ? update_version() : "");
            save_update_note();
            if (ours && !update_open && update_waiting())
                update_pop = 1;
            notes_load();
        }
        ours = 0;
    }
    was = state;
    if (!update_every || update_open || ours || repair_pop || repairing || now < next_try || state == UPDATE_INSTALLING || state == UPDATE_READY)
        return;
    next_try = now + 60000000;
    long long past = (long long)time(NULL) - update_checked;
    if (past >= 0 && past < EVERY_DAYS[update_every] * 86400LL)
        return;
    ours = 1;
    update_check();
    was = UPDATE_CHECKING;
}

// Closes PS5ita after an update. With a new enough plugin it comes back by itself; without,
// the new one runs the next time it is opened.
static void close_updated(void) {
    if (plugin_version >= VALCOVER_HAS_REOPEN) {
        sceIoMkdir("ux0:data/VitaAutoLauncher", 0777);
        SceUID note = sceIoOpen(REOPEN_NOTE, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
        if (note >= 0) {
            sceIoClose(note);
            valCoverBoot(5000);             // the logo, not LiveArea, on the way
            sceKernelDelayThread(100000);
        }
    }
    ps_button_release();
    sceKernelExitProcess(0);
}

static void update_input(unsigned pressed, const Touch *t) {
    int state = update_state();
    int big = state == UPDATE_AVAILABLE, top = big ? 40 : 140, row = top + (big ? 402 : 222);
    int left = big ? 170 : 235, width = big ? 620 : 490, height = big ? 464 : 280;
    if (t->tap) {
        if (touch_in(t, left, row - 30, width, 40))
            pressed |= SCE_CTRL_RIGHT;                  // the "how often" row
        else if (!touch_in(t, left, top, width, height))
            pressed |= SCE_CTRL_CIRCLE;
        else if (!big || t->y > row + 10)               // not while reading the notes
            pressed |= SCE_CTRL_CROSS;
    }
    if (big) {
        if (pressed & SCE_CTRL_UP)
            news_scroll(-1);
        if (pressed & SCE_CTRL_DOWN)
            news_scroll(1);
        if (t->step_y)
            news_scroll(-t->step_y);
    }
    if (state == UPDATE_INSTALLING)
        return;                             // let it finish
    if (pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT)) {
        update_every = (update_every + ((pressed & SCE_CTRL_RIGHT) ? 1 : EVERY_CHOICES - 1)) % EVERY_CHOICES;
        save_settings();
        sound_play(&snd_move);
    }
    if (pressed & SCE_CTRL_CIRCLE) {
        if (state != UPDATE_READY) {
            update_open = 0;
            sound_play(&snd_back);
        }
    }
    if (!(pressed & SCE_CTRL_CROSS))
        return;
    sound_play(&snd_enter);
    if (state == UPDATE_AVAILABLE)
        update_install();
    else if (state == UPDATE_READY)
        close_updated();
    else if ((state == UPDATE_FAILED || state == UPDATE_OFFLINE) && repairing)
        update_repair();
    else if (state == UPDATE_FAILED || state == UPDATE_OFFLINE)
        update_check();
    else if (state != UPDATE_CHECKING)
        update_open = 0;
}

static void draw_update(void) {
    int state = update_state();
    vita2d_draw_rectangle(0, 0, 960, 544, RGBA8(0, 0, 0, 190));
    int big = state == UPDATE_AVAILABLE, top = big ? 40 : 140, row = top + (big ? 402 : 222);
    int x = big ? 200 : 265, wide = big ? 560 : 430;
    vita2d_draw_rectangle(x - 30, top, wide + 60, big ? 464 : 280, RGBA8(36, 39, 46, 255));
    text(x, top + 48, WHITE, 26, tr("Check for updates"));
    char line[96] = "";
    const char *says = "Checking...", *keys = "O: back";
    vita2d_texture *first = tex_btn_o, *second = NULL;
    if (state == UPDATE_CURRENT) {
        says = "You have the newest version.";
    } else if (state == UPDATE_NONE_PUBLISHED) {
        says = "No updates have been published yet.";
    } else if (state == UPDATE_AVAILABLE) {
        snprintf(line, sizeof(line), "%s  >  %s", "v" APP_VERSION, update_version());
        says = "A new version is available.";
        keys = "X: install     O: back";
        first = tex_btn_x, second = tex_btn_o;
    } else if (state == UPDATE_INSTALLING) {
        says = "Downloading. Keep your Vita on.";
        keys = "";
    } else if (state == UPDATE_READY) {
        says = "Installed.";
        keys = plugin_version >= VALCOVER_HAS_REOPEN ? "X: restart PS5ita" : "X: close PS5ita";
        first = tex_btn_x;
    } else if (state == UPDATE_OFFLINE) {
        says = "Connect to Wi-Fi first.";
        keys = "X: try again     O: back";
        first = tex_btn_x, second = tex_btn_o;
    } else if (state == UPDATE_FAILED) {
        says = "That didn't work. Nothing was changed.";
        keys = "X: try again     O: back";
        first = tex_btn_x, second = tex_btn_o;
    }
    wrapped_text(x, top + (big ? 84 : 104), wide, WHITE, 21, tr(says));
    if (line[0])
        text(x, top + 116, GREY, 21, line);
    if (big)
        draw_news(x, top + 154, wide, 9);
    if (state == UPDATE_INSTALLING) {
        int done = update_percent();
        vita2d_draw_rectangle(265, 292, 430, 10, RGBA8(255, 255, 255, 45));
        vita2d_draw_rectangle(265, 292, 430 * done / 100, 10, WHITE);
        snprintf(line, sizeof(line), "%d%%", done);
        right_text(695, 332, GREY, 18, line);
    }
    if (state != UPDATE_INSTALLING) {
        vita2d_draw_rectangle(x, row - 32, wide, 1, RGBA8(255, 255, 255, 45));
        text(x, row, WHITE, 19, tr("Check automatically"));
        char choice[64];
        snprintf(choice, sizeof(choice), "<  %s  >", tr(EVERY_NAMES[update_every]));
        right_text(x + wide, row, GREY, 19, choice);
    }
    hint_line(x, row + 40, GREY, 18, tr(keys), first, second);
}

// The pop-up on the home screen. "Hide" leaves it to the notification center.
static void draw_update_pop(void) {
    vita2d_draw_rectangle(0, 0, 960, 544, RGBA8(0, 0, 0, 170));
    vita2d_draw_rectangle(170, 60, 620, 424, RGBA8(36, 39, 46, 255));
    text(200, 108, WHITE, 24, tr("A new version is available."));
    char line[64];
    snprintf(line, sizeof(line), "%s  >  %s", "v" APP_VERSION, update_found);
    text(200, 142, GREY, 21, line);
    draw_news(200, 186, 560, 9);
    text(200, 428, GREY, 17, tr("Hidden, it waits in your notifications."));
    hint_line(200, 462, WHITE, 18, tr("X: update     O: hide"), tex_btn_x, tex_btn_o);
}

// After an update by an older updater: the new files are still to be fetched.
static void draw_repair_pop(void) {
    vita2d_draw_rectangle(0, 0, 960, 544, RGBA8(0, 0, 0, 170));
    vita2d_draw_rectangle(230, 160, 500, 224, RGBA8(36, 39, 46, 255));
    text(260, 208, WHITE, 24, tr("Finish updating"));
    wrapped_text(260, 250, 440, GREY, 19, tr("A few new files are still to be downloaded."));
    hint_line(260, 356, WHITE, 18, tr("X: download     O: later"), tex_btn_x, tex_btn_o);
}

// ---------------------------------------------------------------- notification center

#define NOTE_ROWS  5
#define NOTE_Y     104
#define NOTE_H     78

// Cuts a line short, with dots, so that it fits.
static void fitted_text(int x, int y, unsigned color, int size, int room, const char *s) {
    if (!font)
        return;
    char line[200];
    snprintf(line, sizeof(line), "%s", s);
    if (vita2d_font_text_width(font_for(size), size, line) > room) {
        size_t n = strlen(line);
        if (n > sizeof(line) - 4)
            n = sizeof(line) - 4;
        do {
            do {
                n--;
            } while (n && ((unsigned char)line[n] & 0xC0) == 0x80);      // not inside a letter
            strcpy(line + n, "...");
        } while (n && vita2d_font_text_width(font_for(size), size, line) > room);
    }
    text(x, y, color, size, line);
}

// The Vita stores UTC; show it as your own clock would.
static void note_when(const char *utc, char *out, size_t room) {
    int year, month, day, hour, minute;
    out[0] = 0;
    if (sscanf(utc, "%d-%d-%d %d:%d", &year, &month, &day, &hour, &minute) != 5)
        return;
    SceDateTime t;
    memset(&t, 0, sizeof(t));
    t.year = year;
    t.month = month;
    t.day = day;
    t.hour = hour;
    t.minute = minute;
    SceRtcTick tick, local;
    if (sceRtcGetTick(&t, &tick) >= 0 && sceRtcConvertUtcToLocalTime(&tick, &local) >= 0)
        sceRtcSetTick(&t, &local);
    snprintf(out, room, "%d/%d  %02d:%02d", t.day, t.month, t.hour, t.minute);
}

static const char *note_sender(const Notif *n) {
    if (n->title[0])
        return n->title;
    for (int i = 0; i < game_count; i++)
        if (strcmp(games[i].id, n->app) == 0)
            return games[i].title;
    return strncmp(n->app, "NPXS", 4) == 0 ? "PS Vita" : n->app;
}

// Where opening it leads: a place (its own address), an installed app, or nowhere.
static const char *note_uri(const Notif *n) {
    static const struct { const char *app, *uri; } VITA[] = {
        { "NPXS10008", "pstc:" }, { "NPXS10014", "psnmsg:" }, { "NPXS10004", "photo:" },
        { "NPXS10009", "music:" }, { "NPXS10015", "settings_dlg:" },
    };
    if (strchr(n->open_uri, ':'))
        return n->open_uri;
    const char *app = n->open_app[0] ? n->open_app : n->app;
    for (int i = 0; i < (int)(sizeof(VITA) / sizeof(VITA[0])); i++)
        if (strcmp(app, VITA[i].app) == 0)
            return VITA[i].uri;
    return NULL;
}

static int note_game(const Notif *n) {
    const char *app = n->open_app[0] ? n->open_app : n->app;
    for (int i = 0; i < game_count; i++)
        if (!games[i].is_store && !games[i].deleted && strcmp(games[i].id, app) == 0)
            return i;
    return -1;
}

static int note_opens(const Notif *n) {
    return strcmp(n->app, UPDATE_APP) == 0 || strcmp(n->app, PLUGINS_APP) == 0 || note_uri(n) || note_game(n) >= 0;
}

#define FOOT_KEYS 4
static const int FOOT_X[FOOT_KEYS + 1] = { 70, 250, 430, 690, 890 };
static const char *FOOT_NAMES[FOOT_KEYS] = { "X: open", "Square: clear", "Triangle: clear all", "O: back" };

// Returns 1 when it should close, 2 to open the selected one.
static int center_input(unsigned pressed, const Touch *t) {
    int before = center.sel;
    if (pressed & SCE_CTRL_UP)
        center.sel--;
    if (pressed & SCE_CTRL_DOWN)
        center.sel++;
    center.sel -= t->step_y;
    if (t->tap && t->y >= NOTE_Y && t->y < NOTE_Y + NOTE_ROWS * NOTE_H)
        center.sel = center.first + (t->y - NOTE_Y) / NOTE_H;
    if (center.sel >= note_count)
        center.sel = note_count - 1;
    if (center.sel < 0)
        center.sel = 0;
    if (center.sel < center.first)
        center.first = center.sel;
    if (center.sel >= center.first + NOTE_ROWS)
        center.first = center.sel - NOTE_ROWS + 1;
    if (center.sel != before)
        sound_play(&snd_move);
    if (t->tap && t->y > 495)                       // the names of the buttons can be tapped
        for (int i = 0; i < FOOT_KEYS; i++)
            if (t->x >= FOOT_X[i] - 20 && t->x < FOOT_X[i + 1] - 20)
                pressed |= i == 0 ? SCE_CTRL_CROSS : i == 1 ? SCE_CTRL_SQUARE : i == 2 ? SCE_CTRL_TRIANGLE
                                                                                       : SCE_CTRL_CIRCLE;
    // a second tap on the selected row opens it
    int again = t->tap && t->y >= NOTE_Y && t->y < NOTE_Y + NOTE_ROWS * NOTE_H && center.sel == before;
    if (note_count && ((pressed & SCE_CTRL_SQUARE) || (pressed & SCE_CTRL_TRIANGLE))) {
        if (pressed & SCE_CTRL_TRIANGLE)
            notes_clear(0, note_count);
        else
            notes_clear(center.sel, 1);
        if (center.sel >= note_count)
            center.sel = note_count ? note_count - 1 : 0;
        if (center.first > center.sel)
            center.first = center.sel;
        sound_play(&snd_enter);
        return 0;
    }
    if (((pressed & SCE_CTRL_CROSS) || again) && center.sel < note_count && note_opens(&notes[center.sel]))
        return 2;
    return (pressed & SCE_CTRL_CIRCLE) || (t->tap && t->y < 90);
}

static void draw_center(void) {
    vita2d_draw_rectangle(0, 0, 960, 544, RGBA8(20, 22, 28, 255));
    text(70, 62, WHITE, 28, tr("Notifications"));
    vita2d_draw_rectangle(70, 90, 820, 1, RGBA8(255, 255, 255, 50));
    if (!note_count)
        centred_text(280, GREY, 22, tr("No notifications"));
    for (int i = center.first; i < note_count && i < center.first + NOTE_ROWS; i++) {
        const Notif *n = &notes[i];
        int y = NOTE_Y + (i - center.first) * NOTE_H;
        if (i == center.sel)
            vita2d_draw_rectangle(70, y, 820, NOTE_H - 6, RGBA8(255, 255, 255, 30));
        if (strcmp(n->time, center.new_since) > 0)
            draw_disc(84, y + 24, 5, RGBA8(235, 70, 70, 255));
        char when[24];
        note_when(n->time, when, sizeof(when));
        if (font)
            text(876 - vita2d_font_text_width(font_for(17), 17, when), y + 30, GREY, 17, when);
        fitted_text(100, y + 31, WHITE, 21, 620, note_sender(n));
        fitted_text(100, y + 59, GREY, 18, 760, n->text);
    }
    vita2d_draw_rectangle(70, 497, 820, 1, RGBA8(255, 255, 255, 50));
    for (int i = 0; i < FOOT_KEYS; i++) {
        int off = i < 3 && (!note_count || (i == 0 && !note_opens(&notes[center.sel])));
        vita2d_texture *icons[FOOT_KEYS] = { tex_btn_x, tex_btn_square, tex_btn_triangle, tex_btn_o };
        hint_line(FOOT_X[i], 524, off ? RGBA8(255, 255, 255, 60) : GREY, 18, tr(FOOT_NAMES[i]), icons[i], NULL);
    }
}

#include "panels.h"

// ---------------------------------------------------------------- options menu

#define MENU_ROWS 6          // the usual most; one more with category tabs on
#define MENU_H    432        // how tall it is with that many
#define MENU_STEP 63

enum { ACT_PLAY, ACT_FAVORITE, ACT_HIDE, ACT_ARTWORK, ACT_DELETE, ACT_MOVE, ACT_CLOSE };

// higher up when it has the extra row, to fit on the screen
static int menu_y(int rows) {
    return rows > MENU_ROWS ? 24 : 102;
}

static int menu_confirm;             // the menu is asking "delete this?"
static const char *menu_note;        // what to say there instead of the warning
static int menu_top;                 // where the menu starts

static void draw_menu_row(int slot, int on, const char *label) {
    int y = menu_top + 28 + slot * MENU_STEP;
    if (on)
        draw_scaled(tex_menu_sel, 364, y, 387, 59, 255);
    text(396, y + 37, on ? WHITE : GREY, 21, tr(label));
}

static int is_open(const char *id);

static int menu_no_hide;             // opened in a category tab: hiding is about the home row

// What the menu offers for this game. "Move to ..." is there with category tabs on, and
// "Close game" only when the game is open.
static int menu_list(const Game *g, int *acts) {
    int n = 0;
    for (int a = ACT_PLAY; a <= ACT_DELETE; a++)
        if ((a != ACT_HIDE || !menu_no_hide) && (a != ACT_DELETE || !g->iso[0]))
            acts[n++] = a;
    if (category_tabs && !g->is_store)
        acts[n++] = ACT_MOVE;
    if (is_open(g->id))
        acts[n++] = ACT_CLOSE;
    return n;
}

static int menu_rows(const Game *g) {
    int acts[ACT_CLOSE + 1];
    return menu_list(g, acts);
}

// A PSP game goes between PSP and Games. Anything else between Games and Homebrew.
static int next_kind(const Game *g) {
    if (g->usual_kind == KIND_PSP)
        return g->kind == KIND_PSP ? KIND_GAME : KIND_PSP;
    return g->kind == KIND_GAME ? KIND_HOMEBREW : KIND_GAME;
}

static void draw_menu(const Game *g, int row) {
    static const char *move_to[] = { "Move to Games", "Move to Homebrew", "Move to PSP" };
    const char *labels[] = { "Play", g->favorite ? "Remove from favorites" : "Add to favorites",
                             g->hidden ? "Show on home" : "Hide from home",
                             "Download artwork", "Delete", move_to[next_kind(g)], "Close game" };
    int acts[ACT_CLOSE + 1];
    int rows = menu_list(g, acts);
    menu_top = menu_y(rows);
    vita2d_draw_rectangle(0, 0, 960, 544, RGBA8(0, 0, 0, 120));
    draw_scaled(tex_menu, 364, menu_top, 387, MENU_H - (MENU_ROWS - rows) * MENU_STEP, 255);
    if (menu_confirm) {
        char name[40];
        snprintf(name, sizeof(name), strlen(g->title) > 28 ? "%.28s..." : "%s", g->title);
        text(396, menu_top + 62, WHITE, 22, name);
        text(396, menu_top + 106, GREY, 17, tr(menu_note ? menu_note : "Delete it from your Vita?"));
        draw_menu_row(2, row == 0, "Cancel");
        draw_menu_row(3, row == 1, "Delete");
        return;
    }
    for (int i = 0; i < rows; i++)
        draw_menu_row(i, i == row, labels[acts[i]]);
}

// Removes an installed app the way VitaShell does. Returns 0 when it is gone.
static int delete_app(const char *id) {
    uint32_t opt[0x100] = { 0 };
    opt[1] = (uint32_t)&opt[0];
    uint32_t paf_args[] = { 0x400000, 0xEA60, 0x40000, 0, 0 };
    sceSysmoduleLoadModuleInternalWithArg(SCE_SYSMODULE_INTERNAL_PAF, sizeof(paf_args), paf_args, (void *)opt);
    int result = sceSysmoduleLoadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
    if (result < 0)
        return result;
    result = scePromoterUtilityInit();
    if (result >= 0) {
        result = scePromoterUtilityDeletePkg(id);
        int busy = 1;
        for (int i = 0; result >= 0 && busy && i < 600; i++) {     // a minute at most
            if (scePromoterUtilityGetState(&busy) < 0)
                break;
            sceKernelDelayThread(100000);
        }
        scePromoterUtilityExit();
    }
    sceSysmoduleUnloadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);

    char path[64];
    snprintf(path, sizeof(path), "ux0:app/%s/eboot.bin", id);
    SceIoStat st;
    return sceIoGetstat(path, &st) >= 0 ? -1 : result < 0 ? result : 0;
}

// ---------------------------------------------------------------- search

#define KEY_COLS     6
#define KEY_ROWS     7           // six rows of letters and digits, then Space and Delete
#define RESULT_ROWS  7

static const char KEYS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

static struct {
    int open;
    int naming;              // the keyboard is typing your name (1) or the SteamGridDB key (2)
    int row, col;            // key under the cursor
    int in_results, result;  // or the highlighted result
    char query[48];
    int hits[MAX_GAMES];     // matching games, as indexes into games[]
    int hit_count;
} search;

static int title_matches(const char *title, const char *query) {
    size_t n = strlen(query);
    if (!n)
        return 1;
    for (; *title; title++)
        if (strncasecmp(title, query, n) == 0)
            return 1;
    return 0;
}

static void search_filter(void) {
    search.hit_count = 0;
    for (int i = 0; i < game_count && !search.naming; i++)
        if (!games[i].is_store && !games[i].deleted && title_matches(games[i].title, search.query))
            search.hits[search.hit_count++] = i;
    search.result = 0;
}

static void search_open(void) {
    memset(&search, 0, sizeof(search));
    search.open = 1;
    search_filter();
}

static void name_open(const char *name) {
    memset(&search, 0, sizeof(search));
    search.open = 1;
    search.naming = 1;
    snprintf(search.query, sizeof(search.query), "%.*s", (int)sizeof(search.query) - 1, name);
}

static void key_open(void) {
    memset(&search, 0, sizeof(search));
    search.open = 1;
    search.naming = 2;          // starts empty: the saved key is never shown
}

static void search_delete(void) {
    size_t n = strlen(search.query);
    if (n) {
        search.query[n - 1] = 0;
        search_filter();
        sound_play(&snd_back);
    }
}

static void search_type(char c) {
    size_t n = strlen(search.query);
    if (search.naming == 2 && c == ' ')
        return;                             // keys have no spaces
    if (n + 1 < (search.naming == 2 ? sizeof(search.query) : 24)) {
        if (search.naming == 2 && c >= 'A' && c <= 'Z')
            c += 'a' - 'A';                 // keys are in small letters
        else if (search.naming == 1 && n && search.query[n - 1] != ' ' && c >= 'A' && c <= 'Z')
            c += 'a' - 'A';                 // names get a capital only at the start of a word
        search.query[n] = c;
        search.query[n + 1] = 0;
        search_filter();
        sound_play(&snd_move);
    }
}

// Returns the game to start, or -1.
static int search_input(unsigned pressed) {
    if (pressed & SCE_CTRL_CIRCLE) {
        search.open = 0;
        sound_play(&snd_back);
        return -1;
    }
    if (pressed & SCE_CTRL_SQUARE)
        search_delete();
    if (pressed & SCE_CTRL_TRIANGLE)
        search_type(' ');

    if (search.in_results) {
        if ((pressed & SCE_CTRL_UP) && search.result > 0) {
            search.result--;
            sound_play(&snd_move);
        }
        if ((pressed & SCE_CTRL_DOWN) && search.result < search.hit_count - 1) {
            search.result++;
            sound_play(&snd_move);
        }
        if (pressed & SCE_CTRL_LEFT) {
            search.in_results = 0;
            sound_play(&snd_move);
        }
        if ((pressed & SCE_CTRL_CROSS) && search.result < search.hit_count) {
            search.open = 0;
            return search.hits[search.result];
        }
        if (!search.hit_count)
            search.in_results = 0;
        return -1;
    }

    int last_row = search.row == KEY_ROWS - 1;
    int moved = 0;
    if ((pressed & SCE_CTRL_UP) && search.row > 0) {
        search.row--;
        moved = 1;
    }
    if ((pressed & SCE_CTRL_DOWN) && search.row < KEY_ROWS - 1) {
        search.row++;
        moved = 1;
    }
    if ((pressed & SCE_CTRL_LEFT) && search.col > 0) {
        search.col = last_row ? 0 : search.col - 1;     // the bottom keys are three columns wide
        moved = 1;
    }
    if (pressed & SCE_CTRL_RIGHT) {
        if (last_row ? search.col < 3 : search.col < KEY_COLS - 1) {
            search.col = last_row ? 3 : search.col + 1;
            moved = 1;
        } else if (search.hit_count) {                  // off the right edge: into the results
            search.in_results = 1;
            moved = 1;
        }
    }
    if (moved)
        sound_play(&snd_move);
    if (pressed & SCE_CTRL_CROSS) {
        if (search.row < KEY_ROWS - 1)
            search_type(KEYS[search.row * KEY_COLS + search.col]);
        else if (search.col < 3)
            search_type(' ');
        else
            search_delete();
    }
    return -1;
}

// Moves the cursor to whatever was tapped and returns the button that tap stands for.
static unsigned search_touch(const Touch *t) {
    int first = search.result >= RESULT_ROWS ? search.result - RESULT_ROWS + 1 : 0;
    if (t->step_y && t->x >= 500) {                 // swipe through the results
        search.result -= t->step_y;
        if (search.result >= search.hit_count)
            search.result = search.hit_count - 1;
        if (search.result < 0)
            search.result = 0;
        search.in_results = search.hit_count > 0;
    }
    if (!t->tap)
        return 0;
    if (touch_in(t, 60, 505, 400, 39))              // the hint line: back
        return SCE_CTRL_CIRCLE;
    for (int r = 0; r < KEY_ROWS - 1; r++) {
        for (int c = 0; c < KEY_COLS; c++) {
            if (touch_in(t, 60 + c * 68, 140 + r * 52, 68, 52)) {
                search.row = r;
                search.col = c;
                search.in_results = 0;
                return SCE_CTRL_CROSS;
            }
        }
    }
    if (touch_in(t, 60, 452, 402, 50)) {            // Space, Delete
        search.row = KEY_ROWS - 1;
        search.col = t->x < 261 ? 0 : 3;
        search.in_results = 0;
        return SCE_CTRL_CROSS;
    }
    for (int i = 0; i < RESULT_ROWS && first + i < search.hit_count; i++) {
        if (touch_in(t, 512, 70 + i * 62, 420, 62)) {
            search.in_results = 1;
            search.result = first + i;
            return SCE_CTRL_CROSS;
        }
    }
    return 0;
}

static void draw_key(int x, int y, int w, int on, const char *label) {
    vita2d_draw_rectangle(x, y, w, 46, on ? WHITE : RGBA8(255, 255, 255, 28));
    if (font)
        text(x + (w - vita2d_font_text_width(font_for(21), 21, label)) / 2, y + 31,
             on ? RGBA8(20, 22, 30, 255) : WHITE, 21, label);
}

static void draw_search(void) {
    draw_scaled(tex_startup, 0, 0, 960, 544, 255);
    text(60, 52, WHITE, 30, tr(search.naming == 2 ? "SteamGridDB key" : search.naming ? "Your name" : "Search"));
    vita2d_draw_rectangle(60, 74, 402, 50, RGBA8(0, 0, 0, 120));
    if (search.query[0])
        text(76, search.naming == 2 ? 106 : 108, WHITE, search.naming == 2 ? 18 : 24, search.query);
    else
        text(76, 108, GREY, 21, tr(search.naming == 2 ? "Type your key" : search.naming ? "Type your name"
                                                                         : "Type a game's name"));

    for (int r = 0; r < KEY_ROWS - 1; r++) {
        for (int c = 0; c < KEY_COLS; c++) {
            char label[2] = { KEYS[r * KEY_COLS + c], 0 };
            draw_key(60 + c * 68, 140 + r * 52, 62, !search.in_results && search.row == r && search.col == c, label);
        }
    }
    int bottom = !search.in_results && search.row == KEY_ROWS - 1;
    draw_key(60, 452, 198, bottom && search.col < 3, tr("Space"));
    draw_key(264, 452, 198, bottom && search.col >= 3, tr("Delete"));
    char hint[160];
    snprintf(hint, sizeof(hint), "%s     %s", tr("Square: delete     Triangle: space"),
             tr(search.naming ? "O: done" : "O: back"));
    vita2d_texture *icons[3] = { tex_btn_square, tex_btn_triangle, tex_btn_o };
    hint_parts(60, 530, GREY, 17, hint, icons, 3, 1);

    if (search.naming == 2) {               // where to find it, and how far along you are
        char typed[24];
        snprintf(typed, sizeof(typed), "%d / 32", (int)strlen(search.query));
        text(520, 108, WHITE, 24, typed);
        wrapped_text(520, 160, 380, GREY, 18, tr("Get your free key at steamgriddb.com: sign in, open Preferences, then API."));
        wrapped_text(520, 260, 380, GREY, 18, tr("Press O when you're done. Leave it empty to keep your old key."));
    }
    if (search.naming)
        return;
    if (!search.hit_count) {
        text(520, 108, GREY, 21, tr("No games match"));
        return;
    }
    int first = search.result >= RESULT_ROWS ? search.result - RESULT_ROWS + 1 : 0;
    for (int i = 0; i < RESULT_ROWS && first + i < search.hit_count; i++) {
        Game *g = &games[search.hits[first + i]];
        int y = 74 + i * 62;
        if (search.in_results && first + i == search.result)
            vita2d_draw_rectangle(512, y - 4, 420, 60, RGBA8(255, 255, 255, 45));
        if (g->cover)
            draw_scaled(g->cover, 520, y, 52, 52, 255);
        else
            vita2d_draw_rectangle(520, y, 52, 52, RGBA8(58, 62, 74, 255));
        vita2d_set_clip_rectangle(584, y, 924, y + 52);
        vita2d_enable_clipping();
        text(586, y + 34, WHITE, 21, g->title);
        vita2d_disable_clipping();
    }
}

// ---------------------------------------------------------------- main

// ---------------------------------------------------------------- game library

#define GRID_COLS   4
#define GRID_X      78
#define GRID_Y      70
#define GRID_SIZE   195
#define GRID_STEP   212
#define LETTERS     27           // A to Z, then # for everything else
#define LETTER_Y    62
#define LETTER_STEP 17

static struct {
    int open;
    int sel;                 // position in list[]
    int list[MAX_GAMES];     // every game, in the chosen order, as indexes into games[]
    int sort;                // SORT_...
    int count;
    float scroll;            // first row on screen
} lib;

static int letter_of(const char *title) {
    int c = (unsigned char)title[0];
    if (c >= 'a' && c <= 'z')
        c -= 'a' - 'A';
    return c >= 'A' && c <= 'Z' ? c - 'A' : LETTERS - 1;
}

static int by_letter(const void *a, const void *b) {
    const char *x = games[*(const int *)a].title, *y = games[*(const int *)b].title;
    int d = letter_of(x) - letter_of(y);
    return d ? d : strcasecmp(x, y);
}

enum { SORT_NAME, SORT_RECENT, SORT_MOST, SORT_COUNT };
#define SORT_FILE "ux0:data/PS5ita/sort.cfg"

// games[] is already kept with the last played first
static int by_recent(const void *a, const void *b) {
    return *(const int *)a - *(const int *)b;
}

static int by_play_time(const void *a, const void *b) {
    unsigned x = play_seconds(games[*(const int *)a].id), y = play_seconds(games[*(const int *)b].id);
    return x != y ? (x < y ? 1 : -1) : by_letter(a, b);
}

static void lib_sort(void) {
    qsort(lib.list, lib.count, sizeof(int),
          lib.sort == SORT_RECENT ? by_recent : lib.sort == SORT_MOST ? by_play_time : by_letter);
}

// On to the next order, remembered for next time.
static void lib_next_sort(void) {
    lib.sort = (lib.sort + 1) % SORT_COUNT;
    lib_sort();
    lib.sel = 0;
    lib.scroll = 0;
    sceIoMkdir(DATA_DIR, 0777);
    SceUID fd = sceIoOpen(SORT_FILE, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd >= 0) {
        char digit = '0' + lib.sort;
        sceIoWrite(fd, &digit, 1);
        sceIoClose(fd);
    }
    sound_play(&snd_tab);
}

static void lib_open(void) {
    static int sort_read;
    if (!sort_read) {
        sort_read = 1;
        int size = 0;
        char *saved = read_file(SORT_FILE, &size);
        if (saved && size >= 1 && saved[0] >= '0' && saved[0] < '0' + SORT_COUNT)
            lib.sort = saved[0] - '0';
        free(saved);
    }
    lib.count = 0;
    for (int i = 0; i < game_count; i++)
        if (!games[i].is_store && !games[i].deleted)
            lib.list[lib.count++] = i;
    lib_sort();
    if (lib.sel >= lib.count)
        lib.sel = 0;
    int row = lib.sel / GRID_COLS;
    lib.scroll = row ? row - 1 : 0;
    lib.open = 1;
}

// The first game under a letter, or under the next letter that has any.
static void lib_jump(int letter) {
    for (int i = 0; i < lib.count; i++) {
        lib.sel = i;
        if (letter_of(games[lib.list[i]].title) >= letter)
            break;
    }
}

enum { LIB_STAY, LIB_CLOSE, LIB_PLAY, LIB_OPTIONS };

static int lib_update(unsigned pressed, const Touch *t) {
    int before = lib.sel;
    if (t->tap) {
        if (t->y < 55 && t->x < 300)
            pressed |= SCE_CTRL_CIRCLE;                         // the title: back
        else if (t->y < 55 && t->x < 640)
            pressed |= SCE_CTRL_SQUARE;                         // the sort order
        else if (t->x < 62) {
            if (lib.sort == SORT_NAME)
                lib_jump((t->y - LETTER_Y) / LETTER_STEP);
        } else {
            for (int i = 0; i < lib.count; i++) {
                int x = GRID_X + (i % GRID_COLS) * GRID_STEP;
                int y = GRID_Y + (int)((i / GRID_COLS - lib.scroll) * GRID_STEP);
                if (y > 40 && touch_in(t, x, y, GRID_SIZE, GRID_SIZE)) {
                    if (i == lib.sel)
                        pressed |= SCE_CTRL_CROSS;              // tap again to play
                    lib.sel = i;
                }
            }
        }
    }
    if (t->hold)
        pressed |= SCE_CTRL_TRIANGLE;
    if (t->step_y)
        lib.sel -= t->step_y * GRID_COLS;                       // swipe up and down

    if (pressed & SCE_CTRL_SQUARE) {
        lib_next_sort();
        return LIB_STAY;
    }
    if (lib.sort != SORT_NAME) {                // no letters to jump by: L and R go a page
        if (pressed & SCE_CTRL_LTRIGGER)
            lib.sel -= 2 * GRID_COLS;
        if (pressed & SCE_CTRL_RTRIGGER)
            lib.sel += 2 * GRID_COLS;
    }
    if (pressed & SCE_CTRL_LEFT)
        lib.sel--;
    if (pressed & SCE_CTRL_RIGHT)
        lib.sel++;
    if ((pressed & SCE_CTRL_UP) && lib.sel >= GRID_COLS)
        lib.sel -= GRID_COLS;
    if ((pressed & SCE_CTRL_DOWN) && lib.sel / GRID_COLS < (lib.count - 1) / GRID_COLS)
        lib.sel += GRID_COLS;
    if (lib.sel >= lib.count)
        lib.sel = lib.count - 1;
    if (lib.sel < 0)
        lib.sel = 0;
    if ((pressed & SCE_CTRL_RTRIGGER) && lib.count && lib.sort == SORT_NAME)
        lib_jump(letter_of(games[lib.list[lib.sel]].title) + 1);
    if ((pressed & SCE_CTRL_LTRIGGER) && lib.count && lib.sort == SORT_NAME) {
        int letter = letter_of(games[lib.list[lib.sel]].title);
        int i = lib.sel;
        while (i > 0 && letter_of(games[lib.list[i]].title) == letter)
            i--;
        lib_jump(letter_of(games[lib.list[i]].title));
    }
    if (lib.sel != before)
        sound_play(&snd_move);

    if (pressed & SCE_CTRL_CIRCLE)
        return LIB_CLOSE;
    if ((pressed & SCE_CTRL_TRIANGLE) && lib.count)
        return LIB_OPTIONS;
    if ((pressed & SCE_CTRL_CROSS) && lib.count)
        return LIB_PLAY;
    return LIB_STAY;
}

static void draw_library(void) {
    draw_scaled(tex_startup, 0, 0, 960, 544, 255);
    text(30, 40, WHITE, 24, tr("Game Library"));
    static const char *sorts[SORT_COUNT] = { "Name", "Recently played", "Most played" };
    char order[80];
    snprintf(order, sizeof(order), "%s: %s", tr("Sort"), tr(sorts[lib.sort]));
    text(330, 40, GREY, 19, order);
    SceDateTime now;
    sceRtcGetCurrentClockLocalTime(&now);
    char buf[16];
    snprintf(buf, sizeof(buf), "%02d:%02d", now.hour, now.minute);
    text(781, 40, GREY, 19, buf);
    draw_battery(1.0f);

    int here = lib.count ? letter_of(games[lib.list[lib.sel]].title) : -1;
    for (int i = 0; i < LETTERS && lib.sort == SORT_NAME; i++) {
        char letter[2] = { i < 26 ? 'A' + i : '#', 0 };
        text(30, LETTER_Y + i * LETTER_STEP + 13, i == here ? WHITE : RGBA8(255, 255, 255, 100),
             i == here ? 18 : 13, letter);
    }

    // keep the selected row on screen, gliding to it
    int row = lib.sel / GRID_COLS;
    float target = lib.scroll;
    if (row < target)
        target = row;
    if (row > target + 1)
        target = row - 1;
    lib.scroll += (target - lib.scroll) * ease(0.3f);
    if (fabsf(target - lib.scroll) < 0.01f)
        lib.scroll = target;

    vita2d_enable_clipping();
    vita2d_set_clip_rectangle(60, 56, 959, 511);
    for (int i = 0; i < lib.count; i++) {
        Game *g = &games[lib.list[i]];
        int x = GRID_X + (i % GRID_COLS) * GRID_STEP;
        int y = GRID_Y + (int)((i / GRID_COLS - lib.scroll) * GRID_STEP);
        if (y > 544 || y + GRID_SIZE < 0)
            continue;
        vita2d_set_clip_rectangle(60, 56, 959, 511);
        if (g->cover)
            draw_scaled(g->cover, x, y, GRID_SIZE, GRID_SIZE, 255);
        else
            vita2d_draw_rectangle(x, y, GRID_SIZE, GRID_SIZE, RGBA8(58, 62, 74, 255));
        if (g->running)
            draw_open_wheel(x + GRID_SIZE, y);
        if (i != lib.sel)
            continue;
        for (int k = 0; k < 10; k++)            // darken the bottom so the name can be read
            vita2d_draw_rectangle(x + 4, y + GRID_SIZE - 84 + k * 8, GRID_SIZE - 8, 8, RGBA8(0, 0, 0, 22 * (k + 1)));
        draw_scaled(tex_psvita, x + 10, y + GRID_SIZE - 54, 62, 19, 255);
        if (g->favorite)
            draw_scaled(tex_heart, x + 80, y + GRID_SIZE - 52, 16, 15, 255);
        unsigned minutes = lib.sort == SORT_MOST ? play_seconds(g->id) / 60 : 0;
        if (minutes) {
            char played_for[32];
            if (minutes < 60)
                snprintf(played_for, sizeof(played_for), "%u min", minutes);
            else
                snprintf(played_for, sizeof(played_for), "%u h %u min", minutes / 60, minutes % 60);
            text(x + 104, y + GRID_SIZE - 39, WHITE, 15, played_for);
        }
        draw_scaled(tex_outline, x - 7, y - 7, GRID_SIZE + 14, GRID_SIZE + 14, 255);
        vita2d_set_clip_rectangle(x + 8, 56, x + GRID_SIZE - 8, 511);
        text(x + 10, y + GRID_SIZE - 14, WHITE, 17, g->title);
    }
    vita2d_disable_clipping();
    char hint[200];
    snprintf(hint, sizeof(hint), "%s     %s     %s     %s", tr("Triangle: options"), tr("Square: sort"),
             tr(lib.sort == SORT_NAME ? "L / R: jump by letter" : "L / R: page"), tr("O: back"));
    vita2d_texture *icons[4] = { tex_btn_triangle, tex_btn_square, NULL, tex_btn_o };
    hint_parts(GRID_X, 533, GREY, 16, hint, icons, 4, 1);
}

// ---------------------------------------------------------------- covers, loaded off the drawing thread

// Reading from the memory card while drawing makes the screen stutter, so a second thread
// loads every cover ahead of time, one at a time, nearest to the selection first.
enum { COVER_IDLE, COVER_LOADING, COVER_DONE };

static struct {
    char id[10];
    int is_store;
    vita2d_texture *tex;
    volatile int state;
} cover_job;

static SceUID cover_wake;

static int cover_thread(SceSize args, void *argp) {
    while (1) {
        sceKernelWaitSema(cover_wake, 1, NULL);
        cover_job.tex = make_cover(cover_job.id, cover_job.is_store);
        __sync_synchronize();
        cover_job.state = COVER_DONE;
    }
    return 0;
}

// Is this cover on screen, or close to it?
static int cover_wanted(const Game *g, int near) {
    if (g->is_library)
        return 1;
    for (int i = lib.sel - 15; lib.open && i <= lib.sel + 15; i++)
        if (i >= 0 && i < lib.count && &games[lib.list[i]] == g)
            return 1;
    for (int i = near - 6; i <= near + 8; i++)
        if (i >= 0 && i < view_count && item(i) == g)
            return 1;
    return 0;
}

static void drop_far_covers(int near) {
    int loaded = 0;
    for (int i = 0; i < game_count; i++)
        loaded += games[i].cover != NULL;
    for (int i = game_count - 1; i >= 0 && loaded > MAX_COVERS; i--) {
        if (!games[i].cover || cover_wanted(&games[i], near))
            continue;
        vita2d_wait_rendering_done();
        vita2d_free_texture(games[i].cover);
        games[i].cover = NULL;
        games[i].cover_tried = 0;
        loaded--;
    }
}

static Game *next_cover(int near) {
    for (int step = 0; lib.open && step < 31; step++) {
        int i = lib.sel + ((step & 1) ? -(step + 1) / 2 : step / 2);
        if (i >= 0 && i < lib.count && !games[lib.list[i]].cover_tried)
            return &games[lib.list[i]];
    }
    for (int step = 0; step < view_count * 2; step++) {
        int i = near + ((step & 1) ? -(step + 1) / 2 : step / 2);
        if (i >= 0 && i < view_count && !item(i)->cover_tried && cover_wanted(item(i), near))
            return item(i);
    }
    return NULL;
}

// Called every frame: hands over a finished cover and asks for the next one.
static void cover_pump(int near) {
    if (cover_job.state == COVER_DONE) {
        __sync_synchronize();
        // found by ID because the games may have been reordered meanwhile
        for (int i = 0; i < game_count && cover_job.tex; i++) {
            if (games[i].is_store != cover_job.is_store || strcmp(games[i].id, cover_job.id) != 0)
                continue;
            if (games[i].cover) {
                vita2d_wait_rendering_done();
                vita2d_free_texture(games[i].cover);
            }
            games[i].cover = cover_job.tex;
            cover_job.tex = NULL;
        }
        if (cover_job.tex)
            vita2d_free_texture(cover_job.tex);
        cover_job.state = COVER_IDLE;
        drop_far_covers(near);
    }
    if (cover_job.state != COVER_IDLE)
        return;
    Game *g = next_cover(near);
    if (!g)
        return;
    g->cover_tried = 1;
    snprintf(cover_job.id, sizeof(cover_job.id), "%s", g->id);
    cover_job.is_store = g->is_store;
    cover_job.state = COVER_LOADING;
    __sync_synchronize();
    sceKernelSignalSema(cover_wake, 1);
}

// One of the Vita's own apps, by its address (asking by title ID gives error C2-12570-5).
// They are system apps, which Vita Auto Launcher normally ignores, so leave a note asking
// it to bring us back when this one is closed.
// ---------------------------------------------------------------- picking up where you left off

// The Vita can't keep us open beside a game, so we note where you were on the way
// out and go straight back there, without the intro or the profile screen.
#define RESUME_CFG DATA_DIR "/resume.cfg"

typedef struct {
    int tab, from_library;
    int in_settings;            // 1: in Settings; 2 and up: on its Vita apps page, at that row + 2
    char id[10];                // the highlighted game; "-" for the Game Library tile
} Resume;

static void save_resume(int tab, int from_library, int in_settings, const char *id) {
    sceIoMkdir(DATA_DIR, 0777);
    SceUID fd = sceIoOpen(RESUME_CFG, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0)
        return;
    char out[48];
    int n = snprintf(out, sizeof(out), "%d %d %d %.9s\n", tab, from_library, in_settings, id[0] ? id : "-");
    sceIoWrite(fd, out, n);
    sceIoClose(fd);
}

// Reads the note and throws it away: it is good for one start.
static int load_resume(Resume *r) {
    SceUID fd = sceIoOpen(RESUME_CFG, SCE_O_RDONLY, 0);
    if (fd < 0)
        return 0;
    char in[48] = "";
    sceIoRead(fd, in, sizeof(in) - 1);
    sceIoClose(fd);
    sceIoRemove(RESUME_CFG);
    return sscanf(in, "%d %d %d %9s", &r->tab, &r->from_library, &r->in_settings, r->id) == 4;
}

// Loads a cover right away, so that it is there on the first frame.
static void cover_now(Game *g) {
    if (g->cover_tried)
        return;
    g->cover_tried = 1;
    g->cover = make_cover(g->id, g->is_store);
}

static SceUInt64 launch_done;       // when we last finished asking for something to be started

static void open_vita_app(const char *uri) {
    sceIoMkdir("ux0:data/VitaAutoLauncher", 0777);
    SceUID fd = sceIoOpen(RETURN_NOTE, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd >= 0)
        sceIoClose(fd);
    sceKernelDelayThread(250000);           // let the sound be heard
    SceIoStat st;
    if (sceIoGetstat("ux0:data/VitaAutoLauncher/nocover", &st) < 0) {
        sceIoRemove(VALCOVER_PICTURE);      // black, not the last game's artwork
        cover_show(2000);                   // so LiveArea isn't seen on the way
    }
    ps_button_release();
    sceAppMgrLaunchAppByUri(0xFFFFF, uri);
    launch_done = sceKernelGetSystemTimeWide();
}

static char away_with[10];      // the game we started, until we are back from it

// Full speed while we are on screen; the normal speeds again before a game takes over.
static void full_speed(int on) {
    scePowerSetArmClockFrequency(on ? 444 : 333);
    scePowerSetBusClockFrequency(222);
    scePowerSetGpuClockFrequency(on ? 222 : 111);
    scePowerSetGpuXbarClockFrequency(on ? 166 : 111);
}

// Games have IDs of four letters and five digits (PCSF00438, ULUS10041). Adrenaline is the
// one homebrew counted with them, as there is a game running inside it.
static int is_a_game(const char *id) {
    if (!strcmp(id, "PSPEMUCFW"))
        return 1;
    for (int i = 0; i < 9; i++)
        if (i < 4 ? !(id[i] >= 'A' && id[i] <= 'Z') : !(id[i] >= '0' && id[i] <= '9'))
            return 0;
    return 1;
}

static int is_open(const char *id) {
    SceUID pid = -1;
    if (psp_game(id))       // the bubble is open, and it is this disc it was given
        return psp_pointed && strcmp(id, psp_last) == 0 && sceAppMgrGetIdByName(&pid, psp_helper) >= 0;
    return sceAppMgrGetIdByName(&pid, id) >= 0;
}

// The first app, other than us and the one being started, that is still open.
static const char *open_app(const char *starting, const char **name) {
    for (int i = 0; i < game_count; i++)
        // (While the bubble is pointed at a disc, the disc's own line stands for it.)
        if (!games[i].is_store && strcmp(games[i].id, starting) &&
            !(psp_pointed && strcmp(games[i].id, psp_helper) == 0) && is_open(games[i].id)) {
            *name = games[i].title;
            return games[i].id;
        }
    return NULL;
}

// A line in the middle of the screen, cut short if it is too long for the box.
static void middle_text(int y, unsigned color, int size, const char *line) {
    int w = font ? vita2d_font_text_width(font_for(size), size, line) : 0;
    if (w > 430)
        w = 430;
    fitted_text(480 - w / 2, y, color, size, 430, line);
}

static int ask_to_close(const char *id, const char *name, int game) {
    // the same picture as on the home screen of the Vita
    char path[96];
    snprintf(path, sizeof(path), "ur0:appmeta/%.9s/icon0.png", id);
    vita2d_texture *icon = load_png(path);
    if (!icon) {
        snprintf(path, sizeof(path), "ux0:app/%.9s/sce_sys/icon0.png", id);
        icon = load_png(path);
    }
    if (!icon) {
        snprintf(path, sizeof(path), DATA_DIR "/psp/%.9s.png", id);
        icon = load_png(path);
    }
    if (icon)
        round_corners(icon, 0.22f);
    unsigned before = ~0u;              // whatever is held now doesn't count
    int touched = 1, answer = -1;
    while (1) {
        SceCtrlData pad;
        sceCtrlPeekBufferPositive(0, &pad, 1);
        unsigned pressed = pad.buttons & ~before;
        before = pad.buttons;
        Touch t = touch_read();
        if (t.tap && !touched)
            pressed |= touch_in(&t, 235, 82, 490, 380) ? SCE_CTRL_CROSS : SCE_CTRL_CIRCLE;
        touched = 0;
        if (answer < 0 && (pressed & (SCE_CTRL_CROSS | SCE_CTRL_CIRCLE))) {
            answer = (pressed & SCE_CTRL_CROSS) != 0;
            sound_play(answer ? &snd_enter : &snd_back);
        }
        // leave once the button is let go, so the screen behind doesn't get it too
        if (answer >= 0 && !(pad.buttons & (SCE_CTRL_CROSS | SCE_CTRL_CIRCLE))) {
            if (icon) {
                vita2d_wait_rendering_done();
                vita2d_free_texture(icon);
            }
            return answer;
        }

        vita2d_start_drawing();
        vita2d_clear_screen();
        vita2d_draw_rectangle(235, 82, 490, 380, RGBA8(36, 39, 46, 255));
        if (icon)
            vita2d_draw_texture_scale(icon, 416, 112, 128.0f / vita2d_texture_get_width(icon),
                                      128.0f / vita2d_texture_get_height(icon));
        middle_text(284, WHITE, 25, name);
        middle_text(322, WHITE, 20, "is still open. Close it?");
        if (game)
            middle_text(356, GREY, 17, "Anything you haven't saved in it will be lost.");
        hint_middle(480, 426, GREY, 18, "X: close it     O: cancel", tex_btn_x, tex_btn_o);
        vita2d_end_drawing();
        vita2d_swap_buffers();
    }
}

// Some apps take a while to end (a PSP game, for one). Waits until it has, so that we
// neither ask again nor draw over it too soon.
static void wait_until_closed(const char *id, const char *name) {
    SceUInt64 give_up = sceKernelGetSystemTimeWide() + 12000000;
    while (is_open(id) && sceKernelGetSystemTimeWide() < give_up) {
        vita2d_start_drawing();
        vita2d_clear_screen();
        middle_text(262, WHITE, 25, name);
        middle_text(304, GREY, 20, tr("Closing..."));
        vita2d_end_drawing();
        vita2d_swap_buffers();
    }
    sceKernelDelayThread(300000);       // and a moment for the Vita to settle
}

// Because we stay open, other apps can be left open too, and the Vita would then stop to ask
// about closing them before starting a game. Ask here instead. Returns 0 to not start it.
static int close_others(const char *starting) {
    for (int tries = 0; tries < 4; tries++) {
        const char *name = NULL;
        const char *id = open_app(starting, &name);
        if (!id)
            return 1;
        if (!ask_to_close(id, name, is_a_game(id)))
            return 0;
        const char *run = run_id(id);
        int result = sceAppMgrDestroyAppByName(run);
        if (result < 0)
            return 1;                   // couldn't: the Vita will ask instead
        wait_until_closed(run, name);
    }
    return 1;
}

// ---------------------------------------------------------------- the pause menu's picture

// A big game closes us, so Vita Auto Launcher's plugin shows the pause menu without us.
// We draw it ahead of time, with the games you played last, and it only has to add the
// frame round what is selected.
#define SHOT_COVER 150
#define SHOT_STEP  172
#define SHOT_X     61
#define SHOT_Y     282

static void shot_label(int middle, int y, unsigned color, int size, const char *s, int room) {
    char fits[64];
    snprintf(fits, sizeof(fits), "%s", s);
    vita2d_font *f = font_for(size);
    for (int n = strlen(fits); n > 1 && vita2d_font_text_width(f, size, fits) > room; n--) {
        while (n > 1 && (fits[n - 1] & 0xC0) == 0x80)       // not in the middle of a letter
            n--;
        snprintf(fits + n - 1, sizeof(fits) - n + 1, "...");
    }
    text(middle - vita2d_font_text_width(f, size, fits) / 2, y, color, size, fits);
}

// A picture we draw into instead of the screen. Finish with save_canvas.
static vita2d_texture *start_canvas_sized(int w, int h) {
    vita2d_texture *canvas = vita2d_create_empty_texture_rendertarget(w, h,
                                                                     SCE_GXM_TEXTURE_FORMAT_A8B8G8R8);
    if (!canvas)
        return NULL;
    vita2d_wait_rendering_done();
    vita2d_pool_reset();
    vita2d_start_drawing_advanced(canvas, 0);
    vita2d_clear_screen();
    return canvas;
}

static vita2d_texture *start_canvas(void) {
    return start_canvas_sized(VALMENU_W, VALMENU_H);
}

// Writes it to a file, after the header if there is one, and lets it go.
static void save_canvas(vita2d_texture *canvas, const char *path, const void *head, int head_size) {
    vita2d_end_drawing();
    vita2d_wait_rendering_done();
    SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd >= 0) {
        const uint8_t *pixels = vita2d_texture_get_datap(canvas);
        int stride = vita2d_texture_get_stride(canvas);
        // through a buffer: reading the picture's own memory a little at a time is slow
        uint8_t *copy = malloc(VALMENU_W * VALMENU_H * 4);
        if (copy) {
            for (int y = 0; y < VALMENU_H; y++)
                memcpy(copy + y * VALMENU_W * 4, pixels + y * stride, VALMENU_W * 4);
            if (head_size)
                sceIoWrite(fd, head, head_size);
            sceIoWrite(fd, copy, VALMENU_W * VALMENU_H * 4);
            free(copy);
        }
        sceIoClose(fd);
    }
    vita2d_free_texture(canvas);
}

// "Are you sure?" for the pause menu, in the language in use: how bright each pixel is.
static void save_sure_picture(void) {
    vita2d_texture *canvas = start_canvas();     // vita2d always draws in 960x544: we use its top left corner
    if (!canvas)
        return;
    shot_label(VALSURE_W / 2, 63, WHITE, 30, tr("Close this game?"), VALSURE_W - 30);
    shot_label(VALSURE_W / 2, 106, WHITE, 16, tr("Anything you haven't saved will be lost."), VALSURE_W - 30);
    hint_middle(118, 172, WHITE, 22, tr("X: close it"), tex_btn_x, NULL);       // inside the two choices
    hint_middle(322, 172, WHITE, 22, tr("O: go back"), tex_btn_o, NULL);
    vita2d_end_drawing();
    vita2d_wait_rendering_done();
    const uint8_t *pixels = vita2d_texture_get_datap(canvas);
    int stride = vita2d_texture_get_stride(canvas);
    uint8_t *gray = malloc(VALSURE_W * VALSURE_H);
    if (gray) {
        for (int y = 0; y < VALSURE_H; y++)
            for (int x = 0; x < VALSURE_W; x++)
                gray[y * VALSURE_W + x] = pixels[y * stride + x * 4];       // red: it is all white
        SceUID fd = sceIoOpen(VALSURE_PATH, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
        if (fd >= 0) {
            sceIoWrite(fd, gray, VALSURE_W * VALSURE_H);
            sceIoClose(fd);
        }
        free(gray);
    }
    vita2d_free_texture(canvas);
}

// ---------------------------------------------------------------- starting a game

// The chosen tile grows until you are inside it, where it turns into the game's own
// background and logo. The same picture then stays up while the game loads.
#define LAUNCH_FRAMES 40        // from pressing the button to starting the game
#define LAUNCH_GROW   32        // of which the tile is growing; then the picture holds

static struct {
    int game;                   // whose artwork is here, plus one
    vita2d_texture *back, *name;
} opening;

static void drop_opening_art(void) {
    if (!opening.game)
        return;
    vita2d_wait_rendering_done();
    if (opening.back)
        vita2d_free_texture(opening.back);
    if (opening.name)
        vita2d_free_texture(opening.name);
    opening.back = opening.name = NULL;
    opening.game = 0;
}

static void load_opening_art(int g) {
    if (opening.game == g + 1)
        return;
    drop_opening_art();
    opening.game = g + 1;
    Image img;
    if (games[g].is_store || !load_cached("backgrounds960", games[g].id, &img))
        return;
    opening.back = to_texture(&img);
    free(img.file);
    if (load_cached("logos_processed", games[g].id, &img)) {
        opening.name = to_texture(&img);
        free(img.file);
    }
}

// zoom 1 is the picture as it stays; a little more is on the way there. Without a
// background it is just black.
static void draw_opening_art(unsigned alpha, float zoom) {
    if (!opening.back) {
        vita2d_draw_rectangle(0, 0, 960, 544, RGBA8(0, 0, 0, alpha));
        return;
    }
    draw_scaled(opening.back, 480 - 480 * zoom, 272 - 272 * zoom, 960 * zoom, 544 * zoom, alpha);
    if (opening.name) {
        float w = vita2d_texture_get_width(opening.name), h = vita2d_texture_get_height(opening.name);
        float k = (460 / w < 200 / h ? 460 / w : 200 / h) * zoom;
        draw_scaled(opening.name, 480 - w * k / 2, 272 - h * k / 2, w * k, h * k, alpha);
    }
}

// Drawn over everything else while a game is being started.
static void draw_opening(int left, int g, int from_library) {
    if (!left) {
        drop_opening_art();
        return;
    }
    load_opening_art(g);
    float t = (float)(LAUNCH_FRAMES - left) / LAUNCH_GROW;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float e = t * t * (3 - 2 * t);              // gently off, gently in
    float x = SEL_X, y = SEL_Y, size = SEL_SIZE;
    if (from_library) {
        x = GRID_X + (lib.sel % GRID_COLS) * GRID_STEP;
        y = GRID_Y + (lib.sel / GRID_COLS - lib.scroll) * GRID_STEP;
        size = GRID_SIZE;
    }
    // to a square wider than the screen, in the middle of it
    x += (-80 - x) * e;
    y += (-288 - y) * e;
    size += (1120 - size) * e;
    vita2d_draw_rectangle(0, 0, 960, 544, RGBA8(0, 0, 0, (unsigned)(255 * e)));
    if (games[g].cover)
        draw_scaled(games[g].cover, x, y, size, size, 255);
    float show = (t - 0.4f) / 0.6f;
    if (show > 0)
        draw_opening_art((unsigned)(255 * (show > 1 ? 1 : show)), 1.0f + 0.12f * (1 - e));
}

// What is shown while the game loads, for Vita Auto Launcher's plugin to put up. Without
// a background the screen is simply black.
static void save_loading_picture(int g) {
    sceIoRemove(VALCOVER_PICTURE);
    if (!cover_installed())
        return;
    load_opening_art(g);
    vita2d_texture *canvas = opening.back ? start_canvas() : NULL;
    if (canvas) {
        draw_opening_art(255, 1.0f);
        save_canvas(canvas, VALCOVER_PICTURE, NULL, 0);
    }
}

static void save_menu_picture(int playing_now) {
    if (!font || !cover_installed())
        return;
    ValMenuHeader head = { VALMENU_MAGIC };
    snprintf(head.game, sizeof(head.game), "%.9s", run_id(games[playing_now].id));
    head.box[0] = (ValMenuBox){ 205, 140, 260, 58 };
    head.box[1] = (ValMenuBox){ 495, 140, 260, 58 };
    int shown[VALMENU_GAMES];
    for (int i = 0; i < game_count && head.count < VALMENU_GAMES; i++) {    // they are in the order played
        if (i == playing_now || games[i].is_store || games[i].is_library || games[i].hidden ||
            games[i].deleted || games[i].iso[0])        // (the plugin can't start a disc)
            continue;
        cover_now(&games[i]);
        shown[head.count] = i;
        snprintf(head.ids[head.count], sizeof(head.ids[0]), "%.9s", games[i].id);
        head.box[2 + head.count] = (ValMenuBox){ SHOT_X + head.count * SHOT_STEP, SHOT_Y, SHOT_COVER, SHOT_COVER };
        head.count++;
    }

    vita2d_texture *canvas = start_canvas();
    if (!canvas)
        return;
    draw_scaled(tex_startup, 0, 0, VALMENU_W, VALMENU_H, 255);
    vita2d_draw_rectangle(0, 0, VALMENU_W, VALMENU_H, RGBA8(0, 0, 0, 90));
    shot_label(480, 66, WHITE, 34, tr("Game paused"), 800);
    shot_label(480, 104, GREY, 20, games[playing_now].title, 700);
    for (int i = 0; i < 2; i++) {
        ValMenuBox b = head.box[i];
        draw_scaled(tex_play, b.x, b.y, b.w, b.h, 255);
        shot_label(b.x + b.w / 2, b.y + 37, WHITE, 22, i ? tr("Close game") : tr("Resume game"), b.w - 20);
    }
    if (head.count)
        text(SHOT_X, 258, GREY, 20, tr("Switch to"));
    for (unsigned int i = 0; i < head.count; i++) {
        Game *other = &games[shown[i]];
        int x = SHOT_X + i * SHOT_STEP;
        if (other->cover)
            draw_scaled(other->cover, x, SHOT_Y, SHOT_COVER, SHOT_COVER, 255);
        else
            vita2d_draw_rectangle(x, SHOT_Y, SHOT_COVER, SHOT_COVER, RGBA8(40, 46, 66, 255));
        shot_label(x + SHOT_COVER / 2, SHOT_Y + SHOT_COVER + 30, WHITE, 16, other->title, SHOT_COVER + 12);
    }
    hint_middle(480, 520, GREY, 17, tr("X: choose     O: resume"), tex_btn_x, tex_btn_o);
    save_canvas(canvas, VALMENU_PATH, &head, sizeof(head));
    save_sure_picture();
}

// Asks about closing whatever else is open, before anything else happens. Returns how long
// the opening animation should run: not at all if the answer was no.
static int ready_to_start(int g) {
    return close_others(games[g].id) ? LAUNCH_FRAMES : 0;
}

static void launch(int g) {
    char uri[48];
    const char *run = games[g].iso[0] ? psp_helper : games[g].id;
    if (games[g].iso[0] && !is_open(games[g].id) && !psp_point(&games[g]))
        return;
    snprintf(uri, sizeof(uri), "psgm:play?titleid=%s", run);
    if (!games[g].is_store)
        note_played(games[g].id);
    if (games[g].hidden) {              // played again: back on the home row
        games[g].hidden = 0;
        save_hidden();
    }
    // Tell VAL what is starting, so it notices when it closes even if it is sent
    // to the background before it has appeared.
    sceIoMkdir("ux0:data/VitaAutoLauncher", 0777);
    sceIoRemove(VAL_TIMING);            // it puts it back if it is there to do the timing
    SceUID told = sceIoOpen(LAUNCHED_NOTE, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (told >= 0) {
        sceIoWrite(told, run, strlen(run));
        sceIoClose(told);
    }
    save_menu_picture(g);      // the Store too: it closes us like a big game does
    // With VAL's kernel plugin installed, the screen stays black instead of showing
    // LiveArea until the game draws. Without the plugin these calls do nothing.
    SceIoStat no_cover;
    if (sceIoGetstat("ux0:data/VitaAutoLauncher/nocover", &no_cover) < 0) {
        if (!is_open(games[g].id))
            save_loading_picture(g);
        if (cover_show(5000) >= 2 && is_open(games[g].id))     // 2: the first with Resume
            valCoverResume();       // it is back at once: keep LiveArea hidden a moment longer
        // Stay on screen until the plugin has our picture (it deletes the file once read),
        // or there is a moment of black between us and it.
        SceIoStat unread;
        for (int i = 0; i < 40 && cover_installed() && sceIoGetstat(VALCOVER_PICTURE, &unread) >= 0; i++)
            sceKernelDelayThread(10000);
    }
    // We are a system app: the game starts and we are paused behind it.
    full_speed(0);
    ps_button_release();
    int result = sceAppMgrLaunchAppByUri(0xFFFFF, uri);
    launch_done = sceKernelGetSystemTimeWide();
    if (result >= 0) {
        snprintf(away_with, sizeof(away_with), "%.9s", games[g].id);
        snprintf(playing, sizeof(playing), "%.9s", games[g].id);
        save_playing();
    } else {
        cover_hide();
        sceIoRemove(LAUNCHED_NOTE);
    }
}

// ---------------------------------------------------------------- loaded after we're on screen

// A sound can be asked for while it is still loading: its length goes in last, and until
// then it counts as empty.
static void load_sound_late(Sound *to, const char *path) {
    Sound s = load_sound(path);
    to->samples = s.samples;
    to->gain = s.gain;
    __sync_synchronize();
    to->frames = s.frames;
}

// What the first screen doesn't show, so that we appear sooner. A picture that isn't
// there yet is simply not drawn.
static int late_thread(SceSize args, void *argp) {
    load_sound_late(&snd_move, "app0:assets/audio/carousel.wav");
    load_sound_late(&snd_enter, "app0:assets/audio/enter.wav");
    load_sound_late(&snd_back, "app0:assets/audio/cancel.wav");
    load_sound_late(&snd_tab, "app0:assets/audio/tab.wav");
    tex_menu = load_png("app0:assets/ui/context_menu_bg.png");
    tex_menu_sel = load_png("app0:assets/ui/context_menu_selection.png");
    tex_search_sel = load_png("app0:assets/ui/search_selected.png");
    tex_gear_sel = load_png("app0:assets/ui/settings_selected.png");
    for (int i = 0; i < ANIM_FRAMES; i++) {
        char path[64];
        snprintf(path, sizeof(path), "app0:assets/ui/rs%02d.png", i);
        tex_shine[i] = load_png(path);
        snprintf(path, sizeof(path), "app0:assets/ui/ro%02d.png", i);
        tex_ring[i] = load_png(path);
    }
    return sceKernelExitDeleteThread(0);
}

int main(void) {
    sceSysmoduleLoadModule(SCE_SYSMODULE_PGF);
    vita2d_init();
    vita2d_set_vblank_wait(0);          // done in sysapp.c, after the drawing is complete
    full_speed(1);
    // Pictures in uncached memory are drawn about three times faster in a system app.
    vita2d_texture_set_alloc_memblock_type(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE);
    vita2d_set_clear_color(RGBA8(10, 13, 26, 255));

    // made ready for your own pictures and sounds, so they are easy to find
    sceIoMkdir(DATA_DIR, 0777);
    sceIoMkdir(DATA_DIR "/ui", 0777);
    sceIoMkdir(DATA_DIR "/audio", 0777);
    sceIoMkdir(DATA_DIR "/fonts", 0777);
    font = load_font("app0:assets/fonts/sst_medium.ttf");
    tex_overlay = load_png("app0:assets/ui/background_overlay.png");
    tex_outline = load_png("app0:assets/ui/cover_selected_outline.png");
    tex_play = load_png("app0:assets/ui/install_unselected.png");
    tex_play_sel = load_png("app0:assets/ui/install_selected.png");
    tex_psvita = load_png("app0:assets/ui/catpsvita.png");
    tex_search = load_png("app0:assets/ui/search.png");
    tex_settings = load_png("app0:assets/ui/settings.png");
    tex_btn_x = load_png("app0:assets/ui/button_x.png");
    tex_btn_o = load_png("app0:assets/ui/button_o.png");
    tex_btn_square = load_png("app0:assets/ui/button_square.png");
    tex_btn_triangle = load_png("app0:assets/ui/button_triangle.png");

    tex_startup = load_png("app0:assets/ui/startupbg.png");
    tex_heart = load_png("app0:assets/ui/Heart_Unselected.png");
    sound_start();
    touch_start();
    load_settings();
    load_profile();

    find_games();
    load_favorites();
    load_hidden();
    load_kinds();
    load_play_times();
    notes_start();
    artwork_start();
    for (int i = 0; i < game_count; i++)        // fetch pictures for games that have none
        if (!games[i].is_store && !has_cover_art(games[i].id))
            artwork_request(games[i].id, games[i].title, 0);
    Game *library = &games[LIB_TILE];
    library->is_store = library->is_library = 1;
    library->cover_tried = 1;
    library->cover = load_png("app0:assets/ui/cover_library.png");
    round_corners(library->cover, 0.15f);
    int tab = TAB_VITA;
    build_view(tab);

    art_wake = sceKernelCreateSema("art_wake", 0, 0, 1024, NULL);
    art_lock = sceKernelCreateMutex("art_lock", 0, 0, NULL);
    SceUID loader = sceKernelCreateThread("art_loader", art_thread, 0x10000100 + 20, 0x10000, 0, 0, NULL);
    sceKernelStartThread(loader, 0, NULL);
    cover_wake = sceKernelCreateSema("cover_wake", 0, 0, 1, NULL);
    SceUID covers = sceKernelCreateThread("cover_loader", cover_thread, 0x10000100 + 10, 0x40000, 0, 0, NULL);
    sceKernelStartThread(covers, 0, NULL);

    // start on the first game, with the Store tile to its left
    int selected = view_count > 1 ? 1 : 0, shown = -1;      // shown: whose background is loaded
    float scroll = selected, art_fade = 0;
    vita2d_texture *bg = NULL, *logo = NULL;
    int bg_mixed = 0;
    unsigned old_buttons = 0;
    int held_frames = 0;
    int intro_t = 0, since_intro = 0;
    int launch_in = 0;        // frames left until the chosen game is started
    int launch_game = 0;      // which one, as an index into games[]
    int menu_game = 0;        // whose options menu is open
    SceIoStat note;
    int fresh_boot = sceIoGetstat(BOOT_NOTE, &note) >= 0;
    load_playing(fresh_boot);
    take_val_times();
    load_update_note();
    plugins_wrong = val_state() == VAL_OTHER_VERSION;
    notes_load();
    repair_pop = update_missing_files();
    int welcome = welcome_mode == WELCOME_ALWAYS || (welcome_mode == WELCOME_FIRST_BOOT && fresh_boot);
    if (fresh_boot && !welcome)
        sceIoRemove(BOOT_NOTE);
    int on_top = 0, in_settings = 0;      // on_top: 0 the games, otherwise what has the cursor on the top bar (TOP_...)
    int menu_open = 0, menu_row = 0;
    int welcome_t = 0, leaving = 0, on_power = 0;
    int rested = 0;          // frames the selection has stayed where it is
    Resume back;
    if (load_resume(&back) && !fresh_boot) {
        welcome = 0;
        intro_t = INTRO_END;
        tab = tab_shown(back.tab) ? back.tab : TAB_VITA;
        build_view(tab);
        selected = tab == TAB_VITA && view_count > 1 ? 1 : 0;
        int on_library_tile = back.from_library || strcmp(back.id, "-") == 0;
        for (int i = 0; i < view_count; i++)
            if (on_library_tile ? item(i)->is_library : strcmp(item(i)->id, back.id) == 0)
                selected = i;
        scroll = selected;
        if (back.from_library) {
            lib_open();
            for (int i = 0; i < lib.count; i++)
                if (strcmp(games[lib.list[i]].id, back.id) == 0)
                    lib.sel = i;
            lib_open();                     // again, to scroll to it
            int first = (int)lib.scroll * GRID_COLS;
            for (int i = first; i < first + 3 * GRID_COLS && i < lib.count; i++)
                cover_now(&games[lib.list[i]]);
        } else {
            for (int i = selected > 0 ? selected - 1 : 0; i < selected + 6 && i < view_count; i++)
                cover_now(item(i));
        }
        if (back.in_settings) {
            in_settings = 1;
            settings_open();
            if (back.in_settings >= 2 && back.in_settings - 2 < VITA_APP_COUNT) {
                st.section = st.section_row = SEC_VITA;
                st.row = back.in_settings - 2;
            }
        }
    } else if (val_state() == VAL_OTHER_VERSION) {
        // Starting up with plugins that aren't ours, such as Vita Auto Launcher's own.
        ask_plugins();
    }
    if (view_count)
        request_art(view[selected]);
    SceUID late = sceKernelCreateThread("late_loader", late_thread, 0x10000100 + 30, 0x40000, 0, 0, NULL);
    sceKernelStartThread(late, 0, NULL);
    SceUInt64 last_frame = sceKernelGetSystemTimeWide();

    while (1) {
        // The clock jumps when we have been paused: if a game was started, we're back from it.
        SceUInt64 this_frame = sceKernelGetSystemTimeWide();
        // The time we were paused is time spent in the game we started. It may still be
        // open, to be carried on with from the home screen, so keep counting until it isn't.
        // Short stalls don't count: there is one while the game is still starting up, before
        // it can even be seen to be open.
        if (playing[0] && this_frame - last_frame > 5000000) {
            SceUInt64 seconds = (this_frame - last_frame + 500000) / 1000000;
            if (seconds < 12 * 60 * 60 && !val_is_timing())     // longer than that, it wasn't being played
                add_play_time(playing, (unsigned)seconds);
            if (!is_open(playing))
                playing[0] = 0;
            save_playing();
        }
        // How long we were really gone. Starting a game takes us a while too (we draw its
        // pictures first), and that must not look like having been away and come back.
        SceUInt64 away_us = this_frame - (launch_done > last_frame ? launch_done : last_frame);
        if (away_us > 700000) {             // something may have been installed meanwhile
            char on[10] = "";
            if (view_count && !item(selected)->is_library)
                snprintf(on, sizeof(on), "%.9s", item(selected)->id);
            if (sceKernelGetSystemTimeWide() - launch_done > 30000000)
                psp_settle();
            if (refresh_games()) {
                load_favorites();
                load_hidden();
                load_kinds();
                lib.open = 0;               // the games may have changed places
                menu_open = 0;
                cards_close();
                build_view(tab);
                selected = view_count > 1 ? 1 : 0;
                for (int i = 0; i < view_count; i++)
                    if (on[0] && strcmp(item(i)->id, on) == 0)
                        selected = i;
                scroll = selected;
                shown = -1;
                anim_forget();
                if (view_count)
                    request_art(view[selected]);
            }
        }
        if (away_with[0] && away_us > 700000) {
            full_speed(1);
            int first = game_count && games[0].is_store ? 1 : 0;
            for (int i = first + 1; i < game_count; i++)
                if (strcmp(games[i].id, away_with) == 0) {
                    move_game(i, first);            // last played goes first
                    break;
                }
            lib.open = 0;
            on_top = 0;
            cards_close();                      // the games are about to change places
            build_view(tab);
            selected = 0;
            for (int i = 0; i < view_count; i++)
                if (strcmp(item(i)->id, away_with) == 0)
                    selected = i;
            scroll = selected;
            shown = -1;
            anim_forget();
            if (view_count)
                request_art(view[selected]);
            away_with[0] = 0;
            old_buttons = ~0u;                      // buttons still held don't count
        }
        // which games are open: a few are looked up each frame, so all of them are seen often
        static int look_at;
        for (int k = 0; k < 4 && game_count; k++) {
            look_at = (look_at + 1) % game_count;
            games[look_at].running = !games[look_at].is_store && is_open(games[look_at].id);
        }
        auto_update(this_frame);
        SceUInt64 frame_us = this_frame - last_frame;
        // After being away, VAL has play time for us, a moment after we are back.
        static int times_in;
        if (away_us > 700000)
            times_in = 30;
        if (times_in && --times_in == 0)
            take_val_times();
        last_frame = this_frame;
        // The cover lifts by itself when an app starts drawing, but it can't tell when a
        // system app does. So we lift it, once we have drawn after starting or coming back.
        static int uncover_in = 3;
        if (away_us > 200000)           // PS pressed here brings us back that quickly
            uncover_in = 3;
        if (uncover_in && --uncover_in == 0) {
            cover_hide();
            ps_button_start();          // once; after the cover, which asking would end
        }
        static SceUInt64 owed;
        owed += frame_us < 100000 ? frame_us : 100000;
        ticks = (int)(owed / 16667);
        owed -= ticks * 16667;
        if (ticks < 1) {
            ticks = 1;
            owed = 0;
        }

        SceCtrlData pad;
        sceCtrlPeekBufferPositive(0, &pad, 1);
        unsigned buttons = pad.buttons;
        if (pad.lx < 50)
            buttons |= SCE_CTRL_LEFT;
        if (pad.lx > 205)
            buttons |= SCE_CTRL_RIGHT;
        // up and down on the stick, and repeating, only where there is a list to go through
        int lists = lib.open || in_settings || center.open;
        if (lists && pad.ly < 50)
            buttons |= SCE_CTRL_UP;
        if (lists && pad.ly > 205)
            buttons |= SCE_CTRL_DOWN;
        unsigned repeats = SCE_CTRL_LEFT | SCE_CTRL_RIGHT | (lists ? SCE_CTRL_UP | SCE_CTRL_DOWN : 0);
        unsigned pressed = buttons & ~old_buttons;
        if (ps_pressed) {                   // PS does what START does: the control center
            ps_pressed = 0;
            pressed |= SCE_CTRL_START;
        }
        // holding a direction repeats it
        if (buttons & old_buttons & repeats) {
            held_frames += ticks;
            if (held_frames > 18 && held_frames % 7 < ticks)
                pressed |= buttons & repeats;
        } else {
            held_frames = 0;
        }
        old_buttons = buttons;
        cover_pump(selected);
        Touch touch = touch_read();
        if (welcome) {
            welcome_t += ticks;
            if (touch.tap && touch_in(&touch, 386, 148, 188, 230)) {       // picture or name
                on_power = 0;
                pressed |= SCE_CTRL_CROSS;
            } else if (touch.tap && touch_in(&touch, 440, 455, 80, 80)) {  // power button
                on_power = 1;
                pressed |= SCE_CTRL_CROSS;
            }
            if (!leaving) {
                if ((pressed & SCE_CTRL_DOWN) && !on_power) {
                    on_power = 1;
                    sound_play(&snd_move);
                }
                if ((pressed & SCE_CTRL_UP) && on_power) {
                    on_power = 0;
                    sound_play(&snd_move);
                }
                if (pressed & SCE_CTRL_CROSS) {
                    sound_play(&snd_enter);
                    if (on_power) {
                        scePowerRequestSuspend();
                        on_power = 0;
                    } else {
                        leaving = 1;
                    }
                }
            } else if ((leaving = leaving + ticks < 21 ? leaving + ticks : 21) > 20) {
                welcome = 0;
                sceIoRemove(BOOT_NOTE);
            }
            vita2d_start_drawing();
            vita2d_clear_screen();
            draw_welcome(welcome_t, on_power, leaving ? 1.0f - (leaving - 1) / 20.0f : 1.0f);
            vita2d_end_drawing();
            vita2d_swap_buffers();
            continue;
        }
        if ((pressed || touch.tap) && intro_t < INTRO_END)
            intro_t = INTRO_END;          // any button or a tap skips the intro
        int calm = !launch_in && !cc.open && !center.open && !in_settings && !search.open &&
                   !update_open && !plugin_ask && !lib.open && !menu_open && intro_t >= INTRO_END;
        int finishing = repair_pop && calm, popped = update_pop && calm && !finishing;
        if (finishing) {
            int go = (pressed & SCE_CTRL_CROSS) || (touch.tap && touch_in(&touch, 230, 320, 250, 64));
            if (go || (pressed & SCE_CTRL_CIRCLE) || (touch.tap && !touch_in(&touch, 230, 160, 500, 224))) {
                repair_pop = 0;
                sound_play(go ? &snd_enter : &snd_back);
                if (go) {
                    cards_close();
                    repairing = 1;
                    update_open = 1;
                    update_repair();
                }
            }
            pressed = 0;
            memset(&touch, 0, sizeof(touch));
        }
        if (popped) {                       // it has the buttons and the screen
            if (pressed & SCE_CTRL_UP)
                news_scroll(-1);
            if (pressed & SCE_CTRL_DOWN)
                news_scroll(1);
            if (touch.step_y)
                news_scroll(-touch.step_y);
            int inside = touch.tap && touch_in(&touch, 170, 60, 620, 424);
            int go = (pressed & SCE_CTRL_CROSS) || (inside && touch.y > 436);
            if (go || (pressed & SCE_CTRL_CIRCLE) || (touch.tap && !inside)) {
                update_pop = 0;
                sound_play(go ? &snd_enter : &snd_back);
                if (go) {
                    cards_close();
                    update_open = 1;
                    update_check();
                }
            }
            pressed = 0;
            memset(&touch, 0, sizeof(touch));
        }
        if (launch_in) {
            pressed = 0;
            memset(&touch, 0, sizeof(touch));
        }
        // The update box and the plugin question have the buttons wherever they are up.
        if (!cc.open && !in_settings && (update_open || plugin_ask)) {
            if (update_open)
                update_input(pressed, &touch);
            else
                plugins_input(pressed, &touch);
            pressed = 0;
            memset(&touch, 0, sizeof(touch));
        }

        if (cc.open) {
            int go = cc_input(pressed, &touch);
            if (go != CC_STAY) {                        // leave whatever screen is underneath
                if (in_settings) {
                    in_settings = update_open = 0;
                    if (!tab_shown(tab))
                        tab = TAB_VITA;
                    build_view(tab);
                    if (selected >= view_count)
                        selected = view_count ? view_count - 1 : 0;
                    scroll = selected;
                    if (view_count)
                        request_art(view[selected]);
                }
                center.open = lib.open = menu_open = menu_confirm = on_top = 0;
                update_open = 0;
                if (!st.val_todo)
                    plugin_ask = 0;
                cards_close();
                if (go == CC_GO_NOTES) {
                    center_open();
                } else if (go == CC_GO_SETTINGS || go == CC_GO_PROFILE) {
                    in_settings = 1;
                    settings_open();
                    if (go == CC_GO_PROFILE) {
                        st.section = st.section_row = SEC_PROFILE;
                        st.row = 0;
                    }
                }
            }
            pressed = 0;
            memset(&touch, 0, sizeof(touch));
        } else if ((pressed & SCE_CTRL_START) && !search.open && !menu_open && !update_open && !plugin_ask) {
            cc_open();
            sound_play(&snd_enter);
            pressed = 0;
        }

        if (in_settings) {
            int was_animated = animations_on;
            if (update_open) {                          // the update box has the buttons
                update_input(pressed, &touch);
                pressed = 0;
                memset(&touch, 0, sizeof(touch));
            }
            int what = settings_update(pressed, &touch);
            if (animations_on != was_animated) {
                if (!animations_on)
                    anim_stop();
                else if (view_count)
                    request_art(view[selected]);
            }
            if (what == SETTINGS_CLOSE) {
                in_settings = 0;
                if (!tab_shown(tab))
                    tab = TAB_VITA;
                build_view(tab);
                if (selected >= view_count)
                    selected = view_count ? view_count - 1 : 0;
                scroll = selected;
                if (view_count)
                    request_art(view[selected]);
            } else if (what == SETTINGS_VITA) {
                save_resume(tab, 0, 2 + st.row, view_count ? item(selected)->id : "");
                open_vita_app(VITA_APPS[st.row].uri);
            } else if (what == SETTINGS_UPDATE) {
                update_open = 1;
                update_check();
            } else if (what == SETTINGS_EDIT_KEY) {
                in_settings = 0;
                key_open();
            } else if (what == SETTINGS_EDIT_NAME) {
                in_settings = 0;
                name_open(profile.name);
            }
            vita2d_start_drawing();
            vita2d_clear_screen();
            draw_settings();
            if (update_open)
                draw_update();
            panels_draw();
            vita2d_end_drawing();
            vita2d_swap_buffers();
            continue;
        }
        if (center.open) {
            int out = center_input(pressed, &touch);
            if (center.sel >= note_count)
                center.sel = note_count ? note_count - 1 : 0;
            if (out == 2 && strcmp(notes[center.sel].app, UPDATE_APP) == 0) {
                sound_play(&snd_enter);
                update_open = 1;
                update_check();
            } else if (out == 2 && strcmp(notes[center.sel].app, PLUGINS_APP) == 0) {
                sound_play(&snd_enter);
                ask_plugins();
            } else if (out) {
                center.open = 0;
                sound_play(out == 2 ? &snd_enter : &snd_back);
                if (out == 2) {
                    const Notif *n = &notes[center.sel];
                    if (note_uri(n)) {
                        open_vita_app(note_uri(n));
                    } else {                                // as if PLAY was pressed
                        launch_game = note_game(n);
                        launch_in = ready_to_start(launch_game);
                    }
                }
            }
            vita2d_start_drawing();
            vita2d_clear_screen();
            draw_center();
            if (update_open)
                draw_update();
            else if (plugin_ask)
                draw_plugins();
            panels_draw();
            vita2d_end_drawing();
            vita2d_swap_buffers();
            continue;
        }
        if (search.open) {
            pressed |= search_touch(&touch);
            int found = search_input(pressed);
            memset(&touch, 0, sizeof(touch));
            pressed = 0;
            if (search.naming && !search.open) {        // done typing: save, back to settings
                if (search.naming == 2) {
                    if (search.query[0])
                        artwork_set_key(search.query);
                } else {
                    snprintf(profile.name, sizeof(profile.name), "%s", search.query);
                    save_profile();
                }
                search.naming = 0;
                in_settings = 1;
                continue;
            }
            if (found < 0) {
                vita2d_start_drawing();
                vita2d_clear_screen();
                draw_search();
                vita2d_end_drawing();
                vita2d_swap_buffers();
                continue;
            }
            // show the chosen game on the home screen and start it
            on_top = 0;
            tab = TAB_VITA;
            build_view(tab);
            selected = view_count > 1 ? 1 : 0;
            for (int i = 0; i < view_count; i++)
                if (view[i] == found)
                    selected = i;
            scroll = selected;
            request_art(view[selected]);
            sound_play(&snd_enter);
            launch_game = found;
            launch_in = ready_to_start(launch_game);
        }

        if (menu_open) {
            if (touch.tap) {
                int rows = menu_rows(&games[menu_game]);
                if (touch_in(&touch, 364, menu_y(rows), 387, MENU_H - (MENU_ROWS - rows) * MENU_STEP)) {
                    for (int i = 0; i < rows; i++) {
                        if (menu_confirm && (i < 2 || i > 3))
                            continue;
                        if (touch_in(&touch, 364, menu_y(rows) + 28 + i * MENU_STEP, 387, 59)) {
                            menu_row = menu_confirm ? i - 2 : i;
                            pressed |= SCE_CTRL_CROSS;
                        }
                    }
                } else {
                    pressed |= SCE_CTRL_CIRCLE;             // tapped outside
                }
            }
            if ((pressed & SCE_CTRL_UP) && menu_row > 0) {
                menu_row--;
                sound_play(&snd_move);
            }
            if ((pressed & SCE_CTRL_DOWN) && menu_row < (menu_confirm ? 1 : menu_rows(&games[menu_game]) - 1)) {
                menu_row++;
                sound_play(&snd_move);
            }
            int acts[ACT_CLOSE + 1];
            int offered = menu_list(&games[menu_game], acts);
            int act = menu_row < offered ? acts[menu_row] : -1;
            if ((pressed & SCE_CTRL_CROSS) && menu_confirm) {
                if (menu_row == 0) {
                    menu_open = menu_confirm = 0;
                    sound_play(&snd_back);
                } else if (strcmp(games[menu_game].id, "VITASHELL") == 0) {
                    menu_note = "VitaShell can't be deleted here.";     // it is how you fix things
                    menu_row = 0;
                    sound_play(&snd_back);
                } else {
                    sound_play(&snd_enter);
                    menu_note = "Deleting...";
                    vita2d_start_drawing();
                    vita2d_clear_screen();
                    draw_menu(&games[menu_game], menu_row);
                    vita2d_end_drawing();
                    vita2d_swap_buffers();
                    if (delete_app(games[menu_game].id) != 0) {
                        menu_note = "Couldn't delete it.";
                        menu_row = 0;
                    } else {
                        menu_open = menu_confirm = 0;
                        games[menu_game].deleted = 1;
                        if (games[menu_game].favorite) {
                            games[menu_game].favorite = 0;
                            save_favorites();
                        }
                        build_view(tab);
                        if (selected >= view_count)
                            selected = view_count ? view_count - 1 : 0;
                        scroll = selected;
                        if (view_count)
                            request_art(view[selected]);
                        if (lib.open)
                            lib_open();
                    }
                }
            } else if ((pressed & SCE_CTRL_CROSS) && act == ACT_DELETE) {
                menu_confirm = 1;
                menu_note = NULL;
                menu_row = 0;                 // Cancel is the safe one to start on
                sound_play(&snd_enter);
            } else if (pressed & SCE_CTRL_CROSS) {
                menu_open = 0;
                if (act == ACT_PLAY) {
                    sound_play(&snd_enter);
                    launch_game = menu_game;
                    launch_in = ready_to_start(launch_game);
                } else if (act == ACT_FAVORITE) {
                    sound_play(&snd_enter);
                    games[menu_game].favorite = !games[menu_game].favorite;
                    save_favorites();
                    if (tab == TAB_FAVORITES) {     // it just left this tab
                        build_view(tab);
                        if (selected >= view_count)
                            selected = view_count ? view_count - 1 : 0;
                        scroll = selected;
                        if (view_count)
                            request_art(view[selected]);
                    }
                } else if (act == ACT_MOVE) {
                    sound_play(&snd_enter);
                    games[menu_game].kind = next_kind(&games[menu_game]);
                    save_kinds();
                    if (!tab_shown(tab))
                        tab = TAB_VITA;
                    build_view(tab);
                    if (selected >= view_count)
                        selected = view_count ? view_count - 1 : 0;
                    scroll = selected;
                    if (view_count)
                        request_art(view[selected]);
                } else if (act == ACT_HIDE) {
                    sound_play(&snd_enter);
                    games[menu_game].hidden = !games[menu_game].hidden;
                    save_hidden();
                    build_view(tab);
                    if (selected >= view_count)
                        selected = view_count ? view_count - 1 : 0;
                    scroll = selected;
                    if (view_count)
                        request_art(view[selected]);
                } else if (act == ACT_ARTWORK) {
                    sound_play(&snd_enter);
                    artwork_request(games[menu_game].id, games[menu_game].title, 1);
                    if (animations_on)
                        artwork_request_animated(games[menu_game].id, games[menu_game].title, 1);
                } else if (act == ACT_CLOSE) {
                    sound_play(&snd_enter);
                    if (ask_to_close(games[menu_game].id, games[menu_game].title, 1) &&
                        sceAppMgrDestroyAppByName(run_id(games[menu_game].id)) >= 0) {
                        if (strcmp(playing, games[menu_game].id) == 0) {
                            playing[0] = 0;
                            save_playing();
                        }
                        wait_until_closed(run_id(games[menu_game].id), games[menu_game].title);
                        cover_hide();                 // Vita Auto Launcher covers the screen
                    }
                } else {
                    sound_play(&snd_back);
                }
            } else if (pressed & (SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE)) {
                menu_open = menu_confirm = 0;
                sound_play(&snd_back);
            }
            pressed = 0;
            memset(&touch, 0, sizeof(touch));
        }

        if (lib.open) {
            int what = menu_open ? LIB_STAY : lib_update(pressed, &touch);
            if (what == LIB_CLOSE) {
                lib.open = 0;
                sound_play(&snd_back);
            } else if (what == LIB_PLAY) {
                sound_play(&snd_enter);
                launch_game = lib.list[lib.sel];
                launch_in = ready_to_start(launch_game);
            } else if (what == LIB_OPTIONS) {
                menu_game = lib.list[lib.sel];
                menu_no_hide = 0;
                menu_open = 1;
                menu_row = 0;
                sound_play(&snd_enter);
            }
            if (launch_in && (launch_in = launch_in > 2 && ticks > 1 ? launch_in - 2 : launch_in - 1) == 0) {
                save_resume(tab, 1, 0, games[launch_game].id);
                launch(launch_game);
            }
            vita2d_start_drawing();
            vita2d_clear_screen();
            draw_library();
            if (menu_open)
                draw_menu(&games[menu_game], menu_row);
            draw_opening(launch_in, launch_game, 1);
            panels_draw();
            vita2d_end_drawing();
            vita2d_swap_buffers();
            continue;
        }

        // On the PLAY button the cards about this game show small beside it. Right brings
        // them into full view, and they have the buttons until you go back.
        static int on_play = 0;
        int has_cards = view_count && !item(selected)->is_store && !item(selected)->is_library;
        if (cards.open) {
            pressed = cards_input(pressed, &touch);
            memset(&touch, 0, sizeof(touch));
        } else if (has_cards && !on_top && !menu_open &&
                   ((on_play && (pressed & (SCE_CTRL_RIGHT | SCE_CTRL_DOWN))) || touch.step_y < 0 ||
                    (touch.tap && touch_in(&touch, SMALL_X(0), SMALL_Y, SMALL_X(2) + SMALL_W - SMALL_X(0), SMALL_H)))) {
            cards_open(&games[view[selected]]);
            on_play = 1;                        // where going back leads
            sound_play(&snd_move);
            pressed = 0;
            memset(&touch, 0, sizeof(touch));
        }

        int want_tab = -1;          // a tab picked by touch or with the cursor
        // taps on the top bar
        if (touch.tap) {
            int hit = TOP_NONE;
            for (int i = TOP_SEARCH; i < TOP_COUNT; i++)
                if (touch_in(&touch, top_hit[i].x, top_hit[i].y, top_hit[i].w, top_hit[i].h))
                    hit = i;
            if (hit) {
                on_top = hit >= TOP_TAB ? 0 : hit;
                touch.tap = 0;                      // the tap is used up
                if (hit >= TOP_TAB) {
                    want_tab = hit - TOP_TAB;
                } else {
                    if (hit == TOP_SEARCH) {
                        search_open();
                    } else {
                        in_settings = 1;
                        settings_open();
                    }
                    sound_play(&snd_enter);
                }
            }
        }
        if (touch.tap || touch.hold || touch.step_x)
            on_top = on_play = 0;
        if (!view_count)
            on_play = 0;

        // Up goes to the top bar: the tabs, search and settings.
        int order[TAB_COUNT + 2], tabs_there[TAB_COUNT], stops = shown_tabs(tabs_there);
        for (int i = 0; i < stops; i++)
            order[i] = TOP_TAB + tabs_there[i];
        order[stops++] = TOP_SEARCH;
        order[stops++] = TOP_GEAR;
        if (on_top && (pressed & SCE_CTRL_CROSS)) {
            if (on_top == TOP_SEARCH) {
                search_open();
            } else if (on_top == TOP_GEAR) {
                in_settings = 1;
                settings_open();
            } else {
                on_top = 0;                         // on a tab, X goes back to its games
            }
            sound_play(&snd_enter);
            pressed = 0;
        } else if ((pressed & SCE_CTRL_UP) && !on_top && !on_play && !cards.open) {
            on_top = TOP_TAB + tab;
            sound_play(&snd_move);
        } else if (on_top && (pressed & (SCE_CTRL_DOWN | SCE_CTRL_CIRCLE))) {
            on_top = 0;
            sound_play(&snd_move);
            pressed &= ~(SCE_CTRL_DOWN | SCE_CTRL_CIRCLE);
        } else if (on_top && (pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT))) {
            int i = 0;
            while (i < stops - 1 && order[i] != on_top)
                i++;
            int to = i + ((pressed & SCE_CTRL_RIGHT) ? 1 : -1);
            if (to >= 0 && to < stops) {
                on_top = order[to];
                if (on_top >= TOP_TAB)              // moving onto a tab shows it, like on a PS5
                    want_tab = on_top - TOP_TAB;
                sound_play(&snd_move);
            }
        }
        if (on_top)
            pressed = 0;

        // Down goes to the PLAY button, Up or Circle back to the games; moving sideways does too.
        if (!on_top && view_count) {
            if (!on_play && (pressed & SCE_CTRL_DOWN)) {
                on_play = 1;
                sound_play(&snd_move);
            } else if (on_play && (pressed & (SCE_CTRL_UP | SCE_CTRL_CIRCLE))) {
                on_play = 0;
                sound_play(&snd_move);
                pressed &= ~(SCE_CTRL_UP | SCE_CTRL_CIRCLE);
            }
        }
        if (pressed & (SCE_CTRL_LEFT | SCE_CTRL_RIGHT | SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER))
            on_play = 0;

        // L and R switch tabs
        int new_tab = tab;
        if (pressed & SCE_CTRL_LTRIGGER)
            new_tab = next_tab(tab, -1);
        if (pressed & SCE_CTRL_RTRIGGER)
            new_tab = next_tab(tab, 1);
        if (want_tab >= 0) {
            new_tab = want_tab;
            on_play = 0;
        }
        if (new_tab != tab) {
            tab = new_tab;
            build_view(tab);
            selected = tab == TAB_VITA && view_count > 1 ? 1 : 0;
            scroll = selected;
            if (view_count)
                request_art(view[selected]);
            sound_play(&snd_tab);
        }

        int before = selected;
        if ((pressed & SCE_CTRL_RIGHT) && selected < view_count - 1)
            selected++;
        if ((pressed & SCE_CTRL_LEFT) && selected > 0)
            selected--;
        if (view_count) {
            // swiping drags the row: finger to the left shows the games further right
            if (touch.step_x && touch.y < 330) {
                selected -= touch.step_x;
                if (selected >= view_count)
                    selected = view_count - 1;
                if (selected < 0)
                    selected = 0;
            }
            int on_selected = touch_in(&touch, SEL_X, SEL_Y, SEL_SIZE, SEL_SIZE);
            if (touch.tap) {
                if (on_selected || touch_in(&touch, 113, 448, 276, 55))     // the tile or PLAY
                    pressed |= SCE_CTRL_CROSS;
                else if (touch_in(&touch, 27, TILE_Y, TILE_SIZE, TILE_SIZE) && selected > 0)
                    selected--;
                else if (touch.x >= 364 && touch_in(&touch, 364, TILE_Y, 600, TILE_SIZE)) {
                    int i = selected + 1 + (touch.x - 364) / 120;
                    if (i < view_count)
                        selected = i;
                }
            }
            if (touch.hold && on_selected)                                  // press and hold: options
                pressed |= SCE_CTRL_TRIANGLE;
        }
        if (selected != before) {
            request_art(view[selected]);
            sound_play(&snd_move);
        }
        if ((pressed & SCE_CTRL_TRIANGLE) && view_count && !item(selected)->is_store) {
            menu_game = view[selected];
            menu_no_hide = tab == TAB_GAMES || tab == TAB_HOMEBREW || tab == TAB_PSP;
            menu_open = 1;
            menu_row = 0;
            sound_play(&snd_enter);
        }
        if ((pressed & SCE_CTRL_CROSS) && view_count && item(selected)->is_library) {
            sound_play(&snd_enter);
            lib_open();
        } else if ((pressed & SCE_CTRL_CROSS) && view_count && item(selected)->id[0]) {
            sound_play(&snd_enter);
            launch_game = view[selected];
            launch_in = ready_to_start(launch_game);
        }
        if (launch_in && (launch_in = launch_in > 2 && ticks > 1 ? launch_in - 2 : launch_in - 1) == 0) {
            save_resume(tab, 0, 0, games[launch_game].id);
            launch(launch_game);
        }

        // the last thing on this tab has left it, and the tab with it
        if (!tab_shown(tab)) {
            tab = TAB_VITA;
            build_view(tab);
            selected = view_count > 1 ? 1 : 0;
            scroll = selected;
            if (on_top >= TOP_TAB && on_top < TOP_TAB + TAB_COUNT)
                on_top = TOP_TAB + tab;
            if (view_count)
                request_art(view[selected]);
        }

        scroll += (selected - scroll) * ease(0.25f);

        int current = view_count ? view[selected] : -1;

        // pictures that have just been downloaded
        char fresh[10];
        while (artwork_finished(fresh)) {
            for (int i = 0; i < game_count; i++) {
                if (games[i].is_store || strcmp(games[i].id, fresh) != 0)
                    continue;
                if (games[i].cover) {
                    vita2d_wait_rendering_done();
                    vita2d_free_texture(games[i].cover);
                    games[i].cover = NULL;
                }
                games[i].cover_tried = 0;
                if (i == current)
                    request_art(i);
            }
        }

        // stay on a game for a moment and its animated cover is fetched
        static int resting_on = -1;
        rested = current == resting_on ? rested + ticks : 0;
        resting_on = current;
        if (animations_on && current >= 0 && rested >= 90 && rested - ticks < 90 && !games[current].is_store &&
            !games[current].anim_asked && !has_animation(games[current].id)) {
            games[current].anim_asked = 1;
            artwork_request_animated(games[current].id, games[current].title, 0);
        }
        if (anim.data && anim.game != current)
            anim_stop();

        // pick up finished background art
        sceKernelLockMutex(art_lock, 1, NULL);
        if (art_ready_for >= 0) {
            if (art_ready_for == current) {
                vita2d_wait_rendering_done();
                if (bg)
                    vita2d_free_texture(bg);
                if (logo)
                    vita2d_free_texture(logo);
                bg = art_has_bg ? to_texture(&art_bg) : NULL;
                bg_mixed = art_bg_mixed;
                logo = art_has_logo ? to_texture(&art_logo) : NULL;
                shown = current;
                art_fade = 0;
            }
            if (art_has_bg)
                free(art_bg.file);
            if (art_has_logo)
                free(art_logo.file);
            art_ready_for = -1;
        }
        uint8_t *new_anim = NULL;
        if (anim_ready_for >= 0) {
            if (anim_ready_for == current && animations_on)
                new_anim = anim_ready;
            else
                free(anim_ready);
            anim_ready = NULL;
            anim_ready_for = -1;
        }
        sceKernelUnlockMutex(art_lock, 1);
        if (new_anim)
            anim_begin(new_anim, current);
        anim_tick();
        if (art_fade < 1.0f)
            art_fade += 0.08f * ticks;
        unsigned fade = (unsigned)(255 * (art_fade > 1.0f ? 1.0f : art_fade));

        if (intro_t < INTRO_END)
            intro_t = intro_t + ticks < INTRO_END ? intro_t + ticks : INTRO_END;
        else
            since_intro += ticks;
        float bar_in = phase(intro_t, 66, 80);      // top bar and real background
        float info_in = phase(intro_t, 74, 90);     // title, logo, button

        vita2d_start_drawing();
        vita2d_clear_screen();
        int on_library = view_count && item(selected)->is_library;
        int on_store = view_count && item(selected)->is_store && !on_library;
        static float up;                    // how far the screen has changed over to the top bar
        up += ((on_top ? 1.0f : 0.0f) - up) * ease(0.25f);
        if (up < 0.004f)
            up = 0;
        if (!on_store && bg && bg_mixed && view_count && shown == current) {
            unsigned strength = (unsigned)(fade * (1 - up));
            if (strength < 255) {                       // still fading in
                draw_scaled(tex_startup, 0, 0, 960, 544, 255);
                draw_scaled(tex_overlay, 0, 0, 960, 544, 255);
            }
            draw_scaled(bg, 0, 0, 960, 544, strength);
        } else {
            // the plain background, for when there is no picture to show over it
            draw_scaled(tex_startup, 0, 0, 960, 544, 255);
            if (!on_store && bg && view_count && shown == current)
                draw_scaled(bg, 0, 0, 960, 544, (unsigned)(fade * (1 - up)));
            draw_scaled(tex_overlay, 0, 0, 960, 544, 255);
        }
        if (bar_in < 1)
            draw_scaled(tex_startup, 0, 0, 960, 544, (unsigned)(255 * (1 - bar_in)));
        top_focus = on_top;
        bar_zoom = up;
        draw_top_bar(bar_in, tab);
        // the cards: always there, small, when a game is selected, so you know about them
        static const Game *cards_game;
        if (!cards.open) {
            const Game *here = current >= 0 && !games[current].is_store && !games[current].is_library
                                   ? &games[current] : NULL;
            if (here != cards_game)
                cards.peek = 0;                     // fade in again for the new game
            cards_game = here;
            if (details.game != here)
                cards_load(NULL);
            if (here && rested >= 20)               // measure its size once you stop on it
                cards_load(here);
        }
        cards.peek += ((cards_game && !on_top && intro_t >= INTRO_END ? 1.0f : 0.0f) - cards.peek) * ease(0.2f);
        if (cards.peek < 0.02f)
            cards.peek = 0;
        cards.in += ((cards.open ? 1.0f : 0.0f) - cards.in) * ease(0.25f);
        if (cards.in < 0.004f)
            cards.in = 0;
        info_in *= 1 - up;                  // the game's title, logo and button step aside
        info_in *= 1 - cards.in;
        unsigned info_a = (unsigned)(255 * info_in);

        if (view_count) {
            if (cards.in < 0.5f) {
                draw_tiles(scroll, intro_t, up);
                if (up < 0.05f && !on_play && cards.in < 0.05f && fabsf(scroll - selected) < 0.15f && intro_t >= 60)
                    draw_selection(since_intro);
            }
            if (on_store) {
                text(364, 222, faded(WHITE, info_in), 30, tr("Store"));
                if (!item(selected)->id[0])
                    text(113, 420, faded(GREY, info_in), 19, tr("VitaForge is not installed"));
            } else {
                draw_scaled(tex_psvita, 355, 190, 135, 42, info_a);
                text(494, 222, faded(WHITE, info_in), 30, on_library ? tr("Game Library") : item(selected)->title);
                unsigned minutes = on_library ? 0 : play_seconds(item(selected)->id) / 60;
                if (minutes) {
                    char line[96];
                    if (minutes < 60)
                        snprintf(line, sizeof(line), "%s: %u min", tr("Time played"), minutes);
                    else
                        snprintf(line, sizeof(line), "%s: %u h %u min", tr("Time played"), minutes / 60, minutes % 60);
                    text(494, 254, faded(GREY, info_in), 19, line);
                }
                if (item(selected)->favorite && font)
                    draw_scaled(tex_heart, 494 + vita2d_font_text_width(font_for(30), 30, item(selected)->title) + 14, 202,
                                20, 19, info_a);
            }
            if (!on_store && logo && shown == current) {
                float w = vita2d_texture_get_width(logo), h = vita2d_texture_get_height(logo);
                float k = fminf(1.0f, fminf(340.0f / w, 140.0f / h));
                draw_scaled(logo, 113, 348 - h * k / 2, w * k, h * k, (unsigned)(fade * info_in));
            }
            // Down on PLAY: the button and the cards rise to meet you.
            play_lift += ((on_play && !on_top ? 1.0f : 0.0f) - play_lift) * ease(0.25f);
            float rise = 12 * play_lift;
            draw_scaled(on_play && tex_play_sel ? tex_play_sel : tex_play, 113 - rise / 2, 448 - rise, 276 + rise,
                        55 + rise / 4, info_a);
            if (font) {
                const char *label = tr(on_store || on_library ? "OPEN" : item(selected)->running ? "RESUME" : "PLAY");
                int w = vita2d_font_text_width(font_for(21), 21, label);
                text(251 - w / 2, 483 - (int)(rise * 0.85f), faded(on_play && tex_play_sel ? RGBA8(20, 22, 28, 255) : WHITE, info_in), 21, label);
            }
        } else {
            centred_text(280, WHITE, 24, tr("No games found"));
        }
        const char *note_text = artwork_status();
        if (note_text && font)
            text(940 - vita2d_font_text_width(font_for(17), 17, note_text), 528, GREY, 17, note_text);
        cards_draw(cards_game);
        if (finishing && repair_pop)
            draw_repair_pop();
        if (popped && update_pop)
            draw_update_pop();
        if (update_open)
            draw_update();
        else if (plugin_ask)
            draw_plugins();
        if (menu_open)
            draw_menu(&games[menu_game], menu_row);
        draw_opening(launch_in, launch_game, 0);
        panels_draw();

        vita2d_end_drawing();
        vita2d_swap_buffers();
    }
    return 0;
}
