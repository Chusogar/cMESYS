// fdimg.c - floppy disk images as tracks of sectors (fdimg.h).
#include "fdimg.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define ORIC_TRACK 6400

uint16_t fd_crc(uint16_t crc, uint8_t b)
{
    crc ^= (uint16_t)b << 8;
    for (int i = 0; i < 8; i++) crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    return crc;
}

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static bool ends_with(const char *name, const char *ext)
{
    const size_t n = name ? strlen(name) : 0, e = strlen(ext);
    if (n < e) return false;
    for (size_t i = 0; i < e; i++)
        if (tolower((unsigned char)name[n - e + i]) != ext[i]) return false;
    return true;
}

static bool is_mfm(const uint8_t *data, size_t size) { return size >= 256 + ORIC_TRACK && !memcmp(data, "MFM_DISK", 8); }

bool fd_is_disk(const char *name, const uint8_t *data, size_t size)
{
    return (data && is_mfm(data, size)) || ends_with(name, ".ssd") || ends_with(name, ".dsd");
}

// The sectors of a raw MFM track: A1 A1 A1 FE <ID> <CRC>, then within the
// gap A1 A1 A1 FB / F8 <data> <CRC>
static void parse_raw(fd_track *t)
{
    free(t->s);
    t->s = NULL;
    t->n = 0;
    const uint8_t *r = t->raw;
    const int len = t->raw_len;
    int cap = 0;
    for (int i = 0; i + 10 <= len; i++) {
        if (!(r[i] == 0xa1 && r[i + 1] == 0xa1 && r[i + 2] == 0xa1 && r[i + 3] == 0xfe)) continue;
        if (t->n == cap) {
            cap = cap ? cap * 2 : 16;
            fd_sector *ns = (fd_sector *)realloc(t->s, (size_t)cap * sizeof *ns);
            if (!ns) return;
            t->s = ns;
        }
        fd_sector *s = &t->s[t->n];
        memset(s, 0, sizeof *s);
        s->raw = -1;
        s->track = r[i + 4];
        s->side = r[i + 5];
        s->sector = r[i + 6];
        s->size = r[i + 7] & 3;
        s->id_crc = (uint16_t)(r[i + 8] << 8 | r[i + 9]);
        uint16_t c = 0xffff;
        for (int k = 0; k < 8; k++) c = fd_crc(c, r[i + k]);
        s->id_bad = c != s->id_crc;
        const int n = 128 << s->size;
        for (int j = i + 10; j + 4 <= len && j < i + 10 + 64; j++) {
            if (r[j] == 0xa1 && r[j + 1] == 0xa1 && r[j + 2] == 0xa1 && (r[j + 3] == 0xfb || r[j + 3] == 0xf8)) {
                if (j + 4 + n + 2 > len) break;
                s->mark = r[j + 3];
                s->raw = j + 4;
                s->data = t->raw + j + 4;
                s->len = (uint16_t)n;
                uint16_t d = 0xffff;
                for (int k = j; k < j + 4 + n; k++) d = fd_crc(d, r[k]);
                s->data_bad = d != (uint16_t)(r[j + 4 + n] << 8 | r[j + 5 + n]);
                break;
            }
        }
        t->n++;
        i += 9;
    }
}

static fd_disk *open_mfm(const uint8_t *data, size_t size, const char **why)
{
    const uint32_t sides = le32(data + 8), tracks = le32(data + 12), geom = le32(data + 16);
    if (sides < 1 || sides > 2 || tracks < 1 || tracks > 90) { *why = "bad MFM_DISK header"; return NULL; }
    if (256 + (size_t)sides * tracks * ORIC_TRACK > size) { *why = "MFM_DISK image too short"; return NULL; }
    fd_disk *d = (fd_disk *)calloc(1, sizeof *d);
    if (!d || !(d->t = (fd_track *)calloc((size_t)sides * tracks, sizeof *d->t)) || !(d->image = (uint8_t *)malloc(size))) {
        fd_free(d);
        *why = "out of memory";
        return NULL;
    }
    memcpy(d->image, data, size);
    d->size = size;
    d->kind = FD_ORIC;
    d->sides = (int)sides;
    d->tracks = (int)tracks;
    for (uint32_t s = 0; s < sides; s++)
        for (uint32_t t = 0; t < tracks; t++) {
            const uint32_t idx = geom == 2 ? t * sides + s : s * tracks + t;
            fd_track *tr = &d->t[s * tracks + t];
            tr->raw = d->image + 256 + (size_t)idx * ORIC_TRACK;
            tr->raw_len = ORIC_TRACK;
            parse_raw(tr);
        }
    return d;
}

