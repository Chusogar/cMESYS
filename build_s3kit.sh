#!/bin/sh
# Builds the cMESYS ESP32-S3 kit firmwares into dist/: every machine of the
# TTGO VGA32 (build_vga32.sh: the CYD's, the megabyte computers, the arcades
# that fit 8 MB, the consoles), on the kit's port (main/ports/esp32s3-kit:
# SPI LCD + touch, I2S amplifier, buttons, USB keyboard / mouse, microSD,
# 8 MB of PSRAM):
#   <game>_s3kit_full.bin          write at 0x0
#   <game>_s3kit_app_0x10000.bin   app only, at 0x10000
# Needs ESP-IDF 5.3 in the environment (. $IDF_PATH/export.sh). Every machine
# shares one build folder (the same sdkconfig): only cMESYS is built again.
#   ./build_s3kit.sh                  every machine
#   ./build_s3kit.sh starwars c64     some
#   ROMS=external ./build_s3kit.sh    no ROMs built in (from the microSD) -> *_noroms_*
#   LCD=st7789 ./build_s3kit.sh       for a 2.8" module with an ST7789 (not an ILI9341)
set -e
if [ "$ROMS" = external ]; then X=-noroms; XS=_noroms; else X=; XS=; fi
if [ "$LCD" = st7789 ]; then L=-st7789; LS=_st7789; export S3KIT_LCD_ST7789=1; else L=; LS=; fi
mkdir -p dist
CONSOLES=$(sed -n 's/^CONSOLES := //p' main/drivers/consoles/consoles.mk)
ALL=$(sed -n 's/^for g in \(.*\) \$CONSOLES; do$/\1/p' build_all.sh)
# the computers of megabytes (their RP2350 frontends on ports/esp32s3-kit/pico_kit.c)
ALL="$ALL amiga atarist apple2gs macplus macii specnext samcoupe bbcbp128"
ARCADES=$(sed -n 's/^ARCADES := //p' main/drivers/arcades/arcades.mk)
ARC_BIG=$(sed -n 's/^ARC_BIG := //p' main/drivers/arcades/arcades.mk)
b=build/s3kit$X$L
for g in ${*:-$ALL $(echo " $ARCADES " | tr ' ' '\n' | grep -vxF $(printf -- '-e %s ' $ALL $ARC_BIG) | tr '\n' ' ') $CONSOLES}; do
    idf.py -B $b -DBOARD=s3kit -DGAME=$g -DROMS=${ROMS:-builtin} build
    (cd $b && esptool.py --chip esp32s3 merge_bin -o ../../dist/${g}_s3kit${LS}${XS}_full.bin @flash_args)
    cp $b/${g}_s3kit.bin dist/${g}_s3kit${LS}${XS}_app_0x10000.bin
done
