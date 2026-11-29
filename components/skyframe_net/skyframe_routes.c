/* Flight routes from adsb.lol: see skyframe_routes.h. */
#include "skyframe_routes.h"
#include "cJSON.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

bool sf_route_url(char *out, size_t cap, const char *callsign)
{
    char cs[9];
    size_t n = callsign ? strlen(callsign) : 0;
    if (!out || !cap || n < 3 || n > 8) return false;
    for (size_t i = 0; i < n; i++) {
        if (!isalnum((unsigned char)callsign[i])) return false;
        cs[i] = (char)toupper((unsigned char)callsign[i]);
    }
    cs[n] = 0;
    int k = snprintf(out, cap, "https://vrs-standing-data.adsb.lol/routes/%.2s/%s.json", cs, cs);
    return k > 0 && (size_t)k < cap;
}

static const char *str_of(const cJSON *o, const char *key)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsString(v) && v->valuestring ? v->valuestring : "";
}
static void airport_of(const cJSON *a, sf_airport_t *out)
{
    memset(out, 0, sizeof(*out));
    const char *iata = str_of(a, "iata");
    snprintf(out->code, sizeof(out->code), "%s", strlen(iata) == 3 ? iata : str_of(a, "icao"));
    snprintf(out->name, sizeof(out->name), "%s", str_of(a, "name"));
    snprintf(out->city, sizeof(out->city), "%s", str_of(a, "location"));
}

/* Appends `s` after `sep` when it fits whole; a stop that doesn't fit is left out. */
static void append(char *buf, size_t cap, const char *sep, const char *s)
{
    size_t used = strlen(buf), need = (used ? strlen(sep) : 0) + strlen(s);
    if (!s[0] || used + need >= cap) return;
    if (used) strcat(buf, sep);
    strcat(buf, s);
}

bool sf_parse_route(const char *json, size_t len, sf_airport_t *from, sf_airport_t *to,
                    char *via, size_t via_cap, char *via_names, size_t names_cap)
{
    if (!json || !from || !to || !via || !via_cap || !via_names || !names_cap) return false;
    via[0] = via_names[0] = 0;
    cJSON *root = cJSON_ParseWithLength(json, len);
    if (!root) return false;
    const cJSON *stops = cJSON_GetObjectItemCaseSensitive(root, "_airports");
    int n = cJSON_IsArray(stops) ? cJSON_GetArraySize(stops) : 0;
    bool ok = false;
    if (n >= 2) {
        airport_of(cJSON_GetArrayItem(stops, 0), from);
        airport_of(cJSON_GetArrayItem(stops, n - 1), to);
        for (int i = 1; i < n - 1; i++) {
            sf_airport_t s;
            airport_of(cJSON_GetArrayItem(stops, i), &s);
            append(via, via_cap, " ", s.code);
            append(via_names, names_cap, ", ", s.name[0] ? s.name : s.code);
        }
        ok = from->code[0] && to->code[0];
        if (!ok) via[0] = via_names[0] = 0;
    }
    cJSON_Delete(root);
    return ok;
}