// .ssd / .dsd: 10 sectors of 256 bytes a track (a .dsd: the sides
// alternate), the tracks up to 80, short images padded
static fd_disk *open_acorn(const uint8_t *data, size_t size, bool dsd, const char **why)
{
    const int sides = dsd ? 2 : 1, tsize = 10 * 256;
    int tracks = (int)((size + (size_t)tsize * sides - 1) / ((size_t)tsize * sides));
    if (tracks < 40) tracks = 40;
    if (tracks > 80) tracks = 80;
    const size_t full = (size_t)tracks * sides * tsize;
    fd_disk *d = (fd_disk *)calloc(1, sizeof *d);
    if (!d || !(d->t = (fd_track *)calloc((size_t)sides * tracks, sizeof *d->t)) || !(d->image = (uint8_t *)calloc(1, full))) {
        fd_free(d);
        *why = "out of memory";
        return NULL;
    }
    memcpy(d->image, data, size < full ? size : full);
    d->size = full;
    d->kind = dsd ? FD_DSD : FD_SSD;
    d->sides = sides;
    d->tracks = tracks;
    for (int s = 0; s < sides; s++)
        for (int t = 0; t < tracks; t++) {
            fd_track *tr = &d->t[s * tracks + t];
            if (!(tr->s = (fd_sector *)calloc(10, sizeof *tr->s))) { fd_free(d); *why = "out of memory"; return NULL; }
            tr->n = 10;
            uint8_t *base = d->image + ((size_t)t * sides + s) * tsize;
            for (int i = 0; i < 10; i++) {
                fd_sector *sec = &tr->s[i];
                sec->track = (uint8_t)t;
                sec->side = (uint8_t)s;
                sec->sector = (uint8_t)i;
                sec->size = 1;
                sec->mark = 0xfb;
                sec->data = base + i * 256;
                sec->len = 256;
                sec->raw = -1;
                uint16_t c = 0xffff;
                const uint8_t id[8] = { 0xa1, 0xa1, 0xa1, 0xfe, (uint8_t)t, (uint8_t)s, (uint8_t)i, 1 };
                for (int k = 0; k < 8; k++) c = fd_crc(c, id[k]);
                sec->id_crc = c;
            }
        }
    return d;
}

fd_disk *fd_open(const char *name, const uint8_t *data, size_t size, const char **why)
{
    *why = NULL;
    if (data && is_mfm(data, size)) return open_mfm(data, size, why);
    if (ends_with(name, ".dsd")) return open_acorn(data, size, true, why);
    if (ends_with(name, ".ssd")) return open_acorn(data, size, false, why);
    *why = "not a disk image (MFM_DISK .dsk, .ssd, .dsd)";
    return NULL;
}

void fd_free(fd_disk *d)
{
    if (!d) return;
    if (d->t)
        for (int i = 0; i < d->sides * d->tracks; i++) free(d->t[i].s);
    free(d->t);
    free(d->image);
    free(d);
}

fd_track *fd_track_at(fd_disk *d, int side, int track)
{
    if (!d || side < 0 || side >= d->sides || track < 0 || track >= d->tracks) return NULL;
    return &d->t[side * d->tracks + track];
}

bool fd_write_raw(fd_disk *d, int side, int track, const uint8_t *raw, int len)
{
    fd_track *t = fd_track_at(d, side, track);
    if (!t || !t->raw) return t != NULL;        // (.ssd: the format as it was)
    memset(t->raw, 0x4e, (size_t)t->raw_len);
    memcpy(t->raw, raw, (size_t)(len < t->raw_len ? len : t->raw_len));
    parse_raw(t);
    d->dirty = true;
    return true;
}

void fd_sector_written(fd_disk *d, fd_track *t, fd_sector *s)
{
    d->dirty = true;
    s->data_bad = false;
    if (!t->raw || s->raw < 4) return;
    uint16_t c = 0xffff;
    for (int k = s->raw - 4; k < s->raw + s->len; k++) {
        if (k == s->raw - 1) t->raw[k] = s->mark;
        c = fd_crc(c, t->raw[k]);
    }
    if (s->raw + s->len + 2 <= t->raw_len) {
        t->raw[s->raw + s->len] = (uint8_t)(c >> 8);
        t->raw[s->raw + s->len + 1] = (uint8_t)c;
    }
}

const uint8_t *fd_bytes(const fd_disk *d, size_t *size)
{
    *size = d ? d->size : 0;
    return d ? d->image : NULL;
}
