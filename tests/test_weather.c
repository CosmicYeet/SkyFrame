#include "skyframe_weather.h"
#include "cJSON.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void near(float a, float b) { assert(fabsf(a - b) < 0.01f); }
static bool parse(const char *json, sf_weather_t *w) {
    cJSON *root = cJSON_Parse(json);
    assert(root);
    bool ok = sf_weather_from_json(root, w);
    cJSON_Delete(root);
    return ok;
}

int main(void) {
    /* A real reply for the made-up point (Dec 6, 10 AM): now, 25 hours, 7 days. */
    FILE *f = fopen("tests/sample_weather.json", "rb");
    assert(f);
    static char buf[8192];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = 0;
    static sf_weather_t w;
    assert(parse(buf, &w) && w.valid);
    near(w.temp_f, 48.8f); near(w.feels_f, 43.8f); near(w.high_f, 58.9f); near(w.low_f, 48.7f);
    assert(w.weather_code == 3 && w.is_day && w.humidity == 85 && w.precip_chance == 94);
    assert(!strcmp(w.sunrise, "07:11") && !strcmp(w.sunset, "16:43"));
    assert(!strcmp(w.observation_time, "2026-12-06T10:00"));   /* the service's local date: a check on the clock */
    /* The hours after now: the current hour is left out, so 24. */
    assert(w.hour_count == 24);
    assert(!strcmp(w.hours[0].time, "2026-12-06T11:00") && !strcmp(w.hours[23].time, "2026-12-07T10:00"));
    near(w.hours[0].temp_f, 49.2f);
    assert(w.hours[0].precip_chance == 2 && w.hours[0].valid);
    /* The weather page's four come from the same hours. */
    assert(w.hourly[0].valid && !strcmp(w.hourly[0].time, "11:00") && w.hourly[3].valid);
    assert(!strcmp(w.hourly[3].time, w.hours[3].time + 11));
    /* A forecast's rain only with a real chance of it: a day's "drizzle" at 7% shows its sky
       (Open-Meteo's code is the worst of the day, however unlikely). */
    assert(sf_weather_shown_code(51, 7, 52) == 2);    /* drizzle, 7%, half cloudy: partly cloudy */
    assert(sf_weather_shown_code(61, 29, 90) == 3);   /* rain, 29%: cloudy */
    assert(sf_weather_shown_code(95, 10, 5) == 0);    /* storms, 10%, clear sky: clear */
    assert(sf_weather_shown_code(73, 5, 20) == 1);    /* snow, 5%: mostly clear */
    assert(sf_weather_shown_code(51, 7, -1) == 3);    /* no cloud figure: cloudy */
    assert(sf_weather_shown_code(61, 30, 90) == 61);  /* 30% and up: rain it is */
    assert(sf_weather_shown_code(65, -1, 10) == 65);  /* chance unknown: as given */
    assert(sf_weather_shown_code(3, 10, 15) == 1);    /* "cloudy" for an hour, 15% on average: mostly clear */
    assert(sf_weather_shown_code(1, 0, 80) == 3 && sf_weather_shown_code(2, 0, -1) == 2);   /* the average; unknown: as given */
    assert(sf_weather_shown_code(45, 5, 0) == 45);    /* fog: as given */
    /* The week. */
    assert(w.day_count == 7);
    assert(!strcmp(w.days[0].date, "2026-12-06") && !strcmp(w.days[1].date, "2026-12-07"));
    assert(w.days[1].weather_code == 65 && w.days[1].precip_chance == 98);
    near(w.days[1].high_f, 61.7f); near(w.days[1].low_f, 34.8f);
    near(w.days[1].precip_in, 0.452f); near(w.days[1].gust_mph, 46.1f); near(w.days[1].uv_max, 2.85f);
    assert(!strcmp(w.days[1].sunrise, "07:12") && !strcmp(w.days[6].sunset, w.days[6].sunset));
    for (int i = 0; i < w.day_count; i++) assert(w.days[i].valid && w.days[i].high_f >= w.days[i].low_f);

    /* Optional parts missing: still valid, with nothing made up. */
    const char *bare = "{\"current\":{\"time\":\"2026-12-06T10:00\",\"temperature_2m\":50,\"weather_code\":0,\"is_day\":0},"
                       "\"daily\":{\"temperature_2m_max\":[60],\"temperature_2m_min\":[40]}}";
    assert(parse(bare, &w) && w.valid && w.hour_count == 0 && w.day_count == 0);
    assert(isnan(w.feels_f) && w.humidity == -1 && w.precip_chance == -1 && !w.sunrise[0] && !w.hourly[0].valid);
    /* A day with a hole ends the week there; an hour without a temperature is skipped. */
    const char *holes = "{\"current\":{\"time\":\"2026-12-06T10:00\",\"temperature_2m\":50,\"weather_code\":0,\"is_day\":1},"
                        "\"daily\":{\"time\":[\"2026-12-06\",\"2026-12-07\",\"2026-12-08\"],\"weather_code\":[0,1,2],"
                        "\"temperature_2m_max\":[60,61,null],\"temperature_2m_min\":[40,41,42]},"
                        "\"hourly\":{\"time\":[\"2026-12-06T10:00\",\"2026-12-06T11:00\",\"2026-12-06T12:00\"],"
                        "\"temperature_2m\":[50,null,52],\"weather_code\":[0,0,0]}}";
    assert(parse(holes, &w) && w.day_count == 2 && isnan(w.days[0].uv_max) && w.days[0].precip_chance == -1);
    assert(w.hour_count == 1 && !strcmp(w.hours[0].time, "2026-12-06T12:00") && w.hours[0].precip_chance == -1);
    /* Without the current weather or today's range: not valid. */
    assert(!parse("{\"daily\":{\"temperature_2m_max\":[60],\"temperature_2m_min\":[40]}}", &w) && !w.valid);
    assert(!parse("{\"current\":{\"temperature_2m\":50,\"weather_code\":0,\"is_day\":1},\"daily\":{}}", &w));
    puts("weather parsing tests passed");
    return 0;
}
