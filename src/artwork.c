#include <vitasdk.h>
#include <sys/socket.h>
#include <curl/curl.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/sha.h>
#include <openssl/ssl.h>
#include <png.h>
#include <jpeglib.h>
#include <webp/demux.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "artwork.h"
#include "i18n.h"
#include "release.h"
#include "vpk.h"

#define KEY_FILE     "ux0:data/MyShell/config/steamgriddb.key"     // saved there by MyShell
#define OWN_KEY      "ux0:data/PS5ita/steamgriddb.key"             // typed into PS5ita
#define CA_FILE      "app0:assets/certs/cacert.pem"
#define API          "https://www.steamgriddb.com/api/v2"
#define QUEUE_SIZE   256
#define MAX_DOWNLOAD (12 * 1024 * 1024)
#define MAX_PIXELS   (4096 * 2048)

typedef struct {
    char id[10];
    char title[96];
    int force;
    int animated;
    int update;       // 0: artwork, 1: look for a new PS5ita, 2: install it
} Job;

static Job queue[QUEUE_SIZE];
static int queue_head, queue_tail;
static char done_ids[QUEUE_SIZE][10];
static int done_head, done_tail;
static SceUID wake, lock;

static char status_text[128];
static volatile uint64_t status_until;      // microseconds of process time

static void say(int seconds, const char *fmt, const char *what) {
    snprintf(status_text, sizeof(status_text), fmt, what);
    status_until = sceKernelGetProcessTimeWide() + (uint64_t)seconds * 1000000;
}

const char *artwork_status(void) {
    return sceKernelGetProcessTimeWide() < status_until ? status_text : NULL;
}

// ---------------------------------------------------------------- network

// The toolkit's inet_pton accepts host names as if they were addresses. curl then leaves the
// site's name out of the secure handshake and servers refuse it. This one is strict.
// (Linked in place of the original with --wrap=inet_pton.)
int __real_inet_pton(int family, const char *text, void *out);

int __wrap_inet_pton(int family, const char *text, void *out) {
    if (family != AF_INET)
        return strchr(text, ':') ? __real_inet_pton(family, text, out) : 0;
    unsigned a, b, c, d;
    char extra;
    if (sscanf(text, "%3u.%3u.%3u.%3u%c", &a, &b, &c, &d, &extra) != 4 || a > 255 || b > 255 || c > 255 || d > 255)
        return 0;
    uint8_t *bytes = out;
    bytes[0] = a;
    bytes[1] = b;
    bytes[2] = c;
    bytes[3] = d;
    return 1;
}

typedef struct {
    uint8_t *data;
    size_t size;
} Buffer;

static size_t collect(char *chunk, size_t size, size_t n, void *user) {
    Buffer *b = user;
    size_t add = size * n;
    if (b->size + add > MAX_DOWNLOAD)
        return 0;
    uint8_t *grown = realloc(b->data, b->size + add + 1);
    if (!grown)
        return 0;
    memcpy(grown + b->size, chunk, add);
    b->data = grown;
    b->size += add;
    b->data[b->size] = 0;
    return add;
}

static char api_key[80];

// The list of certificate authorities, read into memory once. The secure connection library
// cannot be relied on to open an "app0:" path by itself (curl error 77).
static struct curl_blob *certificates(void) {
    static struct curl_blob ca;
    if (ca.data)
        return &ca;
    SceUID fd = sceIoOpen(CA_FILE, SCE_O_RDONLY, 0);
    if (fd < 0)
        return NULL;
    int size = sceIoLseek32(fd, 0, SCE_SEEK_END);
    sceIoLseek32(fd, 0, SCE_SEEK_SET);
    void *data = size > 0 ? malloc(size) : NULL;
    if (data && sceIoRead(fd, data, size) == size) {
        ca.data = data;
        ca.len = size;
        ca.flags = CURL_BLOB_NOCOPY;
    } else {
        free(data);
    }
    sceIoClose(fd);
    return ca.data ? &ca : NULL;
}

// Why a download failed, for working out what is wrong. The key is never written.
#define FAIL_LOG "ux0:data/PS5ita/artwork.log"

// Each certificate held in memory takes up a system lock, and the Vita runs out of those long
// before the whole list is loaded (curl then fails with error 77, or "out of memory"). So only
// the authorities behind SteamGridDB and GitHub are loaded, with a few spares in case they change.
static const char *const AUTHORITIES[] = { "GTS Root", "GlobalSign", "ISRG Root", "USERTrust", "Sectigo",
                                           "DigiCert Global", "SSL.com", "Amazon Root" };

static char certificate_trouble[200];    // why it didn't work, for the log

static int wanted(X509 *cert) {
    char name[256] = "";
    X509_NAME_oneline(X509_get_subject_name(cert), name, sizeof(name));
    for (unsigned i = 0; i < sizeof(AUTHORITIES) / sizeof(AUTHORITIES[0]); i++)
        if (strstr(name, AUTHORITIES[i]))
            return 1;
    return 0;
}

