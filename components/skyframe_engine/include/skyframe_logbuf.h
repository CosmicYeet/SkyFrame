#pragma once
/* The log kept in memory for the log page (http://skyframe.local/log) and the USB serial port.
   Pure logic, host-tested; the device glue (capture, locking, the previous run) is skyframe_log.

   A byte ring: text goes in at the end and the oldest falls out. Positions are absolute,
   bytes written since the start (64-bit, so they never wrap), so a reader keeps its place
   with one number and can tell how much it missed. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char *mem;
    uint32_t cap;
    uint64_t head;   /* position of the next byte (= bytes ever written) */
} sf_logbuf_t;

void sf_logbuf_init(sf_logbuf_t *b, char *mem, uint32_t cap);
void sf_logbuf_write(sf_logbuf_t *b, const char *text, size_t n);
/* The oldest position still held. */
uint64_t sf_logbuf_oldest(const sf_logbuf_t *b);
/* Copies up to `cap` bytes from position `from` and returns how many. *start: where the copy
   really begins. Asked for text that has already fallen out, it begins at the first whole
   line still held (`*start - from` bytes were missed). From past the end: nothing, and
   *start is the end. */
size_t sf_logbuf_read(const sf_logbuf_t *b, uint64_t from, char *out, size_t cap, uint64_t *start);

/* Blanks every word of `words` (n of them; empty, NULL or shorter than 3 letters: skipped)
   out of `line` (NUL-terminated, `cap` bytes), as "<Wi-Fi>". Matches exactly (case counts).
   Stays inside `cap`, cutting the end if it must. Returns how many it blanked. */
#define SF_LOG_REDACTED "<Wi-Fi>"
int sf_log_redact(char *line, size_t cap, const char *const *words, int n);

/* The colour of an ESP-IDF log line ("E (123) tag: ..." or with its colour code first):
   'E', 'W', 'I', 'D', 'V', or 0 for anything else. */
char sf_log_level(const char *line, size_t n);
