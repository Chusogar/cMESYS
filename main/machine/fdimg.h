// fdimg.h - floppy disk images as tracks of sectors, for the sector-level
// disc controllers (wd179x.c, i8271.c): the Oric's MFM_DISK (.dsk, raw MFM
// tracks: the sectors point into them) and the BBC Micro's .ssd / .dsd
// (sectors one after another, 10 x 256 bytes a track).
#ifndef FDIMG_H
#define FDIMG_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t track, side, sector, size;  // the ID (size: 128 << size bytes)
    uint8_t mark;                       // the data mark: 0xFB, 0xF8 deleted
    bool id_bad, data_bad;              // CRC errors
    uint16_t id_crc;
    uint8_t *data;                      // NULL: no data field
    uint16_t len;
    int raw;                            // where the data starts in the raw track (-1: none)
} fd_sector;

typedef struct {
    int n;
    fd_sector *s;
    uint8_t *raw;                       // the raw track (MFM_DISK) or NULL
    int raw_len;
} fd_track;

enum { FD_ORIC = 0, FD_SSD, FD_DSD };

typedef struct fd_disk {
    int kind, sides, tracks;
    fd_track *t;                        // [side * tracks + track]
    uint8_t *image;                     // the file (its sectors point into it)
    size_t size;
    bool wp, dirty;
} fd_disk;

uint16_t fd_crc(uint16_t crc, uint8_t b);           // CRC-CCITT, as the FDCs
// An image by its contents (MFM_DISK) or its name (.ssd, .dsd; copied);
// NULL: not one (*why)
fd_disk *fd_open(const char *name, const uint8_t *data, size_t size, const char **why);
bool fd_is_disk(const char *name, const uint8_t *data, size_t size);
void fd_free(fd_disk *d);
// The track, NULL when there is none
fd_track *fd_track_at(fd_disk *d, int side, int track);
// A raw track written (Write Track: the bytes as the FDC wrote them, F5 as
// A1): parsed again into sectors when the image keeps raw tracks
bool fd_write_raw(fd_disk *d, int side, int track, const uint8_t *raw, int len);
// A sector's data written: its CRC (and the raw track) updated
void fd_sector_written(fd_disk *d, fd_track *t, fd_sector *s);
// The file as it is now (the image's own buffer)
const uint8_t *fd_bytes(const fd_disk *d, size_t *size);
#endif