static CURLcode add_certificates(CURL *curl, void *ssl_context, void *user) {
    struct curl_blob *ca = certificates();
    X509_STORE *store = SSL_CTX_get_cert_store((SSL_CTX *)ssl_context);
    BIO *bio = ca ? BIO_new_mem_buf(ca->data, (int)ca->len) : NULL;
    int read = 0, added = 0;
    X509 *cert;
    ERR_clear_error();
    while (bio && store && (cert = PEM_read_bio_X509(bio, NULL, NULL, NULL))) {
        read++;
        if (wanted(cert) && X509_STORE_add_cert(store, cert))
            added++;
        X509_free(cert);
    }
    unsigned long error = ERR_peek_last_error();
    ERR_clear_error();                      // reaching the end of the file counts as one
    BIO_free(bio);
    if (added)
        return CURLE_OK;
    char text[128] = "";
    if (error)
        ERR_error_string_n(error, text, sizeof(text));
    snprintf(certificate_trouble, sizeof(certificate_trouble), "file %d, store %d, read %d, added 0 %s",
             ca != NULL, store != NULL, read, text);
    return CURLE_SSL_CACERT_BADFILE;
}

static void log_failure(const char *url, CURLcode rc, const char *why, long code) {
    SceUID fd = sceIoOpen(FAIL_LOG, SCE_O_WRONLY | SCE_O_CREAT, 0666);
    if (fd < 0)
        return;
    if (sceIoLseek32(fd, 0, SCE_SEEK_END) > 16384) {       // start over rather than grow for ever
        sceIoClose(fd);
        fd = sceIoOpen(FAIL_LOG, SCE_O_WRONLY | SCE_O_TRUNC, 0666);
        if (fd < 0)
            return;
    }
    SceDateTime now;
    sceRtcGetCurrentClockLocalTime(&now);
    char line[700];
    snprintf(line, sizeof(line), "%04d-%02d-%02d %02d:%02d  curl %d (%s) %s  http %ld  %.300s\n",
             now.year, now.month, now.day, now.hour, now.minute, (int)rc, curl_easy_strerror(rc), why, code, url);
    sceIoWrite(fd, line, strlen(line));
    if (certificate_trouble[0]) {
        sceIoWrite(fd, certificate_trouble, strlen(certificate_trouble));
        sceIoWrite(fd, "\n", 1);
        certificate_trouble[0] = 0;
    }
    sceIoClose(fd);
}

static volatile int percent;
static long expected;               // size of the update being downloaded, 0 for anything else

static int progress(void *user, curl_off_t total, curl_off_t now, curl_off_t up_total, curl_off_t up_now) {
    long long done = (long long)now * 100 / expected;
    percent = done > 100 ? 100 : (int)done;
    return 0;
}

// Returns the HTTP status, or -1 if the server couldn't be reached. The key is only sent to the API.
static int fetch(CURL *curl, const char *url, int with_key, Buffer *out) {
    out->data = NULL;
    out->size = 0;
    if (strncmp(url, "https://", 8) != 0)
        return -1;
    struct curl_slist *headers = NULL;
    if (with_key) {
        char line[128];
        snprintf(line, sizeof(line), "Authorization: Bearer %s", api_key);
        headers = curl_slist_append(NULL, line);
    }
    curl_easy_reset(curl);
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_CAINFO, NULL);
    curl_easy_setopt(curl, CURLOPT_CAPATH, NULL);
    curl_easy_setopt(curl, CURLOPT_SSL_CTX_FUNCTION, add_certificates);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "PS5ita/1.0");
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, expected ? 300L : 45L);
    if (expected) {
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progress);
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    }
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, collect);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, out);
    char why[CURL_ERROR_SIZE] = "";
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, why);
    CURLcode rc = curl_easy_perform(curl);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    curl_slist_free_all(headers);
    if (rc != CURLE_OK || code != 200)
        log_failure(url, rc, why, code);
    if (rc != CURLE_OK || !out->data) {
        free(out->data);
        out->data = NULL;
        sceClibPrintf("artwork: request failed: %s (%s)\n", curl_easy_strerror(rc), why);
        return -1;
    }
    return (int)code;
}

// ---------------------------------------------------------------- just enough JSON

// The number after the first "id": in the "data" list, or 0.
static long first_id(const char *json) {
    const char *at = strstr(json, "\"data\"");
    at = at ? strstr(at, "\"id\":") : NULL;
    return at ? strtol(at + 5, NULL, 10) : 0;
}

// The first "url" string in the "data" list.
static int first_url(const char *json, char *out, int size) {
    const char *at = strstr(json, "\"data\"");
    at = at ? strstr(at, "\"url\":\"") : NULL;
    if (!at)
        return 0;
    at += 7;
    int n = 0;
    while (*at && *at != '"' && n < size - 1) {
        if (*at == '\\' && at[1])
            at++;                       // "\/" is just "/"
        out[n++] = *at++;
    }
    out[n] = 0;
    return *at == '"' && n > 0;
}

