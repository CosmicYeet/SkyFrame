#include "skyframe_lifetime.h"
#include "skyframe_today.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Dates ------------------------------------------------------------------ */
static long days_from_civil(int y, int m, int d) {   /* days since 1970-01-01 */
    y -= m <= 2;
    long era = (y >= 0 ? y : y - 399) / 400;
    unsigned yoe = (unsigned)(y - era * 400);
    unsigned doy = (unsigned)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long)doe - 719468;
}
#define EPOCH_2020 18262L   /* days_from_civil(2020, 1, 1) */
uint16_t sf_life_day(int year, int month, int day) {
    if (month < 1 || month > 12 || day < 1 || day > 31) return 0;
    long n = days_from_civil(year, month, day) - EPOCH_2020 + 1;   /* 2020-01-01 is day 1 */
    return n < 1 || n > 65535 ? 0 : (uint16_t)n;
}
void sf_life_date(uint16_t n, int *year, int *month, int *mday) {
    long z = (long)n - 1 + EPOCH_2020 + 719468;
    long era = z / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    unsigned d = doy - (153 * mp + 2) / 5 + 1;
    unsigned m = mp < 10 ? mp + 3 : mp - 9;
    if (year) *year = (int)(yoe + era * 400 + (m <= 2));
    if (month) *month = (int)m;
    if (mday) *mday = (int)d;
}
int sf_life_weekday(uint16_t n) {   /* 2020-01-01 (day 1) was a Wednesday */
    return (int)((n + 2) % 7);
}

