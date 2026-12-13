#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include "vpk.h"

static uint32_t le16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | le16(p + 2) << 16; }

int vpk_next(const uint8_t *zip, size_t size, size_t *at, int *left, VpkFile *out) {
    if (!*at) {                                 // find the list of files, at the end
        if (size < 22)
            return -1;
        for (size_t end = size - 22; ; end--) {
            if (le32(zip + end) == 0x06054b50) {
                *left = le16(zip + end + 10);
                *at = le32(zip + end + 16);
                break;
            }
            if (!end || size - end > 70000)
                return -1;
        }
    }
    for (;;) {
        if (!*left)
            return 0;
        if (*at > size || size - *at < 46 || le32(zip + *at) != 0x02014b50)
            return -1;
        const uint8_t *e = zip + *at;
        uint32_t name = le16(e + 28), extra = le16(e + 30), comment = le16(e + 32);
        uint32_t local = le32(e + 42);
        if (size - *at - 46 < (size_t)name + extra + comment)
            return -1;
        *at += 46 + name + extra + comment;
        (*left)--;
        if (name >= sizeof(out->name))
            return -1;
        memcpy(out->name, e + 46, name);
        out->name[name] = 0;
        if (name && out->name[name - 1] == '/')
            continue;                           // a folder
        out->method = le16(e + 10);
        out->crc = le32(e + 16);
        out->stored = le32(e + 20);
        out->size = le32(e + 24);
        if (local > size || size - local < 30 || le32(zip + local) != 0x04034b50)
            return -1;
        size_t start = (size_t)local + 30 + le16(zip + local + 26) + le16(zip + local + 28);
        if (start > size || size - start < out->stored || out->size > 32 * 1024 * 1024)
            return -1;
        out->data = zip + start;
        return 1;
    }
}

uint8_t *vpk_unpack(const VpkFile *file) {
    uint8_t *out = malloc(file->size ? file->size : 1);
    if (!out)
        return NULL;
    int good = 0;
    if (file->method == 0) {
        good = file->stored == file->size;
        if (good)
            memcpy(out, file->data, file->size);
    } else if (file->method == 8) {
        z_stream z;
        memset(&z, 0, sizeof(z));
        if (inflateInit2(&z, -MAX_WBITS) == Z_OK) {
            z.next_in = (Bytef *)file->data;
            z.avail_in = file->stored;
            z.next_out = out;
            z.avail_out = file->size;
            good = inflate(&z, Z_FINISH) == Z_STREAM_END && z.total_out == file->size;
            inflateEnd(&z);
        }
    }
    if (!good || crc32(crc32(0, Z_NULL, 0), out, file->size) != file->crc) {
        free(out);
        return NULL;
    }
    return out;
}

int vpk_wanted(const char *name) {
    if (strcmp(name, "eboot.bin") == 0)
        return 1;
    return strncmp(name, "assets/", 7) == 0 && !strstr(name, "..") && !strchr(name, '\\');
}
