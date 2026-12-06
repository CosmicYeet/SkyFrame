#include "skyframe_forecast.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

int sf_wx_weekday(const char *s) {
    int y, m, d;
    if (!s || sscanf(s, "%4d-%2d-%2d", &y, &m, &d) != 3 || m < 1 || m > 12 || d < 1 || d > 31) return -1;
    static const int t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};   /* Sakamoto's method */
    if (m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}
const char *sf_wx_day_label(const char *iso_date, const char *today, int index) {
    static const char *const names[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    if (today && today[0] ? iso_date && !strncmp(iso_date, today, 10) : index == 0) return "Today";
    int wd = sf_wx_weekday(iso_date);
    return wd < 0 ? "--" : names[wd];
}
int sf_wx_first_hour(const char *const *times, int n, const char *now) {
    int i = 0;
    if (now && now[0])
        while (i < n && (!times[i] || strncmp(times[i], now, 13) <= 0)) i++;   /* this hour and before */
    return i;
}
int sf_wx_first_day(const char *const *dates, int n, const char *now) {
    int i = 0;
    if (now && now[0])
        while (i < n && (!dates[i] || strncmp(dates[i], now, 10) < 0)) i++;
    return i;
}
void sf_wx_hour_label(const char *hhmm, char *out, size_t cap) {
    int h = -1;
    if (!cap) return;
    out[0] = 0;
    const char *t = hhmm ? strchr(hhmm, 'T') : NULL;
    if (t) hhmm = t + 1;
    if (!hhmm || sscanf(hhmm, "%2d", &h) != 1 || h < 0 || h > 23) return;
    snprintf(out, cap, "%d %s", h % 12 ? h % 12 : 12, h >= 12 ? "PM" : "AM");
}
void sf_wx_bar(float low, float high, float week_low, float week_high, int track, int min_w, int *x, int *w) {
    if (track < 1) track = 1;
    if (min_w > track) min_w = track;
    if (min_w < 1) min_w = 1;
    float span = week_high - week_low;
    if (!isfinite(low) || !isfinite(high) || !isfinite(span) || span < 0.5f) { *x = (track - min_w) / 2; *w = min_w; return; }
    if (high < low) { float t = low; low = high; high = t; }
    int a = (int)lroundf((low - week_low) / span * (float)track);
    int b = (int)lroundf((high - week_low) / span * (float)track);
    if (a < 0) a = 0;
    if (b > track) b = track;
    if (b - a < min_w) {   /* widen around the middle, kept inside the track */
        int mid = (a + b) / 2;
        a = mid - min_w / 2;
        if (a < 0) a = 0;
        if (a + min_w > track) a = track - min_w;
        b = a + min_w;
    }
    *x = a; *w = b - a;
}
const char *sf_wx_uv_word(float uv) {
    if (!isfinite(uv) || uv < 0) return "";
    if (uv < 2.5f) return "Low";
    if (uv < 5.5f) return "Moderate";
    if (uv < 7.5f) return "High";
    if (uv < 10.5f) return "Very high";
    return "Extreme";
}
bool sf_wx_is_snow(int code) { return (code >= 71 && code <= 77) || code == 85 || code == 86; }
bool sf_wx_snow_today(int now_code, int today_code) { return sf_wx_is_snow(now_code) || sf_wx_is_snow(today_code); }
int sf_wx_daylight_minutes(const char *rise, const char *set) {
    int h1, m1, h2, m2;
    if (!rise || !set || sscanf(rise, "%d:%d", &h1, &m1) != 2 || sscanf(set, "%d:%d", &h2, &m2) != 2) return -1;
    if (h1 < 0 || h1 > 23 || h2 < 0 || h2 > 23 || m1 < 0 || m1 > 59 || m2 < 0 || m2 > 59) return -1;
    int d = (h2 * 60 + m2) - (h1 * 60 + m1);
    return d >= 0 ? d : -1;
}
