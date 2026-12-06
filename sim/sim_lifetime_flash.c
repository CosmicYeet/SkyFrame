/* The lifetime log's flash in the simulator: a file beside the executable
   (lifetime_flash.bin), so the log survives closing and restarting the simulator. Delete the
   file to start over. Behaves like NOR flash: erase sets 0xFF, writes only clear bits. */
#include "lifetime_flash.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FILE *f;

static bool f_read(void *ctx, uint32_t off, void *buf, uint32_t n) {
    (void)ctx;
    return fseek(f, (long)off, SEEK_SET) == 0 && fread(buf, 1, n, f) == n;
}
static bool f_write(void *ctx, uint32_t off, const void *buf, uint32_t n) {
    (void)ctx;
    uint8_t *cur = malloc(n);
    if (!cur || !f_read(NULL, off, cur, n)) { free(cur); return false; }
    const uint8_t *b = buf;
    for (uint32_t i = 0; i < n; i++) cur[i] &= b[i];
    bool ok = fseek(f, (long)off, SEEK_SET) == 0 && fwrite(cur, 1, n, f) == n && fflush(f) == 0;
    free(cur);
    return ok;
}
static bool f_erase(void *ctx, uint32_t off, uint32_t n) {
    (void)ctx;
    static uint8_t ff[SF_LIFE_SECTOR];
    memset(ff, 0xFF, sizeof(ff));
    if (fseek(f, (long)off, SEEK_SET)) return false;
    for (uint32_t done = 0; done < n; done += SF_LIFE_SECTOR)
        if (fwrite(ff, 1, sizeof(ff), f) != sizeof(ff)) return false;
    return fflush(f) == 0;
}

bool lifetime_flash_get(sf_life_flash_t *out) {
    if (!f) {
        f = fopen("lifetime_flash.bin", "r+b");
        if (!f) {   /* new: erased flash */
            f = fopen("lifetime_flash.bin", "w+b");
            if (!f) return false;
            if (!f_erase(NULL, 0, SF_LIFE_FLASH_SIZE)) { fclose(f); f = NULL; return false; }
        }
    }
    *out = (sf_life_flash_t){NULL, f_read, f_write, f_erase};
    return true;
}
