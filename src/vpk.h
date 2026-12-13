// Reading a VPK (a zip file) held in memory, for the updater.
#ifndef VPK_H
#define VPK_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char name[128];
    const uint8_t *data;        // as stored in the zip
    uint32_t stored, size, crc;
    int method;                 // 0: as it is, 8: deflated
} VpkFile;

// Fills `out` with the next file. Start with *at = 0 and *left = 0. Returns 1 for a file,
// 0 after the last one and -1 if the zip is damaged.
int vpk_next(const uint8_t *zip, size_t size, size_t *at, int *left, VpkFile *out);

// The file's contents, checked against its checksum (free them), or NULL.
uint8_t *vpk_unpack(const VpkFile *file);

// Whether an update takes this file over: the program and the assets, nothing else.
int vpk_wanted(const char *name);

#endif
