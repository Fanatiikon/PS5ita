#include "pspiso.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define SECTOR     2048
#define ICON_MAX   (512 * 1024)

typedef struct {
    FILE *f;
    uint32_t *index;        // of a .cso: where each block starts; NULL for a plain image
    uint32_t block, blocks;
    int shift;
} Disc;

static int disc_open(Disc *d, const char *path) {
    memset(d, 0, sizeof(*d));
    d->f = fopen(path, "rb");
    if (!d->f)
        return 0;
    uint8_t head[24];
    if (fread(head, 1, sizeof(head), d->f) != sizeof(head))
        return 0;
    if (memcmp(head, "CISO", 4) != 0)
        return 1;
    uint64_t total;
    memcpy(&total, head + 8, 8);
    memcpy(&d->block, head + 16, 4);
    d->shift = head[21];
    if (d->block != SECTOR || !total || total > 4ull << 30 || d->shift > 16)
        return 0;
    d->blocks = (uint32_t)(total / SECTOR);
    d->index = malloc((d->blocks + 1) * 4);
    return d->index && fread(d->index, 4, d->blocks + 1, d->f) == d->blocks + 1;
}

static void disc_close(Disc *d) {
    if (d->f)
        fclose(d->f);
    free(d->index);
}

static int disc_sector(Disc *d, uint32_t n, uint8_t *out) {
    if (!d->index)
        return fseek(d->f, (long)n * SECTOR, SEEK_SET) == 0 && fread(out, 1, SECTOR, d->f) == SECTOR;
    if (n >= d->blocks)
        return 0;
    long long from = (long long)(d->index[n] & 0x7FFFFFFF) << d->shift;
    long long to = (long long)(d->index[n + 1] & 0x7FFFFFFF) << d->shift;
    int plain = d->index[n] >> 31;
    long long size = plain ? SECTOR : to - from;
    uint8_t packed[SECTOR * 2];
    if (size <= 0 || size > (long long)sizeof(packed) || from > 0x7FFFFFFF ||
        fseek(d->f, (long)from, SEEK_SET) != 0 || fread(packed, 1, (size_t)size, d->f) != (size_t)size)
        return 0;
    if (plain) {
        memcpy(out, packed, SECTOR);
        return 1;
    }
    z_stream z;
    memset(&z, 0, sizeof(z));
    if (inflateInit2(&z, -15) != Z_OK)
        return 0;
    z.next_in = packed;
    z.avail_in = (unsigned)size;
    z.next_out = out;
    z.avail_out = SECTOR;
    inflate(&z, Z_FINISH);          // the padding after a block may upset it: the size tells
    int ok = z.total_out == SECTOR;
    inflateEnd(&z);
    return ok;
}

static uint32_t le32(const uint8_t *p) {
    return p[0] | p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

// Looks for a name in a directory, giving where it is and how long.
static int find(Disc *d, uint32_t at, uint32_t size, const char *name, uint32_t *where, uint32_t *length) {
    uint8_t s[SECTOR];
    int want = strlen(name);
    for (uint32_t done = 0; done < size && done < 64 * SECTOR; done += SECTOR) {
        if (!disc_sector(d, at + done / SECTOR, s))
            return 0;
        for (int i = 0; i + 34 <= SECTOR && s[i]; i += s[i]) {
            int n = s[i + 32];
            if (i + 33 + n > SECTOR)
                break;
            // files are listed as "NAME;1"
            if (n >= want && memcmp(s + i + 33, name, want) == 0 && (n == want || s[i + 33 + want] == ';')) {
                *where = le32(s + i + 2);
                *length = le32(s + i + 10);
                return 1;
            }
        }
    }
    return 0;
}

static uint8_t *load(Disc *d, uint32_t at, uint32_t length) {
    uint8_t *data = malloc(length + SECTOR);
    if (!data)
        return NULL;
    for (uint32_t done = 0; done < length; done += SECTOR)
        if (!disc_sector(d, at + done / SECTOR, data + done)) {
            free(data);
            return NULL;
        }
    return data;
}

static int sfo_text(const uint8_t *sfo, uint32_t size, const char *key, char *out, int out_size) {
    if (size < 20 || memcmp(sfo, "\0PSF", 4) != 0)
        return 0;
    uint32_t keys = le32(sfo + 8), values = le32(sfo + 12), count = le32(sfo + 16);
    for (uint32_t i = 0; i < count && 20 + (i + 1) * 16 <= size; i++) {
        const uint8_t *e = sfo + 20 + i * 16;
        uint32_t k = keys + (e[0] | e[1] << 8), len = le32(e + 4), v = values + le32(e + 12);
        if (k < size && v < size && len <= size - v && strncmp((const char *)sfo + k, key, size - k) == 0) {
            snprintf(out, out_size, "%.*s", (int)len, sfo + v);
            return 1;
        }
    }
    return 0;
}

int psp_iso_read(const char *path, char id[10], char *title, int title_size, const char *icon_out) {
    Disc d;
    uint8_t s[SECTOR], *sfo = NULL;
    uint32_t game, game_size, at, length;
    int ok = 0;
    if (!disc_open(&d, path) || !disc_sector(&d, 16, s) || memcmp(s + 1, "CD001", 5) != 0)
        goto done;
    if (!find(&d, le32(s + 156 + 2), le32(s + 156 + 10), "PSP_GAME", &game, &game_size))
        goto done;
    if (!find(&d, game, game_size, "PARAM.SFO", &at, &length) || length > 64 * 1024 || !(sfo = load(&d, at, length)))
        goto done;
    char disc_id[16] = "";
    if (!sfo_text(sfo, length, "DISC_ID", disc_id, sizeof(disc_id)) || strlen(disc_id) != 9)
        goto done;
    memcpy(id, disc_id, 10);
    if (!sfo_text(sfo, length, "TITLE", title, title_size))
        snprintf(title, title_size, "%s", id);
    for (char *c = title; *c; c++)
        if (*c == '\n' || *c == '\r')
            *c = ' ';
    ok = 1;
    if (icon_out && find(&d, game, game_size, "ICON0.PNG", &at, &length) && length && length <= ICON_MAX) {
        uint8_t *icon = load(&d, at, length);
        FILE *out = icon ? fopen(icon_out, "wb") : NULL;
        if (out) {
            fwrite(icon, 1, length, out);
            fclose(out);
        }
        free(icon);
    }
done:
    free(sfo);
    disc_close(&d);
    return ok;
}
