// ql_win.h - QXL.WIN hard-disk containers (QPC2, SMSQmulator, sQLux,
// Q-emuLator, QL-SD) for a QL with only its two microdrives: the files in the
// container (every folder, by their QDOS names) are copied to one or two
// QLAY cartridges (mdv1_, mdv2_), the BOOT first, the way QDOS lays out an
// empty cartridge. "win1_" / "win2_" in the files becomes "mdv1_" / "mdv2_"
// (the same length), so a BOOT that loads from win1_ loads from mdv1_.
#ifndef QL_WIN_H
#define QL_WIN_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

// A QXL.WIN container ("QLWA" at the start)?
bool ql_win_is(const uint8_t *data, size_t size);

typedef struct {
    int files;          // the files in the container
    int copied;         // on the cartridges
    int skipped;        // that did not fit (two cartridges, ~126 KB each; a file up to ~130 KB)
} ql_win_info;

// Returns the cartridges made (1 or 2; mdv[i]: malloc'd QL_MDV_IMAGE_BYTES,
// the caller frees them), 0 when it is not a container it can read (*why).
int ql_win_to_mdv(const uint8_t *win, size_t size, uint8_t *mdv[2], ql_win_info *info, const char **why);

#endif
