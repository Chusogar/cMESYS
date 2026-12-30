#!/bin/sh
# The TTGO VGA32's ULP PS/2 receiver on the PC (tools/test_ps2_ulp.c); needs
# ESP-IDF's sources ($IDF_PATH), not its toolchain.
set -e
I="-Ibuild/test_ps2_ulp_stub -I$IDF_PATH/components/soc/esp32/include -I$IDF_PATH/components/soc/include -I$IDF_PATH/components/esp_common/include \
   -I$IDF_PATH/components/ulp/ulp_fsm/include -I$IDF_PATH/components/ulp/ulp_fsm/include/esp32 -I$IDF_PATH/components/ulp/ulp_common/include \
   -I$IDF_PATH/components/log/include -I$IDF_PATH/components/esp_hw_support/include -I$IDF_PATH/components/esp_rom/include \
   -I$IDF_PATH/components/esp_system/include -I$IDF_PATH/components/hal/include -I$IDF_PATH/components/hal/esp32/include \
   -I$IDF_PATH/components/xtensa/include -I$IDF_PATH/components/xtensa/esp32/include"
mkdir -p build/test_ps2_ulp_stub build
printf '#pragma once\n#define CONFIG_ULP_COPROC_RESERVE_MEM 1024\n#define CONFIG_IDF_TARGET_ESP32 1\n#define CONFIG_LOG_MAXIMUM_LEVEL 3\n#define CONFIG_LOG_DEFAULT_LEVEL 3\n' > build/test_ps2_ulp_stub/sdkconfig.h
printf '#pragma once\n#include <stdio.h>\n#define ESP_LOGE(t, ...) (fprintf(stderr, __VA_ARGS__), fputc(10, stderr))\n#define ESP_LOGW ESP_LOGE\n#define ESP_LOGI(t, ...) ((void)0)\n#define ESP_LOGD ESP_LOGI\n#define ESP_LOGV ESP_LOGI\n' > build/test_ps2_ulp_stub/esp_log.h
printf '#include <inttypes.h>\n#include "soc/soc.h"\n#include "ulp_common_defs.h"\n#undef RTC_SLOW_MEM\nextern unsigned int sim_mem[];\n#define RTC_SLOW_MEM sim_mem\n#include "%s/components/ulp/ulp_fsm/ulp_macro.c"\n' "$IDF_PATH" > build/ulp_macro_host.c
cc -O2 -w -DPS2ULP_HOST_TEST $I -o build/test_ps2_ulp tools/test_ps2_ulp.c main/ports/esp32-vga32/ps2_ulp.c build/ulp_macro_host.c
./build/test_ps2_ulp
