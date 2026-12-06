/* Internal RAM watch: finds what pushes internal RAM to its lowest.
   Tasks flag what they are doing (sf_busy_begin / sf_busy_end, or sf_busy_mark for a moment).
   The UI loop calls sf_ramwatch_check() every frame: each new low point (below 24 KB, at least
   1 KB lower than the last one logged) is logged as a warning with the screen showing and
   everything that was busy since the previous check. An allocation that fails outright is
   recorded when it happens and logged by the next check (logging inside the allocator is
   not safe). A DMA request of 8 KB or less is the SD card driver's bounce buffer, which it
   retries smaller: those are only an info line (first, 10th, 100th...), not a warning. */
#pragma once
#include <stdbool.h>

typedef enum {
    SF_BUSY_HTTPS      = 1u << 0,   /* a download (the host is noted with sf_busy_https_url) */
    SF_BUSY_JPEG       = 1u << 1,   /* decoding a picture */
    SF_BUSY_TRANSITION = 1u << 2,   /* a screen transition */
    SF_BUSY_UPDATE     = 1u << 3,   /* downloading and writing an update */
    SF_BUSY_CARD       = 1u << 4,   /* writing the all-time log to the card */
} sf_busy_t;

/* Registers the failed-allocation hook. Call once, early. */
void sf_ramwatch_start(void);
void sf_busy_begin(sf_busy_t what);   /* nestable: several decodes at once */
void sf_busy_end(sf_busy_t what);
void sf_busy_mark(sf_busy_t what);    /* was busy just now (no end) */
/* The download's host, for the log ("api.open-meteo.com"): never the rest of the address,
   which carries the location. */
void sf_busy_https_url(const char *url);
/* `where` says what is on screen, e.g. "radar" or "weather + forecast"; called only when a
   low point is logged. UI task only. */
void sf_ramwatch_check(const char *(*where)(void));