// ---------------------------------------------------------------- pictures

typedef struct {
    uint8_t *px;     // RGBA
    int w, h;
} Picture;

static int decode_png(const Buffer *b, Picture *p) {
    png_image image;
    memset(&image, 0, sizeof(image));
    image.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_memory(&image, b->data, b->size))
        return 0;
    if ((uint64_t)image.width * image.height > MAX_PIXELS) {
        png_image_free(&image);
        return 0;
    }
    image.format = PNG_FORMAT_RGBA;
    p->w = image.width;
    p->h = image.height;
    p->px = malloc(PNG_IMAGE_SIZE(image));
    if (!p->px || !png_image_finish_read(&image, NULL, p->px, 0, NULL)) {
        png_image_free(&image);
        free(p->px);
        return 0;
    }
    return 1;
}

struct jpeg_failure {
    struct jpeg_error_mgr base;
    jmp_buf back;
};

static void jpeg_fail(j_common_ptr info) {
    longjmp(((struct jpeg_failure *)info->err)->back, 1);
}

static int decode_jpeg(const Buffer *b, Picture *p) {
    struct jpeg_decompress_struct info;
    struct jpeg_failure failure;
    uint8_t *volatile pixels = NULL;
    uint8_t *volatile row = NULL;
    info.err = jpeg_std_error(&failure.base);
    failure.base.error_exit = jpeg_fail;
    if (setjmp(failure.back)) {
        jpeg_destroy_decompress(&info);
        free(pixels);
        free(row);
        return 0;
    }
    jpeg_create_decompress(&info);
    jpeg_mem_src(&info, b->data, b->size);
    jpeg_read_header(&info, TRUE);
    info.out_color_space = JCS_RGB;
    if (info.image_width >= 1900) {     // half size is still plenty for a 960-wide screen
        info.scale_num = 1;
        info.scale_denom = 2;
    }
    jpeg_start_decompress(&info);
    int w = info.output_width, h = info.output_height;
    if ((uint64_t)w * h > MAX_PIXELS)
        longjmp(failure.back, 1);
    pixels = malloc(w * h * 4);
    row = malloc(w * 3);
    if (!pixels || !row)
        longjmp(failure.back, 1);
    while ((int)info.output_scanline < h) {
        int y = info.output_scanline;
        JSAMPROW rows[1] = { row };
        jpeg_read_scanlines(&info, rows, 1);
        for (int x = 0; x < w; x++) {
            uint8_t *d = pixels + (y * w + x) * 4;
            d[0] = row[x * 3];
            d[1] = row[x * 3 + 1];
            d[2] = row[x * 3 + 2];
            d[3] = 255;
        }
    }
    jpeg_finish_decompress(&info);
    jpeg_destroy_decompress(&info);
    free(row);
    p->px = pixels;
    p->w = w;
    p->h = h;
    return 1;
}

static int decode(const Buffer *b, Picture *p) {
    if (b->size > 8 && !memcmp(b->data, "\x89PNG", 4))
        return decode_png(b, p);
    if (b->size > 3 && b->data[0] == 0xFF && b->data[1] == 0xD8)
        return decode_jpeg(b, p);
    return 0;
}

// Scales the area (sx, sy, sw, sh) of src to dw x dh, averaging the pixels that fall together.
static uint8_t *scale(const Picture *src, int sx, int sy, int sw, int sh, int dw, int dh) {
    uint8_t *out = malloc(dw * dh * 4);
    if (!out)
        return NULL;
    for (int y = 0; y < dh; y++) {
        int y0 = sy + y * sh / dh, y1 = sy + (y + 1) * sh / dh;
        if (y1 <= y0)
            y1 = y0 + 1;
        for (int x = 0; x < dw; x++) {
            int x0 = sx + x * sw / dw, x1 = sx + (x + 1) * sw / dw;
            if (x1 <= x0)
                x1 = x0 + 1;
            uint32_t r = 0, g = 0, b = 0, a = 0, n = 0;
            for (int j = y0; j < y1; j++) {
                const uint8_t *s = src->px + (j * src->w + x0) * 4;
                for (int i = x0; i < x1; i++, s += 4) {
                    r += s[0] * s[3];       // see-through pixels shouldn't tint the edges
                    g += s[1] * s[3];
                    b += s[2] * s[3];
                    a += s[3];
                    n++;
                }
            }
            uint8_t *d = out + (y * dw + x) * 4;
            d[0] = a ? r / a : 0;
            d[1] = a ? g / a : 0;
            d[2] = a ? b / a : 0;
            d[3] = a / n;
        }
    }
    return out;
}

