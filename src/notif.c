// Just enough of the SQLite file format to read one table: walk its b-tree and
// decode the rows. See https://www.sqlite.org/fileformat2.html
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "notif.h"

typedef struct {
    const uint8_t *data;
    size_t size;
    uint32_t page, usable;
} Db;

typedef void (*RowFn)(const uint8_t *record, size_t len, void *arg);

static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }
static uint32_t be32(const uint8_t *p) { return be16(p) << 16 | be16(p + 2); }

// A variable length number; moves *p past it, never beyond end.
static uint64_t varint(const uint8_t **p, const uint8_t *end) {
    uint64_t v = 0;
    for (int i = 0; i < 9 && *p < end; i++) {
        uint8_t b = *(*p)++;
        if (i == 8)
            return v << 8 | b;
        v = v << 7 | (b & 0x7f);
        if (!(b & 0x80))
            break;
    }
    return v;
}

static const uint8_t *page_at(const Db *db, uint32_t n) {
    if (n < 1 || (uint64_t)n * db->page > db->size)
        return NULL;
    return db->data + (size_t)(n - 1) * db->page;
}

// A row too big for its page continues on a chain of other pages: put it back together.
static void leaf_cell(const Db *db, const uint8_t *cell, const uint8_t *end, RowFn fn, void *arg) {
    uint64_t len = varint(&cell, end);
    varint(&cell, end);                             // row number
    if (!len || len > 1 << 20)
        return;
    uint32_t u = db->usable, most = u - 35, local = (uint32_t)len;
    if (len > most) {
        uint32_t least = (u - 12) * 32 / 255 - 23;
        local = least + (uint32_t)((len - least) % (u - 4));
        if (local > most)
            local = least;
    }
    if (cell + local > end)
        return;
    if (local == len) {
        fn(cell, local, arg);
        return;
    }
    uint8_t *whole = malloc((size_t)len);
    if (!whole || cell + local + 4 > end) {
        free(whole);
        return;
    }
    memcpy(whole, cell, local);
    size_t got = local;
    uint32_t next = be32(cell + local);
    while (got < len) {
        const uint8_t *p = page_at(db, next);
        if (!p)
            break;
        size_t take = len - got < u - 4 ? (size_t)len - got : u - 4;
        memcpy(whole + got, p + 4, take);
        got += take;
        next = be32(p);
    }
    if (got == len)
        fn(whole, got, arg);
    free(whole);
}

static void walk(const Db *db, uint32_t n, int depth, RowFn fn, void *arg) {
    const uint8_t *page = page_at(db, n);
    if (!page || depth > 20)
        return;
    const uint8_t *end = page + db->page;
    const uint8_t *h = page + (n == 1 ? 100 : 0);   // page 1 starts with the file header
    int type = h[0];
    if (type != 0x0d && type != 0x05)
        return;
    uint32_t cells = be16(h + 3);
    const uint8_t *pointers = h + (type == 0x05 ? 12 : 8);
    for (uint32_t i = 0; i < cells && pointers + 2 * i + 2 <= end; i++) {
        uint32_t at = be16(pointers + 2 * i);
        if (at + 4 > db->page)
            continue;
        if (type == 0x05)
            walk(db, be32(page + at), depth + 1, fn, arg);
        else
            leaf_cell(db, page + at, end, fn, arg);
    }
    if (type == 0x05)
        walk(db, be32(h + 8), depth + 1, fn, arg);
}

typedef struct {
    const uint8_t *at;
    size_t len;
    uint64_t type;
} Field;

static int fields_of(const uint8_t *rec, size_t len, Field *f, int max) {
    const uint8_t *p = rec, *end = rec + len;
    uint64_t header = varint(&p, end);
    if (header > len)
        return 0;
    const uint8_t *body = rec + header, *header_end = body;
    int n = 0;
    while (p < header_end && n < max) {
        uint64_t t = varint(&p, header_end);
        static const uint8_t sizes[12] = { 0, 1, 2, 3, 4, 6, 8, 8, 0, 0, 0, 0 };
        size_t size = t < 12 ? sizes[t] : (size_t)((t - 12) / 2);
        if (size > (size_t)(end - body))
            break;
        f[n].at = body;
        f[n].len = size;
        f[n].type = t;
        body += size;
        n++;
    }
    return n;
}

