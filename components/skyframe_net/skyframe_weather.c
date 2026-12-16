#include "skyframe_weather.h"
#include "cJSON.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static bool num(const cJSON *parent, const char *key, double *out) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(parent, key);
    if (!cJSON_IsNumber(v) || !isfinite(v->valuedouble)) return false;
    *out = v->valuedouble;
    return true;
}
/* Item i of the array `key` in `parent` as a number. */
static bool num_at(const cJSON *parent, const char *key, int i, double *out) {
    const cJSON *v = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(parent, key), i);
    if (!cJSON_IsNumber(v) || !isfinite(v->valuedouble)) return false;
    *out = v->valuedouble;
    return true;
}
static const char *str_at(const cJSON *parent, const char *key, int i) {
    const cJSON *v = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(parent, key), i);
    return cJSON_IsString(v) && v->valuestring ? v->valuestring : NULL;
}
/* "2026-11-19T16:52" -> "16:52" */
static void clock_of(const char *iso, char *dest, size_t cap) {
    if (!iso) return;
    const char *t = strchr(iso, 'T');
    snprintf(dest, cap, "%.5s", t ? t + 1 : iso);
}

int sf_weather_shown_code(int code, int precip_chance, int cloud_pct)
{
    bool wet = (code >= 51 && code <= 67) || (code >= 71 && code <= 77) || (code >= 80 && code <= 86) || code >= 95;
    bool sky = code >= 0 && code <= 3;
    if (wet && (precip_chance < 0 || precip_chance >= SF_WX_SHOWN_PCT)) return code;
    if (!wet && !sky) return code;                    /* fog */
    if (cloud_pct < 0) return sky ? code : 3;
    if (cloud_pct >= 70) return 3;                    /* cloudy */
    if (cloud_pct >= 35) return 2;                    /* partly cloudy */
    return cloud_pct >= 10 ? 1 : 0;                   /* mostly clear, clear */
}

bool sf_weather_from_json(const struct cJSON *root, sf_weather_t *out) {
    memset(out, 0, sizeof(*out));
    const cJSON *current = cJSON_GetObjectItemCaseSensitive(root, "current");
    const cJSON *daily = cJSON_GetObjectItemCaseSensitive(root, "daily");
    double temp = 0, code = 0, day = 0, v = 0, hi = 0, lo = 0;
    if (!cJSON_IsObject(current) || !cJSON_IsObject(daily) || !num(current, "temperature_2m", &temp) ||
        !num(current, "weather_code", &code) || !num(current, "is_day", &day) ||
        !num_at(daily, "temperature_2m_max", 0, &hi) || !num_at(daily, "temperature_2m_min", 0, &lo))
        return false;
    out->temp_f = (float)temp; out->weather_code = (int)code; out->is_day = day != 0;
    out->high_f = (float)hi; out->low_f = (float)lo;
    /* Supporting details are optional; a missing field shows as "--", never a made-up value. */
    out->feels_f = num(current, "apparent_temperature", &v) ? (float)v : NAN;
    out->humidity = num(current, "relative_humidity_2m", &v) ? (int)lround(v) : -1;
    out->wind_mph = num(current, "wind_speed_10m", &v) ? (float)v : NAN;
    out->wind_dir_deg = num(current, "wind_direction_10m", &v) ? (float)v : NAN;
    out->precip_chance = num_at(daily, "precipitation_probability_max", 0, &v) ? (int)lround(v) : -1;
    if (num(root, "utc_offset_seconds", &v) && fabs(v) <= 14 * 3600) { out->utc_offset_s = (int)v; out->has_utc_offset = true; }
    clock_of(str_at(daily, "sunrise", 0), out->sunrise, sizeof(out->sunrise));
    clock_of(str_at(daily, "sunset", 0), out->sunset, sizeof(out->sunset));
    const cJSON *time = cJSON_GetObjectItemCaseSensitive(current, "time");
    const char *now = cJSON_IsString(time) && time->valuestring ? time->valuestring : NULL;
    if (now) snprintf(out->observation_time, sizeof(out->observation_time), "%s", now);

    /* The hours after the current one. */
    const cJSON *hourly = cJSON_GetObjectItemCaseSensitive(root, "hourly");
    int n = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(hourly, "time"));
    for (int i = 0; i < n && out->hour_count < SF_FORECAST_HOURS; i++) {
        const char *t = str_at(hourly, "time", i);
        double tv, w;
        if (!t || (now && strncmp(t, now, 13) <= 0)) continue;   /* this hour or earlier */
        if (!num_at(hourly, "temperature_2m", i, &tv) || !num_at(hourly, "weather_code", i, &w)) continue;
        sf_weather_hour_t *h = &out->hours[out->hour_count++];
        snprintf(h->time, sizeof(h->time), "%.16s", t);
        h->temp_f = (float)tv; h->weather_code = (int)w;
        h->is_day = num_at(hourly, "is_day", i, &v) ? v != 0 : true;
        h->precip_chance = num_at(hourly, "precipitation_probability", i, &v) ? (int)lround(v) : -1;
        h->weather_code = sf_weather_shown_code(h->weather_code, h->precip_chance,
                                                num_at(hourly, "cloud_cover", i, &v) ? (int)lround(v) : -1);
        h->valid = true;
    }
    for (int i = 0; i < SF_WEATHER_HOURS && i < out->hour_count; i++) {   /* the weather page's row */
        const sf_weather_hour_t *h = &out->hours[i];
        clock_of(h->time, out->hourly[i].time, sizeof(out->hourly[i].time));
        out->hourly[i].temp_f = h->temp_f; out->hourly[i].weather_code = h->weather_code;
        out->hourly[i].is_day = h->is_day; out->hourly[i].precip_chance = h->precip_chance;
        out->hourly[i].valid = true;
    }

    /* The week: a day without its date, range and sky is left out (and so are the days after). */
    for (int i = 0; i < SF_FORECAST_DAYS; i++) {
        const char *date = str_at(daily, "time", i);
        double dh, dl, dc;
        if (!date || !num_at(daily, "temperature_2m_max", i, &dh) || !num_at(daily, "temperature_2m_min", i, &dl) ||
            !num_at(daily, "weather_code", i, &dc))
            break;
        sf_weather_day_t *d = &out->days[out->day_count++];
        snprintf(d->date, sizeof(d->date), "%.10s", date);
        d->high_f = (float)dh; d->low_f = (float)dl; d->weather_code = (int)dc;
        d->precip_chance = num_at(daily, "precipitation_probability_max", i, &v) ? (int)lround(v) : -1;
        d->weather_code = sf_weather_shown_code(d->weather_code, d->precip_chance,
                                                num_at(daily, "cloud_cover_mean", i, &v) ? (int)lround(v) : -1);
        d->precip_in = num_at(daily, "precipitation_sum", i, &v) ? (float)v : NAN;
        d->gust_mph = num_at(daily, "wind_gusts_10m_max", i, &v) ? (float)v : NAN;
        d->uv_max = num_at(daily, "uv_index_max", i, &v) ? (float)v : NAN;
        clock_of(str_at(daily, "sunrise", i), d->sunrise, sizeof(d->sunrise));
        clock_of(str_at(daily, "sunset", i), d->sunset, sizeof(d->sunset));
        d->valid = true;
    }
    out->valid = true;
    return true;
}
