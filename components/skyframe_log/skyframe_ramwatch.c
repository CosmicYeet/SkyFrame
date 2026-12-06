/* Internal RAM watch (see skyframe_ramwatch.h). */
#include "skyframe_ramwatch.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_log.h"

static const char *TAG = "ramwatch";

#define BUSY_KINDS 5
#define WATCH_BELOW (24 * 1024)        /* low points above this aren't worth a line */
#define WATCH_STEP 1024                /* a new line only this much below the last one */

static uint8_t busy_count[BUSY_KINDS];  /* running now, per kind */
static unsigned busy_seen;              /* ran since the last check */
static char https_host[40];             /* the latest download's host */

/* An allocation that failed: written by the allocator's hook, read by the check. */
static volatile uint32_t fail_count;
static volatile size_t fail_size;
static volatile uint32_t fail_caps;
static const char *volatile fail_func;

/* The SD card driver asks for a DMA bounce buffer of up to 8 KB when a read lands in PSRAM, and
   halves it on failure (sdmmc_cmd.c allocate_dma_buf): those misses are counted on their own. */
#define SD_FALLBACK_MAX 8192
static volatile uint32_t sd_fallbacks;

static void failed_alloc(size_t size, uint32_t caps, const char *function_name)
{
    if ((caps & MALLOC_CAP_DMA) && size <= SD_FALLBACK_MAX) {
        sd_fallbacks = sd_fallbacks + 1;
        return;
    }
    fail_size = size;
    fail_caps = caps;
    fail_func = function_name;
    fail_count = fail_count + 1;
}

void sf_ramwatch_start(void)
{
    heap_caps_register_failed_alloc_callback(failed_alloc);
}

static int kind_index(sf_busy_t what)
{
    for (int i = 0; i < BUSY_KINDS; i++) if (what == (1u << i)) return i;
    return -1;
}
void sf_busy_begin(sf_busy_t what)
{
    int i = kind_index(what);
    if (i < 0) return;
    __atomic_add_fetch(&busy_count[i], 1, __ATOMIC_RELAXED);
    __atomic_or_fetch(&busy_seen, (unsigned)what, __ATOMIC_RELAXED);
}
void sf_busy_end(sf_busy_t what)
{
    int i = kind_index(what);
    if (i < 0) return;
    if (__atomic_load_n(&busy_count[i], __ATOMIC_RELAXED)) __atomic_sub_fetch(&busy_count[i], 1, __ATOMIC_RELAXED);
}
void sf_busy_mark(sf_busy_t what)
{
    __atomic_or_fetch(&busy_seen, (unsigned)what, __ATOMIC_RELAXED);
}
void sf_busy_https_url(const char *url)
{
    if (!url) return;
    const char *h = strstr(url, "://");
    h = h ? h + 3 : url;
    size_t n = strcspn(h, "/?:");
    if (n >= sizeof(https_host)) n = sizeof(https_host) - 1;
    char tmp[sizeof(https_host)];
    memcpy(tmp, h, n);
    tmp[n] = 0;
    memcpy(https_host, tmp, sizeof(tmp));   /* read only for a log line: a torn copy is harmless */
}

static unsigned busy_now(void)
{
    unsigned m = 0;
    for (int i = 0; i < BUSY_KINDS; i++) if (__atomic_load_n(&busy_count[i], __ATOMIC_RELAXED)) m |= 1u << i;
    return m;
}

void sf_ramwatch_check(const char *(*where)(void))
{
    static size_t reported = SIZE_MAX;
    static uint32_t fails_logged;
    unsigned seen = __atomic_exchange_n(&busy_seen, 0, __ATOMIC_RELAXED) | busy_now();

    uint32_t fails = fail_count;
    if (fails != fails_logged) {
        ESP_LOGW(TAG, "Allocation failed: %u bytes, caps 0x%lx, in %s (%lu so far)", (unsigned)fail_size,
                 (unsigned long)fail_caps, fail_func ? fail_func : "?", (unsigned long)fails);
        fails_logged = fails;
    }
    /* SD card fallbacks: an info line the first time, then at 10, 100, 1000... */
    static uint32_t sd_logged, sd_next = 1;
    uint32_t sd = sd_fallbacks;
    if (sd != sd_logged && sd >= sd_next) {
        ESP_LOGI(TAG, "SD card read fallback: no 8 KB DMA buffer, retried smaller (%lu so far)", (unsigned long)sd);
        sd_logged = sd;
        while (sd_next <= sd) sd_next = sd_next < 10 ? 10 : sd_next * 10;
    }

    size_t low = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
    if (low >= WATCH_BELOW || low + WATCH_STEP > reported) return;
    reported = low;
    static const char *const names[BUSY_KINDS] = {"download", "picture decode", "transition", "update", "card copy"};
    char busy[120];
    size_t len = 0;
    busy[0] = 0;
    for (int i = 0; i < BUSY_KINDS; i++) {
        if (!(seen & (1u << i))) continue;
        int n = snprintf(busy + len, sizeof(busy) - len, "%s%s", len ? ", " : "", names[i]);
        if (n < 0 || (size_t)n >= sizeof(busy) - len) break;
        len += (size_t)n;
        if (i == 0 && https_host[0]) {
            n = snprintf(busy + len, sizeof(busy) - len, " (%.39s)", https_host);
            if (n < 0 || (size_t)n >= sizeof(busy) - len) break;
            len += (size_t)n;
        }
    }
    const char *on = where ? where() : NULL;
    ESP_LOGW(TAG, "Internal RAM low point: %.1f KB (now %.1f KB free, largest block %.1f KB) on %s; busy: %s",
             low / 1024.f, heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024.f,
             heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024.f, on ? on : "?",
             len ? busy : "nothing else");
}
