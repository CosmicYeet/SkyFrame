/* Weather from Open-Meteo: now, the next hours and the week. The parser is portable and
   host-tested (tests/test_weather.c); skyframe_net fetches it. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
struct cJSON;   /* cJSON.h: only the parser needs it */

#define SF_WEATHER_HOURS 4       /* the weather page's row of hours */
#define SF_FORECAST_HOURS 24     /* the forecast page (swipe up) */
#define SF_FORECAST_DAYS 7       /* today and the next six days */

typedef struct {
    char time[17];               /* local "YYYY-MM-DDTHH:MM" (the date: old data can be told apart) */
    float temp_f;
    int weather_code;
    int precip_chance;           /* %, -1 when unavailable */
    bool is_day;
    bool valid;
} sf_weather_hour_t;

typedef struct {
    char date[11];               /* local "YYYY-MM-DD" */
    float high_f, low_f;
    int weather_code;
    int precip_chance;           /* %, -1 when unavailable */
    float precip_in;             /* rain and melted snow, inches; NAN when unavailable */
    float gust_mph;              /* strongest gust; NAN when unavailable */
    float uv_max;                /* NAN when unavailable */
    char sunrise[6], sunset[6];  /* local "HH:MM", empty when unavailable */
    bool valid;
} sf_weather_day_t;

typedef struct {
    float temp_f;
    float feels_f;           /* NAN when unavailable */
    float high_f;
    float low_f;
    int weather_code;
    bool is_day;
    int humidity;            /* %, -1 when unavailable */
    float wind_mph;          /* NAN when unavailable */
    float wind_dir_deg;      /* direction the wind comes FROM; NAN when unavailable */
    int precip_chance;       /* today's max %, -1 when unavailable */
    char sunrise[6], sunset[6];   /* local "HH:MM", empty when unavailable */
    char observation_time[40];
    int utc_offset_s;        /* local time = UTC + this (follows daylight saving) */
    bool has_utc_offset;
    bool valid;
    struct { char time[12]; float temp_f; int weather_code; int precip_chance; bool is_day; bool valid; } hourly[SF_WEATHER_HOURS];
    sf_weather_hour_t hours[SF_FORECAST_HOURS];   /* the hours after now */
    int hour_count;
    sf_weather_day_t days[SF_FORECAST_DAYS];      /* days[0] is today */
    int day_count;
} sf_weather_t;

/* Fills `out` from Open-Meteo's reply. False (out->valid false) without the current weather
   and today's range; the hours and days are optional, and a missing field is never made up. */
bool sf_weather_from_json(const struct cJSON *root, sf_weather_t *out);
