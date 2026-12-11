#pragma once
/* The lifetime log: every aircraft SkyFrame has ever seen, each counted once per local day,
   with all-time records. Pure logic (no ESP-IDF): the caller supplies memory and flash.

   Everything that changes the log is a 32-byte record. A record is applied to the state in
   RAM and appended to a journal in flash; at startup the newest snapshot is loaded and the
   journal replayed through the same code, so the log comes back exactly as it was (minus
   records not yet written when the power went). When the journal fills up, a new snapshot
   is written to the other slot and the journal starts over. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "skyframe_engine.h"

#define SF_LIFE_MAX_AIRCRAFT 98304u   /* 3/4 of the largest table (131072 slots, 1 MB) */
/* Never full: from SF_LIFE_FORGET_AT, well short of the limit, about SF_LIFE_FORGET are
   forgotten at once, those seen on the fewest days and longest ago (never one of the most
   seen). Totals keep counting. The limit itself is never reached in normal use. */
#define SF_LIFE_FORGET_AT 90000u
#define SF_LIFE_FORGET 1024u
#define SF_LIFE_MAX_TYPES 512
#define SF_LIFE_CACHE 32              /* the most-seen aircraft, with their names */
#define SF_LIFE_TOP 5

/* Day numbers: days since 2020-01-01 (local dates). 0 = none. */
uint16_t sf_life_day(int year, int month, int day);
void sf_life_date(uint16_t day, int *year, int *month, int *mday);
int sf_life_weekday(uint16_t day);   /* 0 = Sunday */

typedef struct { uint32_t key; uint16_t days, last; } sf_life_entry_t;
typedef struct { char code[5]; char desc[21]; uint32_t count; } sf_life_type_t;
typedef struct { char who[9]; char type[5]; uint16_t day; float value; } sf_life_pick_t;
typedef struct {
    uint32_t key;
    uint16_t days;
    uint32_t since;                  /* sightings count when it reached `days`: earlier wins ties */
    char label[9];                   /* registration, else callsign */
    char type[5];
} sf_life_regular_t;

typedef struct {
    void *(*alloc)(size_t);          /* for the aircraft table (PSRAM on the device) */
    void (*release)(void *);
    sf_life_entry_t *table;
    uint32_t cap;                    /* slots: a power of two, 0 = none yet */
    uint32_t aircraft;               /* different aircraft in the table */
    uint32_t forgotten;              /* aircraft forgotten to make room (SF_LIFE_FORGET) */
    uint32_t sightings;              /* aircraft-days: each aircraft once per day */
    uint16_t first_day, today, busiest_day;
    uint32_t today_count, busiest_count;
    uint32_t vip, military, emergency;
    sf_life_pick_t highest, closest, fastest;   /* feet, miles, knots; who empty = none */
    sf_life_pick_t rarest;           /* value: the rarity score (sf_type_rarity) */
    sf_life_regular_t cache[SF_LIFE_CACHE];
    unsigned cache_count;
    sf_life_type_t types[SF_LIFE_MAX_TYPES];
    unsigned type_count;
    /* What has been shown, so a page comes up once (and still after a restart). */
    uint32_t milestone_shown;        /* the last milestone celebrated */
    uint16_t recap_day;              /* the day of the last weekly recap */
    uint32_t top_shown;              /* key of the #1 aircraft last announced */
    bool no_room;                    /* a new aircraft couldn't be added: the log is full
                                        (SF_LIFE_MAX_AIRCRAFT) or there was no memory to
                                        grow it. Since start; not saved. */
} sf_lifetime_t;

void sf_lifetime_init(sf_lifetime_t *l, void *(*alloc)(size_t), void (*release)(void *));
void sf_lifetime_free(sf_lifetime_t *l);   /* releases the table; the log is empty again */

/* ---- Records ------------------------------------------------------------- */
/* SF_LIFE_CLOSE: the closest by ground distance (v0.7.10 and before), ignored now: every
   plane overhead was "0.0 miles". SF_LIFE_NEAR: the closest by straight-line distance,
   altitude included. (Older firmware skips kinds it doesn't know.) */
