#include "skyframe_log.h"
#include "skyframe_logbuf.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#define RING_BYTES (192 * 1024)
#define TAIL_BYTES 4000
#define LINE_BYTES 320               /* longer lines are cut in the copy (never on the UART) */
#define TAIL_MAGIC 0x53464C47u       /* "SFLG" */
#define LOCK_WAIT_MS 20              /* a logging task never waits longer than this for the copy */

/* The tail kept across a restart. RTC slow memory isn't cleared by a crash, a watchdog or
   esp_restart, only by power: the magic says it was ours. */
typedef struct {
    uint32_t magic;
    uint32_t cap;
    uint64_t head;
    char mem[TAIL_BYTES];
} tail_t;
static RTC_NOINIT_ATTR tail_t rtc_tail;

static StaticSemaphore_t lock_mem;
static SemaphoreHandle_t lock;       /* guards everything below while logging */
static sf_logbuf_t ring, tail;
static vprintf_like_t uart_vprintf;
static char *line;                   /* LINE_BYTES, in PSRAM (internal RAM is for Wi-Fi) */
static bool line_start = true;       /* the next byte begins a line (for counting E and W) */
static char (*secrets)[33];          /* SF_LOG_SECRETS of them, in PSRAM */
static int secret_count;
static uint32_t errors, warnings, missed;
static TaskHandle_t listener;

static char *previous;               /* the previous run's tail, NUL-terminated */
static size_t previous_len;
static char ended[48];
static uint32_t boot_id;

/* Called for every log line, in the logging task. The UART gets it first, untouched. */
static int capture(const char *fmt, va_list args)
{
    va_list copy;
    va_copy(copy, args);
    int r = uart_vprintf(fmt, args);
    /* Not from an interrupt, and not while the scheduler is stopped: the lock can't be taken. */
    if (lock && !xPortInIsrContext() && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        if (xSemaphoreTake(lock, pdMS_TO_TICKS(LOCK_WAIT_MS)) == pdTRUE) {
            int n = vsnprintf(line, LINE_BYTES, fmt, copy);
            if (n > 0) {
                size_t len = (size_t)n < LINE_BYTES ? (size_t)n : LINE_BYTES - 1;
                bool newline = (size_t)n >= LINE_BYTES || line[len - 1] == '\n';   /* cut: end it anyway */
                if (secret_count) {
                    const char *words[SF_LOG_SECRETS];
                    for (int i = 0; i < secret_count; i++) words[i] = secrets[i];
                    if (sf_log_redact(line, LINE_BYTES, words, secret_count)) len = strlen(line);
                }
                if (newline && (len == 0 || line[len - 1] != '\n')) {
                    if (len > LINE_BYTES - 2) len = LINE_BYTES - 2;
                    line[len++] = '\n';
                    line[len] = 0;
                }
                if (line_start) {
                    char level = sf_log_level(line, len);
                    if (level == 'E') errors++;
                    else if (level == 'W') warnings++;
                }
                line_start = len && line[len - 1] == '\n';
                sf_logbuf_write(&ring, line, len);
                sf_logbuf_write(&tail, line, len);
                rtc_tail.head = tail.head;
            }
            TaskHandle_t wake = listener;
            xSemaphoreGive(lock);
            if (wake) xTaskNotifyGive(wake);
        } else {
            missed++;   /* (unguarded: only a count) */
        }
    }
    va_end(copy);
    return r;
}

void sf_log_start(void)
{
    if (lock) return;
    line = heap_caps_malloc(LINE_BYTES, MALLOC_CAP_SPIRAM);
    secrets = heap_caps_calloc(SF_LOG_SECRETS, sizeof(*secrets), MALLOC_CAP_SPIRAM);
    if (!line || !secrets) {   /* no PSRAM: no copy at all (the UART log is unaffected) */
        free(line); free(secrets); line = NULL; secrets = NULL;
        return;
    }
    lock = xSemaphoreCreateMutexStatic(&lock_mem);
    char *mem = heap_caps_malloc(RING_BYTES, MALLOC_CAP_SPIRAM);
    sf_logbuf_init(&ring, mem, RING_BYTES);
    /* The previous run's tail: only after a restart (power on leaves RTC memory random). */
    if (esp_reset_reason() != ESP_RST_POWERON && rtc_tail.magic == TAIL_MAGIC && rtc_tail.cap == TAIL_BYTES &&
        (previous = heap_caps_malloc(TAIL_BYTES + 1, MALLOC_CAP_SPIRAM)) != NULL) {
        sf_logbuf_t old = {rtc_tail.mem, TAIL_BYTES, rtc_tail.head};
        uint64_t from;
        previous_len = sf_logbuf_read(&old, 0, previous, TAIL_BYTES, &from);
        previous[previous_len] = 0;
        for (size_t i = 0; i < previous_len; i++)   /* a half-written byte must not end the text */
            if (!previous[i]) previous[i] = ' ';
    }
    rtc_tail.magic = 0;
    sf_logbuf_init(&tail, rtc_tail.mem, TAIL_BYTES);
    rtc_tail.cap = TAIL_BYTES;
    rtc_tail.head = 0;
    rtc_tail.magic = TAIL_MAGIC;
    boot_id = esp_random() | 1;   /* never 0 */
    uart_vprintf = esp_log_set_vprintf(capture);
    if (!uart_vprintf) uart_vprintf = vprintf;
    if (!mem) ESP_LOGW("skyframe_log", "No memory for the log page; only the last %d bytes are kept", TAIL_BYTES);
}

void sf_log_set_secrets(const char *const *words, int n)
{
    if (!lock) return;
    xSemaphoreTake(lock, portMAX_DELAY);
    secret_count = 0;
    for (int i = 0; i < n && secret_count < SF_LOG_SECRETS; i++)
        if (words[i] && strlen(words[i]) >= 3)
            snprintf(secrets[secret_count++], sizeof(secrets[0]), "%.32s", words[i]);
    xSemaphoreGive(lock);
}

size_t sf_log_read(uint64_t from, char *out, size_t cap, uint64_t *start)
{
    if (!lock) { *start = 0; return 0; }
    xSemaphoreTake(lock, portMAX_DELAY);
    size_t n = sf_logbuf_read(&ring, from, out, cap, start);
    xSemaphoreGive(lock);
    return n;
}

uint64_t sf_log_end(void)
{
    if (!lock) return 0;
    xSemaphoreTake(lock, portMAX_DELAY);
    uint64_t end = ring.head;
    xSemaphoreGive(lock);
    return end;
}

uint32_t sf_log_boot_id(void) { return boot_id; }

void sf_log_set_listener(void *task_handle)
{
    if (!lock) return;
    xSemaphoreTake(lock, portMAX_DELAY);
    listener = (TaskHandle_t)task_handle;
    xSemaphoreGive(lock);
}

const char *sf_log_previous(size_t *len)
{
    if (len) *len = previous_len;
    return previous;
}
void sf_log_set_ended(const char *why) { snprintf(ended, sizeof(ended), "%s", why ? why : ""); }
const char *sf_log_ended(void) { return ended; }

void sf_log_stats(sf_log_stats_t *out)
{
    memset(out, 0, sizeof(*out));
    if (!lock) return;
    xSemaphoreTake(lock, portMAX_DELAY);
    out->running = ring.cap > 0;
    out->total = ring.head;
    out->kept = (uint32_t)(ring.head - sf_logbuf_oldest(&ring));
    out->errors = errors;
    out->warnings = warnings;
    out->missed = missed;
    out->previous = previous != NULL;
    xSemaphoreGive(lock);
}
