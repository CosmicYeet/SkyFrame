#pragma once
#include <stdbool.h>
#include <stddef.h>
/* Pure, host-testable URL construction; no device-private coordinates in code. */
bool sf_aircraft_url(char *out, size_t cap, double lat, double lon, double miles);
/* The same request to adsb.lol, used while adsb.fi isn't answering: the same reply format,
   without the type's full name, operator or year. */
bool sf_aircraft_backup_url(char *out, size_t cap, double lat, double lon, double miles);
/* After a reply at `miles` was too big to take (a large radius over a busy area): the
   radius to ask for next, half as far but not under `floor_miles` (or 1); 0 when there
   is nothing smaller to try. */
float sf_aircraft_retry_miles(float miles, float floor_miles);
bool sf_weather_url(char *out, size_t cap, double lat, double lon);
/* The radar's satellite backdrop: a size x size image (USGS National Map imagery, public
   domain, US only) centered on lat/lon, `half_miles` from the center to each edge, in Web
   Mercator scaled so distances match the radar's. */
bool sf_satellite_url(char *out, size_t cap, double lat, double lon, double half_miles, int size);
