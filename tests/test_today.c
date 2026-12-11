#include "skyframe_today.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static sf_plane_t plane(const char *icao, const char *cs, const char *type, int alt, float dist, float kt) {
    sf_plane_t p;
    memset(&p, 0, sizeof(p));
    snprintf(p.icao, sizeof(p.icao), "%s", icao);
    snprintf(p.callsign, sizeof(p.callsign), "%s", cs);
    snprintf(p.type_code, sizeof(p.type_code), "%s", type);
    snprintf(p.aircraft_type, sizeof(p.aircraft_type), "%s", type);
    snprintf(p.category, sizeof(p.category), "A3");
    snprintf(p.emergency, sizeof(p.emergency), "none");
    p.altitude_ft = alt; p.has_altitude = true;
    p.distance_miles = dist;
    p.speed_knots = kt; p.has_speed = true;
    return p;
}

int main(void) {
    /* Special traffic: emergency beats VIP beats military; lifeguard is not an emergency. */
    sf_plane_t p = plane("a1b2c3", "UAL1", "B738", 30000, 5, 450);
    assert(sf_plane_special(&p) == SF_SPECIAL_NONE);
    strcpy(p.squawk, "7700"); assert(sf_plane_special(&p) == SF_SPECIAL_EMERGENCY);
    strcpy(p.squawk, "1200"); strcpy(p.emergency, "lifeguard"); assert(sf_plane_special(&p) == SF_SPECIAL_NONE);
    strcpy(p.emergency, "minfuel"); assert(sf_plane_special(&p) == SF_SPECIAL_EMERGENCY);
    strcpy(p.emergency, "none"); strcpy(p.callsign, "AF1"); p.db_flags = 1; assert(sf_plane_special(&p) == SF_SPECIAL_VIP);
    strcpy(p.callsign, "RCH451"); assert(sf_plane_special(&p) == SF_SPECIAL_MILITARY);
    strcpy(p.callsign, "SAM44"); p.db_flags = 0; assert(sf_plane_special(&p) == SF_SPECIAL_VIP);

    /* Helicopters by category or type. */
    sf_plane_t h = plane("aaaaaa", "LIFE1", "EC35", 1500, 3, 120);
    assert(sf_is_helicopter(&h));
    strcpy(h.type_code, "ZZZZ"); strcpy(h.category, "A7"); assert(sf_is_helicopter(&h));
    strcpy(h.category, "A1"); assert(!sf_is_helicopter(&h));

    /* Type lists: exact codes, '*' prefixes, case and spacing don't matter. */
    assert(sf_type_list_match("B74*,A388", "B748") && sf_type_list_match("B74*,A388", "A388"));
    assert(!sf_type_list_match("B74*,A388", "B738") && !sf_type_list_match("B74*", "B7"));
    assert(sf_type_list_match(" c17 , b74* ", "C17") && !sf_type_list_match("", "B748"));
    assert(!sf_type_list_match("A38", "A388"));

    /* Rarity: an airliner is everyday, a 747 rarer, a VC-25 rarest. */
    sf_plane_t a = plane("111111", "DAL1", "B738", 30000, 5, 450), b = plane("222222", "CLX1", "B748", 30000, 5, 450);
    sf_plane_t c = plane("333333", "AF1", "VC25", 30000, 5, 450);
    assert(sf_type_rarity(&a) == 0 && sf_type_rarity(&b) == 6 && sf_type_rarity(&c) == 9);

    /* Today: each aircraft counted once; records follow airborne planes only. */
    static sf_today_t t;
    sf_today_reset(&t, 20261124);
    assert(sf_today_add(&t, &a, 20261124, 9));
    a.distance_miles = 2.5f;
    assert(sf_today_add(&t, &a, 20261124, 9) && t.planes == 1 && t.per_hour[9] == 1);   /* closer: a record, not a new plane */
    const float d1 = sf_plane_slant_miles(&a);                       /* 2.5 mi along the ground, 30,000 ft up */
    assert(fabsf(d1 - sqrtf(2.5f * 2.5f + (30000 / 5280.f) * (30000 / 5280.f))) < 1e-4f);
    assert(t.closest.value == d1 && !strcmp(t.closest.who, "DAL1"));
    assert(!sf_today_add(&t, &a, 20261124, 10) && t.planes == 1);                        /* nothing new */
    assert(sf_today_add(&t, &b, 20261124, 10) && t.planes == 2 && t.per_hour[10] == 1);
    sf_plane_t g = plane("444444", "N123", "C172", 0, 0.5f, 5);
    g.on_ground = true;
    assert(sf_today_add(&t, &g, 20261124, 10) && t.planes == 3 && t.closest.value == d1);   /* ground: not "closest" */
    sf_plane_t v = plane("555555", "TUG1", "", 0, 0.2f, 5);
    strcpy(v.category, "C1");
    assert(!sf_today_add(&t, &v, 20261124, 10) && t.planes == 3);                        /* vehicles don't count */
    assert(sf_today_add(&t, &c, 20261124, 11) && t.vip == 1 && t.notable_count == 1);
    const sf_today_type_t *r = sf_today_rarest(&t);
    assert(r && !strcmp(r->type_code, "VC25") && !strcmp(r->who, "AF1"));
    assert(!r->desc[0]);                                  /* only the bare code so far: no name */
    sf_plane_t c2 = plane("333334", "SAM28000", "VC25", 30000, 5, 450);
    strcpy(c2.aircraft_type, "BOEING VC-25A");
    sf_today_add(&t, &c2, 20261124, 11);
    assert(!strcmp(sf_today_rarest(&t)->desc, "BOEING VC-25A"));   /* the name, once one comes */
    sf_plane_t junk = plane("666666", "BAD1", "B738", 90000, 9, 2000);                   /* broken report */
    assert(sf_today_add(&t, &junk, 20261124, 11) && t.highest.value == 30000 && t.fastest.value == 450);
    unsigned before = t.planes;
    sf_plane_t tisb = plane("~2a0002", "", "C172", 1500, 0.3f, 600);                   /* TIS-B: made-up address */
    assert(!sf_today_add(&t, &tisb, 20261124, 11) && t.planes == before && t.fastest.value == 450 && t.closest.value == d1);

    /* Closest is the straight line, altitude included: a jet straight overhead at 35,000 ft
       is 6.6 miles away (no record over DAL1's 6.2); a helicopter 0.4 miles off at 500 ft
       is closer; a plane without an altitude can't say. */
    sf_plane_t jet = plane("777777", "UAL9", "B77W", 35000, 0, 480);
    assert(fabsf(sf_plane_slant_miles(&jet) - 35000 / 5280.f) < 1e-4f);
    sf_today_add(&t, &jet, 20261124, 12);
    assert(t.closest.value == d1 && !strcmp(t.closest.who, "DAL1"));
    sf_plane_t blind = plane("999999", "NOALT", "C172", 0, 0.05f, 90);
    blind.has_altitude = false;
    assert(sf_plane_slant_miles(&blind) < 0);
    sf_today_add(&t, &blind, 20261124, 12);
    assert(!strcmp(t.closest.who, "DAL1"));
    sf_plane_t heli = plane("888888", "LIFE2", "EC35", 500, 0.4f, 100);
    sf_today_add(&t, &heli, 20261124, 12);
    assert(!strcmp(t.closest.who, "LIFE2") && fabsf(t.closest.value - sqrtf(0.16f + (500 / 5280.f) * (500 / 5280.f))) < 1e-4f);

    /* A new day starts over. */
    assert(sf_today_add(&t, &a, 20261125, 0) && t.planes == 1 && t.day == 20261125 && t.vip == 0);
    puts("PASS: special traffic, type lists, rarity, Today's sky tally");
    return 0;
}
