// ql_fastmem.h - the QL's RAM and ROM reads inline in the 68008's handlers
// (m68k_game_conf.h): every instruction fetch and most data reads are of the
// 128 KB RAM or the 48 KB ROM; a call to ql_core.c's cpu_read_* each time
// was some 20% of the emulation. Anything else goes there as before.
#pragma once
#include <stdint.h>

extern uint8_t *ql_fm_ram[4];               // ql_core.c's q.ram, $20000 + i * $8000
extern const uint8_t *ql_fm_rom;            // q.rom, $0000-$BFFF
unsigned int cpu_read_byte(unsigned int a);
unsigned int cpu_read_word(unsigned int a);

#define QL_FM_AMASK 0xfffffu                // (q.amask: the 68008's 20 address lines)
#define QL_FM_ROM   0xc000u                 // (QL_ROM_BYTES)

static inline __attribute__((always_inline)) unsigned int ql_fm_read_8(unsigned int a)
{
    a &= QL_FM_AMASK;
    const uint32_t r = a - 0x20000;
    if (r < 0x20000) return ql_fm_ram[r >> 15][r & 0x7fff];
    if (a < QL_FM_ROM) return ql_fm_rom[a];
    return cpu_read_byte(a);
}

static inline __attribute__((always_inline)) unsigned int ql_fm_read_16(unsigned int a)
{
    a &= QL_FM_AMASK;
    const uint32_t r = a - 0x20000;
    if (r < 0x20000) {
        const uint8_t *p = ql_fm_ram[r >> 15] + (r & 0x7fff);
        return ((unsigned)p[0] << 8) | p[1];
    }
    if (a < QL_FM_ROM - 1) return ((unsigned)ql_fm_rom[a] << 8) | ql_fm_rom[a + 1];
    return cpu_read_word(a);
}

static inline __attribute__((always_inline)) unsigned int ql_fm_read_32(unsigned int a)
{
    return (ql_fm_read_16(a) << 16) | ql_fm_read_16(a + 2);
}
