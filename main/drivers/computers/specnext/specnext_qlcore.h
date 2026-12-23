// specnext_qlcore.h - the Next's Sinclair QL core (machines/ql on the card:
// core.bit, "ql.ncd"), as cMESYS's QL (drivers/computers/ql/ql_core.c).
//
// When the Next boots a flash slot that holds that core (the firmware's
// "Extra cores" menu: hold C at power on, flash it, start it), the machine
// becomes an 896 KB QL: its system ROM from the card (machines/ql:
// min198a1.rom, Minerva 1.98, else JS4M.ROM; else the QL's own from roms/ql),
// the IPC's program from roms/ql (ipc8049.ic24: not on the card) and the
// card's QXL.WIN (in its root) as win1_, booted (ql_windev.h). What the real
// core adds for the Next's hardware (the QLFAT32 SD driver of CLASSAE.ROM,
// FCOFF, its RTC, the ESP) is not there: the card's BOOT stops at FCOFF.
// Power off and on (a hard reset) goes back to the Next.
#ifndef SPECNEXT_QLCORE_H
#define SPECNEXT_QLCORE_H
#include <stdbool.h>
#include <stdint.h>
#include "blkfile.h"

// Becomes the QL, its files from the card; NULL, or why not
const char *snql_start(blkfile *card);
void snql_stop(void);
// Shows why it could not start, until snql_stop (a hard reset)
void snql_error(const char *why);
bool snql_active(void);
// One frame with the Next's keys held (NK_COUNT): samples at rate in *audio
int snql_run_frame(const bool *held, const int16_t **audio, int rate);
void snql_render_row(int y, uint32_t *out, int width);       // 0xRRGGBB
void snql_render_row565(int y, uint16_t *out, int width);
#endif
