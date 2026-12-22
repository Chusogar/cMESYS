// ql_windev.h - a WIN device for the QL: a QXL.WIN hard disk (QPC2,
// SMSQmulator, sQLux, Q-emuLator, QL-SD) read as win1_, as on a QL with a
// hard disk interface. A plug-in ROM at $C000 (ql_windev.s) links a QDOS
// device driver at start-up; its open, input/output and close are done here
// in C (ql_core.h: QL_EXT_CALL). Every folder's files, by their whole names
// (level-2 names: "games_boot"). Read only (writes: ERR.RO).
//
// While mdv1 has no cartridge, mdv1_ names are win1_'s too: the QL boots
// from the hard disk's BOOT (F1 at the start-up prompt) and programs that
// load from mdv1_ find their files.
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

// Puts the plug-in ROM in the QL: after each ql_init (QDOS links the driver
// at its start-up, so before the reset that boots it).
void ql_windev_install(void);

#endif