/* ---- Little helpers ------------------------------------------------------- */
uint32_t sf_life_crc32(uint32_t crc, const void *data, size_t n) {
    static const uint32_t t[16] = {
        0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
        0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};
    const uint8_t *p = data;
    crc = ~crc;
    while (n--) {
        crc ^= *p++;
        crc = (crc >> 4) ^ t[crc & 15];
        crc = (crc >> 4) ^ t[crc & 15];
    }
    return ~crc;
}
static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t float_bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static float bits_float(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
/* A fixed-width text field: padded with zeros, not necessarily terminated. */
static void put_text(uint8_t *p, size_t n, const char *s) {
    memset(p, 0, n);
    for (size_t i = 0; i < n && s && s[i]; i++) p[i] = (uint8_t)s[i];
}
static void get_text(char *dst, size_t cap, const uint8_t *p, size_t n) {
    size_t i = 0;
    for (; i < n && i + 1 < cap && p[i]; i++) dst[i] = (char)p[i];
    dst[i] = 0;
}

bool sf_life_key(const char *icao, uint32_t *key) {
    if (!icao) return false;
    bool other = icao[0] == '~';
    const char *h = other ? icao + 1 : icao;
    char *end;
    if (!h[0]) return false;
    unsigned long v = strtoul(h, &end, 16);
    if (*end || v > 0xFFFFFFul || (!v && !other)) return false;   /* 000000 is not an address */
    *key = (uint32_t)v | (other ? 0x80000000u : 0);
    return *key != 0;
}

/* ---- The aircraft table (open addressing) ------------------------------- */
#define FIRST_CAP 16384u
#define MAX_CAP 131072u
static uint32_t slot_of(uint32_t key, uint32_t cap) { return (key * 2654435761u) & (cap - 1); }
static sf_life_entry_t *find(const sf_lifetime_t *l, uint32_t key) {
    if (!l->cap) return NULL;
    for (uint32_t i = slot_of(key, l->cap);; i = (i + 1) & (l->cap - 1)) {
        if (l->table[i].key == key) return &l->table[i];
        if (!l->table[i].key) return NULL;
    }
}
static void place(sf_life_entry_t *table, uint32_t cap, const sf_life_entry_t *e) {
    uint32_t i = slot_of(e->key, cap);
    while (table[i].key) i = (i + 1) & (cap - 1);
    table[i] = *e;
}
static bool reserve(sf_lifetime_t *l, uint32_t aircraft) {
    uint32_t cap = l->cap ? l->cap : FIRST_CAP;
    while ((uint64_t)aircraft * 4 > (uint64_t)cap * 3) {
        if (cap >= MAX_CAP) return false;
        cap *= 2;
    }
    if (cap == l->cap) return true;
    if (!l->alloc) return false;
    sf_life_entry_t *t = l->alloc((size_t)cap * sizeof(*t));
    if (!t) return false;
    memset(t, 0, (size_t)cap * sizeof(*t));
    for (uint32_t i = 0; i < l->cap; i++) if (l->table[i].key) place(t, cap, &l->table[i]);
    if (l->table && l->release) l->release(l->table);
    l->table = t; l->cap = cap;
    return true;
}
/* ---- Making room ----------------------------------------------------------------
   From SF_LIFE_FORGET_AT the log forgets about SF_LIFE_FORGET aircraft at once: the ones
   seen on the fewest days, and of those the ones seen longest ago; never one of the most
   seen (the cache). Which ones depends only on what the log holds, never on where they sit
   in the table, so replaying the journal over a snapshot forgets exactly the same ones.
   Only the count starts it, not a failed allocation (which a replay might not repeat); if
   nothing could go, adding still works up to SF_LIFE_MAX_AIRCRAFT. */
static bool is_cached(const sf_lifetime_t *l, uint32_t key) {
    for (unsigned i = 0; i < l->cache_count; i++) if (l->cache[i].key == key) return true;
    return false;
}
/* Forgotten at the cut (days, last): seen on fewer days, or as many and last seen by `last`. */
static bool below(const sf_life_entry_t *e, uint16_t days, uint16_t last) {
    return e->key && (e->days < days || (e->days == days && e->last <= last));
}
typedef struct { const sf_lifetime_t *l; uint16_t cache_min; } cut_t;   /* cache_min: fewest days in the cache */
static bool goes(const cut_t *c, const sf_life_entry_t *e, uint16_t days, uint16_t last) {
    return below(e, days, last) && !(e->days >= c->cache_min && is_cached(c->l, e->key));
}
/* How many go at (days, last); *next: the fewest days above `days` among those staying (0: none).
   Only the level search uses it now (usually one pass); cut_day finds the day. */
static uint32_t count_going(const cut_t *c, uint16_t days, uint16_t last, uint16_t *next) {
    uint32_t n = 0, nd = 0x10000;
    for (uint32_t i = 0; i < c->l->cap; i++) {
        const sf_life_entry_t *e = &c->l->table[i];
        if (goes(c, e, days, last)) n++;
        else if (next && e->key && e->days > days && e->days < nd) nd = e->days;
    }
    if (next) *next = nd > 0xFFFF ? 0 : (uint16_t)nd;
    return n;
}
/* Empties slot i and closes the gap (backward shift), so every other entry is still found. */
static void remove_at(sf_lifetime_t *l, uint32_t i) {
    uint32_t mask = l->cap - 1, j = i;
    for (;;) {
        l->table[i].key = 0;
        for (;;) {
            j = (j + 1) & mask;
            if (!l->table[j].key) return;
            uint32_t k = slot_of(l->table[j].key, l->cap);
            if (i <= j ? (i < k && k <= j) : (i < k || k <= j)) continue;   /* home in (i, j]: stays */
            break;
        }
        l->table[i] = l->table[j];
        i = j;
    }
}
/* At `days`, the earliest last-seen day D with count_going(days, D) >= want (0xFFFF: all
   of them aren't enough). Two passes of 256 counts (days, then the day within 256), not a
   search: the table is 1 MB of PSRAM and this runs on the UI loop. */
static uint16_t cut_day(const cut_t *c, uint16_t days, uint32_t want) {
    uint32_t hist[256], lo = 0, width = 256;
    for (int round = 0; round < 2; round++, width = 1) {
        uint32_t before = 0;   /* going whatever D is in this range */
        memset(hist, 0, sizeof(hist));
        for (uint32_t i = 0; i < c->l->cap; i++) {
            const sf_life_entry_t *e = &c->l->table[i];
            if (!e->key || e->days > days || (e->days >= c->cache_min && is_cached(c->l, e->key))) continue;
            if (e->days < days || e->last < lo) before++;
            else if (e->last < lo + 256 * width) hist[(e->last - lo) / width]++;
        }
        unsigned b = 0;
        for (uint32_t sum = before; b < 256 && (sum += hist[b]) < want; b++) {}
        if (b == 256) return 0xFFFF;
        lo += b * width;
    }
    return (uint16_t)lo;
}
static uint32_t forget_some(sf_lifetime_t *l) {
    if (!l->cap || !l->aircraft) return 0;
    cut_t c = {l, 0xFFFF};
    for (unsigned i = 0; i < l->cache_count; i++) if (l->cache[i].days < c.cache_min) c.cache_min = l->cache[i].days;
    /* The fewest days that make up the batch... */
    uint16_t days = 1, next;
    while (count_going(&c, days, 0xFFFF, &next) < SF_LIFE_FORGET && next) days = next;
    /* ...and at that many days, the earliest last-seen day that does. */
    uint16_t lo = cut_day(&c, days, SF_LIFE_FORGET);
    /* One sweep; a removal can pull the next entry into this slot, so look at it again. */
    uint32_t gone = 0;
    for (uint32_t i = 0; i < l->cap;) {
        if (goes(&c, &l->table[i], days, lo)) { remove_at(l, i); gone++; }
        else i++;
    }
    l->aircraft -= gone;
    l->forgotten += gone;
    return gone;
}
uint32_t sf_lifetime_different(const sf_lifetime_t *l) { return l ? l->aircraft + l->forgotten : 0; }

static sf_life_entry_t *find_or_add(sf_lifetime_t *l, uint32_t key, bool *added) {
    *added = false;
    sf_life_entry_t *e = find(l, key);
    if (e) return e;
    if (l->aircraft >= SF_LIFE_FORGET_AT) forget_some(l);
    if (l->aircraft >= SF_LIFE_MAX_AIRCRAFT || !reserve(l, l->aircraft + 1)) return NULL;
    sf_life_entry_t n = {.key = key};
    place(l->table, l->cap, &n);
    l->aircraft++;
    *added = true;
    return find(l, key);
}

void sf_lifetime_init(sf_lifetime_t *l, void *(*alloc)(size_t), void (*release)(void *)) {
    memset(l, 0, sizeof(*l));
    l->alloc = alloc; l->release = release;
}
void sf_lifetime_free(sf_lifetime_t *l) {
    if (!l) return;
    void *(*alloc)(size_t) = l->alloc;
    void (*release)(void *) = l->release;
    if (l->table && release) release(l->table);
    sf_lifetime_init(l, alloc, release);
}
unsigned sf_lifetime_days_of(const sf_lifetime_t *l, uint32_t key) {
    const sf_life_entry_t *e = l && key ? find(l, key) : NULL;
    return e ? e->days : 0;
}

/* ---- Types and the most-seen list ------------------------------------- */
const sf_life_type_t *sf_lifetime_type(const sf_lifetime_t *l, const char *code) {
    for (unsigned i = 0; l && code && code[0] && i < l->type_count; i++)
        if (!strcmp(l->types[i].code, code)) return &l->types[i];
    return NULL;
}
static sf_life_type_t *type_entry(sf_lifetime_t *l, const char *code) {
    sf_life_type_t *t = (sf_life_type_t *)sf_lifetime_type(l, code);
    if (t || !code[0] || l->type_count >= SF_LIFE_MAX_TYPES) return t;
    t = &l->types[l->type_count++];
    memset(t, 0, sizeof(*t));
    snprintf(t->code, sizeof(t->code), "%s", code);
    return t;
}
const sf_life_type_t *sf_lifetime_common_type(const sf_lifetime_t *l) {
    const sf_life_type_t *best = NULL;
    for (unsigned i = 0; l && i < l->type_count; i++)
        if (l->types[i].count && (!best || l->types[i].count > best->count)) best = &l->types[i];
    return best;
}
static bool ranks_above(const sf_life_regular_t *a, const sf_life_regular_t *b) {
    return a->days > b->days || (a->days == b->days && a->since < b->since);
}
static uint32_t top_key(const sf_lifetime_t *l) {
    const sf_life_regular_t *best = NULL;
    for (unsigned i = 0; i < l->cache_count; i++) if (!best || ranks_above(&l->cache[i], best)) best = &l->cache[i];
    return best ? best->key : 0;
}
/* The cache holds every aircraft that could be in the top list: an aircraft enters it when its
   count passes the cache's lowest, and that lowest only ever rises. */
static void note_regular(sf_lifetime_t *l, uint32_t key, uint16_t days, const char *label, const char *type) {
    sf_life_regular_t *r = NULL;
    for (unsigned i = 0; i < l->cache_count && !r; i++) if (l->cache[i].key == key) r = &l->cache[i];
    if (!r) {
        if (l->cache_count < SF_LIFE_CACHE) r = &l->cache[l->cache_count++];
        else {
            sf_life_regular_t *low = &l->cache[0];
            for (unsigned i = 1; i < l->cache_count; i++) if (ranks_above(low, &l->cache[i])) low = &l->cache[i];
            if (low->days >= days) return;
            r = low;
        }
        memset(r, 0, sizeof(*r));
        r->key = key;
    }
    r->days = days;
    r->since = l->sightings;
    if (label && label[0]) snprintf(r->label, sizeof(r->label), "%s", label);
    if (type && type[0]) snprintf(r->type, sizeof(r->type), "%s", type);
}
unsigned sf_lifetime_top(const sf_lifetime_t *l, sf_life_regular_t *out, unsigned n) {
    unsigned k = 0;
    for (unsigned i = 0; l && i < l->cache_count; i++) {   /* insertion into the sorted output */
        const sf_life_regular_t *c = &l->cache[i];
        unsigned at = k;
        while (at > 0 && ranks_above(c, &out[at - 1])) at--;
        if (at >= n) continue;
        unsigned last = k < n ? k : n - 1;
        for (unsigned j = last; j > at; j--) out[j] = out[j - 1];
        out[at] = *c;
        if (k < n) k++;
    }
    return k;
}
uint32_t sf_lifetime_milestone(uint32_t s) {
    if (s >= 10000) return s / 10000 * 10000;
    if (s >= 5000) return 5000;
    if (s >= 1000) return 1000;
    return 0;
}

/* ---- Records ------------------------------------------------------------- */
#define REC_MAGIC 0x5A
static void rec_begin(sf_life_rec_t *r, uint8_t kind) {
    memset(r, 0, sizeof(*r));
    r->b[0] = REC_MAGIC; r->b[1] = kind;
}
static void pick_from(sf_life_pick_t *p, const uint8_t *b) {   /* HIGH / CLOSE / FAST payload */
    p->day = get16(b + 4);
    p->value = bits_float(get32(b + 8));
    get_text(p->type, sizeof(p->type), b + 12, 4);
    get_text(p->who, sizeof(p->who), b + 16, 8);
}
static void pick_rec(sf_life_rec_t *r, uint8_t kind, uint16_t day, float value, const char *type, const char *who) {
    rec_begin(r, kind);
    put16(r->b + 4, day);
    put32(r->b + 8, float_bits(value));
    put_text(r->b + 12, 4, type);
    put_text(r->b + 16, 8, who);
}

unsigned sf_lifetime_apply(sf_lifetime_t *l, const sf_life_rec_t *r) {
    if (!l || !r) return 0;
    const uint8_t *b = r->b;
    switch (b[1]) {
    case SF_LIFE_SEEN: {
        uint32_t key = get32(b + 4);
        uint16_t day = get16(b + 8);
        if (!key || !day) return 0;
        char type[5], label[9];
        get_text(type, sizeof(type), b + 12, 4);
        get_text(label, sizeof(label), b + 16, 8);
        bool added;
        sf_life_entry_t *e = find_or_add(l, key, &added);
        if (!e || day <= e->last) return 0;   /* full, or already counted that day */
        uint32_t before = top_key(l);
        if (e->days < UINT16_MAX) e->days++;
        e->last = day;
        uint16_t days = e->days;
        l->sightings++;
        if (!l->first_day || day < l->first_day) l->first_day = day;
        if (day > l->today) { l->today = day; l->today_count = 0; }
        if (day == l->today && ++l->today_count > l->busiest_count) {
            l->busiest_count = l->today_count; l->busiest_day = day;
        }
        switch (b[10]) {
        case SF_SPECIAL_MILITARY: l->military++; break;
        case SF_SPECIAL_VIP: l->vip++; break;
        case SF_SPECIAL_EMERGENCY: l->emergency++; break;
        default: break;
        }
        sf_life_type_t *t = type[0] ? type_entry(l, type) : NULL;
        if (t) t->count++;
        int score = b[11];
        if (!l->rarest.who[0] || score > (int)l->rarest.value) {
            snprintf(l->rarest.who, sizeof(l->rarest.who), "%s", label);
            snprintf(l->rarest.type, sizeof(l->rarest.type), "%s", type);
            l->rarest.day = day; l->rarest.value = (float)score;
        }
        note_regular(l, key, days, label, type);
        uint32_t after = top_key(l);
        return SF_LIFE_EV_SIGHTING | (before && after != before ? SF_LIFE_EV_NEW_TOP : 0);
    }
    case SF_LIFE_CLOSE:
        return 0;   /* the old ground-distance closest: dropped (see SF_LIFE_NEAR) */
    case SF_LIFE_HIGH: case SF_LIFE_NEAR: case SF_LIFE_FAST: {
        sf_life_pick_t *dst = b[1] == SF_LIFE_HIGH ? &l->highest : b[1] == SF_LIFE_NEAR ? &l->closest : &l->fastest;
        pick_from(dst, b);
        return SF_LIFE_EV_RECORD;
    }
    case SF_LIFE_DESC: {
        char code[5];
        get_text(code, sizeof(code), b + 4, 4);
        sf_life_type_t *t = code[0] ? type_entry(l, code) : NULL;
        if (t) get_text(t->desc, sizeof(t->desc), b + 8, 20);
        return 0;
    }
    case SF_LIFE_META:
        l->milestone_shown = get32(b + 4);
        l->recap_day = get16(b + 8);
        l->top_shown = get32(b + 12);
        return 0;
    default:
        return 0;
    }
}

bool sf_lifetime_day_ok(const sf_lifetime_t *l, uint16_t day, uint16_t ref_day, sf_life_jump_t *j) {
    if (!l || !day) return false;
    if (ref_day) {   /* checked against another clock */
        if (j) j->seen = 0;
        return day <= ref_day + 1 && day + 1 >= ref_day;
    }
    int gap = l->today ? (int)day - (int)l->today : 0;
    if (gap >= -1 && gap <= 1) { if (j) j->seen = 0; return true; }
    if (!j) return false;
    if (j->day != day) { j->day = day; j->seen = 0; }
    uint16_t need = gap > SF_LIFE_FAR_DAYS ? SF_LIFE_JUMP_CONFIRM_FAR : SF_LIFE_JUMP_CONFIRM;
    if (j->seen < need) j->seen++;
    return j->seen >= need;
}

unsigned sf_lifetime_observe(sf_lifetime_t *l, const sf_plane_t *p, uint16_t day,
                             sf_life_rec_t *out, unsigned *events) {
    unsigned n = 0, ev = 0;
    if (events) *events = 0;
    uint32_t key;
    if (!l || !p || !out || !day || p->category[0] == 'C' || !sf_life_key(p->icao, &key)) return 0;
    const char *flight = p->callsign[0] ? p->callsign : p->registration[0] ? p->registration : p->icao;
    const char *tail = p->registration[0] ? p->registration : p->callsign[0] ? p->callsign : p->icao;
    char type[5];
    snprintf(type, sizeof(type), "%.4s", p->type_code);
    if (key & 0x80000000u) return 0;   /* "~" tracks (TIS-B): made-up addresses that change */
    const sf_life_entry_t *e = find(l, key);
    bool counted = e && e->last >= day;
    /* Room for a new one, the table grown first: a record that couldn't be applied would be
       made again on every update, flooding the journal. */
    bool room = e || ((l->aircraft < SF_LIFE_FORGET_AT || forget_some(l) || l->aircraft < SF_LIFE_MAX_AIRCRAFT) &&
                      reserve(l, l->aircraft + 1));
    if (!counted && !room) l->no_room = true;
    if (!counted && room) {
        const sf_life_type_t *t = sf_lifetime_type(l, type);
        /* The type's name, once. Not the bare code ("B738": a reply without names): the name
           comes with a later sighting. */
        if (type[0] && p->aircraft_type[0] && strcmp(p->aircraft_type, p->type_code) &&
            (t ? !t->desc[0] : l->type_count < SF_LIFE_MAX_TYPES)) {
            rec_begin(&out[n], SF_LIFE_DESC);
            put_text(out[n].b + 4, 4, type);
            put_text(out[n].b + 8, 20, p->aircraft_type);
            n++;
        }
        rec_begin(&out[n], SF_LIFE_SEEN);
        put32(out[n].b + 4, key);
        put16(out[n].b + 8, day);
        out[n].b[10] = (uint8_t)sf_plane_special(p);
        out[n].b[11] = (uint8_t)sf_type_rarity(p);
        put_text(out[n].b + 12, 4, type);
        put_text(out[n].b + 16, 8, tail);
        n++;
    }
    if (!p->on_ground) {   /* the same sanity limits as Today's sky */
        if (p->has_altitude && p->altitude_ft > 0 && p->altitude_ft <= 60000 &&
            (!l->highest.who[0] || (float)p->altitude_ft > l->highest.value))
            pick_rec(&out[n++], SF_LIFE_HIGH, day, (float)p->altitude_ft, type, flight);
        float near = sf_plane_slant_miles(p);   /* straight-line distance, altitude included */
        if (near > 0 && (!l->closest.who[0] || near < l->closest.value))
            pick_rec(&out[n++], SF_LIFE_NEAR, day, near, type, flight);
        if (p->has_speed && p->speed_knots <= 1000.f && (!l->fastest.who[0] || p->speed_knots > l->fastest.value))
            pick_rec(&out[n++], SF_LIFE_FAST, day, p->speed_knots, type, flight);
    }
    for (unsigned i = 0; i < n; i++) ev |= sf_lifetime_apply(l, &out[i]);
    if (events) *events = ev;
    return n;
}

sf_life_rec_t sf_lifetime_mark_shown(sf_lifetime_t *l, uint32_t milestone, uint16_t recap_day, uint32_t top) {
    sf_life_rec_t r;
    rec_begin(&r, SF_LIFE_META);
    put32(r.b + 4, milestone);
    put16(r.b + 8, recap_day);
    put32(r.b + 12, top);
    sf_lifetime_apply(l, &r);
    return r;
}

/* ---- Snapshots ---------------------------------------------------------------
   version 1: summary, the most-seen cache, types, then every aircraft. Little-endian.
   version 2: the same, with the forgotten count after the summary. Both are read. */
#define SNAP_VERSION 2
#define PICK_BYTES 18
#define CACHE_BYTES 22
#define TYPE_BYTES 28
#define FIXED_V1 (2 + 4 * 2 + 2 * 3 + 4 * 5 + 4 * PICK_BYTES + 4 + 2 + 4)
#define FIXED_BYTES (FIXED_V1 + 4)
uint32_t sf_lifetime_encoded_size(const sf_lifetime_t *l) {
    return FIXED_BYTES + 2 + l->cache_count * CACHE_BYTES + 2 + l->type_count * TYPE_BYTES + 4 + l->aircraft * 8u;
}
static uint8_t *put_pick(uint8_t *p, const sf_life_pick_t *k) {
    put_text(p, 8, k->who); put_text(p + 8, 4, k->type); put16(p + 12, k->day); put32(p + 14, float_bits(k->value));
    return p + PICK_BYTES;
}
uint32_t sf_lifetime_encode(const sf_lifetime_t *l, uint8_t *buf, uint32_t cap) {
    uint32_t size = sf_lifetime_encoded_size(l);
    if (!buf || cap < size) return 0;
    uint8_t *p = buf;
    put16(p, SNAP_VERSION); p += 2;
    put32(p, l->aircraft); put32(p + 4, l->sightings); p += 8;
    put16(p, l->first_day); put16(p + 2, l->today); put16(p + 4, l->busiest_day); p += 6;
    put32(p, l->today_count); put32(p + 4, l->busiest_count); put32(p + 8, l->vip);
    put32(p + 12, l->military); put32(p + 16, l->emergency); p += 20;
    /* The closest is written negative: a straight-line distance. Older firmware wrote the
       ground distance (0 or more) in the same place, in the same snapshot version, so a
       rollback can still read the snapshot. */
    sf_life_pick_t near = l->closest;
    near.value = -near.value;
    p = put_pick(p, &l->highest); p = put_pick(p, &near); p = put_pick(p, &l->fastest); p = put_pick(p, &l->rarest);
    put32(p, l->milestone_shown); put16(p + 4, l->recap_day); put32(p + 6, l->top_shown); p += 10;
    put32(p, l->forgotten); p += 4;
    put16(p, (uint16_t)l->cache_count); p += 2;
    for (unsigned i = 0; i < l->cache_count; i++, p += CACHE_BYTES) {
        const sf_life_regular_t *r = &l->cache[i];
        put32(p, r->key); put16(p + 4, r->days); put32(p + 6, r->since);
        put_text(p + 10, 8, r->label); put_text(p + 18, 4, r->type);
    }
    put16(p, (uint16_t)l->type_count); p += 2;
    for (unsigned i = 0; i < l->type_count; i++, p += TYPE_BYTES) {
        put_text(p, 4, l->types[i].code); put_text(p + 4, 20, l->types[i].desc); put32(p + 24, l->types[i].count);
    }
    put32(p, l->aircraft); p += 4;
    for (uint32_t i = 0; i < l->cap; i++) {
        const sf_life_entry_t *e = &l->table[i];
        if (!e->key) continue;
        put32(p, e->key); put16(p + 4, e->days); put16(p + 6, e->last); p += 8;
    }
    return (uint32_t)(p - buf) == size ? size : 0;
}
static void get_pick(const uint8_t *p, sf_life_pick_t *k) {
    get_text(k->who, sizeof(k->who), p, 8); get_text(k->type, sizeof(k->type), p + 8, 4);
    k->day = get16(p + 12); k->value = bits_float(get32(p + 14));
}
/* 1: decoded; 0: not a log (corrupt); -1: couldn't be read now (no memory, a read failed). */
static int decode(sf_lifetime_t *l, sf_life_read_fn read, void *ctx, uint32_t len) {
    sf_lifetime_free(l);
    uint8_t f[FIXED_BYTES], small[TYPE_BYTES];
    uint32_t used = 0;
    int fail = 0;
    #define READ(dst, n) do { if (used + (n) > len) goto bad; if (!read(ctx, (dst), (n))) { fail = -1; goto bad; } used += (n); } while (0)
    READ(f, FIXED_V1);
    const uint8_t *p = f;
    unsigned version = get16(p);
    if (version == 2) READ(f + FIXED_V1, 4);
    else if (version != 1) goto bad;
    p += 2;
    uint32_t aircraft = get32(p); l->sightings = get32(p + 4); p += 8;
    l->first_day = get16(p); l->today = get16(p + 2); l->busiest_day = get16(p + 4); p += 6;
    l->today_count = get32(p); l->busiest_count = get32(p + 4); l->vip = get32(p + 8);
    l->military = get32(p + 12); l->emergency = get32(p + 16); p += 20;
    get_pick(p, &l->highest); get_pick(p + PICK_BYTES, &l->closest);
    get_pick(p + 2 * PICK_BYTES, &l->fastest); get_pick(p + 3 * PICK_BYTES, &l->rarest); p += 4 * PICK_BYTES;
    if (l->closest.value < 0) l->closest.value = -l->closest.value;   /* straight-line (see the encoder) */
    else memset(&l->closest, 0, sizeof(l->closest));                  /* an old ground distance: dropped */
    l->milestone_shown = get32(p); l->recap_day = get16(p + 4); l->top_shown = get32(p + 6);
    l->forgotten = version >= 2 ? get32(f + FIXED_V1) : 0;
    READ(small, 2);
    unsigned n = get16(small);
    if (n > SF_LIFE_CACHE) goto bad;
    for (unsigned i = 0; i < n; i++) {
        READ(small, CACHE_BYTES);
        sf_life_regular_t *r = &l->cache[i];
        r->key = get32(small); r->days = get16(small + 4); r->since = get32(small + 6);
        get_text(r->label, sizeof(r->label), small + 10, 8); get_text(r->type, sizeof(r->type), small + 18, 4);
    }
    l->cache_count = n;
    READ(small, 2);
    n = get16(small);
    if (n > SF_LIFE_MAX_TYPES) goto bad;
    for (unsigned i = 0; i < n; i++) {
        READ(small, TYPE_BYTES);
        get_text(l->types[i].code, sizeof(l->types[i].code), small, 4);
        get_text(l->types[i].desc, sizeof(l->types[i].desc), small + 4, 20);
        l->types[i].count = get32(small + 24);
    }
    l->type_count = n;
    READ(small, 4);
    if (get32(small) != aircraft || aircraft > SF_LIFE_MAX_AIRCRAFT) goto bad;
    if (aircraft && !reserve(l, aircraft)) { fail = -1; goto bad; }
    for (uint32_t i = 0; i < aircraft; i++) {
        READ(small, 8);
        sf_life_entry_t e = {get32(small), get16(small + 4), get16(small + 6)};
        if (!e.key || find(l, e.key)) goto bad;
        place(l->table, l->cap, &e);
    }
    l->aircraft = aircraft;
    if (used != len) goto bad;
    return 1;
    #undef READ
bad:
    sf_lifetime_free(l);
    return fail;
}
bool sf_lifetime_decode(sf_lifetime_t *l, sf_life_read_fn read, void *ctx, uint32_t len) {
    return decode(l, read, ctx, len) == 1;
}

/* ---- Flash store -------------------------------------------------------------
   Slot header (first sector of a slot): magic, version, generation, body length, body
   CRC, header CRC. The body starts at the slot's second sector and is written first, the
   header last: a slot is only valid once its snapshot is complete. */
#define SLOT_MAGIC 0x4C465953u   /* "SYFL" */
#define HDR_BYTES 24
#define BODY_MAX (SF_LIFE_SLOT_SIZE - SF_LIFE_SECTOR)
typedef struct { uint32_t gen, len, crc; bool ok, foreign, unread; } slot_hdr_t;
static slot_hdr_t read_header(const sf_life_flash_t *f, int slot) {
    slot_hdr_t h = {0};
    uint8_t b[HDR_BYTES];
    if (!f->read(f->ctx, (uint32_t)slot * SF_LIFE_SLOT_SIZE, b, sizeof(b))) { h.unread = true; return h; }
    if (get32(b) != SLOT_MAGIC || get32(b + 20) != sf_life_crc32(0, b, 20)) return h;
    if (get16(b + 4) < 1 || get16(b + 4) > SNAP_VERSION) { h.foreign = true; return h; }   /* a newer firmware's format */
    h.gen = get32(b + 8); h.len = get32(b + 12); h.crc = get32(b + 16);
    h.ok = h.len <= BODY_MAX;
    return h;
}
/* Reads the body in order through a buffer: one flash call per 512 bytes, not per entry. */
typedef struct { const sf_life_flash_t *f; uint32_t off, end, have, at; uint8_t buf[512]; } flash_reader_t;
static bool flash_read_seq(void *ctx, void *dst, uint32_t n) {
    flash_reader_t *r = ctx;
    uint8_t *d = dst;
    while (n) {
        if (r->at == r->have) {
            uint32_t k = r->end - r->off < sizeof(r->buf) ? r->end - r->off : (uint32_t)sizeof(r->buf);
            if (!k || !r->f->read(r->f->ctx, r->off, r->buf, k)) return false;
            r->off += k; r->have = k; r->at = 0;
        }
        uint32_t k = r->have - r->at < n ? r->have - r->at : n;
        memcpy(d, r->buf + r->at, k);
        r->at += k; d += k; n -= k;
    }
    return true;
}
/* 1: the body matches the header's CRC; 0: it doesn't; -1: it couldn't be read. */
static int body_crc(const sf_life_flash_t *f, int slot, uint32_t len, uint32_t want) {
    uint8_t buf[512];
    uint32_t crc = 0, off = (uint32_t)slot * SF_LIFE_SLOT_SIZE + SF_LIFE_SECTOR;
    for (uint32_t done = 0; done < len;) {
        uint32_t n = len - done < sizeof(buf) ? len - done : (uint32_t)sizeof(buf);
        if (!f->read(f->ctx, off + done, buf, n)) return -1;
        crc = sf_life_crc32(crc, buf, n);
        done += n;
    }
    return crc == want;
}
static bool all_ff(const uint8_t *b, size_t n) {
    for (size_t i = 0; i < n; i++) if (b[i] != 0xFF) return false;
    return true;
}
static bool rec_valid(const uint8_t *b, uint32_t gen) {
    return b[0] == REC_MAGIC && b[2] == (uint8_t)gen && get32(b + 28) == sf_life_crc32(0, b, 28);
}

bool sf_life_store_open(sf_life_store_t *s, const sf_life_flash_t *f, sf_lifetime_t *l, sf_life_open_info_t *info) {
    sf_life_open_info_t dummy;
    if (!info) info = &dummy;
    memset(info, 0, sizeof(*info));
    memset(s, 0, sizeof(*s));
    s->f = *f; s->slot = -1;
    sf_lifetime_free(l);
    /* The newest snapshot that checks out; the other one if it doesn't. Only a snapshot that
       is really corrupt is passed over: one that can't be read just now (no memory for the
       table, a flash read failed) or is in a newer firmware's format makes the store
       read-only, so nothing in flash is overwritten (the next start tries again). */
    slot_hdr_t h[2] = {read_header(f, 0), read_header(f, 1)};
    if (h[0].foreign || h[1].foreign || h[0].unread || h[1].unread) s->read_only = true;
    int order[2] = {0, 1};
    if (h[1].ok && (!h[0].ok || h[1].gen > h[0].gen)) { order[0] = 1; order[1] = 0; }
    for (int k = 0; k < 2 && s->slot < 0 && !s->read_only; k++) {
        int slot = order[k];
        if (!h[slot].ok) continue;
        int crc = body_crc(f, slot, h[slot].len, h[slot].crc);
        if (crc < 0) { s->read_only = true; break; }
        if (!crc) continue;
        static flash_reader_t r;   /* 512 bytes off the stack; open runs once, at startup */
        memset(&r, 0, sizeof(r));
        r.f = f; r.off = (uint32_t)slot * SF_LIFE_SLOT_SIZE + SF_LIFE_SECTOR; r.end = r.off + h[slot].len;
        int d = decode(l, flash_read_seq, &r, h[slot].len);
        if (d < 0) { s->read_only = true; break; }
        if (!d) continue;
        s->slot = slot; s->gen = h[slot].gen;
        info->from_snapshot = true;
    }
    if (s->read_only) {   /* counted in RAM only until the next start */
        sf_lifetime_free(l);
        return true;
    }
    if (s->slot < 0 && (h[0].ok || h[1].ok)) {
        /* Snapshots exist but none is readable: start from the generation after them, so the
           journal's records (which belong to a snapshot we no longer have) aren't replayed
           onto an empty log as if they were the whole history. */
        s->gen = (h[0].ok && h[0].gen > h[1].gen ? h[0].gen : h[1].gen) + 1;
        s->needs_compact = true;
    }
    /* The journal: records of this generation in order, then all 0xFF. Anything else
       (records of an older generation, data after the end) means it must be rewritten. */
    uint8_t buf[512];
    bool ended = false;
    s->pos = SF_LIFE_JOURNAL_SIZE;
    for (uint32_t off = 0; off < SF_LIFE_JOURNAL_SIZE; off += sizeof(buf)) {
        if (!f->read(f->ctx, SF_LIFE_JOURNAL_OFF + off, buf, sizeof(buf))) return false;
        if (ended && all_ff(buf, sizeof(buf))) continue;
        for (uint32_t i = 0; i < sizeof(buf); i += sizeof(sf_life_rec_t)) {
            const uint8_t *b = buf + i;
            if (all_ff(b, sizeof(sf_life_rec_t))) {
                if (!ended) { ended = true; s->pos = off + i; }
                continue;
            }
            if (ended) s->needs_compact = true;
            if (rec_valid(b, s->gen)) {
                sf_life_rec_t r;
                memcpy(r.b, b, sizeof(r.b));
                sf_lifetime_apply(l, &r);
                info->replayed++;
            } else {
                /* A torn write (the power went mid-record) is harmless; an older
                   generation's record means a compaction was interrupted. */
                if (b[0] == REC_MAGIC && get32(b + 28) == sf_life_crc32(0, b, 28)) s->needs_compact = true;
                info->skipped++;
            }
        }
    }
    if (!ended) s->needs_compact = true;   /* full (or never erased): rewrite before appending */
    return true;
}

uint32_t sf_life_store_room(const sf_life_store_t *s) {
    return s->pos >= SF_LIFE_JOURNAL_SIZE ? 0 : (SF_LIFE_JOURNAL_SIZE - s->pos) / sizeof(sf_life_rec_t);
}

bool sf_life_store_append(sf_life_store_t *s, const sf_life_rec_t *r, unsigned n) {
    if (s->needs_compact || s->read_only) return false;
    while (n) {
        uint8_t buf[8 * sizeof(sf_life_rec_t)];
        unsigned k = n < 8 ? n : 8;
        if (sf_life_store_room(s) < k) return false;
        for (unsigned i = 0; i < k; i++) {
            uint8_t *b = buf + i * sizeof(sf_life_rec_t);
            memcpy(b, r[i].b, sizeof(sf_life_rec_t));
            b[0] = REC_MAGIC; b[2] = (uint8_t)s->gen; b[3] = 0;
            put32(b + 28, sf_life_crc32(0, b, 28));
        }
        uint32_t bytes = k * (uint32_t)sizeof(sf_life_rec_t);
        if (!s->f.write(s->f.ctx, SF_LIFE_JOURNAL_OFF + s->pos, buf, bytes)) {
            s->needs_compact = true;   /* that spot may hold half a write now */
            return false;
        }
        s->pos += bytes;
        r += k; n -= k;
    }
    return true;
}

bool sf_life_store_compact(sf_life_store_t *s, const uint8_t *image, uint32_t len) {
    if (!image || len > BODY_MAX || s->read_only) return false;
    const sf_life_flash_t *f = &s->f;
    int slot = s->slot == 0 ? 1 : 0;
    uint32_t base = (uint32_t)slot * SF_LIFE_SLOT_SIZE, gen = s->gen + 1, crc = sf_life_crc32(0, image, len);
    if (!f->erase(f->ctx, base, SF_LIFE_SLOT_SIZE)) return false;
    if (!f->write(f->ctx, base + SF_LIFE_SECTOR, image, len)) return false;
    if (body_crc(f, slot, len, crc) != 1) return false;   /* read back before it counts */
    uint8_t h[HDR_BYTES];
    put32(h, SLOT_MAGIC); put16(h + 4, SNAP_VERSION); put16(h + 6, 0);
    put32(h + 8, gen); put32(h + 12, len); put32(h + 16, crc);
    put32(h + 20, sf_life_crc32(0, h, 20));
    if (!f->write(f->ctx, base, h, sizeof(h))) return false;
    slot_hdr_t check = read_header(f, slot);
    if (!check.ok || check.gen != gen || check.len != len || check.crc != crc) return false;
    /* The new snapshot is in place: the journal's records are all in it. Erase what was
       used (all of it if it held leftovers). */
    uint32_t used = s->needs_compact ? SF_LIFE_JOURNAL_SIZE : (s->pos + SF_LIFE_SECTOR - 1) / SF_LIFE_SECTOR * SF_LIFE_SECTOR;
    s->slot = slot; s->gen = gen; s->pos = 0;
    s->needs_compact = true;   /* until the erase is done */
    if (used && !f->erase(f->ctx, SF_LIFE_JOURNAL_OFF, used)) return false;
    s->needs_compact = false;
    return true;
}

/* ---- Readable copy (CSV) -------------------------------------------------------- */
static int entry_order(const void *pa, const void *pb) {   /* most days, then most recent, then key */
    const sf_life_entry_t *a = pa, *b = pb;
    if (a->days != b->days) return a->days > b->days ? -1 : 1;
    if (a->last != b->last) return a->last > b->last ? -1 : 1;
    return a->key < b->key ? -1 : a->key > b->key;
}
uint32_t sf_lifetime_entries(const sf_lifetime_t *l, sf_life_entry_t *out, uint32_t cap) {
    uint32_t n = 0;
    for (uint32_t i = 0; l && i < l->cap && n < cap; i++) if (l->table[i].key) out[n++] = l->table[i];
    return n;
}
void sf_lifetime_sort_entries(sf_life_entry_t *e, uint32_t n) {
    if (n > 1) qsort(e, n, sizeof(*e), entry_order);
}

typedef struct { sf_life_write_fn write; void *ctx; bool ok; } csv_t;
static void csv_raw(csv_t *c, const char *s) {
    if (c->ok && s[0]) c->ok = c->write(c->ctx, s, strlen(s));
}
/* A text field: quoted when it holds a comma, a quote or a line break (quotes doubled). */
/* Trailing spaces (names cut to fit) are left out. */
static void csv_text(csv_t *c, const char *s) {
    if (!s) return;
    size_t n = strlen(s);
    while (n && s[n - 1] == ' ') n--;
    if (!n) return;
    bool plain = true;
    for (size_t i = 0; i < n && plain; i++) plain = !strchr(",\"\r\n", s[i]);
    if (plain) { if (c->ok) c->ok = c->write(c->ctx, s, n); return; }
    char buf[96];
    size_t k = 0;
    buf[k++] = '"';
    for (const char *p = s; p < s + n && k + 3 < sizeof(buf); p++) {
        if (*p == '"') buf[k++] = '"';
        buf[k++] = *p;
    }
    buf[k++] = '"'; buf[k] = 0;
    csv_raw(c, buf);
}
static void date_text(char *buf, size_t n, uint16_t day) {
    int y, m, d;
    if (!day) { buf[0] = 0; return; }
    sf_life_date(day, &y, &m, &d);
    snprintf(buf, n, "%04d-%02d-%02d", y, m, d);
}
static void key_text(char *buf, size_t n, uint32_t key) {
    snprintf(buf, n, "%s%06lx", key & 0x80000000u ? "~" : "", (unsigned long)(key & 0xFFFFFFu));
}
/* One summary row: item, value, aircraft, type, date. */
static void summary_row(csv_t *c, const char *item, const char *value, const char *who, const char *type, uint16_t day) {
    char date[12];
    date_text(date, sizeof(date), day);
    csv_text(c, item); csv_raw(c, ",");
    csv_text(c, value); csv_raw(c, ",");
    csv_text(c, who); csv_raw(c, ",");
    csv_text(c, type); csv_raw(c, ",");
    csv_raw(c, date); csv_raw(c, "\r\n");
}
static void count_row(csv_t *c, const char *item, uint32_t v) {
    char n[12];
    snprintf(n, sizeof(n), "%lu", (unsigned long)v);
    summary_row(c, item, n, NULL, NULL, 0);
}
static void pick_row(csv_t *c, const char *item, const sf_life_pick_t *p, const char *fmt) {
    if (!p->who[0]) return;
    char v[24];
    snprintf(v, sizeof(v), fmt, (double)p->value);
    summary_row(c, item, v, p->who, p->type, p->day);
}
static uint16_t last_seen(const sf_lifetime_t *l, uint32_t key) {
    const sf_life_entry_t *e = key ? find(l, key) : NULL;
    return e ? e->last : 0;
}

bool sf_lifetime_csv_summary(const sf_lifetime_t *l, uint16_t today, sf_life_write_fn write, void *ctx) {
    csv_t c = {write, ctx, true};
    csv_raw(&c, "item,value,aircraft,type,date\r\n");
    summary_row(&c, "Copied", NULL, NULL, NULL, today);
    summary_row(&c, "Counting since", NULL, NULL, NULL, l->first_day);
    count_row(&c, "Different aircraft", sf_lifetime_different(l));
    if (l->forgotten) count_row(&c, "Forgotten to make room (seen on fewest days, longest ago)", l->forgotten);
    count_row(&c, "Sightings (each aircraft once a day)", l->sightings);
    if (l->busiest_count) {
        char n[12];
        snprintf(n, sizeof(n), "%lu", (unsigned long)l->busiest_count);
        summary_row(&c, "Busiest day", n, NULL, NULL, l->busiest_day);
    }
    pick_row(&c, "Highest (feet)", &l->highest, "%.0f");
    pick_row(&c, "Closest (miles)", &l->closest, "%.2f");
    pick_row(&c, "Fastest (knots)", &l->fastest, "%.0f");
    if (l->rarest.who[0] && l->rarest.value >= 1) pick_row(&c, "Rarest (rarity score)", &l->rarest, "%.0f");
    count_row(&c, "VIP sightings", l->vip);
    count_row(&c, "Military sightings", l->military);
    count_row(&c, "Emergency sightings", l->emergency);
    const sf_life_type_t *t = sf_lifetime_common_type(l);
    if (t) {
        char n[12];
        snprintf(n, sizeof(n), "%lu", (unsigned long)t->count);
        summary_row(&c, "Most common type", n, t->desc, t->code, 0);
    }
    sf_life_regular_t top[SF_LIFE_TOP];
    unsigned k = sf_lifetime_top(l, top, SF_LIFE_TOP);
    for (unsigned i = 0; i < k; i++) {
        char item[24], n[12], who[12];
        snprintf(item, sizeof(item), "Most seen #%u (days)", i + 1);
        snprintf(n, sizeof(n), "%u", (unsigned)top[i].days);
        if (top[i].label[0]) snprintf(who, sizeof(who), "%s", top[i].label);
        else key_text(who, sizeof(who), top[i].key);
        summary_row(&c, item, n, who, top[i].type, last_seen(l, top[i].key));
    }
    return c.ok;
}

static int type_order(const void *pa, const void *pb) {
    const sf_life_type_t *a = *(const sf_life_type_t *const *)pa, *b = *(const sf_life_type_t *const *)pb;
    if (a->count != b->count) return a->count > b->count ? -1 : 1;
    return strcmp(a->code, b->code);
}
bool sf_lifetime_csv_types(const sf_lifetime_t *l, sf_life_write_fn write, void *ctx) {
    csv_t c = {write, ctx, true};
    csv_raw(&c, "type,name,sightings\r\n");
    const sf_life_type_t *order[SF_LIFE_MAX_TYPES];
    unsigned n = 0;
    for (unsigned i = 0; i < l->type_count; i++) if (l->types[i].count) order[n++] = &l->types[i];
    qsort(order, n, sizeof(order[0]), type_order);
    for (unsigned i = 0; i < n && c.ok; i++) {
        char num[16];
        snprintf(num, sizeof(num), ",%lu\r\n", (unsigned long)order[i]->count);
        csv_text(&c, order[i]->code); csv_raw(&c, ",");
        csv_text(&c, order[i]->desc); csv_raw(&c, num);
    }
    return c.ok;
}

bool sf_lifetime_csv_aircraft_header(sf_life_write_fn write, void *ctx) {
    csv_t c = {write, ctx, true};
    csv_raw(&c, "icao,days_seen,last_seen,name,type\r\n");
    return c.ok;
}
/* Rows are gathered so the card gets bigger writes. */
typedef struct { sf_life_write_fn write; void *ctx; char buf[2048]; size_t k; } gather_t;
static bool gather_flush(gather_t *g) {
    bool ok = !g->k || g->write(g->ctx, g->buf, g->k);
    g->k = 0;
    return ok;
}
static bool gather_write(void *ctx, const char *text, size_t n) {
    gather_t *g = ctx;
    if (g->k + n > sizeof(g->buf) && !gather_flush(g)) return false;
    if (n > sizeof(g->buf)) return g->write(g->ctx, text, n);
    memcpy(g->buf + g->k, text, n); g->k += n;
    return true;
}
bool sf_lifetime_csv_aircraft_rows(const sf_lifetime_t *l, const sf_life_entry_t *e, uint32_t from, uint32_t to,
                                   sf_life_write_fn write, void *ctx) {
    static gather_t g;   /* one writer at a time (the backup task); 2 KB off the stack */
    g.write = write; g.ctx = ctx; g.k = 0;
    csv_t c = {gather_write, &g, true};
    for (uint32_t i = from; i < to && c.ok; i++) {
        const sf_life_regular_t *r = NULL;
        for (unsigned j = 0; j < l->cache_count && !r; j++) if (l->cache[j].key == e[i].key) r = &l->cache[j];
        char icao[12], date[12], mid[24];
        key_text(icao, sizeof(icao), e[i].key);
        date_text(date, sizeof(date), e[i].last);
        snprintf(mid, sizeof(mid), ",%u,%s,", (unsigned)e[i].days, date);
        csv_raw(&c, icao); csv_raw(&c, mid);
        if (r) { csv_text(&c, r->label); csv_raw(&c, ","); csv_text(&c, r->type); }
        else csv_raw(&c, ",");
        csv_raw(&c, "\r\n");
    }
    return c.ok && gather_flush(&g);
}
