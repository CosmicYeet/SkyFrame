#pragma once
/* SkyFrame's log, kept for when the serial cable can't reach: every ESP-IDF log line still goes
   to the UART exactly as before, and a copy goes to
     - a 192 KB ring in PSRAM, read by the log page (http://skyframe.local/log) and sent to the
       USB serial port on the native USB connector;
     - the last 4 KB in RTC memory, which survives a crash or restart (not a power cut): at the
       next start it becomes "how the last run ended".
   Saved Wi-Fi names are blanked out of the copy (never out of the UART). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* First thing in app_main: takes over the previous run's tail and starts copying. */
void sf_log_start(void);
/* Words to blank out of the copy from now on (the saved Wi-Fi names); copied. */
#define SF_LOG_SECRETS 8
void sf_log_set_secrets(const char *const *words, int n);

/* This run's text from absolute position `from` (bytes since start); see sf_logbuf_read. */
size_t sf_log_read(uint64_t from, char *out, size_t cap, uint64_t *start);
uint64_t sf_log_end(void);
/* Random per start: a page that sees it change knows SkyFrame restarted. */
uint32_t sf_log_boot_id(void);
/* The task to wake (task notification) whenever text is added; NULL: none. */
void sf_log_set_listener(void *task_handle);

/* The previous run's last lines (NULL if none kept: first start after power on), and why it
   ended ("Software crash"), as set by sf_log_set_ended. */
const char *sf_log_previous(size_t *len);
void sf_log_set_ended(const char *why);
const char *sf_log_ended(void);

typedef struct {
    bool running;        /* capturing (false: not started, or no PSRAM for the ring) */
    uint64_t total;      /* bytes logged this run */
    uint32_t kept;       /* of them still in the ring */
    uint32_t errors, warnings;
    uint32_t missed;     /* lines not copied (log lock busy) */
    bool previous;       /* a previous run's tail was kept */
} sf_log_stats_t;
void sf_log_stats(sf_log_stats_t *out);
