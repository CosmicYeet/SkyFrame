#include "skyframe_routes.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char *TWO =
    "{\"callsign\":\"SWA2140\",\"_airport_codes_iata\":\"AUS-BWI\",\"_airports\":["
    "{\"name\":\"Austin Bergstrom International Airport\",\"icao\":\"KAUS\",\"iata\":\"AUS\",\"location\":\"Austin\"},"
    "{\"name\":\"Baltimore/Washington International Thurgood Marshal Airport\",\"icao\":\"KBWI\",\"iata\":\"BWI\",\"location\":\"Baltimore\"}]}";
static const char *THREE =
    "{\"callsign\":\"SWA1234\",\"_airports\":["
    "{\"name\":\"San Francisco International\",\"icao\":\"KSFO\",\"iata\":\"SFO\",\"location\":\"San Francisco\"},"
    "{\"name\":\"San Diego International\",\"icao\":\"KSAN\",\"iata\":\"SAN\",\"location\":\"San Diego\"},"
    "{\"name\":\"Baltimore/Washington\",\"icao\":\"KBWI\",\"iata\":\"BWI\",\"location\":\"Baltimore\"}]}";
static const char *FOUR =
    "{\"_airports\":["
    "{\"name\":\"Dallas Love Field\",\"iata\":\"DAL\",\"location\":\"Dallas\"},"
    "{\"name\":\"Phoenix Sky Harbor\",\"iata\":\"PHX\",\"location\":\"Phoenix\"},"
    "{\"name\":\"\",\"icao\":\"KDEN\",\"iata\":\"\",\"location\":\"Denver\"},"
    "{\"name\":\"Las Vegas Harry Reid\",\"iata\":\"LAS\",\"location\":\"Las Vegas\"}]}";

int main(void)
{
    char url[120];
    assert(sf_route_url(url, sizeof(url), "swa2140"));
    assert(!strcmp(url, "https://vrs-standing-data.adsb.lol/routes/SW/SWA2140.json"));
    assert(!sf_route_url(url, sizeof(url), "AB"));            /* too short */
    assert(!sf_route_url(url, sizeof(url), "N12 3AB"));       /* not a callsign */
    assert(!sf_route_url(url, 20, "SWA2140"));

    sf_airport_t a, b;
    char via[16], names[64];
    /* Nonstop: no stops in between. */
    assert(sf_parse_route(TWO, strlen(TWO), &a, &b, via, sizeof(via), names, sizeof(names)));
    assert(!strcmp(a.code, "AUS") && !strcmp(b.code, "BWI") && !strcmp(a.city, "Austin") && !strcmp(b.city, "Baltimore"));
    assert(!via[0] && !names[0]);
    /* One stop: the whole route, the stop in the middle. */
    assert(sf_parse_route(THREE, strlen(THREE), &a, &b, via, sizeof(via), names, sizeof(names)));
    assert(!strcmp(a.code, "SFO") && !strcmp(b.code, "BWI") && !strcmp(via, "SAN"));
    assert(!strcmp(names, "San Diego International"));
    /* Two stops; one without an IATA code uses its ICAO code, and its code when it has no name. */
    assert(sf_parse_route(FOUR, strlen(FOUR), &a, &b, via, sizeof(via), names, sizeof(names)));
    assert(!strcmp(a.code, "DAL") && !strcmp(b.code, "LAS") && !strcmp(via, "PHX KDEN"));
    assert(!strcmp(names, "Phoenix Sky Harbor, KDEN"));
    /* Small buffers: a stop that doesn't fit is left out, never cut in half. */
    char tiny[8];
    assert(sf_parse_route(FOUR, strlen(FOUR), &a, &b, tiny, sizeof(tiny), names, 20));
    assert(!strcmp(tiny, "PHX") && !strcmp(names, "Phoenix Sky Harbor"));
    /* Broken or empty replies. */
    assert(!sf_parse_route("{\"_airports\":[]}", 16, &a, &b, via, sizeof(via), names, sizeof(names)));
    assert(!sf_parse_route("not json", 8, &a, &b, via, sizeof(via), names, sizeof(names)) && !via[0]);
    puts("PASS: route files: address, whole route with the stops in between, refusals");
    return 0;
}
