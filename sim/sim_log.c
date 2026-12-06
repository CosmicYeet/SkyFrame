/* Simulator version of skyframe_log: the same ring (skyframe_logbuf), fed by sim_log, so the
   test-mode numbers are real. No previous run (there is no RTC memory) and no USB serial. */
#include "sim_esp.h"
#include "skyframe_log.h"
#include "skyframe_ramwatch.h"
#include "skyframe_logbuf.h"
#include "skyframe_sd.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char mem[192 * 1024];
static sf_logbuf_t ring;
static bool running;
static uint32_t errors, warnings, boot_id;
static char secrets[SF_LOG_SECRETS][33];
static int secret_count;
static char ended[48];

void sf_log_start(void) {
    pthread_mutex_lock(&lock);
    if (!running) { sf_logbuf_init(&ring, mem, sizeof(mem)); running = true; boot_id = esp_random() | 1; }
    pthread_mutex_unlock(&lock);
}
/* From sim_log, one whole line ("I (12) tag: text\n"). */
void sim_log_keep(const char *line) {
    char copy[320];
    snprintf(copy, sizeof(copy), "%s", line);
    pthread_mutex_lock(&lock);
    if (running) {
        const char *words[SF_LOG_SECRETS];
        for (int i = 0; i < secret_count; i++) words[i] = secrets[i];
        sf_log_redact(copy, sizeof(copy), words, secret_count);
        char level = sf_log_level(copy, strlen(copy));
        if (level == 'E') errors++;
        else if (level == 'W') warnings++;
        sf_logbuf_write(&ring, copy, strlen(copy));
    }
    pthread_mutex_unlock(&lock);
}
void sf_log_set_secrets(const char *const *words, int n) {
    pthread_mutex_lock(&lock);
    secret_count = 0;
    for (int i = 0; i < n && secret_count < SF_LOG_SECRETS; i++)
        if (words[i] && strlen(words[i]) >= 3) snprintf(secrets[secret_count++], sizeof(secrets[0]), "%.32s", words[i]);
    pthread_mutex_unlock(&lock);
}
size_t sf_log_read(uint64_t from, char *out, size_t cap, uint64_t *start) {
    pthread_mutex_lock(&lock);
    size_t n = sf_logbuf_read(&ring, from, out, cap, start);
    pthread_mutex_unlock(&lock);
    return n;
}
uint64_t sf_log_end(void) { return ring.head; }
uint32_t sf_log_boot_id(void) { return boot_id; }
void sf_log_set_listener(void *task_handle) { (void)task_handle; }
const char *sf_log_previous(size_t *len) { if (len) *len = 0; return NULL; }
void sf_log_set_ended(const char *why) { snprintf(ended, sizeof(ended), "%s", why ? why : ""); }
const char *sf_log_ended(void) { return ended; }
/* The RAM watch: nothing to watch on a PC. */
void sf_ramwatch_start(void) {}
void sf_busy_begin(sf_busy_t what) { (void)what; }
void sf_busy_end(sf_busy_t what) { (void)what; }
void sf_busy_mark(sf_busy_t what) { (void)what; }
void sf_busy_https_url(const char *url) { (void)url; }
void sf_ramwatch_check(const char *(*where)(void)) { (void)where; }
void sf_log_stats(sf_log_stats_t *out) {
    memset(out, 0, sizeof(*out));
    pthread_mutex_lock(&lock);
    out->running = running;
    out->total = ring.head;
    out->kept = (uint32_t)(ring.head - sf_logbuf_oldest(&ring));
    out->errors = errors;
    out->warnings = warnings;
    pthread_mutex_unlock(&lock);
}
sf_usb_serial_state_t sf_usb_serial_state(void) { return SF_USB_SERIAL_OFF; }