static int save(const char *folder, const char *id, const uint8_t *px, int w, int h) {
    char path[160], temp[170];
    snprintf(path, sizeof(path), ART_OWN_DIR "/%s", folder);
    sceIoMkdir(path, 0777);
    snprintf(path, sizeof(path), ART_OWN_DIR "/%s/%s.bin", folder, id);
    snprintf(temp, sizeof(temp), "%s.tmp", path);
    uint8_t header[56] = "MSC1";
    uint32_t uw = w, uh = h, bytes = w * h * 4;
    memcpy(header + 40, &uw, 4);
    memcpy(header + 44, &uh, 4);
    memcpy(header + 48, &bytes, 4);
    SceUID fd = sceIoOpen(temp, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0)
        return 0;
    int ok = sceIoWrite(fd, header, sizeof(header)) == sizeof(header) && sceIoWrite(fd, px, bytes) == (int)bytes;
    sceIoClose(fd);
    if (ok) {
        sceIoRemove(path);
        ok = sceIoRename(temp, path) >= 0;
    }
    if (!ok)
        sceIoRemove(temp);
    return ok;
}

// ---------------------------------------------------------------- one game

enum { COVER, BACKGROUND, LOGO, KINDS };

static const struct {
    const char *query;      // %ld is the SteamGridDB game number
    const char *folder;
} kinds[KINDS] = {
    { API "/grids/game/%ld?dimensions=512x512,1024x1024&types=static&mimes=image/png,image/jpeg&nsfw=false", "covers205" },
    { API "/heroes/game/%ld?dimensions=1920x620,1600x650&types=static&mimes=image/png,image/jpeg&nsfw=false", "backgrounds960" },
    { API "/logos/game/%ld?types=static&mimes=image/png&nsfw=false", "logos_processed" },
};

static int fetch_kind(CURL *curl, long game, int kind, const char *id) {
    char url[512];
    snprintf(url, sizeof(url), kinds[kind].query, game);
    Buffer list;
    if (fetch(curl, url, 1, &list) != 200) {
        free(list.data);
        return 0;
    }
    int found = first_url((const char *)list.data, url, sizeof(url));
    free(list.data);
    if (!found)
        return 0;
    Buffer file;
    if (fetch(curl, url, 0, &file) != 200) {
        free(file.data);
        return 0;
    }
    Picture p;
    int ok = decode(&file, &p);
    free(file.data);
    if (!ok)
        return 0;
    uint8_t *out = NULL;
    int w = 0, h = 0;
    if (kind == LOGO) {                 // fit inside the logo space, never enlarged
        w = p.w;
        h = p.h;
        if (w > 340) {
            h = h * 340 / w;
            w = 340;
        }
        if (h > 140) {
            w = w * 140 / h;
            h = 140;
        }
        if (w > 0 && h > 0)
            out = scale(&p, 0, 0, p.w, p.h, w, h);
    } else {                            // fill the space, trimming whichever sides stick out
        w = kind == COVER ? 205 : 960;
        h = kind == COVER ? 205 : 544;
        int sw = p.w, sh = p.w * h / w;
        if (sh > p.h) {
            sh = p.h;
            sw = p.h * w / h;
        }
        out = scale(&p, (p.w - sw) / 2, (p.h - sh) / 2, sw, sh, w, h);
    }
    free(p.px);
    ok = out && save(kinds[kind].folder, id, out, w, h);
    free(out);
    return ok;
}

// Drops the trademark signs that games put in their titles.
static void plain_title(const char *in, char *out, int size) {
    int n = 0;
    while (*in && n < size - 1) {
        if (!strncmp(in, "\xE2\x84\xA2", 3))
            in += 3;
        else if (!strncmp(in, "\xC2\xAE", 2) || !strncmp(in, "\xC2\xA9", 2))
            in += 2;
        else
            out[n++] = *in++;
    }
    out[n] = 0;
}

// Games already searched for, so they aren't looked up again on every start.
static void tried_path(const Job *job, char *out, int size) {
    snprintf(out, size, ART_OWN_DIR "/tried/%s%s", job->id, job->animated ? ".anim" : "");
}

static void mark_tried(const Job *job) {
    char path[96];
    sceIoMkdir(ART_OWN_DIR "/tried", 0777);
    tried_path(job, path, sizeof(path));
    SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT, 0666);
    if (fd >= 0)
        sceIoClose(fd);
}

// ---------------------------------------------------------------- animated covers