enum { SF_LIFE_SEEN = 1, SF_LIFE_HIGH, SF_LIFE_CLOSE, SF_LIFE_FAST, SF_LIFE_DESC, SF_LIFE_META, SF_LIFE_NEAR };
typedef struct { uint8_t b[32]; } sf_life_rec_t;
/* What applying records did (bits). */
#define SF_LIFE_EV_SIGHTING 1u   /* an aircraft counted for the first time today */
#define SF_LIFE_EV_RECORD   2u   /* a new all-time highest, closest or fastest */
#define SF_LIFE_EV_NEW_TOP  4u   /* a different aircraft is now the most seen */

/* One plane from a traffic update, on local day `day`. Writes the records it takes (at most
   SF_LIFE_MAX_RECS) to `out`, applies them, and returns how many; *events gets the bits. */
#define SF_LIFE_MAX_RECS 5
unsigned sf_lifetime_observe(sf_lifetime_t *l, const sf_plane_t *p, uint16_t day,
                             sf_life_rec_t *out, unsigned *events);
/* Is `day`, from the clock, safe to count on? A day more than one away from the log's
   newest (a clock that jumped) would stop the counting until that date. Believed when
   `ref_day`, the date from somewhere else (the weather service; 0 if not known), agrees
   within a day, or without one after the clock has said it SF_LIFE_JUMP_CONFIRM checks
   in a row (`j` keeps track; zero it to start). */
#define SF_LIFE_JUMP_CONFIRM 30   /* traffic updates: about 10 minutes */
/* More than a month ahead with nothing to check against: a bad clock is far more likely than a
   month switched off, and believing it would stop the counting until that date. About 6 hours. */
#define SF_LIFE_FAR_DAYS 31
#define SF_LIFE_JUMP_CONFIRM_FAR 1080
typedef struct { uint16_t day, seen; } sf_life_jump_t;
bool sf_lifetime_day_ok(const sf_lifetime_t *l, uint16_t day, uint16_t ref_day, sf_life_jump_t *j);
/* Mark pages shown (a META record: write it to the journal too). */
sf_life_rec_t sf_lifetime_mark_shown(sf_lifetime_t *l, uint32_t milestone, uint16_t recap_day, uint32_t top_key);
/* Apply one record (replay). Returns event bits; an invalid record changes nothing. */
unsigned sf_lifetime_apply(sf_lifetime_t *l, const sf_life_rec_t *r);

/* ---- Reading the log ------------------------------------------------------ */
/* The most-seen aircraft, most days first (ties: the one that got there first). */
unsigned sf_lifetime_top(const sf_lifetime_t *l, sf_life_regular_t *out, unsigned n);
const sf_life_type_t *sf_lifetime_common_type(const sf_lifetime_t *l);
const sf_life_type_t *sf_lifetime_type(const sf_lifetime_t *l, const char *code);
/* Different aircraft ever seen: the ones in the log and the ones forgotten to make room (one
   forgotten that comes back is counted again). */
uint32_t sf_lifetime_different(const sf_lifetime_t *l);
/* Days this aircraft has been seen (0: never). */
unsigned sf_lifetime_days_of(const sf_lifetime_t *l, uint32_t key);
/* The milestone `sightings` has reached: 1,000, 5,000, 10,000, then every 10,000; 0 = none. */
uint32_t sf_lifetime_milestone(uint32_t sightings);
/* The ICAO address as the log's key (non-ICAO "~" addresses get the top bit); false: invalid. */
bool sf_life_key(const char *icao, uint32_t *key);

/* ---- Snapshots -------------------------------------------------------------- */
/* Bytes sf_lifetime_encode needs for the log as it is now. */
uint32_t sf_lifetime_encoded_size(const sf_lifetime_t *l);
/* The whole log as bytes; returns the length, 0 if `cap` is too small. */
uint32_t sf_lifetime_encode(const sf_lifetime_t *l, uint8_t *buf, uint32_t cap);
/* Reads `n` bytes in order; false: failed. */
typedef bool (*sf_life_read_fn)(void *ctx, void *dst, uint32_t n);
/* Replaces the log with an encoded one; false (and an empty log) if it doesn't decode. */
bool sf_lifetime_decode(sf_lifetime_t *l, sf_life_read_fn read, void *ctx, uint32_t len);
uint32_t sf_life_crc32(uint32_t crc, const void *data, size_t n);

