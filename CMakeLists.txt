# Arcade / computer ports for the ESP32 CYD: one machine per firmware.
#   idf.py -DGAME=indytemp build
# GAME: indytemp | roadrunn | gauntlet | outrun | snowbros | trackfld | pbobble |
#       retofinv | robocop | ql | spectrum48 | spectrum128 | plus3 | pentagon | pentagon1024 | scorpion |
#       exl100 | exeltel | ... (main/CMakeLists.txt)
cmake_minimum_required(VERSION 3.16)
if(NOT DEFINED GAME)
    if(DEFINED ENV{GAME})
        set(GAME $ENV{GAME})
    else()
        set(GAME indytemp)
    endif()
endif()
set(GAME ${GAME} CACHE STRING "Machine to build (arcade GAME or ql / spectrum48 / spectrum128 / plus3 / pentagon / pentagon1024 / scorpion)")
# BOARD: cyd (the ESP32 Cheap Yellow Display, by default) or vga32 (LilyGO TTGO
# VGA32 v1.4: VGA, PS/2, 4 MB of PSRAM; its own sdkconfig in the build folder)
# or s3kit (the cMESYS ESP32-S3 kit: ports/esp32s3-kit) or galagino (Galagino's
# breadboard build: classic ESP32, ILI9341, buttons; ports/esp32-galagino).
if(NOT DEFINED BOARD)
    if(DEFINED ENV{BOARD})
        set(BOARD $ENV{BOARD})
    else()
        set(BOARD cyd)
    endif()
endif()
set(BOARD ${BOARD} CACHE STRING "Board: cyd, vga32, s3kit or galagino")
# The CYD arcades on the common frontend (ARCADES in arcades.mk): their ROMs
# and graphics live in the flash (no PSRAM), so their own partition table,
# with the arccache, and sdkconfig.
file(STRINGS ${CMAKE_CURRENT_LIST_DIR}/main/drivers/arcades/arcades.mk _arc_flash REGEX "^ARCADES :=")
string(REGEX REPLACE "^ARCADES := *" "" _arc_flash "${_arc_flash}")
string(REPLACE " " ";" _arc_flash "${_arc_flash}")
if(BOARD STREQUAL "vga32")
    set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults;${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults.vga32")
    set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
elseif(BOARD STREQUAL "s3kit")
    # the cMESYS ESP32-S3 kit (ESP32-S3 N16R8: 16 MB of flash, 8 MB of octal
    # PSRAM): every machine, its RAM and ROMs in the PSRAM, as the VGA32's
    set(IDF_TARGET esp32s3)
    set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults;${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults.s3kit")
    set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
elseif(GAME MATCHES "^(indytemp|roadrunn|gauntlet|outrun|snowbros|trackfld|pbobble|retofinv|robocop|polepos|polepos2|starwars|exl100|exeltel)$")
    # the arcades with their own ROM loaders (and the Exelvision computers, the
    # EXELTEL's 64 KB system ROM): the ROM images in the flash (rom/romimg.c)
    set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults;${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults.romimg")
    set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
elseif(GAME IN_LIST _arc_flash)
    set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults;${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults.arccache")
    set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(GAME ${GAME})          # read by main/CMakeLists.txt
idf_build_set_property(BOARD ${BOARD})
project(${GAME}_${BOARD})