// Turns an animated WebP into our frame file, keeping at most ANIM_MAX_FRAMES evenly spaced ones.
static int convert_animation(const Buffer *file, const char *id) {
    WebPData data = { file->data, file->size };
    WebPAnimDecoderOptions options;
    if (!WebPAnimDecoderOptionsInit(&options))
        return 0;
    options.color_mode = MODE_RGBA;
    WebPAnimDecoder *dec = WebPAnimDecoderNew(&data, &options);
    if (!dec)
        return 0;
    WebPAnimInfo info;
    int ok = WebPAnimDecoderGetInfo(dec, &info) && info.frame_count > 1 &&
             (uint64_t)info.canvas_width * info.canvas_height <= 1100 * 1100;
    char path[160], temp[170];
    sceIoMkdir(ART_OWN_DIR "/animated", 0777);
    snprintf(path, sizeof(path), ART_OWN_DIR "/animated/%s.anim", id);
    snprintf(temp, sizeof(temp), "%s.tmp", path);
    SceUID fd = ok ? sceIoOpen(temp, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666) : -1;
    ok = fd >= 0;
    AnimHeader header;
    memset(&header, 0, sizeof(header));
    memcpy(header.magic, "HSA1", 4);
    if (ok)
        ok = sceIoWrite(fd, &header, sizeof(header)) == sizeof(header);    // rewritten at the end
    unsigned step = ok ? (info.frame_count + ANIM_MAX_FRAMES - 1) / ANIM_MAX_FRAMES : 1;
    int before = 0;
    for (unsigned i = 0; ok && WebPAnimDecoderHasMoreFrames(dec); i++) {
        uint8_t *canvas;
        int ends_at;                    // milliseconds from the start
        if (!WebPAnimDecoderGetNext(dec, &canvas, &ends_at)) {
            ok = 0;
            break;
        }
        int length = ends_at - before;
        before = ends_at;
        if (i % step == 0 && header.count < ANIM_MAX_FRAMES) {
            Picture p = { canvas, (int)info.canvas_width, (int)info.canvas_height };
            int side = p.w < p.h ? p.w : p.h;
            uint8_t *frame = scale(&p, (p.w - side) / 2, (p.h - side) / 2, side, side, ANIM_SIZE, ANIM_SIZE);
            int bytes = ANIM_SIZE * ANIM_SIZE * 4;
            ok = frame && sceIoWrite(fd, frame, bytes) == bytes;
            free(frame);
            header.count++;
        }
        if (header.count) {             // skipped frames add to the one before them
            unsigned total = header.delay_ms[header.count - 1] + (length > 0 ? length : 0);
            header.delay_ms[header.count - 1] = total > 60000 ? 60000 : total;
        }
    }
    WebPAnimDecoderDelete(dec);
    if (fd >= 0) {
        if (ok) {
            sceIoLseek32(fd, 0, SCE_SEEK_SET);
            ok = header.count > 1 && sceIoWrite(fd, &header, sizeof(header)) == sizeof(header);
        }
        sceIoClose(fd);
        if (ok) {
            sceIoRemove(path);
            ok = sceIoRename(temp, path) >= 0;
        }
        if (!ok)
            sceIoRemove(temp);
    }
    return ok;
}

static int fetch_animated(CURL *curl, long game, const char *id) {
    char url[512];
    snprintf(url, sizeof(url),
             API "/grids/game/%ld?dimensions=512x512,1024x1024&types=animated&mimes=image/webp&nsfw=false", game);
    Buffer list;
    if (fetch(curl, url, 1, &list) != 200) {
        free(list.data);
        return 0;
    }
    int found = first_url((const char *)list.data, url, sizeof(url));
    free(list.data);
    if (!found)
        return 0;
    Buffer file;
    int ok = fetch(curl, url, 0, &file) == 200 && convert_animation(&file, id);
    free(file.data);
    return ok;
}

static void download(CURL *curl, const Job *job) {
    char title[96];
    plain_title(job->title, title, sizeof(title));
    say(60, tr(job->animated ? "Getting animated cover: %s" : "Getting artwork: %s"), title);

    char *escaped = curl_easy_escape(curl, title, 0);
    if (!escaped)
        return;
    char url[512];
    snprintf(url, sizeof(url), API "/search/autocomplete/%s", escaped);
    curl_free(escaped);
    Buffer found;
    int code = fetch(curl, url, 1, &found);
    if (code == 401 || code == 403) {
        say(8, "%s", tr("SteamGridDB didn't accept your key"));
        free(found.data);
        return;
    }
    if (code != 200) {
        say(8, "%s", tr("Couldn't reach SteamGridDB"));
        free(found.data);
        return;
    }
    long game = first_id((const char *)found.data);
    free(found.data);
    int saved = 0;
    if (job->animated) {
        if (game > 0)
            saved = fetch_animated(curl, game, job->id);
    } else {
        for (int kind = 0; game > 0 && kind < KINDS; kind++)
            saved += fetch_kind(curl, game, kind, job->id);
    }
    mark_tried(job);
    if (!saved) {
        if (job->animated)
            status_until = 0;           // many games simply don't have one
        else
            say(5, tr("No artwork found for %s"), title);
        return;
    }
    say(3, tr("Artwork added: %s"), title);
    sceKernelLockMutex(lock, 1, NULL);
    memcpy(done_ids[done_tail % QUEUE_SIZE], job->id, sizeof(job->id));
    done_tail++;
    sceKernelUnlockMutex(lock, 1);
}

// ---------------------------------------------------------------- updates

