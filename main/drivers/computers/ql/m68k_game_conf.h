/* Musashi set-up for the Sinclair QL, included by m68kconf.h */
#define M68K_EMULATE_010            OPT_OFF
#define M68K_SEPARATE_READS         OPT_OFF
#define M68K_EMULATE_PREFETCH       OPT_OFF
/* no per-instruction hook: the IPC and the microdrives run between slices */
#define M68K_INSTRUCTION_CALLBACK() do { } while (0)
/* No address errors: their return point is a setjmp at each m68k_execute(),
 * which on the ESP32's windowed Xtensa spills every register window (a
 * SYSCALL exception) and underflows them back on the returns; the QL runs
 * the 68008 in slices of 128 cycles, ~58600 of those a second (in QEMU about
 * a third of core 1's time). Only faulty programs make odd word accesses. */
#define M68K_EMULATE_ADDRESS_ERROR  OPT_OFF

/* Reads of the RAM ($20000-$3FFFF) and the ROM inline in the 68008's
 * handlers (ql_fastmem.h); the rest (I/O, the expansion, ...) as before. */
#include "ql_fastmem.h"
#define m68k_read_memory_8(A)  ql_fm_read_8(A)
#define m68k_read_memory_16(A) ql_fm_read_16(A)
#define m68k_read_memory_32(A) ql_fm_read_32(A)
