#pragma once
/* Small helpers for the forecast page (weather screen, swipe up). Pure logic, host-tested. */
#include <stdbool.h>
#include <stddef.h>

/* "2026-12-07" -> 0 (Sunday) .. 6; -1 on bad input. */
int sf_wx_weekday(const char *iso_date);
/* The day's label: "Today" when it is `today` ("YYYY-MM-DD"), else "Mon", "Tue", ...
   (`today` NULL or empty: the clock isn't known; the first day, `index` 0, is "Today"). */
const char *sf_wx_day_label(const char *iso_date, const char *today, int index);
/* What is still ahead at local time `now` ("YYYY-MM-DDTHH", or longer): the first of `n`
   hours ("YYYY-MM-DDTHH:MM") after the current one, and the first of `n` days
   ("YYYY-MM-DD") that isn't over. `now` NULL or empty: 0 (all of them). */
int sf_wx_first_hour(const char *const *times, int n, const char *now);
int sf_wx_first_day(const char *const *dates, int n, const char *now);
/* "14", "14:00" or "2026-12-06T14:00" -> "2 PM"; "" on bad input. */
void sf_wx_hour_label(const char *hhmm, char *out, size_t cap);
/* A day's low-high bar on the week's scale: x offset and width in a track `track` px wide,
   at least `min_w` wide (and still inside the track). */
void sf_wx_bar(float low, float high, float week_low, float week_high, int track, int min_w, int *x, int *w);
/* UV index in words: "Low", "Moderate", "High", "Very high", "Extreme"; "" when unknown (< 0). */
const char *sf_wx_uv_word(float uv);
/* WMO weather code is snow: snowfall, snow grains, snow showers (71-77, 85, 86). */
bool sf_wx_is_snow(int code);
/* The weather page's precipitation chip says SNOW: it is snowing now, or today's weather is
   snow (`today_code` -1 when unknown). Freezing rain and drizzle stay RAIN. */
bool sf_wx_snow_today(int now_code, int today_code);
/* Minutes from sunrise to sunset ("07:12", "16:46"); -1 on bad input. */
int sf_wx_daylight_minutes(const char *sunrise, const char *sunset);