#define LATEST_URL   "https://api.github.com/repos/Fanatiikon/PS5ita/releases/latest"
// The whole VPK: the program and the pictures, sounds and font that come with it. (The
// releases still carry eboot2.bin, which versions up to 2.2.2 take instead.)
#define ASSET        "PS5ita.vpk"
#define DOWNLOAD_URL "https://github.com/Fanatiikon/PS5ita/releases/download/%s/" ASSET
#define APP_DIR      "ux0:app/PS5ITA001/"
#define PROGRAM      APP_DIR "eboot.bin"
#define THIS_URL     "https://api.github.com/repos/Fanatiikon/PS5ita/releases/tags/v" APP_VERSION

// Files that arrived with newer releases. Updaters up to 2.2.2 only replace the program, so
// after one of those they are still to be fetched. Add to this when a release adds files.
static const char *ADDED[] = { "assets/ui/button_square.png", "assets/ui/button_triangle.png" };
#define ADDED_COUNT (int)(sizeof(ADDED) / sizeof(ADDED[0]))

int update_missing_files(void) {
    for (int i = 0; i < ADDED_COUNT; i++) {
        char path[160];
        SceIoStat st;
        snprintf(path, sizeof(path), "app0:%s", ADDED[i]);
        if (sceIoGetstat(path, &st) < 0)
            return 1;
    }
    return 0;
}

// Whether the package has all of them. Without this, a release that lacks them would be
// installed again and again.
static int has_added(const Buffer *b) {
    int found = 0, left = 0;
    size_t at = 0;
    VpkFile file;
    while (vpk_next(b->data, b->size, &at, &left, &file) == 1)
        for (int i = 0; i < ADDED_COUNT; i++)
            found += strcmp(file.name, ADDED[i]) == 0;
    return found == ADDED_COUNT;
}

static Release latest;
static char latest_notes[2048];
static volatile int update_now = UPDATE_CHECKING;

static void check_for_update(CURL *curl) {
    Buffer b;
    int code = fetch(curl, LATEST_URL, 0, &b);
    if (code == 404)
        update_now = UPDATE_NONE_PUBLISHED;
    else if (code != 200)
        update_now = UPDATE_FAILED;
    else if (!release_parse((const char *)b.data, ASSET, &latest))
        update_now = UPDATE_NONE_PUBLISHED;
    else {
        release_notes((const char *)b.data, latest_notes, sizeof(latest_notes));
        update_now = release_newer(latest.tag, APP_VERSION) ? UPDATE_AVAILABLE : UPDATE_CURRENT;
    }
    free(b.data);
}

// The download must be exactly the file GitHub described, and a zip file.
static int genuine(const Buffer *b) {
    if (!b->data || b->size != (size_t)latest.size || b->size < 4 || memcmp(b->data, "PK\3\4", 4) != 0)
        return 0;
    unsigned char sum[SHA256_DIGEST_LENGTH];
    char hex[2 * SHA256_DIGEST_LENGTH + 1];
    SHA256(b->data, b->size, sum);
    for (int i = 0; i < SHA256_DIGEST_LENGTH; i++)
        snprintf(hex + 2 * i, 3, "%02x", sum[i]);
    return strcmp(hex, latest.sha256) == 0;
}

static void log_update(const char *step, int result) {
    SceUID fd = sceIoOpen(FAIL_LOG, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_APPEND, 0666);
    if (fd < 0)
        return;
    char line[96];
    snprintf(line, sizeof(line), "update: %s 0x%08X\n", step, (unsigned)result);
    sceIoWrite(fd, line, strlen(line));
    sceIoClose(fd);
}

// Whether the file there already holds exactly this.
static int unchanged(const char *path, const uint8_t *data, int size) {
    SceIoStat st;
    if (sceIoGetstat(path, &st) < 0 || (int)st.st_size != size)
        return 0;
    SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0)
        return 0;
    uint8_t *old = malloc(size ? size : 1);
    int same = old && sceIoRead(fd, old, size) == size && memcmp(old, data, size) == 0;
    free(old);
    sceIoClose(fd);
    return same;
}

// Every folder on the way to a file inside the app.
static void make_folders(const char *path) {
    char folder[192];
    for (const char *slash = path + strlen(APP_DIR); (slash = strchr(slash, '/')) != NULL; slash++) {
        snprintf(folder, sizeof(folder), "%.*s", (int)(slash - path), path);
        sceIoMkdir(folder, 0777);
    }
}

static int write_new(const char *path, const uint8_t *data, int size) {
    SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
    if (fd < 0) {
        log_update("creating a new file", fd);
        return 0;
    }
    int written = sceIoWrite(fd, data, size);
    int result = sceIoClose(fd);
    if (result < 0 || written != size) {
        log_update("writing a new file", written < 0 ? written : result);
        sceIoRemove(path);
        return 0;
    }
    return 1;
}

#define MAX_CHANGED 200

