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
    return release_newer(val_version(), VAL_VERSION) ? VAL_NEWER : VAL_OTHER_VERSION;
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

// ---------------------------------------------------------------- the app

static int promoter_start(void) {
    uint32_t opt[0x100] = { 0 };
    opt[1] = (uint32_t)&opt[0];
    uint32_t paf_args[] = { 0x400000, 0xEA60, 0x40000, 0, 0 };
    sceSysmoduleLoadModuleInternalWithArg(SCE_SYSMODULE_INTERNAL_PAF, sizeof(paf_args), paf_args, (void *)opt);
    int result = sceSysmoduleLoadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
    if (result < 0)
        return result;
    return scePromoterUtilityInit();
}

static void promoter_stop(void) {
    scePromoterUtilityExit();
    sceSysmoduleUnloadModuleInternal(SCE_SYSMODULE_INTERNAL_PROMOTER_UTIL);
}

#define APP_DIR "ux0:app/" VAL_APP

static int app_installed(void) {
    return exists(APP_DIR "/eboot.bin");
}

static int app_current(void) {
    return holds(APP_DIR "/eboot.bin", val_eboot, SIZE(val_eboot)) &&
           holds(APP_DIR "/plugins/" PLUGIN_FILE, val_plugin, SIZE(val_plugin)) &&
           holds(APP_DIR "/plugins/" COVER_FILE, val_cover, SIZE(val_cover));
}

// The files that change between versions, into `folder`.
static int copy_program(const char *folder) {
    char path[160];
    static const char *inside[] = { "plugins", "certs" };
    for (int i = 0; i < 2; i++) {
        snprintf(path, sizeof(path), "%s/%s", folder, inside[i]);
        sceIoMkdir(path, 0777);
    }
    int size = 0;
    unsigned char *certificates = read_all("app0:assets/certs/cacert.pem", &size);
    snprintf(path, sizeof(path), "%s/certs/cacert.pem", folder);
    int ok = certificates && replace_file(path, certificates, size);
    free(certificates);
    progress = 55;
#define COPY(name, file) \
    snprintf(path, sizeof(path), "%s/%s", folder, file); \
    ok = ok && replace_file(path, name, SIZE(name))
    COPY(val_plugin, "plugins/" PLUGIN_FILE);
    COPY(val_cover, "plugins/" COVER_FILE);
    progress = 65;
    COPY(val_eboot, "eboot.bin");               // last: it says the rest is there
    progress = 75;
    return ok;
}

static volatile int promote_returned;

static int promote_thread(SceSize args, void *argp) {
    note("install call returned", scePromoterUtilityPromotePkgWithRif(STAGING, 1));
    promote_returned = 1;
    return sceKernelExitDeleteThread(0);
}

// An app that is already there only needs its files replaced. Otherwise it is laid out
// in a folder and the system is asked to install it, as VitaShell would.
static int install_app(void) {
    if (app_installed())
        return app_current() || copy_program(APP_DIR);

    static const char *folders[] = { STAGING, STAGING "/sce_sys", STAGING "/sce_sys/package",
                                     STAGING "/sce_sys/livearea", STAGING "/sce_sys/livearea/contents" };
    for (unsigned i = 0; i < sizeof(folders) / sizeof(folders[0]); i++)
        sceIoMkdir(folders[i], 0777);
    int ok = copy_program(STAGING);
#define PUT(name, file) ok = ok && replace_file(STAGING "/" file, name, SIZE(name))
    PUT(val_param, "sce_sys/param.sfo");
    PUT(val_head, "sce_sys/package/head.bin");
    PUT(val_icon, "sce_sys/icon0.png");
    PUT(val_template, "sce_sys/livearea/contents/template.xml");
    PUT(val_bg, "sce_sys/livearea/contents/bg0.png");
    PUT(val_startup, "sce_sys/livearea/contents/startup.png");

    if (!ok || promoter_start() < 0)
        return 0;
    // From PS5ita that call installs the app but may never come back, so it gets a
    // thread of its own and we watch for the app to appear.
    promote_returned = 0;
    SceUID thread = sceKernelCreateThread("val_install", promote_thread, 0x10000100, 0x10000, 0, 0, NULL);
    if (thread < 0 || sceKernelStartThread(thread, 0, NULL) < 0) {
        promoter_stop();
        return 0;
    }
    int there = 0;
    for (int i = 0; !there && i < 120; i++) {          // a minute at most
        int returned = promote_returned;
        sceKernelDelayThread(500000);
        if (progress < 95)
            progress++;
        there = !exists(STAGING "/eboot.bin") && app_current();
        if (returned)
            break;
    }
    if (there)
        sceKernelDelayThread(2000000);                  // let it finish up
    if (promote_returned)
        promoter_stop();
    note("app is there", there);
    return there;
}

static void remove_app(void) {
    if (!exists("ux0:app/" VAL_APP "/eboot.bin") || promoter_start() < 0)
        return;
    int busy = scePromoterUtilityDeletePkg(VAL_APP) >= 0;
    for (int i = 0; busy && i < 600; i++) {
        if (scePromoterUtilityGetState(&busy) < 0)
            break;
        sceKernelDelayThread(100000);
    }
    promoter_stop();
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
    progress = 45;
    if (!install_app())
        return "Installed, but not the Vita Auto Launcher app.";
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
    progress = 50;
    remove_app();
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
