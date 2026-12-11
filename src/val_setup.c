#include <vitasdk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <openssl/sha.h>

#include "artwork.h"
#include "release.h"
#include "taiconfig.h"
#include "val_setup.h"

#define TAI_DIR     "ur0:tai"
#define UR0_CONFIG  "ur0:tai/config.txt"
#define UX0_CONFIG  "ux0:tai/config.txt"      // taiHEN reads this one instead, if it exists
#define CONFIG_MAX  (64 * 1024)
#define VAL_DATA    "ux0:data/VitaAutoLauncher"
#define VAL_APP     "VALC00001"
#define VERSION_FILE VAL_DATA "/version.txt"
#define REPO         "Fanatiikon/vita-auto-launcher"
// not ".../releases/latest": that one leaves out pre-releases
#define NEWEST_URL   "https://api.github.com/repos/" REPO "/releases?per_page=1"
#define DOWNLOAD_URL "https://github.com/" REPO "/releases/download/%s/%s"
// not any deeper: the Vita refuses to create files nested too far down
#define STAGING     "ux0:data/val_pkg"

#define BUILT_IN(name) extern const unsigned char name[], name##_end[]
BUILT_IN(val_eboot);
BUILT_IN(val_param);
BUILT_IN(val_head);
BUILT_IN(val_icon);
BUILT_IN(val_template);
BUILT_IN(val_bg);
BUILT_IN(val_startup);
BUILT_IN(val_plugin);
BUILT_IN(val_cover);
#define SIZE(name) ((int)(name##_end - name))

static volatile int progress;

int val_progress(void) {
    return progress;
}

// ---------------------------------------------------------------- files

// The whole file, with a 0 after it. NULL if it can't be read.
static unsigned char *read_all(const char *path, int *size) {
    SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0)
        return NULL;
    int length = sceIoLseek32(fd, 0, SCE_SEEK_END);
    sceIoLseek32(fd, 0, SCE_SEEK_SET);
    unsigned char *data = length >= 0 && length < 4 * 1024 * 1024 ? malloc(length + 1) : NULL;
    if (data && sceIoRead(fd, data, length) != length) {
        free(data);
        data = NULL;
    }
    sceIoClose(fd);
    if (data) {
        data[length] = 0;
        if (size)
            *size = length;
    }
    return data;
}

static int exists(const char *path) {
    SceIoStat st;
    return sceIoGetstat(path, &st) >= 0;
}

static int holds(const char *path, const void *data, int size) {
    int length = 0;
    unsigned char *now = read_all(path, &length);
    int same = now && length == size && memcmp(now, data, size) == 0;
    free(now);
    return same;
}

