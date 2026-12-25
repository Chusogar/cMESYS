// i2s_audio.c - the CYD's DAC audio API (ports/esp32-cyd/dac_audio.h) on the
// kit's MAX98357A (I2S: BCLK, LRCK, DOUT of kit_pins.h). The ESP32-S3 has no
// DAC: the frontends' unsigned 8-bit samples go out as 16-bit, the same value
// on both slots (the amplifier plays (L + R) / 2 with SD_MODE high).
//
// A ring of samples, as dac_audio.c's: a task writes it to the I2S channel
// (blocking on its DMA), the producer waits while the ring is full, which
// paces the emulation to the I2S clock. If the I2S stops taking samples,
// push() falls back to timer pacing so the machine keeps running.
#include "dac_audio.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/i2s_std.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "cyd.h"

#define RING        2048            // samples, power of two
#define CHUNK       256             // samples written at a time

static const char *TAG = "i2s_audio";
static i2s_chan_handle_t tx;
static uint8_t ring[RING];
static volatile uint32_t r_head, r_tail;
static SemaphoreHandle_t space;
static uint32_t rate_hz;
static volatile uint32_t chunks;
static bool dead, started;
static int64_t t_next;

static void writer_task(void *arg)
{
    (void)arg;
    static int16_t out[CHUNK * 2];
    uint8_t last = 128;
    for (;;) {
        uint32_t t = r_tail, avail = r_head - t;
        for (int i = 0; i < CHUNK; i++) {
            if (avail) { last = ring[t & (RING - 1)]; t++; avail--; }
            // (underrun: the last value held, no click)
            const int16_t v = (int16_t)(((int)last - 128) << 7);   // (half scale: the amplifier's 9 dB)
            out[2 * i] = out[2 * i + 1] = v;
        }
        r_tail = t;
        xSemaphoreGive(space);
        size_t done = 0;
        static int fails;
        if (i2s_channel_write(tx, out, sizeof out, &done, pdMS_TO_TICKS(500)) != ESP_OK || done < sizeof out) {
            if (++fails >= 3) {         // (the I2S is not taking samples: timer pacing from now)
                ESP_LOGE(TAG, "I2S not taking samples; switching to timer pacing");
                dead = true;
                xSemaphoreGive(space);
                vTaskDelete(NULL);
            }
            continue;
        }
        fails = 0;
        chunks++;
    }
}

bool dac_audio_start(uint32_t rate)
{
    rate_hz = rate;
    if (started) return !dead;
    started = true;
    space = xSemaphoreCreateBinary();
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.dma_desc_num = 4;
    cc.dma_frame_num = CHUNK;
    i2s_std_config_t sc = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(rate),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED, .bclk = PIN_I2S_BCLK, .ws = PIN_I2S_LRCK,
            .dout = PIN_I2S_DOUT, .din = I2S_GPIO_UNUSED,
        },
    };
    if (i2s_new_channel(&cc, &tx, NULL) != ESP_OK || i2s_channel_init_std_mode(tx, &sc) != ESP_OK ||
        i2s_channel_enable(tx) != ESP_OK) {
        ESP_LOGW(TAG, "I2S init failed, running without sound (timer pacing)");
        dead = true;
        return false;
    }
    xTaskCreatePinnedToCore(writer_task, "i2s", 3072, NULL, 12, NULL, 0);
    ESP_LOGI(TAG, "I2S output at %u Hz", (unsigned)rate);
    return true;
}

static void timer_pace(int n)
{
    int64_t now = esp_timer_get_time();
    if (!t_next || t_next < now - 100000) t_next = now;
    t_next += (int64_t)n * 1000000 / (rate_hz ? rate_hz : 44100);
    while (esp_timer_get_time() < t_next) vTaskDelay(1);
}

void dac_audio_push(const uint8_t *s, int n)
{
    if (dead || !started) { timer_pace(n); return; }
    while (n > 0) {
        const uint32_t room = RING - (r_head - r_tail);
        if (room == 0) {
            if (dead) { timer_pace(n); return; }
            const uint32_t c0 = chunks;
            if (xSemaphoreTake(space, pdMS_TO_TICKS(500)) != pdTRUE && chunks == c0) {
                ESP_LOGE(TAG, "I2S stopped taking samples; switching to timer pacing");
                dead = true;
                timer_pace(n);
                return;
            }
            continue;
        }
        const int k = (int)room < n ? (int)room : n;
        const uint32_t h = r_head;
        for (int i = 0; i < k; i++) ring[(h + i) & (RING - 1)] = s[i];
        __sync_synchronize();
        r_head = h + (uint32_t)k;
        s += k, n -= k;
    }
}

uint32_t dac_audio_queued(void) { return r_head - r_tail; }
bool dac_audio_ok(void) { return started && !dead; }
void dac_audio_set_rate(uint32_t rate)
{
    if (started && !dead && rate && rate != rate_hz) {     // (already playing: the clock too)
        i2s_std_clk_config_t clk = I2S_STD_CLK_DEFAULT_CONFIG(rate);
        i2s_channel_disable(tx);
        i2s_channel_reconfig_std_clock(tx, &clk);
        i2s_channel_enable(tx);
    }
    rate_hz = rate;
}