/* ---- Readable copy (CSV) ------------------------------------------------------
   A copy of the log a person can open in a spreadsheet, written to the microSD card once a
   day: summary.csv (totals, records, the most seen), types.csv, aircraft.csv (every aircraft,
   most days first). Dates are YYYY-MM-DD. `write` gets the text piece by piece. */
typedef bool (*sf_life_write_fn)(void *ctx, const char *text, size_t n);
/* Every aircraft, in no order: writes up to `cap`, returns how many. Then sort them: most
   days first, then most recently seen (the order of aircraft.csv). */
uint32_t sf_lifetime_entries(const sf_lifetime_t *l, sf_life_entry_t *out, uint32_t cap);
void sf_lifetime_sort_entries(sf_life_entry_t *e, uint32_t n);
bool sf_lifetime_csv_summary(const sf_lifetime_t *l, uint16_t today, sf_life_write_fn write, void *ctx);
bool sf_lifetime_csv_types(const sf_lifetime_t *l, sf_life_write_fn write, void *ctx);
/* aircraft.csv in parts: the header row, then rows [from, to) of the sorted entries.
   Names and types are known for the most-seen aircraft only. */
bool sf_lifetime_csv_aircraft_header(sf_life_write_fn write, void *ctx);
bool sf_lifetime_csv_aircraft_rows(const sf_lifetime_t *l, const sf_life_entry_t *e, uint32_t from, uint32_t to,
                                   sf_life_write_fn write, void *ctx);

/* ---- Flash ------------------------------------------------------------------
   One region of SF_LIFE_FLASH_SIZE bytes: two snapshot slots, then the journal. */
#define SF_LIFE_SLOT_SIZE    0x0D0000u   /* 832 KB: a full log is about 806 KB */
#define SF_LIFE_JOURNAL_OFF  (2u * SF_LIFE_SLOT_SIZE)
#define SF_LIFE_JOURNAL_SIZE 0x200000u   /* 2 MB: about 65,000 records */
#define SF_LIFE_FLASH_SIZE   (SF_LIFE_JOURNAL_OFF + SF_LIFE_JOURNAL_SIZE)
#define SF_LIFE_SECTOR       4096u
typedef struct {
    void *ctx;
    bool (*read)(void *ctx, uint32_t off, void *buf, uint32_t n);
    bool (*write)(void *ctx, uint32_t off, const void *buf, uint32_t n);
    bool (*erase)(void *ctx, uint32_t off, uint32_t n);   /* whole sectors */
} sf_life_flash_t;
typedef struct {
    sf_life_flash_t f;
    uint32_t gen;        /* the snapshot generation the journal belongs to */
    int slot;            /* where that snapshot is: 0, 1, or -1 (none yet) */
    uint32_t pos;        /* journal offset of the next record */
    bool needs_compact;  /* the journal must be rewritten before records can be appended */
    bool read_only;      /* a snapshot couldn't be read now (memory, flash) or is in a newer
                            format: nothing is written; the log is empty in RAM */
} sf_life_store_t;
typedef struct { uint32_t replayed, skipped; bool from_snapshot; } sf_life_open_info_t;
/* Loads the log: the newest good snapshot, then the journal. Returns false only if the flash
   can't be read (the log is then empty). read_only afterwards: a snapshot is there but couldn't
   be loaded for now (or is another firmware's): append and compact refuse, so it's kept. If needs_compact is set afterwards (the journal held
   leftovers, e.g. after a power cut during a compaction), call sf_life_store_compact with
   the encoded log before appending. */
bool sf_life_store_open(sf_life_store_t *s, const sf_life_flash_t *f, sf_lifetime_t *l, sf_life_open_info_t *info);
/* Appends records to the journal. False: the journal is full or the write failed (nothing
   after the failure is written; the caller keeps them and compacts). */
bool sf_life_store_append(sf_life_store_t *s, const sf_life_rec_t *r, unsigned n);
/* Free journal space, in records. */
uint32_t sf_life_store_room(const sf_life_store_t *s);
/* Writes `image` (sf_lifetime_encode) as the next snapshot, then empties the journal. The
   old snapshot stays valid until the new one is complete. Slow: seconds of flash erasing. */
bool sf_life_store_compact(sf_life_store_t *s, const uint8_t *image, uint32_t len);
