#include "skyframe_forecast.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    /* Weekdays and labels. */
    assert(sf_wx_weekday("2026-12-06") == 0);   /* a Sunday */
    assert(sf_wx_weekday("2026-12-07") == 1);
    assert(sf_wx_weekday("2028-02-29") == 2);
    assert(sf_wx_weekday("2027-01-01") == 5);
    assert(sf_wx_weekday("2026-13-01") == -1 && sf_wx_weekday("junk") == -1 && sf_wx_weekday(NULL) == -1);
    assert(!strcmp(sf_wx_day_label("2026-12-06", "2026-12-06", 0), "Today"));
    assert(!strcmp(sf_wx_day_label("2026-12-07", "2026-12-06", 1), "Mon"));
    assert(!strcmp(sf_wx_day_label("2026-12-12", "2026-12-06T14", 6), "Sat"));
    assert(!strcmp(sf_wx_day_label("2026-12-06", "2026-12-07", 0), "Sun"));   /* yesterday's data: not "Today" */
    assert(!strcmp(sf_wx_day_label("2026-12-07", "2026-12-07T01", 1), "Today"));
    assert(!strcmp(sf_wx_day_label("2026-12-06", NULL, 0), "Today"));          /* clock unknown */
    assert(!strcmp(sf_wx_day_label("x", "", 3), "--"));
    /* Old data: what's still ahead. */
    const char *hours[4] = {"2026-12-06T21:00", "2026-12-06T22:00", "2026-12-06T23:00", "2026-12-07T00:00"};
    assert(sf_wx_first_hour(hours, 4, "2026-12-06T20") == 0);
    assert(sf_wx_first_hour(hours, 4, "2026-12-06T22:30") == 2);   /* 22:00 is the current hour */
    assert(sf_wx_first_hour(hours, 4, "2026-12-07T08") == 4);      /* all past */
    assert(sf_wx_first_hour(hours, 4, NULL) == 0 && sf_wx_first_hour(hours, 4, "") == 0);
    const char *days[3] = {"2026-12-06", "2026-12-07", "2026-12-08"};
    assert(sf_wx_first_day(days, 3, "2026-12-06T23") == 0 && sf_wx_first_day(days, 3, "2026-12-07T00") == 1);
    assert(sf_wx_first_day(days, 3, "2027-01-01") == 3 && sf_wx_first_day(days, 3, NULL) == 0);

    /* Hours. */
    char b[16];
    sf_wx_hour_label("00:00", b, sizeof(b)); assert(!strcmp(b, "12 AM"));
    sf_wx_hour_label("12", b, sizeof(b)); assert(!strcmp(b, "12 PM"));
    sf_wx_hour_label("23:00", b, sizeof(b)); assert(!strcmp(b, "11 PM"));
    sf_wx_hour_label("7:00", b, sizeof(b)); assert(!strcmp(b, "7 AM"));
    sf_wx_hour_label("25:00", b, sizeof(b)); assert(!b[0]);
    sf_wx_hour_label(NULL, b, sizeof(b)); assert(!b[0]);
    sf_wx_hour_label("2026-12-06T14:00", b, sizeof(b)); assert(!strcmp(b, "2 PM"));

    /* Bars on the week's scale. */
    int x, w;
    sf_wx_bar(30, 50, 30, 70, 100, 8, &x, &w); assert(x == 0 && w == 50);
    sf_wx_bar(50, 70, 30, 70, 100, 8, &x, &w); assert(x == 50 && w == 50);
    sf_wx_bar(40, 40, 30, 70, 100, 8, &x, &w); assert(w == 8 && x >= 0 && x + w <= 100);   /* one degree: still visible */
    sf_wx_bar(70, 70, 30, 70, 100, 8, &x, &w); assert(w == 8 && x + w == 100);             /* at the end: inside */
    sf_wx_bar(30, 30, 30, 70, 100, 8, &x, &w); assert(w == 8 && x == 0);
    sf_wx_bar(60, 40, 30, 70, 100, 8, &x, &w); assert(x == 25 && w == 50);                 /* swapped */
    sf_wx_bar(10, 90, 30, 70, 100, 8, &x, &w); assert(x == 0 && w == 100);                 /* clamped */
    sf_wx_bar(50, 50, 50, 50, 100, 8, &x, &w); assert(w == 8 && x == 46);                  /* flat week */
    sf_wx_bar(NAN, 50, 30, 70, 100, 8, &x, &w); assert(w == 8);

    /* UV and daylight. */
    assert(!strcmp(sf_wx_uv_word(1.2f), "Low") && !strcmp(sf_wx_uv_word(3), "Moderate") &&
           !strcmp(sf_wx_uv_word(6), "High") && !strcmp(sf_wx_uv_word(9), "Very high") &&
           !strcmp(sf_wx_uv_word(11), "Extreme") && !strcmp(sf_wx_uv_word(-1), ""));
    assert(sf_wx_daylight_minutes("07:12", "16:46") == 574);
    assert(sf_wx_daylight_minutes("", "16:46") == -1 && sf_wx_daylight_minutes("18:00", "06:00") == -1);
    /* Snow or rain. */
    assert(sf_wx_is_snow(71) && sf_wx_is_snow(75) && sf_wx_is_snow(77) && sf_wx_is_snow(85) && sf_wx_is_snow(86));
    assert(!sf_wx_is_snow(61) && !sf_wx_is_snow(66) && !sf_wx_is_snow(80) && !sf_wx_is_snow(3) && !sf_wx_is_snow(-1));
    assert(sf_wx_snow_today(73, 3) && sf_wx_snow_today(3, 85) && sf_wx_snow_today(73, -1));
    assert(!sf_wx_snow_today(61, 63) && !sf_wx_snow_today(-1, -1) && !sf_wx_snow_today(66, 67));
    puts("forecast helper tests passed");
    return 0;
}
