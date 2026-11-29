/* Flight routes from adsb.lol's route files (vrs-standing-data.adsb.lol, community-kept, by
   callsign), which list every stop of a multi-stop flight: "DAL-PHX-LAS". Portable and
   host-tested. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "skyframe_engine.h"

/* "https://vrs-standing-data.adsb.lol/routes/SW/SWA2140.json"; false for an unusable callsign. */
bool sf_route_url(char *out, size_t cap, const char *callsign);
/* The whole route: first stop, last stop, and the stops in between as codes separated by
   spaces ("BWI", "PHX DEN") and as airport names separated by ", " (both empty for nonstop). */
bool sf_parse_route(const char *json, size_t len, sf_airport_t *from, sf_airport_t *to,
                    char *via, size_t via_cap, char *via_names, size_t names_cap);
