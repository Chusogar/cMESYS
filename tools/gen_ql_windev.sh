#!/bin/sh
# gen_ql_windev.sh - assembles main/drivers/computers/ql/ql_windev.s (the QL's
# WIN device ROM) into ql_windev_rom.h. Needs binutils-m68k-linux-gnu.
set -e
D="$(cd "$(dirname "$0")/.." && pwd)/main/drivers/computers/ql"
T=$(mktemp -d)
m68k-linux-gnu-as -m68000 --register-prefix-optional -o "$T/w.o" "$D/ql_windev.s"
m68k-linux-gnu-objcopy -O binary "$T/w.o" "$T/w.bin"
{
    echo "// ql_windev_rom.h - made by tools/gen_ql_windev.sh from ql_windev.s: do not edit"
    echo "static const uint8_t ql_windev_rom[] = {"
    od -An -v -tx1 "$T/w.bin" | sed 's/  */ /g; s/^ //; s/ $//; s/\([0-9a-f][0-9a-f]\)/0x\1,/g; s/^/    /'
    echo "};"
} > "$D/ql_windev_rom.h"
rm -rf "$T"
echo "$D/ql_windev_rom.h"