// Unpacks what changed next to the old files, then swaps them in, the program last: until
// every file is written nothing is touched. The old program is kept as .old.
// Your own pictures, sounds and fonts are in ux0:data/PS5ita, which this never touches.
static int put_in_place(const Buffer *b) {
    // A running app's own folder is locked. Letting go of app0: unlocks it; nothing more can
    // be read from the app's files after this, so PS5ita has to be closed afterwards.
    int result = sceAppMgrUmount("app0:");
    if (result < 0)
        log_update("unlocking the app folder", result);

    static char changed[MAX_CHANGED][128];
    int count = 0, program = 0, good = 1, left = 0, more;
    size_t at = 0;
    VpkFile file;
    while (good && (more = vpk_next(b->data, b->size, &at, &left, &file)) != 0) {
        if (more < 0) {
            log_update("reading the package", count);
            good = 0;
        } else if (vpk_wanted(file.name)) {
            char path[192], fresh[200];
            snprintf(path, sizeof(path), APP_DIR "%s", file.name);
            snprintf(fresh, sizeof(fresh), "%s.new", path);
            uint8_t *data = vpk_unpack(&file);
            int is_program = strcmp(file.name, "eboot.bin") == 0;
            if (!data || (is_program && (file.size < 4 || memcmp(data, "SCE", 4) != 0))) {
                log_update("unpacking a file", count);
                good = 0;
            } else if (is_program || !unchanged(path, data, file.size)) {
                make_folders(path);
                if (count >= MAX_CHANGED || !write_new(fresh, data, file.size)) {
                    good = 0;
                } else if (is_program) {
                    program = 1;
                } else {
                    snprintf(changed[count++], sizeof(changed[0]), "%s", file.name);
                }
            }
            free(data);
        }
    }
    good = good && program;

    for (int i = 0; i < count; i++) {
        char path[192], fresh[200];
        snprintf(path, sizeof(path), APP_DIR "%s", changed[i]);
        snprintf(fresh, sizeof(fresh), "%s.new", path);
        if (good) {
            sceIoRemove(path);
            result = sceIoRename(fresh, path);
            if (result < 0) {
                log_update("moving a new file in", result);
                good = 0;
            }
        }
        if (!good)
            sceIoRemove(fresh);
    }
    if (!good) {
        sceIoRemove(PROGRAM ".new");
        return 0;
    }
    sceIoRemove(PROGRAM ".old");
    result = sceIoRename(PROGRAM, PROGRAM ".old");
    if (result < 0) {
        log_update("setting the old version aside", result);
        sceIoRemove(PROGRAM ".new");
        return 0;
    }
    result = sceIoRename(PROGRAM ".new", PROGRAM);
    if (result < 0) {
        log_update("moving the new version in", result);
        sceIoRename(PROGRAM ".old", PROGRAM);          // put things back
        return 0;
    }
    return 1;
}

static void install_update(CURL *curl, int repair) {
    char url[256];
    snprintf(url, sizeof(url), DOWNLOAD_URL, latest.tag);
    Buffer b;
    expected = latest.size;
    int code = fetch(curl, url, 0, &b);
    expected = 0;
    int good = code == 200 && genuine(&b) && (!repair || has_added(&b));
    if (code == 200 && !good)
        log_update("download did not match, size", (int)b.size);
    update_now = good && put_in_place(&b) ? UPDATE_READY : UPDATE_FAILED;
    free(b.data);
}

static void repair_files(CURL *curl) {
    Buffer b;
    int code = fetch(curl, THIS_URL, 0, &b);
    int found = code == 200 && release_parse((const char *)b.data, ASSET, &latest);
    free(b.data);
    if (found)
        install_update(curl, 1);
    else
        update_now = UPDATE_FAILED;
}

// ---------------------------------------------------------------- thread

int artwork_has_key(void) {
    SceIoStat st;
    return sceIoGetstat(OWN_KEY, &st) >= 0 || sceIoGetstat(KEY_FILE, &st) >= 0;
}

void artwork_set_key(const char *key) {
    sceIoMkdir("ux0:data/PS5ita", 0777);
    SceUID fd = sceIoOpen(OWN_KEY, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd < 0)
        return;
    sceIoWrite(fd, key, strlen(key));
    sceIoClose(fd);
}

// One typed into PS5ita wins; otherwise MyShell's, if it is there.
static int read_key(void) {
    SceUID fd = sceIoOpen(OWN_KEY, SCE_O_RDONLY, 0);
    if (fd < 0)
        fd = sceIoOpen(KEY_FILE, SCE_O_RDONLY, 0);
    if (fd < 0)
        return 0;
    int n = sceIoRead(fd, api_key, sizeof(api_key) - 1);
    sceIoClose(fd);
    if (n < 0)
        n = 0;
    api_key[n] = 0;
    api_key[strcspn(api_key, " \r\n\t")] = 0;
    return api_key[0] != 0;
}

static int online(void) {
    int state = 0;
    return sceNetCtlInetGetState(&state) >= 0 && state == SCE_NETCTL_STATE_CONNECTED;
}