// Why an install didn't work, for working out what is wrong.
static void note(const char *step, int result) {
    SceUID fd = sceIoOpen("ux0:data/PS5ita/val.log", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
    if (fd < 0)
        return;
    char line[160];
    snprintf(line, sizeof(line), "%s: 0x%08X\n", step, (unsigned)result);
    sceIoWrite(fd, line, strlen(line));
    sceIoClose(fd);
}

// Writes beside the file, checks what was written, and only then swaps it in, so a
// failure leaves the old file as it was.
static int replace_file(const char *path, const void *data, int size) {
    char fresh[160], old[160];
    snprintf(fresh, sizeof(fresh), "%s.new", path);
    snprintf(old, sizeof(old), "%s.old", path);
    SceUID fd = sceIoOpen(fresh, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
    if (fd < 0) {
        note(path, 0);
        note("  creating it", fd);
        return 0;
    }
    int written = sceIoWrite(fd, data, size);
    int closed = sceIoClose(fd);
    if (closed < 0 || written != size || !holds(fresh, data, size)) {
        note(path, size);
        note("  written", written);
        note("  closed", closed);
        sceIoRemove(fresh);
        return 0;
    }
    sceIoRemove(old);
    int had = exists(path);
    int moved = had ? sceIoRename(path, old) : 0;
    if (moved < 0) {
        note(path, 0);
        note("  setting the old one aside", moved);
        sceIoRemove(fresh);
        return 0;
    }
    moved = sceIoRename(fresh, path);
    if (moved < 0) {
        note(path, 0);
        note("  moving the new one in", moved);
        if (had)
            sceIoRename(old, path);
        return 0;
    }
    sceIoRemove(old);
    return 1;
}

// ---------------------------------------------------------------- the Vita's settings

static int loads(const char *file) {
    char *config = (char *)read_all(exists(UX0_CONFIG) ? UX0_CONFIG : UR0_CONFIG, NULL);
    int result = config && tai_loads(config, file);
    free(config);
    return result;
}

int val_has_cover(void) {
    return loads(COVER_FILE) && exists(TAI_DIR "/" COVER_FILE);
}

// Whether the installed plugins are the ones built into PS5ita.
static int built_in_installed(void) {
    return holds(TAI_DIR "/" PLUGIN_FILE, val_plugin, SIZE(val_plugin)) &&
           (!val_has_cover() || holds(TAI_DIR "/" COVER_FILE, val_cover, SIZE(val_cover)));
}

const char *val_version(void) {
    static char version[24];
    if (built_in_installed())
        return VAL_VERSION;
    version[0] = 0;
    char *saved = (char *)read_all(VERSION_FILE, NULL);
    if (saved)
        snprintf(version, sizeof(version), "%.*s", (int)strspn(saved, "0123456789."), saved);
    free(saved);
    return version;
}

int val_state(void) {
    if (!loads(PLUGIN_FILE) || !exists(TAI_DIR "/" PLUGIN_FILE))
        return VAL_NONE;
    if (built_in_installed())
        return VAL_CURRENT;
    return VAL_OTHER_VERSION;       // ours replaces whatever is there
}

// Changes one config file, keeping a copy of how it was.
static int change_config(const char *path, int plugin, int cover) {
    int size = 0;
    char *before = (char *)read_all(path, &size);
    if (!before || size >= CONFIG_MAX || (int)strlen(before) != size) {
        free(before);
        return 0;               // never replace settings we couldn't read properly
    }
    static char after[CONFIG_MAX + 256];
    int length = tai_edit(before, plugin, cover, after, sizeof(after));
    int ok = length >= 0;
    if (ok && (length != size || memcmp(before, after, size) != 0)) {
        char backup[128];
        snprintf(backup, sizeof(backup), "%s.val-backup", path);
        ok = replace_file(backup, before, size) && replace_file(path, after, length);
    }
    free(before);
    return ok;
}

static int change_settings(int plugin, int cover) {
    if (!exists(UR0_CONFIG) && !exists(UX0_CONFIG))
        return 0;
    // both, so it doesn't matter which one taiHEN ends up reading
    if (exists(UR0_CONFIG) && !change_config(UR0_CONFIG, plugin, cover))
        return 0;
    if (exists(UX0_CONFIG) && !change_config(UX0_CONFIG, plugin, cover))
        return 0;
    return 1;
}

// ---------------------------------------------------------------- install and remove

// Puts the two plugins in place and has the Vita load them.
static const char *install_plugins(const unsigned char *plugin, int plugin_size,
                                   const unsigned char *cover, int cover_size, int want_cover,
                                   const char *version) {
    int was_new = val_state() == VAL_NONE;
    sceIoMkdir(TAI_DIR, 0777);
    if (!replace_file(TAI_DIR "/" PLUGIN_FILE, plugin, plugin_size))
        return "Couldn't copy the plugin. Nothing was changed.";
    progress = 25;
    if (want_cover && !replace_file(TAI_DIR "/" COVER_FILE, cover, cover_size))
        return "Couldn't copy the black cover. Your settings were not changed.";
    progress = 35;
    if (!change_settings(1, want_cover))
        return "Couldn't change your plugin settings.";
    if (!want_cover)
        sceIoRemove(TAI_DIR "/" COVER_FILE);

    // someone installing it from here wants PS5ita to be what it opens
    sceIoMkdir(VAL_DATA, 0777);
    if (was_new || !exists(VAL_DATA "/config.txt")) {
        replace_file(VAL_DATA "/config.txt", "PS5ITA001", 9);
        sceIoRemove(VAL_DATA "/disabled");
    }
    replace_file(VERSION_FILE, version, strlen(version));
    return NULL;
}

const char *val_install(int cover) {
    progress = 10;
    const char *problem = install_plugins(val_plugin, SIZE(val_plugin), val_cover, SIZE(val_cover),
                                          cover, VAL_VERSION);
    if (problem)
        return problem;
    progress = 100;
    return NULL;
}

const char *val_set_cover(int cover) {
    progress = 30;
    // the cover that is already there, if there is one, so the versions stay matched
    if (cover && !exists(TAI_DIR "/" COVER_FILE) &&
        !replace_file(TAI_DIR "/" COVER_FILE, val_cover, SIZE(val_cover)))
        return "Couldn't copy the black cover. Your settings were not changed.";
    progress = 60;
    if (!change_settings(1, cover))
        return "Couldn't change your plugin settings.";
    progress = 100;
    return NULL;
}

const char *val_uninstall(void) {
    progress = 10;
    // out of the settings first: a plugin that is listed but missing is untidy
    if (!change_settings(0, 0))
        return "Couldn't change your plugin settings. Nothing was removed.";
    sceIoRemove(TAI_DIR "/" PLUGIN_FILE);
    sceIoRemove(TAI_DIR "/" COVER_FILE);
    sceIoRemove(VERSION_FILE);
    progress = 100;
    return NULL;
}

// ---------------------------------------------------------------- updates

static Release newer_plugin, newer_cover;

int val_check(void) {
    progress = 20;
    unsigned char *page;
    size_t size;
    int code = web_get(NEWEST_URL, &page, &size);
    progress = 80;
    int result = code == 0 ? VAL_OFFLINE : VAL_CHECK_FAILED;
    if (code == 200 && page && release_parse((const char *)page, PLUGIN_FILE, &newer_plugin) &&
        release_parse((const char *)page, COVER_FILE, &newer_cover))
        result = release_newer(newer_plugin.tag, val_version()) ? VAL_FOUND_NEWER : VAL_UP_TO_DATE;
    free(page);
    progress = 100;
    return result;
}

// Downloads one file of the release, and checks it is exactly the file GitHub described.
static unsigned char *download(const Release *release, const char *file) {
    char url[256];
    snprintf(url, sizeof(url), DOWNLOAD_URL, release->tag, file);
    unsigned char *data;
    size_t size;
    if (web_get(url, &data, &size) == 200 && data && size == (size_t)release->size && size > 4 &&
        memcmp(data, "SCE", 4) == 0) {
        unsigned char sum[SHA256_DIGEST_LENGTH];
        char hex[2 * SHA256_DIGEST_LENGTH + 1];
        SHA256(data, size, sum);
        for (int i = 0; i < SHA256_DIGEST_LENGTH; i++)
            snprintf(hex + 2 * i, 3, "%02x", sum[i]);
        if (strcmp(hex, release->sha256) == 0)
            return data;
    }
    free(data);
    return NULL;
}

const char *val_update(int cover) {
    progress = 5;
    // both downloads before anything is changed
    unsigned char *plugin = download(&newer_plugin, PLUGIN_FILE);
    progress = 15;
    unsigned char *new_cover = plugin ? download(&newer_cover, COVER_FILE) : NULL;
    const char *problem = "The download failed. Nothing was changed.";
    if (plugin && new_cover)
        problem = install_plugins(plugin, newer_plugin.size, new_cover, newer_cover.size, cover,
                                  newer_plugin.tag + (newer_plugin.tag[0] == 'v'));
    free(plugin);
    free(new_cover);
    if (!problem)
        progress = 100;
    return problem;
}
