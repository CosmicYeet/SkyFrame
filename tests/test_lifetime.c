#include "skyframe_lifetime.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* NOR flash in RAM: erase sets 0xFF, a write can only clear bits. `budget` cuts writes off
   after that many more bytes (the power going out mid-write); -1 = no limit. */
static uint8_t *flash;
static long budget = -1;
static bool f_read(void *c, uint32_t off, void *buf, uint32_t n) {
    (void)c; assert(off + n <= SF_LIFE_FLASH_SIZE); memcpy(buf, flash + off, n); return true;
}
static bool f_write(void *c, uint32_t off, const void *buf, uint32_t n) {
    (void)c; assert(off + n <= SF_LIFE_FLASH_SIZE);
    const uint8_t *b = buf;
    for (uint32_t i = 0; i < n; i++) {
        if (budget == 0) return false;
        if (budget > 0) budget--;
        flash[off + i] &= b[i];
    }
    return true;
}
static bool f_erase(void *c, uint32_t off, uint32_t n) {
    (void)c; assert(off % SF_LIFE_SECTOR == 0 && n % SF_LIFE_SECTOR == 0 && off + n <= SF_LIFE_FLASH_SIZE);
    for (uint32_t s = 0; s < n; s += SF_LIFE_SECTOR) {
        if (budget == 0) return false;
        if (budget > 0) budget = budget > (long)SF_LIFE_SECTOR ? budget - (long)SF_LIFE_SECTOR : 0;
        memset(flash + off + s, 0xFF, SF_LIFE_SECTOR);
    }
    return true;
}
static const sf_life_flash_t FLASH = {NULL, f_read, f_write, f_erase};

static sf_plane_t plane(const char *icao, const char *reg, const char *cs, const char *type) {
    sf_plane_t p;
    memset(&p, 0, sizeof(p));
    snprintf(p.icao, sizeof(p.icao), "%s", icao);
    snprintf(p.registration, sizeof(p.registration), "%s", reg);
    snprintf(p.callsign, sizeof(p.callsign), "%s", cs);
    snprintf(p.type_code, sizeof(p.type_code), "%s", type);
    snprintf(p.aircraft_type, sizeof(p.aircraft_type), "%s %s", "MAKER", type);
    snprintf(p.category, sizeof(p.category), "A3");
    snprintf(p.emergency, sizeof(p.emergency), "none");
    p.altitude_ft = 30000; p.has_altitude = true;
    p.distance_miles = 8; p.speed_knots = 420; p.has_speed = true;
    return p;
}
/* Text written by the CSV functions; `fail_after` makes a write fail (a full card). */
static char csv[1 << 16];
static size_t csv_len;
static int fail_after = -1;
static bool to_text(void *c, const char *t, size_t n) {
    (void)c;
    if (fail_after == 0) return false;
    if (fail_after > 0) fail_after--;
    assert(csv_len + n < sizeof(csv));
    memcpy(csv + csv_len, t, n); csv_len += n; csv[csv_len] = 0;
    return true;
}
static unsigned lines(const char *t) { unsigned n = 0; for (; *t; t++) n += *t == '\n'; return n; }
static void *no_memory(size_t n) { (void)n; return NULL; }
/* Observe and journal, the way main.c does. */
static unsigned see(sf_lifetime_t *l, sf_life_store_t *s, const sf_plane_t *p, uint16_t day) {
    sf_life_rec_t r[SF_LIFE_MAX_RECS];
    unsigned ev;
    unsigned n = sf_lifetime_observe(l, p, day, r, &ev);
    if (s && n) assert(sf_life_store_append(s, r, n));
    return ev;
}
static void same_log(const sf_lifetime_t *a, const sf_lifetime_t *b) {
    assert(a->aircraft == b->aircraft && a->sightings == b->sightings && a->forgotten == b->forgotten);
    assert(a->first_day == b->first_day && a->busiest_count == b->busiest_count && a->busiest_day == b->busiest_day);
    assert(a->today == b->today && a->today_count == b->today_count);
    assert(a->vip == b->vip && a->military == b->military && a->emergency == b->emergency);
    assert(!strcmp(a->highest.who, b->highest.who) && a->highest.value == b->highest.value);
    assert(!strcmp(a->closest.who, b->closest.who) && a->closest.value == b->closest.value);
    assert(!strcmp(a->rarest.who, b->rarest.who) && a->type_count == b->type_count);
    assert(a->milestone_shown == b->milestone_shown && a->recap_day == b->recap_day && a->top_shown == b->top_shown);
    sf_life_regular_t ta[SF_LIFE_TOP], tb[SF_LIFE_TOP];
    unsigned na = sf_lifetime_top(a, ta, SF_LIFE_TOP), nb = sf_lifetime_top(b, tb, SF_LIFE_TOP);
    assert(na == nb);
    for (unsigned i = 0; i < na; i++) assert(ta[i].key == tb[i].key && ta[i].days == tb[i].days && !strcmp(ta[i].label, tb[i].label));
    for (uint32_t i = 0; i < a->cap; i++)
        if (a->table[i].key) assert(sf_lifetime_days_of(b, a->table[i].key) == a->table[i].days);
}
static sf_lifetime_t *new_log(void) {
    sf_lifetime_t *l = malloc(sizeof(*l));
    sf_lifetime_init(l, malloc, free);
    return l;
}
typedef struct { const uint8_t *p; uint32_t at; } mem_reader_t;
static bool read_mem(void *ctx, void *dst, uint32_t n) {
    mem_reader_t *m = ctx; memcpy(dst, m->p + m->at, n); m->at += n; return true;
}
static uint8_t *encode(const sf_lifetime_t *l, uint32_t *len) {
    uint8_t *img = malloc(sf_lifetime_encoded_size(l));
    *len = sf_lifetime_encode(l, img, sf_lifetime_encoded_size(l));
    assert(*len);
    return img;
}

