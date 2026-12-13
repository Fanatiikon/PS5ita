// Reads the Vita's notification list out of its home screen database (an SQLite file).
#ifndef NOTIF_H
#define NOTIF_H
#include <stddef.h>
#include <stdint.h>

#define NOTIF_MAX 50

typedef struct {
    char app[16];        // title ID of whoever sent it
    char time[24];       // "YYYY-MM-DD HH:MM:SS.mmm", in UTC
    char title[128];     // may be empty
    char text[192];      // may be empty
    char open_app[16];   // title ID to open for it, may be empty
    char open_uri[160];  // or the exact place, e.g. a trophy; may be empty
} Notif;

// Fills out[] with the newest notifications first and returns how many there are.
// db is the whole file. Nothing is ever written.
int notif_parse(const uint8_t *db, size_t size, Notif *out, int max);

#endif