// The network is only set up once something needs it.
static CURL *network(CURL *curl) {
    static char net_memory[1024 * 1024];
    static int started;
    if (curl)
        return curl;
    if (!started++) {
        sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
        SceNetInitParam param = { net_memory, sizeof(net_memory), 0 };
        sceNetInit(&param);
        sceNetCtlInit();
        curl_global_init(CURL_GLOBAL_DEFAULT);
    }
    return curl_easy_init();
}

int web_get(const char *url, unsigned char **data, size_t *size) {
    *data = NULL;
    *size = 0;
    CURL *curl = network(NULL);
    if (!curl)
        return -1;
    if (!online()) {
        curl_easy_cleanup(curl);
        return 0;
    }
    Buffer b;
    int code = fetch(curl, url, 0, &b);
    curl_easy_cleanup(curl);
    *data = b.data;
    *size = b.size;
    return code;
}

static int artwork_thread(SceSize args, void *argp) {
    CURL *curl = NULL;
    while (1) {
        sceKernelWaitSema(wake, 1, NULL);
        sceKernelLockMutex(lock, 1, NULL);
        Job job = queue[queue_head % QUEUE_SIZE];
        queue_head++;
        sceKernelUnlockMutex(lock, 1);

        if (job.update) {
            if (!(curl = network(curl)))
                update_now = UPDATE_FAILED;
            else if (!online())
                update_now = UPDATE_OFFLINE;
            else if (job.update == 1)
                check_for_update(curl);
            else if (job.update == 2)
                install_update(curl, 0);
            else
                repair_files(curl);
            continue;
        }
        if (!job.force) {
            char path[96];
            SceIoStat st;
            tried_path(&job, path, sizeof(path));
            if (sceIoGetstat(path, &st) >= 0)
                continue;
        }
        if (!read_key()) {
            if (job.force)
                say(8, "%s", tr("No SteamGridDB key. Add one in Settings, Artwork."));
            continue;
        }
        if (!(curl = network(curl)))
            continue;
        if (!online()) {
            if (job.force)
                say(5, "%s", tr("Connect to Wi-Fi to get artwork"));
            continue;
        }
        download(curl, &job);
    }
    return 0;
}

void artwork_start(void) {
    sceIoMkdir("ux0:data/PS5ita", 0777);
    sceIoMkdir(ART_OWN_DIR, 0777);
    wake = sceKernelCreateSema("artwork_wake", 0, 0, QUEUE_SIZE, NULL);
    lock = sceKernelCreateMutex("artwork_lock", 0, 0, NULL);
    SceUID t = sceKernelCreateThread("artwork", artwork_thread, 0x10000100 + 30, 0x40000, 0, 0, NULL);
    if (t >= 0)
        sceKernelStartThread(t, 0, NULL);
}

static void enqueue(const char *id, const char *title, int force, int animated) {
    sceKernelLockMutex(lock, 1, NULL);
    if (queue_tail - queue_head < QUEUE_SIZE) {
        Job *job = &queue[queue_tail % QUEUE_SIZE];
        snprintf(job->id, sizeof(job->id), "%.9s", id);
        snprintf(job->title, sizeof(job->title), "%s", title);
        job->force = force;
        job->animated = animated;
        job->update = 0;
        queue_tail++;
        sceKernelSignalSema(wake, 1);
    }
    sceKernelUnlockMutex(lock, 1);
}

static void enqueue_update(int what) {
    sceKernelLockMutex(lock, 1, NULL);
    if (queue_tail - queue_head < QUEUE_SIZE) {
        Job *job = &queue[queue_tail % QUEUE_SIZE];
        memset(job, 0, sizeof(*job));
        job->update = what;
        queue_tail++;
        sceKernelSignalSema(wake, 1);
    } else {
        update_now = UPDATE_FAILED;
    }
    sceKernelUnlockMutex(lock, 1);
}

void update_check(void) {
    update_now = UPDATE_CHECKING;
    enqueue_update(1);
}

void update_install(void) {
    percent = 0;
    update_now = UPDATE_INSTALLING;
    enqueue_update(2);
}

const char *update_notes(void) {
    return latest_notes;
}

void update_repair(void) {
    percent = 0;
    update_now = UPDATE_INSTALLING;
    enqueue_update(3);
}

int update_percent(void) {
    return percent;
}

int update_state(void) {
    return update_now;
}

const char *update_version(void) {
    return latest.tag;
}

void artwork_request(const char *id, const char *title, int force) {
    enqueue(id, title, force, 0);
}

void artwork_request_animated(const char *id, const char *title, int force) {
    enqueue(id, title, force, 1);
}

int artwork_finished(char id_out[10]) {
    int got = 0;
    sceKernelLockMutex(lock, 1, NULL);
    if (done_head < done_tail) {
        memcpy(id_out, done_ids[done_head % QUEUE_SIZE], 10);
        done_head++;
        got = 1;
    }
    sceKernelUnlockMutex(lock, 1);
    return got;
}