int main(void) {
    flash = malloc(SF_LIFE_FLASH_SIZE);

    /* Dates. */
    assert(sf_life_day(2020, 1, 1) == 1 && sf_life_day(2026, 12, 6) > 2500);
    int y, m, d;
    sf_life_date(sf_life_day(2028, 2, 29), &y, &m, &d); assert(y == 2028 && m == 2 && d == 29);
    assert(sf_life_weekday(sf_life_day(2026, 12, 6)) == 0);   /* a Sunday */
    assert(sf_life_weekday(sf_life_day(2026, 12, 9)) == 3);

    /* Once per day: repeats the same day don't count, the next day does. */
    sf_lifetime_t *l = new_log();
    uint16_t day = sf_life_day(2026, 12, 6);
    sf_plane_t a = plane("a1b2c3", "N512SP", "N512SP", "C172");
    assert(see(l, NULL, &a, day) & SF_LIFE_EV_SIGHTING);
    assert(!(see(l, NULL, &a, day) & SF_LIFE_EV_SIGHTING));
    assert(l->sightings == 1 && l->aircraft == 1);
    see(l, NULL, &a, day + 1);
    assert(l->sightings == 2 && l->aircraft == 1 && sf_lifetime_days_of(l, 0xa1b2c3) == 2);
    /* Surface vehicles and bad addresses are ignored. */
    sf_plane_t truck = plane("a00001", "", "TRUCK1", ""); strcpy(truck.category, "C1");
    sf_plane_t bad = plane("zzz", "", "X", "");
    sf_plane_t zero = plane("000000", "", "X", "");
    sf_life_rec_t r[SF_LIFE_MAX_RECS]; unsigned ev;
    assert(!sf_lifetime_observe(l, &truck, day, r, &ev) && !sf_lifetime_observe(l, &bad, day, r, &ev) &&
           !sf_lifetime_observe(l, &zero, day, r, &ev));
    /* Records: the highest so far; a lower one changes nothing. */
    sf_plane_t hi = plane("abc001", "N1", "DAL1", "A321"); hi.altitude_ft = 41000;
    assert(see(l, NULL, &hi, day) & SF_LIFE_EV_RECORD);
    assert(l->highest.value == 41000 && !strcmp(l->highest.who, "DAL1"));
    hi.altitude_ft = 39000; see(l, NULL, &hi, day);
    assert(l->highest.value == 41000);
    sf_plane_t broken = plane("abc002", "", "BAD", "B738"); broken.altitude_ft = 70000;
    see(l, NULL, &broken, day); assert(l->highest.value == 41000);
    /* Closest: the straight line, altitude included. A jet straight overhead at 35,000 ft is
       6.6 miles away; a helicopter 0.4 miles off at 500 ft is closer; the old ground-distance
       record kind (an overhead "0.0 miles") is ignored. */
    sf_plane_t over = plane("abc010", "N10", "JET1", "B77W"); over.altitude_ft = 35000; over.distance_miles = 0;
    see(l, NULL, &over, day);
    assert(!strcmp(l->closest.who, "JET1") && fabsf(l->closest.value - 35000 / 5280.f) < 1e-4f);
    sf_plane_t low = plane("abc011", "N11", "HELI1", "EC35"); low.altitude_ft = 500; low.distance_miles = 0.4f;
    assert(see(l, NULL, &low, day) & SF_LIFE_EV_RECORD);
    assert(!strcmp(l->closest.who, "HELI1") && l->closest.value > 0.4f && l->closest.value < 0.42f);
    sf_plane_t noalt = plane("abc012", "N12", "BLIND1", "C172"); noalt.has_altitude = false; noalt.distance_miles = 0.01f;
    see(l, NULL, &noalt, day);
    assert(!strcmp(l->closest.who, "HELI1"));
    sf_life_rec_t old;
    memset(&old, 0, sizeof(old));
    old.b[0] = 0x5A; old.b[1] = SF_LIFE_CLOSE; old.b[4] = (uint8_t)day; old.b[5] = (uint8_t)(day >> 8);
    memcpy(old.b + 16, "OLD0", 4);
    assert(sf_lifetime_apply(l, &old) == 0 && !strcmp(l->closest.who, "HELI1"));
    /* Specials, types and the rarest. */
    sf_plane_t af1 = plane("adfdf8", "92-9000", "AF1", "VC25");
    see(l, NULL, &af1, day);
    assert(l->vip == 1 && !strcmp(l->rarest.type, "VC25"));
    assert(sf_lifetime_type(l, "VC25") && !strcmp(sf_lifetime_type(l, "VC25")->desc, "MAKER VC25"));
    /* A reply without names (the backup source) gives the bare code: not kept as the name;
       the real one comes with a later sighting. */
    sf_plane_t bare = plane("abc003", "N3", "BARE1", "C25A");
    snprintf(bare.aircraft_type, sizeof(bare.aircraft_type), "C25A");
    see(l, NULL, &bare, day);
    assert(!sf_lifetime_type(l, "C25A") || !sf_lifetime_type(l, "C25A")->desc[0]);
    sf_plane_t named = plane("abc004", "N4", "NAMED1", "C25A");
    see(l, NULL, &named, day);
    assert(sf_lifetime_type(l, "C25A") && !strcmp(sf_lifetime_type(l, "C25A")->desc, "MAKER C25A"));
    sf_lifetime_free(l);

    /* Most seen: days, ties to whoever got there first, regulars outrank one-offs. */
    for (int i = 0; i < 300; i++) {
        char icao[8]; snprintf(icao, sizeof(icao), "b%05x", i);
        sf_plane_t once = plane(icao, "", "ONE", "B738");
        see(l, NULL, &once, day + (uint16_t)(i % 30));
    }
    for (int k = 0; k < 6; k++) {
        char icao[8], reg[8]; snprintf(icao, sizeof(icao), "c0000%d", k); snprintf(reg, sizeof(reg), "N%d00", k);
        sf_plane_t reg_plane = plane(icao, reg, "", "C172");
        for (int dd = 0; dd < 10 + k * 3; dd++) see(l, NULL, &reg_plane, day + (uint16_t)dd);
    }
    sf_life_regular_t top[SF_LIFE_TOP];
    assert(sf_lifetime_top(l, top, SF_LIFE_TOP) == SF_LIFE_TOP);
    assert(!strcmp(top[0].label, "N500") && top[0].days == 25 && !strcmp(top[4].label, "N100") && top[4].days == 13);
    for (int i = 1; i < SF_LIFE_TOP; i++) assert(top[i - 1].days >= top[i].days);
    assert(!strcmp(sf_lifetime_common_type(l)->code, "B738"));
    assert(l->busiest_count >= 10);

    /* The readable copy (CSV). */
    csv_len = 0;
    assert(sf_lifetime_csv_summary(l, day + 40, to_text, NULL));
    assert(!strncmp(csv, "item,value,aircraft,type,date\r\n", 31));
    assert(strstr(csv, "Copied,,,,2027-01-15\r\n") && strstr(csv, "Counting since,,,,2026-12-06\r\n"));
    assert(strstr(csv, "Different aircraft,306,,,\r\n"));
    assert(strstr(csv, "Most seen #1 (days),25,N500,C172,2026-12-30\r\n"));
    assert(strstr(csv, "Most common type,300,MAKER B738,B738,\r\n"));
    assert(strstr(csv, "Highest (feet),30000,"));
    csv_len = 0;
    assert(sf_lifetime_csv_types(l, to_text, NULL));
    assert(!strcmp(csv, "type,name,sightings\r\nB738,MAKER B738,300\r\nC172,MAKER C172,105\r\n"));
    sf_life_entry_t *all = malloc(l->aircraft * sizeof(*all));
    assert(sf_lifetime_entries(l, all, l->aircraft) == l->aircraft);
    sf_lifetime_sort_entries(all, l->aircraft);
    for (uint32_t i = 1; i < l->aircraft; i++)
        assert(all[i - 1].days > all[i].days || (all[i - 1].days == all[i].days && all[i - 1].last >= all[i].last));
    assert(sf_lifetime_entries(l, all, 3) == 3);   /* a smaller buffer: only what fits */
    sf_lifetime_sort_entries(all, sf_lifetime_entries(l, all, l->aircraft));
    csv_len = 0;
    assert(sf_lifetime_csv_aircraft_header(to_text, NULL));
    assert(sf_lifetime_csv_aircraft_rows(l, all, 0, 100, to_text, NULL));
    assert(sf_lifetime_csv_aircraft_rows(l, all, 100, l->aircraft, to_text, NULL));   /* in parts */
    assert(lines(csv) == 1 + l->aircraft);
    assert(!strncmp(csv, "icao,days_seen,last_seen,name,type\r\nc00005,25,2026-12-30,N500,C172\r\n", 68));
    assert(strstr(csv, "\r\nb0012b,1,"));   /* a one-off: no name kept */
    fail_after = 0; csv_len = 0;
    assert(!sf_lifetime_csv_aircraft_rows(l, all, 0, l->aircraft, to_text, NULL));
    assert(!sf_lifetime_csv_summary(l, day, to_text, NULL));
    fail_after = -1;
    free(all);
    /* Odd text is quoted. "~" tracks (TIS-B, made-up addresses) aren't kept at all. */
    sf_lifetime_free(l);
    sf_plane_t tisb = plane("~2a0002", "", "TISB", "C172");
    assert(!see(l, NULL, &tisb, day) && l->aircraft == 0);
    sf_plane_t odd = plane("2a0001", "", "A,B\"C", "ZZ1");
    snprintf(odd.aircraft_type, sizeof(odd.aircraft_type), "Odd, \"Co\"   ");   /* spaces: cut off */
    see(l, NULL, &odd, day);
    csv_len = 0;
    sf_lifetime_csv_types(l, to_text, NULL);
    assert(strstr(csv, "ZZ1,\"Odd, \"\"Co\"\"\",1\r\n"));
    sf_lifetime_entries(l, all = malloc(sizeof(*all)), 1);
    csv_len = 0;
    sf_lifetime_csv_aircraft_rows(l, all, 0, 1, to_text, NULL);
    assert(!strcmp(csv, "2a0001,1,2026-12-06,\"A,B\"\"C\",ZZ1\r\n"));
    free(all);
    sf_lifetime_free(l);

    /* Milestones. */
    assert(sf_lifetime_milestone(999) == 0 && sf_lifetime_milestone(1000) == 1000 &&
           sf_lifetime_milestone(7400) == 5000 && sf_lifetime_milestone(34567) == 30000);

    /* Snapshot round trip. */
    for (int i = 0; i < 2000; i++) {
        char icao[8]; snprintf(icao, sizeof(icao), "d%05x", i);
        sf_plane_t p = plane(icao, "N9", "", i % 7 ? "B738" : "A320");
        p.distance_miles = 1.f + (float)(i % 50);
        see(l, NULL, &p, day + (uint16_t)(i % 40));
    }
    sf_life_rec_t meta = sf_lifetime_mark_shown(l, 1000, day, 0xd00007); (void)meta;
    uint32_t len;
    uint8_t *img = encode(l, &len);
    assert(len == sf_lifetime_encoded_size(l) && len < SF_LIFE_SLOT_SIZE);
    {
        sf_lifetime_t *c = new_log();
        mem_reader_t mr = {img, 0};
        assert(sf_lifetime_decode(c, read_mem, &mr, len));
        same_log(l, c);
        assert(c->closest.who[0] && c->closest.value > 0);   /* written negative, read back as it was */
        /* A snapshot from older firmware (v0.7.10): the closest as a ground distance, 0 or
           more, in the same place: dropped; everything else kept. */
        uint8_t *older = malloc(len);
        memcpy(older, img, len);
        older[2 + 8 + 6 + 20 + 18 + 14 + 3] &= 0x7F;   /* the closest's value, its sign bit */
        mem_reader_t mo = {older, 0};
        assert(sf_lifetime_decode(c, read_mem, &mo, len));
        assert(!c->closest.who[0] && c->closest.value == 0);
        assert(c->aircraft == l->aircraft && c->highest.value == l->highest.value && !strcmp(c->fastest.who, l->fastest.who));
        free(older);
        mr.at = 0;
        assert(sf_lifetime_decode(c, read_mem, &mr, len));
        mr.at = 0;
        assert(!sf_lifetime_decode(c, read_mem, &mr, len - 1));   /* short: rejected */
        img[0] ^= 0xFF; mr.at = 0;
        assert(!sf_lifetime_decode(c, read_mem, &mr, len) && c->sightings == 0);   /* unknown version */
        free(c);
    }
    free(img);
    sf_lifetime_free(l);

    /* The store: a fresh flash, records survive a "restart" (open again). */
    memset(flash, 0xFF, SF_LIFE_FLASH_SIZE);
    sf_life_store_t s;
    sf_life_open_info_t info;
    assert(sf_life_store_open(&s, &FLASH, l, &info) && !info.from_snapshot && !s.needs_compact && s.pos == 0);
    for (int i = 0; i < 500; i++) {
        char icao[8]; snprintf(icao, sizeof(icao), "e%05x", i % 120);
        sf_plane_t p = plane(icao, "N7", "SWA1", "B737");
        p.altitude_ft = 1000 + i * 10;
        see(l, &s, &p, day + (uint16_t)(i / 100));
    }
    assert(sf_life_store_append(&s, &(sf_life_rec_t){0}, 0));
    sf_life_rec_t mark = sf_lifetime_mark_shown(l, 0, day, 0);
    assert(sf_life_store_append(&s, &mark, 1));
    sf_lifetime_t *back = new_log();
    sf_life_store_t s2;
    assert(sf_life_store_open(&s2, &FLASH, back, &info) && info.replayed > 0 && !s2.needs_compact);
    same_log(l, back);
    assert(s2.pos == s.pos);

    /* Compaction: a snapshot, an empty journal, the same log after a restart. */
    img = encode(l, &len);
    assert(sf_life_store_compact(&s, img, len) && s.pos == 0 && s.slot == 0 && s.gen == 1);
    free(img);
    sf_plane_t late = plane("f00001", "N55", "", "E75L");
    see(l, &s, &late, day + 9);
    assert(sf_life_store_open(&s2, &FLASH, back, &info) && info.from_snapshot && info.replayed >= 1 && !s2.needs_compact);
    same_log(l, back);
    /* A second compaction goes to the other slot. */
    img = encode(l, &len);
    assert(sf_life_store_compact(&s, img, len) && s.slot == 1 && s.gen == 2);
    free(img);
    assert(sf_life_store_open(&s2, &FLASH, back, &info) && s2.slot == 1);
    same_log(l, back);

    /* No memory for the table at startup: the snapshots are left alone (read-only, counted in
       RAM), and the next start finds everything. Before, the fallback overwrote the good one. */
    {
        static uint8_t keep[SF_LIFE_FLASH_SIZE];
        memcpy(keep, flash, SF_LIFE_FLASH_SIZE);
        sf_lifetime_t *poor = malloc(sizeof(*poor));
        sf_lifetime_init(poor, no_memory, free);
        sf_life_store_t ro;
        assert(sf_life_store_open(&ro, &FLASH, poor, &info) && ro.read_only && poor->sightings == 0);
        sf_life_rec_t junk[SF_LIFE_MAX_RECS]; unsigned ev;
        unsigned nj = sf_lifetime_observe(poor, &late, day + 20, junk, &ev);
        assert(nj == 0 || !sf_life_store_append(&ro, junk, nj));   /* refused */
        img = encode(l, &len);
        assert(!sf_life_store_compact(&ro, img, len));   /* refused */
        free(img);
        assert(!memcmp(keep, flash, SF_LIFE_FLASH_SIZE));   /* not a byte changed */
        assert(sf_life_store_open(&s2, &FLASH, back, &info) && !s2.read_only && s2.slot == 1);
        same_log(l, back);
        free(poor);
        /* A newer firmware's snapshot format (an update that was rolled back): read-only too. */
        uint8_t *hdr = flash + SF_LIFE_SLOT_SIZE;   /* slot 1: the newest */
        hdr[4] = 3; hdr[5] = 0;
        uint32_t c = sf_life_crc32(0, hdr, 20);
        for (int i = 0; i < 4; i++) hdr[20 + i] = (uint8_t)(c >> (8 * i));
        sf_lifetime_t *old = new_log();
        assert(sf_life_store_open(&ro, &FLASH, old, &info) && ro.read_only && old->sightings == 0);
        memcpy(flash, keep, SF_LIFE_FLASH_SIZE);
        sf_lifetime_free(old); free(old);
    }
    /* A full table (no memory to grow): no record is made, so none repeats every update. */
    {
        sf_lifetime_t *tiny = malloc(sizeof(*tiny));
        sf_lifetime_init(tiny, no_memory, free);
        sf_life_rec_t rr[SF_LIFE_MAX_RECS]; unsigned ev;
        sf_plane_t q = plane("e00001", "N1", "", "C172"); q.on_ground = true;   /* no records either */
        assert(sf_lifetime_observe(tiny, &q, day, rr, &ev) == 0 && tiny->sightings == 0);
        assert(tiny->no_room);   /* and the status says so */
        free(tiny);
    }
    /* A clock that jumps: not believed without a second opinion or time to settle. */
    {
        sf_lifetime_t *c = new_log();
        sf_life_rec_t rr[SF_LIFE_MAX_RECS]; unsigned ev;
        sf_plane_t q = plane("a00001", "N1", "", "B738");
        assert(sf_lifetime_observe(c, &q, 2000, rr, &ev) && c->today == 2000 && !c->no_room);
        sf_life_jump_t j = {0};
        assert(sf_lifetime_day_ok(c, 2000, 0, &j) && sf_lifetime_day_ok(c, 2001, 0, &j));   /* midnight */
        assert(sf_lifetime_day_ok(c, 1999, 0, &j));                                     /* a time zone back */
        assert(!sf_lifetime_day_ok(c, 0, 0, &j) && !sf_lifetime_day_ok(c, 2400, 0, NULL));
        for (int i = 1; i < SF_LIFE_JUMP_CONFIRM; i++) assert(!sf_lifetime_day_ok(c, 2020, 0, &j));
        assert(sf_lifetime_day_ok(c, 2020, 0, &j));                                     /* held 10 min: believed */
        j = (sf_life_jump_t){0};
        for (int i = 0; i < SF_LIFE_JUMP_CONFIRM - 1; i++) assert(!sf_lifetime_day_ok(c, 2020 + (i & 1), 0, &j));
        assert(!sf_lifetime_day_ok(c, 2020, 0, &j));                                    /* it kept changing */
        j = (sf_life_jump_t){0};   /* a year ahead: hours, not minutes */
        for (int i = 1; i < SF_LIFE_JUMP_CONFIRM_FAR; i++) assert(!sf_lifetime_day_ok(c, 2400, 0, &j));
        assert(sf_lifetime_day_ok(c, 2400, 0, &j));
        j = (sf_life_jump_t){0};   /* a month back is not "far": that's the clock coming right */
        for (int i = 1; i < SF_LIFE_JUMP_CONFIRM; i++) assert(!sf_lifetime_day_ok(c, 1900, 0, &j));
        assert(sf_lifetime_day_ok(c, 1900, 0, &j));
        assert(sf_lifetime_day_ok(c, 2007, 2007, &j) && sf_lifetime_day_ok(c, 2008, 2007, &j));   /* a week off: the weather agrees */
        assert(!sf_lifetime_day_ok(c, 2400, 2007, &j) && !sf_lifetime_day_ok(c, 2000, 2007, &j)); /* it doesn't */
        sf_lifetime_t *empty = new_log();
        assert(sf_lifetime_day_ok(empty, 2400, 0, NULL));                               /* nothing to compare with */
        sf_lifetime_free(empty); free(empty);
        sf_lifetime_free(c); free(c);
    }

    /* Power cut in the middle of a record: that record is lost, the rest are fine, and new
       records go after it. */
    sf_lifetime_t *before = new_log();
    assert(sf_life_store_open(&s2, &FLASH, before, &info));
    sf_plane_t cut = plane("f00002", "N66", "", "B752");
    budget = 13;
    {
        unsigned n = sf_lifetime_observe(l, &cut, day + 9, r, &ev);
        assert(n && !sf_life_store_append(&s, r, n));
    }
    budget = -1;
    assert(sf_life_store_open(&s2, &FLASH, back, &info) && info.skipped >= 1);
    same_log(before, back);   /* as if the torn record never happened */
    sf_plane_t after = plane("f00003", "N77", "", "B752");
    see(back, &s2, &after, day + 9);
    sf_lifetime_t *again = new_log();
    sf_life_store_t s3;
    assert(sf_life_store_open(&s3, &FLASH, again, &info));
    same_log(back, again);

    /* Power cut at every point of a compaction: either the old or the new log comes back,
       never a mix, and the journal is cleaned before use. */
    /* Coarse steps through the slot erase, then every few bytes from the end of the erase
       through the snapshot, its header and the journal erase. */
    long cuts = 0, completed = 0;
    for (long cut_at = 0; completed < 3;   /* until the budget is enough to finish */
         cut_at = cut_at + 37 * 1024 + 11 < (long)SF_LIFE_SLOT_SIZE - 64 ? cut_at + 37 * 1024 + 11 :
                  cut_at < (long)SF_LIFE_SLOT_SIZE - 64 ? (long)SF_LIFE_SLOT_SIZE - 64 :
                  cut_at < (long)SF_LIFE_SLOT_SIZE + 2 * (long)SF_LIFE_SECTOR ? cut_at + 3 : cut_at + 997) {
        sf_life_store_t cs;
        sf_lifetime_t *cur = new_log();
        assert(sf_life_store_open(&cs, &FLASH, cur, &info));
        if (cs.needs_compact) {   /* a previous iteration's leftovers: clean up first */
            img = encode(cur, &len); assert(sf_life_store_compact(&cs, img, len)); free(img);
        }
        sf_lifetime_t *ref = new_log();
        assert(sf_life_store_open(&cs, &FLASH, ref, &info));
        char icao[8]; snprintf(icao, sizeof(icao), "%06lx", 0x700000l + cut_at % 0xFFFF);
        sf_plane_t p = plane(icao, "N88", "", "B739");
        see(ref, &cs, &p, day + 20);
        img = encode(ref, &len);
        budget = cut_at;
        bool done = sf_life_store_compact(&cs, img, len);
        budget = -1;
        free(img);
        sf_lifetime_t *got = new_log();
        sf_life_store_t gs;
        assert(sf_life_store_open(&gs, &FLASH, got, &info));
        same_log(ref, got);   /* the record was journaled before compacting: nothing lost either way */
        if (done) { assert(!gs.needs_compact); completed++; }
        cuts++;
        if (gs.needs_compact) { img = encode(got, &len); assert(sf_life_store_compact(&gs, img, len)); free(img); }
        assert(!gs.needs_compact && sf_life_store_room(&gs) > 0);
        sf_lifetime_free(cur); free(cur); sf_lifetime_free(ref); free(ref); sf_lifetime_free(got); free(got);
    }

    assert(cuts > 1000 && completed > 0 && completed < cuts);   /* cuts at every stage, and some finished */

    /* A full journal refuses records (the caller then compacts). */
    sf_life_store_t fs;
    sf_lifetime_t *full = new_log();
    assert(sf_life_store_open(&fs, &FLASH, full, &info));
    fs.pos = SF_LIFE_JOURNAL_SIZE - sizeof(sf_life_rec_t);
    assert(sf_life_store_room(&fs) == 1);
    sf_life_rec_t two[2] = {mark, mark};
    assert(!sf_life_store_append(&fs, two, 2) && sf_life_store_append(&fs, two, 1) && sf_life_store_room(&fs) == 0);

    /* Garbage in the region (another firmware's leftovers): no snapshot, cleaned before use. */
    for (uint32_t i = 0; i < SF_LIFE_FLASH_SIZE; i++) flash[i] = (uint8_t)(i * 2654435761u >> 13);
    sf_lifetime_t *g = new_log();
    assert(sf_life_store_open(&fs, &FLASH, g, &info) && !info.from_snapshot && g->sightings == 0 && fs.needs_compact);
    img = encode(g, &len); assert(sf_life_store_compact(&fs, img, len)); free(img);
    assert(sf_life_store_open(&fs, &FLASH, g, &info) && !fs.needs_compact && fs.pos == 0);

    /* Never full: at the limit, the aircraft seen on the fewest days and longest ago make
       room, a batch at a time; the regulars stay, totals keep counting, and a replay forgets
       the same ones. */
    {
        sf_lifetime_t *f = new_log();
        sf_life_rec_t rr[SF_LIFE_MAX_RECS]; unsigned ev;
        char icao[8];
        for (int d = 0; d < 3; d++)   /* 50 regulars, seen on 3 days */
            for (uint32_t k = 1; k <= 50; k++) {
                snprintf(icao, sizeof(icao), "%06x", (unsigned)k);
                sf_plane_t q = plane(icao, "", "", "B738");
                sf_lifetime_observe(f, &q, (uint16_t)(1000 + d), rr, &ev);
            }
        for (uint32_t k = 51; k <= SF_LIFE_FORGET_AT; k++) {   /* the rest once, 100 new a day */
            snprintf(icao, sizeof(icao), "%06x", (unsigned)k);
            sf_plane_t q = plane(icao, "", "", "A320");
            assert(sf_lifetime_observe(f, &q, (uint16_t)(1003 + (k - 51) / 100), rr, &ev));
        }
        assert(f->aircraft == SF_LIFE_FORGET_AT && !f->forgotten && !f->no_room);   /* nothing gone before it */
        uint32_t seen = f->sightings, slen;
        uint8_t *snap = encode(f, &slen);   /* to replay over, below */
        sf_life_rec_t later[4][SF_LIFE_MAX_RECS]; unsigned nlater[4];
        for (int i = 0; i < 4; i++) {   /* four new ones, on a later day */
            snprintf(icao, sizeof(icao), "%06x", (unsigned)(0x200000 + i));
            sf_plane_t q = plane(icao, "", "", "E75L");
            nlater[i] = sf_lifetime_observe(f, &q, 2100, later[i], &ev);
            assert(nlater[i] && (ev & SF_LIFE_EV_SIGHTING));
        }
        uint32_t F = f->forgotten;
        assert(F >= SF_LIFE_FORGET && F < SF_LIFE_FORGET + 100);   /* the cut day's whole hundred */
        assert(f->aircraft == SF_LIFE_FORGET_AT - F + 4 && sf_lifetime_different(f) == SF_LIFE_FORGET_AT + 4);
        assert(f->sightings == seen + 4 && !f->no_room);
        for (uint32_t k = 1; k <= 50; k++) assert(sf_lifetime_days_of(f, k) == 3);   /* regulars stay */
        assert(!sf_lifetime_days_of(f, 51) && !sf_lifetime_days_of(f, 51 + F - 1));    /* the oldest went */
        for (uint32_t k = 51 + F; k <= SF_LIFE_FORGET_AT; k++) assert(sf_lifetime_days_of(f, k) == 1);   /* all still found */
        for (int i = 0; i < 4; i++) assert(sf_lifetime_days_of(f, 0x200000 + i) == 1);
        /* Replay: the snapshot, then the same records, forgets the same ones. */
        sf_lifetime_t *g = new_log();
        mem_reader_t mr = {snap, 0};
        assert(sf_lifetime_decode(g, read_mem, &mr, slen) && !g->forgotten);
        for (int i = 0; i < 4; i++) for (unsigned j = 0; j < nlater[i]; j++) sf_lifetime_apply(g, &later[i][j]);
        same_log(f, g);
        for (uint32_t k = 51; k < 51 + F + 10; k++) assert(sf_lifetime_days_of(g, k) == sf_lifetime_days_of(f, k));
        free(snap);
        /* Snapshots keep the count; an old (version 1) one reads as none forgotten. */
        uint32_t len2; uint8_t *s2 = encode(f, &len2);
        sf_lifetime_t *h = new_log();
        mr = (mem_reader_t){s2, 0};
        assert(sf_lifetime_decode(h, read_mem, &mr, len2)); same_log(f, h);
        const uint32_t at = 118;   /* where version 2 put the forgotten count */
        s2[0] = 1; s2[1] = 0;
        memmove(s2 + at, s2 + at + 4, len2 - at - 4);
        mr = (mem_reader_t){s2, 0};
        assert(sf_lifetime_decode(h, read_mem, &mr, len2 - 4));
        assert(!h->forgotten && h->aircraft == f->aircraft && h->sightings == f->sightings);
        free(s2);
        sf_lifetime_free(f); free(f); sf_lifetime_free(g); free(g); sf_lifetime_free(h); free(h);
    }
    /* Too few one-time visitors for a batch: all of them go, then the two-day ones seen
       longest ago. */
    {
        sf_lifetime_t *f = new_log();
        sf_life_rec_t rr[SF_LIFE_MAX_RECS]; unsigned ev;
        char icao[8];
        const uint32_t once = 500;   /* keys 1..500 seen once (the newest days) */
        for (uint32_t k = once + 1; k <= SF_LIFE_FORGET_AT; k++) {   /* the rest on two days, 200 a day */
            snprintf(icao, sizeof(icao), "%06x", (unsigned)k);
            sf_plane_t q = plane(icao, "", "", "A320");
            uint16_t d = (uint16_t)(1000 + (k - once - 1) / 200);
            sf_lifetime_observe(f, &q, d, rr, &ev);
            sf_lifetime_observe(f, &q, (uint16_t)(d + 1), rr, &ev);
        }
        for (uint32_t k = 1; k <= once; k++) {
            snprintf(icao, sizeof(icao), "%06x", (unsigned)k);
            sf_plane_t q = plane(icao, "", "", "C172");
            sf_lifetime_observe(f, &q, 3000, rr, &ev);
        }
        assert(f->aircraft == SF_LIFE_FORGET_AT);
        sf_plane_t q = plane("300000", "", "", "B738");
        assert(sf_lifetime_observe(f, &q, 3001, rr, &ev));
        /* 500 one-timers, then two-day ones by last day (200 a day) up to day 1003, where the
           batch is reached; the first 32 to reach two days are the most seen (the cache) and stay. */
        assert(f->forgotten == once + 600 - SF_LIFE_CACHE);
        for (uint32_t k = 1; k <= once; k++) assert(!sf_lifetime_days_of(f, k));
        for (uint32_t k = once + 1; k <= once + SF_LIFE_CACHE; k++) assert(sf_lifetime_days_of(f, k) == 2);
        assert(!sf_lifetime_days_of(f, once + SF_LIFE_CACHE + 1) && !sf_lifetime_days_of(f, once + 600));
        assert(sf_lifetime_days_of(f, once + 601) == 2);
        assert(sf_lifetime_days_of(f, 0x300000) == 1 && sf_lifetime_different(f) == SF_LIFE_FORGET_AT + 1);
        sf_lifetime_free(f); free(f);
    }
    /* Reset (test mode): the empty log written as the next snapshot. After a restart the
       old log is gone, and sightings made after the reset are there. */
    {
        memset(flash, 0xFF, SF_LIFE_FLASH_SIZE);
        sf_life_store_t rs; sf_life_open_info_t ri;
        sf_lifetime_t *a = new_log();
        assert(sf_life_store_open(&rs, &FLASH, a, &ri));
        sf_life_rec_t rr[SF_LIFE_MAX_RECS]; unsigned ev, n;
        sf_plane_t q1 = plane("a10001", "N101", "", "B738"), q2 = plane("a10002", "N102", "", "A320");
        n = sf_lifetime_observe(a, &q1, 2100, rr, &ev); assert(n && sf_life_store_append(&rs, rr, n));
        n = sf_lifetime_observe(a, &q2, 2100, rr, &ev); assert(n && sf_life_store_append(&rs, rr, n));
        uint32_t elen; uint8_t *eimg = encode(a, &elen);   /* a snapshot with them, then more journal */
        assert(sf_life_store_compact(&rs, eimg, elen)); free(eimg);
        n = sf_lifetime_observe(a, &q1, 2101, rr, &ev); assert(n && sf_life_store_append(&rs, rr, n));
        assert(a->sightings == 3);
        sf_lifetime_free(a);
        assert(a->sightings == 0 && a->aircraft == 0 && !a->highest.who[0] && a->cap == 0);
        eimg = encode(a, &elen);
        assert(sf_life_store_compact(&rs, eimg, elen)); free(eimg);
        sf_plane_t q3 = plane("a10003", "N103", "", "C172");
        n = sf_lifetime_observe(a, &q3, 2101, rr, &ev); assert(n && sf_life_store_append(&rs, rr, n));
        sf_lifetime_t *b = new_log();
        assert(sf_life_store_open(&rs, &FLASH, b, &ri) && !rs.read_only);
        assert(b->sightings == 1 && b->aircraft == 1 && sf_lifetime_days_of(b, 0xa10003) == 1);
        assert(!sf_lifetime_days_of(b, 0xa10001) && b->first_day == 2101);
        sf_lifetime_free(a); free(a); sf_lifetime_free(b); free(b);
    }

    puts("lifetime tests passed");
    return 0;
}
