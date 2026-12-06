#include "lifetime_flash.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "lifetime";

/* After the last partition (coredump ends at 0xC60000): 3.6 MB that the partition table
   doesn't use, so over-the-air updates never touch it. Registered here at startup rather
   than in partitions.csv, which can only change over USB. A future layout must leave
   0xC60000-0xFFFFFF alone (see CLAUDE.md). */
#define LIFE_FLASH_OFFSET 0xC60000u

static const esp_partition_t *part;

static bool f_read(void *ctx, uint32_t off, void *buf, uint32_t n) {
    (void)ctx;
    return esp_partition_read(part, off, buf, n) == ESP_OK;
}
/* Flash work pauses both cores' caches: do it a piece at a time, letting the display and
   the UI loop run in between. */
static bool f_write(void *ctx, uint32_t off, const void *buf, uint32_t n) {
    (void)ctx;
    const uint8_t *p = buf;
    while (n) {
        uint32_t k = n < 4096 ? n : 4096;
        if (esp_partition_write(part, off, p, k) != ESP_OK) return false;
        off += k; p += k; n -= k;
        if (n) vTaskDelay(1);
    }
    return true;
}
static bool f_erase(void *ctx, uint32_t off, uint32_t n) {
    (void)ctx;
    for (uint32_t done = 0; done < n; done += SF_LIFE_SECTOR) {
        if (esp_partition_erase_range(part, off + done, SF_LIFE_SECTOR) != ESP_OK) return false;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return true;
}

bool lifetime_flash_get(sf_life_flash_t *out) {
    if (!part) {
        /* Refused if the flash is smaller than expected or a partition overlaps. */
        esp_err_t e = esp_partition_register_external(NULL, LIFE_FLASH_OFFSET, SF_LIFE_FLASH_SIZE, "lifetime",
                                                      ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_UNDEFINED, &part);
        if (e != ESP_OK) {
            part = NULL;
            ESP_LOGE(TAG, "No flash for the lifetime log (%s): it won't survive a restart", esp_err_to_name(e));
            return false;
        }
    }
    *out = (sf_life_flash_t){NULL, f_read, f_write, f_erase};
    return true;
}
