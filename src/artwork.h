// Downloads covers, backgrounds and logos from SteamGridDB on a background thread.
// Results go to ART_OWN_DIR in the same file format MyShell uses.
#pragma once

#include <stddef.h>

#define ART_OWN_DIR "ux0:data/PS5ita/art"

// Animated covers are stored as animated/<id>.anim: this header, then `count` RGBA frames.
#define ANIM_SIZE       190
#define ANIM_MAX_FRAMES 48

typedef struct {
    char magic[4];                          // "HSA1"
    unsigned count;
    unsigned short delay_ms[ANIM_MAX_FRAMES];
} AnimHeader;

void artwork_start(void);

// Fetches a web page or file, waiting until it has it. Returns the HTTP status, 0 if the
// Vita is offline, or -1. free(*data) afterwards. The calling thread needs a big stack.
int web_get(const char *url, unsigned char **data, size_t *size);

// Updating PS5ita from its releases on GitHub. Both calls return at once; watch update_state().
enum { UPDATE_CHECKING, UPDATE_CURRENT, UPDATE_AVAILABLE, UPDATE_INSTALLING, UPDATE_READY,
       UPDATE_NONE_PUBLISHED, UPDATE_OFFLINE, UPDATE_FAILED };
void update_check(void);
void update_install(void);          // only after UPDATE_AVAILABLE
void update_repair(void);           // gets the files of this version that aren't here yet
int update_missing_files(void);     // 1 if there are any: an update by an older updater
int update_state(void);
const char *update_notes(void);    // what is new in it, once UPDATE_AVAILABLE
int update_percent(void);           // how far the download is, 0 to 100
const char *update_version(void);   // the version found, e.g. "v1.2.0"

// The SteamGridDB key: whether there is one, and saving one typed in by the user.
int artwork_has_key(void);
void artwork_set_key(const char *key);

// Queue a game. Without `force`, a game that was already searched for is skipped.
void artwork_request(const char *id, const char *title, int force);

// The same, for the game's animated cover.
void artwork_request_animated(const char *id, const char *title, int force);

// Returns 1 and fills id_out for each game that has received new pictures.
int artwork_finished(char id_out[10]);

// A line to show on screen, or NULL when there is nothing to say.
const char *artwork_status(void);