static int64_t as_int(const Field *f) {
    if (f->type == 9)
        return 1;
    if (f->type < 1 || f->type > 6 || !f->len)
        return 0;
    int64_t v = (int8_t)f->at[0];
    for (size_t i = 1; i < f->len; i++)
        v = (int64_t)((uint64_t)v << 8 | f->at[i]);
    return v;
}

// Copies a text field. The Vita puts its own little symbols in some messages
// (U+E000 to U+F8FF), which our font does not have: leave those out.
static void as_text(const Field *f, char *out, size_t room) {
    size_t o = 0;
    if (f->type >= 13 && (f->type & 1)) {
        for (size_t i = 0; i < f->len;) {
            uint8_t c = f->at[i];
            size_t n = c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
            if (i + n > f->len || o + n >= room)
                break;
            int symbol = c == 0xee || (c == 0xef && f->at[i + 1] < 0xa4);
            if (!symbol) {
                if (c == '\n' || c == '\r' || c == '\t')
                    out[o++] = ' ';
                else {
                    memcpy(out + o, f->at + i, n);
                    o += n;
                }
            }
            i += n;
        }
    }
    out[o] = 0;
}

// where tbl_newevent starts
static void find_table(const uint8_t *rec, size_t len, void *arg) {
    Field f[5];
    char name[32];
    if (fields_of(rec, len, f, 5) < 4)
        return;
    as_text(&f[1], name, sizeof(name));
    if (strcmp(name, "tbl_newevent") == 0)
        *(uint32_t *)arg = (uint32_t)as_int(&f[3]);
}

typedef struct {
    Notif *out;
    int max, count;
} List;

// columns: 1 sender, 3 deleted, 6 time, 11 app to open, 12 what to open it with,
// 13 title, 14 description, 15 first message argument
static void add_row(const uint8_t *rec, size_t len, void *arg) {
    List *list = arg;
    Field f[16];
    int n = fields_of(rec, len, f, 16);
    if (n < 15 || as_int(&f[3]))
        return;
    Notif v;
    memset(&v, 0, sizeof(v));
    as_text(&f[1], v.app, sizeof(v.app));
    as_text(&f[6], v.time, sizeof(v.time));
    as_text(&f[11], v.open_app, sizeof(v.open_app));
    as_text(&f[12], v.open_uri, sizeof(v.open_uri));
    as_text(&f[13], v.title, sizeof(v.title));
    as_text(&f[14], v.text, sizeof(v.text));
    if (!v.text[0] && n > 15)
        as_text(&f[15], v.text, sizeof(v.text));

    int at = 0;                                     // keep the list newest first
    while (at < list->count && strcmp(list->out[at].time, v.time) >= 0)
        at++;
    if (at >= list->max)
        return;
    if (list->count < list->max)
        list->count++;
    memmove(&list->out[at + 1], &list->out[at], (list->count - 1 - at) * sizeof(Notif));
    list->out[at] = v;
}

int notif_parse(const uint8_t *data, size_t size, Notif *out, int max) {
    if (!data || size < 512 || memcmp(data, "SQLite format 3", 16) != 0 || max < 1)
        return 0;
    Db db = { data, size, be16(data + 16), 0 };
    if (db.page == 1)
        db.page = 65536;
    if (db.page < 512 || data[20] > db.page - 480)
        return 0;
    db.usable = db.page - data[20];
    uint32_t root = 0;
    walk(&db, 1, 0, find_table, &root);
    List list = { out, max, 0 };
    if (root)
        walk(&db, root, 0, add_row, &list);
    return list.count;
}
