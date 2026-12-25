#!/bin/sh
# Builds cMESYS firmwares for Till Harbaum's Galagino breadboard build
# (github.com/harbaum/galagino; docs: main/ports/esp32-galagino/README.md):
# a classic ESP32 DevKit, a 2.8" ILI9341 without touch, 7 buttons, the DAC on
# GPIO25 and an optional microSD module on the display's bus. The CYD
# frontends (<machine>_cyd.c) on the CYD's port without touch:
#   dist/<machine>_galagino_full.bin          write at 0x0
#   dist/<machine>_galagino_app_0x10000.bin   app only, at 0x10000
# Needs ESP-IDF 5.3 in the environment (. $IDF_PATH/export.sh).
#   ./build_galagino.sh                 the Spectrum 48K (the menus with buttons)
#   ./build_galagino.sh starwars        others (the CYD's machines; Star Wars' ROMs fit in)
#   ROMS=external ./build_galagino.sh gauntlet indytemp roadrunn
#                                       (their ROMs do not fit in the app's MB: from the
#                                       microSD, copied to the flash on the first boot)
#   ROMS=external ./build_galagino.sh   no ROMs built in (from the microSD) -> *_noroms_*
#   LCD=st7789 ./build_galagino.sh      for an ST7789 module (not an ILI9341)
set -e
if [ "$ROMS" = external ]; then X=-noroms; XS=_noroms; else X=; XS=; fi
if [ "$LCD" = st7789 ]; then L=-st7789; LS=_st7789; export LCD_ST7789=1; else L=; LS=; fi
mkdir -p dist
for g in ${*:-spectrum48}; do
    b=build/galagino-$g$X$L
    idf.py -B $b -DBOARD=galagino -DGAME=$g -DROMS=${ROMS:-builtin} build
    (cd $b && esptool.py --chip esp32 merge_bin -o ../../dist/${g}_galagino${LS}${XS}_full.bin @flash_args)
    cp $b/${g}_galagino.bin dist/${g}_galagino${LS}${XS}_app_0x10000.bin
done
