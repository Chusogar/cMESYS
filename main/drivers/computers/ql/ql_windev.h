// ql_windev.h - disk devices for the QL: a QXL.WIN hard disk (QPC2,
// SMSQmulator, sQLux, Q-emuLator, QL-SD) as win1_, and QL floppy disk
// images (.img: QL5A 720 KB / QL5B 1.44 MB, as qltools, Q-emuLator and the
// HxC write them) as flp1_ and flp2_, as on a QL with a disk interface. A
// plug-in ROM at $C000 (ql_windev.s) links a QDOS device driver at start-up;
// its open, input/output and close are done here in C (ql_core.h:
// QL_EXT_CALL). A hard disk's files from every folder, by their whole names
// (level-2 names: "games_boot"). Read only (writes: ERR.RO).
//
// While mdv1 has no cartridge, mdv1_ names are win1_'s (or, with no hard
// disk, flp1_'s): the QL boots from its BOOT (F1 at the start-up prompt) and
// programs that load from mdv1_ find their files. A floppy disk can be
// changed at any time (the files open on the old one are closed).
#ifndef QL_WINDEV_H
#define QL_WINDEV_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

// Reads len bytes of the container at off into dst; 0 on success.
typedef int (*ql_windev_read_fn)(void *user, uint32_t off, void *dst, uint32_t len);

// A QXL.WIN ("QLWA" at the start)?
bool ql_windev_is(const uint8_t *head, size_t n);

// Mounts a container (size bytes; fn / user kept until the next mount or
// ql_windev_unmount). False (and *why) if it cannot be read.
bool ql_windev_mount(ql_windev_read_fn fn, void *user, uint32_t size, const char **why);
// The container in memory (kept by the caller)
bool ql_windev_mount_mem(const uint8_t *data, uint32_t size, const char **why);
void ql_windev_unmount(void);
bool ql_windev_mounted(void);
int ql_windev_files(void);

// A floppy disk image ("QL5A" / "QL5B" at the start)?
bool ql_flp_is(const uint8_t *head, size_t n);
// Mounts a floppy disk image in drive 1 or 2 (flp1_, flp2_), as above
bool ql_flp_mount(int drive, ql_windev_read_fn fn, void *user, uint32_t size, const char **why);
bool ql_flp_mount_mem(int drive, const uint8_t *data, uint32_t size, const char **why);
void ql_flp_unmount(int drive);
bool ql_flp_mounted(int drive);
int ql_flp_files(int drive);

// Puts the plug-in ROM in the QL: after each ql_init (QDOS links the driver
// at its start-up, so before the reset that boots it).
void ql_windev_install(void);
// ... and SuperBASIC's FCOFF and FCON, doing nothing (the Next's QL core)
void ql_windev_install_next(void);

#endif
