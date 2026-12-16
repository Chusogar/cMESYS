// wd179x.h - the WD1793 / WD1770 floppy controller at the sector level, on
// fdimg.h images: a C port of DSP emulator's twd17xx (oric_disc.pas: the
// Oric Microdisc), also the BBC Micro B+'s 1770. The CPU moves the bytes on
// DRQ (the Oric polls it, the BBC takes an NMI); INTRQ ends the commands.
// Its times are in microseconds (wd179x_run).
#ifndef WD179X_H
#define WD179X_H
#include <stdbool.h>
#include <stdint.h>
#include "fdimg.h"

typedef struct wd179x {
    fd_disk *disk[4];                   // the drives (not owned)
    int drive, side;                    // selected by the board
    void (*intrq)(void *user, bool on);
    void (*drq)(void *user, bool on);
    void *user;
    int byte_us;                        // a byte's time (32: MFM)
    // private
    uint8_t status, track, sector, data;
    uint8_t phys[4];
    uint8_t cur, op, sectype, force_mask, pending, fsync;
    bool step_in, fcrc_on;
    int delayed_int, delayed_drq, di_status, drq_deadline, index_us;
    uint16_t off, len, fcrc;
    uint8_t addr[6];
    uint8_t buf[6400];
} wd179x;

void wd179x_reset(wd179x *w);
uint8_t wd179x_read(wd179x *w, int reg);        // 0 status, 1 track, 2 sector, 3 data
void wd179x_write(wd179x *w, int reg, uint8_t v);
void wd179x_run(wd179x *w, int us);
static inline bool wd179x_busy(const wd179x *w) { return (w->status & 1) != 0; }
#endif
