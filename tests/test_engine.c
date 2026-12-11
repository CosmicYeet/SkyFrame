#include "skyframe_engine.h"
#include <assert.h>
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
static void near(float a,float b,float tol){assert(fabsf(a-b)<=tol);}
int main(void){
 FILE *f=fopen("tests/sample_adsb.json","rb");assert(f);char b[4096];size_t n=fread(b,1,sizeof(b),f);fclose(f);
 sf_aircraft_result_t r;
 assert(sf_parse_adsb(b,n,39.15,-76.70,10,&r));   /* a made-up point near BWI */
 assert(r.api_ok&&r.count==2);
 assert(!strcmp(r.planes[0].callsign,"UAL747"));
 near(r.planes[0].distance_miles,6.79f,.12f);
 near(r.planes[0].heading_deg,310.09f,.01f);
 assert(r.planes[0].has_altitude&&r.planes[0].altitude_ft==1775);
 assert(!strcmp(r.planes[1].callsign,"UPS1207"));
 assert(r.planes[1].on_ground&&!r.planes[1].has_altitude);
 near(r.planes[1].heading_deg,165.94f,.01f);
 assert(sf_has_active_traffic(&r,8));
 { sf_aircraft_result_t g=r; g.planes[0]=g.planes[1]; g.count=1;   /* only a plane on the ground */
   assert(!sf_has_active_traffic(&g,10)); }
 assert(sf_parse_adsb("{\"ac\":[]}",9,39,-76,10,&r)&&r.count==0);
 assert(!sf_has_active_traffic(&r,5));
 assert(!sf_parse_adsb("{\"ac\":[",7,39,-76,10,&r));
 assert(!r.api_ok);
 const char *stale="{\"ac\":[{\"lat\":39.1,\"lon\":-76.6,\"seen_pos\":99}]}";
 assert(sf_parse_adsb(stale,strlen(stale),39.1,-76.6,10,&r)&&r.count==0);
 float airport_distance, airport_bearing;
 sf_geo(39.15,-76.70,SF_BWI_LATITUDE,SF_BWI_LONGITUDE,
        &airport_distance,&airport_bearing);
 near(airport_distance,2.62335f,0.005f);
 near(airport_bearing,38.30780f,0.05f);
 assert(airport_distance < SF_DISPLAY_MILES);
 assert(airport_distance < SF_ACTIVATION_MILES); /* marker itself does not trigger scheduler */
 sf_scheduler_t s;sf_schedule_init(&s,0);
 assert(sf_schedule_tick(&s,60000,true,true,false)==SF_SCREEN_RADAR);
 assert(sf_schedule_tick(&s,120000,true,true,false)==SF_SCREEN_WEATHER);
 assert(sf_schedule_tick(&s,150000,true,true,false)==SF_SCREEN_PHOTOS);
 assert(sf_schedule_tick(&s,210000,true,true,false)==SF_SCREEN_RADAR);
 assert(sf_schedule_tick(&s,212000,true,false,false)==SF_SCREEN_RADAR);
 assert(sf_schedule_tick(&s,242000,true,false,false)==SF_SCREEN_WEATHER);
 sf_schedule_init(&s,0);
 assert(sf_schedule_tick(&s,30000,false,false,false)==SF_SCREEN_RADAR); /* outage != clear sky */
 assert(sf_schedule_tick(&s,60000,true,true,true)==SF_SCREEN_RADAR);
 assert(sf_schedule_tick(&s,61000,true,true,false)==SF_SCREEN_RADAR);
 /* Negative pressure altitude: slow means on the ground, fast stays airborne. */
 const char *low="{\"ac\":[{\"hex\":\"a1\",\"lat\":39.1,\"lon\":-76.6,\"alt_baro\":-75,\"gs\":12},"
                 "{\"hex\":\"a2\",\"lat\":39.1,\"lon\":-76.6,\"alt_baro\":-75,\"gs\":140}]}";
 assert(sf_parse_adsb(low,strlen(low),39.1,-76.6,10,&r)&&r.count==2);
 assert(r.planes[0].on_ground!=r.planes[1].on_ground);
 /* TIS-B echoes: a VIP jet placed by receivers (its real address) and again by radar
    (a made-up "~" address) 0.15 miles off at the same height: one plane, the echo dropped.
    A "~" track 3,000 ft below it, and one 3 miles away, are planes of their own. */
 const char *echo="{\"ac\":["
   "{\"hex\":\"ae6962\",\"flight\":\"SAM765\",\"lat\":38.7665,\"lon\":-76.8709,\"alt_baro\":950,\"gs\":133,\"track\":3},"
   "{\"hex\":\"~2ad812\",\"lat\":38.7686,\"lon\":-76.8707,\"alt_baro\":1000,\"gs\":130,\"track\":4},"
   "{\"hex\":\"~2ad813\",\"lat\":38.7690,\"lon\":-76.8700,\"alt_baro\":4000,\"gs\":130,\"track\":4},"
   "{\"hex\":\"~2ad814\",\"lat\":38.8100,\"lon\":-76.8700,\"alt_baro\":1000,\"gs\":130,\"track\":4}]}";
 {
   static sf_plane_t tp[8];
   sf_tally_list_t et={tp,8,0,0};
   assert(sf_parse_adsb_tally(echo,strlen(echo),38.77,-76.87,10,&r,10,&et));
   assert(r.count==3&&et.count==3&&r.ignored==1);
   for(size_t i=0;i<r.count;i++)assert(strcmp(r.planes[i].icao,"~2ad812"));
   for(size_t i=0;i<et.count;i++)assert(strcmp(tp[i].icao,"~2ad812"));
   for(size_t i=1;i<r.count;i++)assert(r.planes[i-1].distance_miles<=r.planes[i].distance_miles);   /* nearest first, still */
 }
 /* A fast jet and its echo a mile behind on the same heading: one plane. Facing the other
    way, or slow, that far apart: two. */
 const char *lag="{\"ac\":["
   "{\"hex\":\"a00001\",\"lat\":39.000,\"lon\":-76.7,\"alt_baro\":30000,\"gs\":450,\"track\":0},"
   "{\"hex\":\"~000001\",\"lat\":38.987,\"lon\":-76.7,\"alt_baro\":30100,\"gs\":440,\"track\":2},"
   "{\"hex\":\"a00002\",\"lat\":39.100,\"lon\":-76.7,\"alt_baro\":20000,\"gs\":450,\"track\":0},"
   "{\"hex\":\"~000002\",\"lat\":39.087,\"lon\":-76.7,\"alt_baro\":20000,\"gs\":440,\"track\":180}]}";
 assert(sf_parse_adsb(lag,strlen(lag),39.05,-76.7,10,&r)&&r.count==3);
 for(size_t i=0;i<r.count;i++)assert(strcmp(r.planes[i].icao,"~000001"));
 /* Without altitudes only a very close match is an echo. */
 const char *noalt="{\"ac\":[{\"hex\":\"a00003\",\"lat\":39.0,\"lon\":-76.7},"
                   "{\"hex\":\"~000003\",\"lat\":39.006,\"lon\":-76.7}]}";   /* 0.41 mi */
 assert(sf_parse_adsb(noalt,strlen(noalt),39.0,-76.7,10,&r)&&r.count==2);
 /* Escaped JSON strings are decoded; accented letters fold to ASCII (an e-acute becomes e). */
 const char *esc="{\"ac\":[{\"hex\":\"a3\",\"lat\":39.1,\"lon\":-76.6,\"flight\":\"AB\\\"C\","
                 "\"ownOp\":\"X\\u0041Y\\u00e9\"}]}";
 assert(sf_parse_adsb(esc,strlen(esc),39.1,-76.6,10,&r)&&r.count==1);
 assert(!strcmp(r.planes[0].callsign,"AB\"C")&&!strcmp(r.planes[0].operator_name,"XAYe"));
 /* The counting list: a fixed radius whatever the radar shows. Planes due north of the
    made-up point at 0.5, 1.5, ... 11.5 miles; radar 1 mile, counting 10 miles, room for 6. */
 {
   char js[2048]; size_t k=(size_t)snprintf(js,sizeof(js),"{\"ac\":[");
   for(int i=0;i<12;i++)
     k+=(size_t)snprintf(js+k,sizeof(js)-k,"%s{\"hex\":\"b%05d\",\"lat\":%.6f,\"lon\":-76.7,\"alt_baro\":3000}",
                         i?",":"",i,39.15+(i+0.5)/69.05);
   k+=(size_t)snprintf(js+k,sizeof(js)-k,"]}");
   sf_plane_t list[6]; sf_tally_list_t t={list,6,0,0};
   assert(sf_parse_adsb_tally(js,k,39.15,-76.70,1,&r,SF_COUNT_MILES,&t));
   assert(r.count==1&&r.planes[0].distance_miles<1&&r.ignored==11);   /* the radar: its own radius */
   assert(t.count==6&&t.dropped==4);                                    /* 10 within 10 miles, 6 fit */
   float far=0; for(size_t i=0;i<t.count;i++) if(t.planes[i].distance_miles>far) far=t.planes[i].distance_miles;
   assert(far<6.f);                                                     /* the nearest were kept */
   sf_plane_t big[SF_COUNT_MAX]; sf_tally_list_t all={big,SF_COUNT_MAX,0,0};
   assert(sf_parse_adsb_tally(js,k,39.15,-76.70,5,&r,SF_COUNT_MILES,&all)&&r.count==5&&all.count==10&&!all.dropped);
   assert(!sf_parse_adsb_tally("{\"ac\":[",7,39,-76,1,&r,SF_COUNT_MILES,&all)&&all.count==0);   /* bad: nothing */
   /* Bad after some planes were read: nothing either. */
   char cut[2048]; memcpy(cut,js,k); memcpy(cut+k-2,"}x]}",4);
   assert(!sf_parse_adsb_tally(cut,k+2,39.15,-76.70,1,&r,SF_COUNT_MILES,&all)&&all.count==0&&!all.dropped);
   /* Farthest first: the nearer ones replace the farther (the 6 nearest stay). */
   k=(size_t)snprintf(js,sizeof(js),"{\"ac\":[");
   for(int i=11;i>=0;i--)
     k+=(size_t)snprintf(js+k,sizeof(js)-k,"%s{\"hex\":\"c%05d\",\"lat\":%.6f,\"lon\":-76.7,\"alt_baro\":3000}",
                         i<11?",":"",i,39.15+(i+0.5)/69.05);
   k+=(size_t)snprintf(js+k,sizeof(js)-k,"]}");
   t.count=0;
   assert(sf_parse_adsb_tally(js,k,39.15,-76.70,1,&r,SF_COUNT_MILES,&t)&&t.count==6&&t.dropped==4);
   for(size_t i=0;i<t.count;i++) assert(t.planes[i].distance_miles<6.f);
   /* On the ground: on the radar, not counted. */
   const char *parked="{\"ac\":[{\"hex\":\"d1\",\"lat\":39.16,\"lon\":-76.7,\"alt_baro\":\"ground\"},"
                      "{\"hex\":\"d2\",\"lat\":39.16,\"lon\":-76.7,\"alt_baro\":2000}]}";
   assert(sf_parse_adsb_tally(parked,strlen(parked),39.15,-76.70,5,&r,SF_COUNT_MILES,&all)&&r.count==2&&all.count==1);
   assert(!strcmp(all.planes[0].icao,"d2"));
 }
 /* Closing a plane's details restarts the quiet window (no instant jump to weather). */
 sf_schedule_init(&s,0);
 assert(sf_schedule_tick(&s,1000,true,false,false)==SF_SCREEN_RADAR);
 assert(sf_schedule_tick(&s,20000,true,false,true)==SF_SCREEN_RADAR);
 assert(sf_schedule_tick(&s,40000,true,false,false)==SF_SCREEN_RADAR);
 assert(sf_schedule_tick(&s,69000,true,false,false)==SF_SCREEN_RADAR);
 assert(sf_schedule_tick(&s,70000,true,false,false)==SF_SCREEN_WEATHER);
 /* Optional screens: verse after weather, birthday after photos; 0 skips them. */
 sf_schedule_init(&s,0);
 sf_schedule_set_optional(&s,20,15);
 assert(sf_schedule_tick(&s,120000,true,true,false)==SF_SCREEN_WEATHER);
 assert(sf_schedule_tick(&s,150000,true,true,false)==SF_SCREEN_VERSE);
 assert(sf_schedule_tick(&s,170000,true,true,false)==SF_SCREEN_PHOTOS);
 assert(sf_schedule_tick(&s,230000,true,true,false)==SF_SCREEN_BIRTHDAY);
 sf_schedule_set_optional(&s,20,0);   /* birthday dismissed while showing: leave at once */
 assert(sf_schedule_tick(&s,231000,true,true,false)==SF_SCREEN_RADAR);
 assert(sf_schedule_next(&s,SF_SCREEN_PHOTOS)==SF_SCREEN_RADAR);
 /* ASCII folding for the display fonts. */
 char folded[32];
 sf_ascii_fold("Z\xC3\xBCrich S\xC3\xA3o Jos\xC3\xA9",folded,sizeof(folded));assert(!strcmp(folded,"Zurich Sao Jose"));
 sf_ascii_fold("\xE2\x80\x9CHi\xE2\x80\x9D \xE2\x80\x94 \xE2\x9C\x88ok",folded,sizeof(folded));assert(!strcmp(folded,"\"Hi\" - ok"));
 /* Birthday file lines. */
 sf_birthday_t bd;
 assert(sf_birthday_parse_line("  Alex, 1960-01-15, alex.jpg, owner ",&bd));
 assert(!strcmp(bd.name,"Alex")&&bd.year==1960&&bd.month==1&&bd.day==15&&!strcmp(bd.photo,"alex.jpg")&&bd.owner);
 assert(sf_birthday_age(&bd,2026)==66&&!strcmp(sf_ordinal_suffix(66),"th"));
 assert(sf_birthday_is_today(&bd,2026,1,15)&&!sf_birthday_is_today(&bd,2026,1,16));
 assert(sf_birthday_parse_line("Sam, 03-02",&bd)&&bd.year==0&&sf_birthday_age(&bd,2026)==-1&&!bd.owner&&!bd.photo[0]);
 assert(sf_birthday_parse_line("Leap, 2004-02-29",&bd)&&sf_birthday_is_today(&bd,2026,2,28)&&sf_birthday_is_today(&bd,2028,2,29));
 assert(!sf_birthday_parse_line("# comment",&bd)&&!sf_birthday_parse_line("",&bd));
 char msg[64];
 assert(sf_birthday_parse_message("  Message:  We love you, Alex! ",msg,sizeof(msg))&&!strcmp(msg,"We love you, Alex!"));
 assert(!sf_birthday_parse_message("Alex, 1960-01-15",msg,sizeof(msg))&&!sf_birthday_parse_line("message: hi",&bd));
 assert(!sf_birthday_parse_line("Bad, 2026-02-30",&bd)&&!sf_birthday_parse_line("Bad, 1999-13-01",&bd));
 assert(!sf_birthday_parse_line("Path, 1990-01-01, ../x.jpg",&bd)||!bd.photo[0]);
 assert(!strcmp(sf_ordinal_suffix(1),"st")&&!strcmp(sf_ordinal_suffix(22),"nd")&&!strcmp(sf_ordinal_suffix(13),"th")&&!strcmp(sf_ordinal_suffix(111),"th"));
 /* Quiet window restarts after an outage instead of counting time with no data. */
 sf_schedule_init(&s,0);
 assert(sf_schedule_tick(&s,1000,true,false,false)==SF_SCREEN_RADAR);
 assert(sf_schedule_tick(&s,20000,false,false,false)==SF_SCREEN_RADAR);
 assert(sf_schedule_tick(&s,32000,true,false,false)==SF_SCREEN_RADAR);
 assert(sf_schedule_tick(&s,61000,true,false,false)==SF_SCREEN_RADAR);
 assert(sf_schedule_tick(&s,62000,true,false,false)==SF_SCREEN_WEATHER);
 /* The lifetime log: not in the rotation; once after Today's sky when due, or on request. */
 sf_schedule_init(&s,0);
 sf_schedule_set_today(&s,20);
 assert(sf_schedule_next(&s,SF_SCREEN_TODAY)==SF_SCREEN_PHOTOS);
 sf_schedule_lifetime_due(&s);
 assert(sf_schedule_next(&s,SF_SCREEN_TODAY)==SF_SCREEN_LIFETIME);
 assert(sf_schedule_tick(&s,120000,true,true,false)==SF_SCREEN_WEATHER);
 assert(sf_schedule_tick(&s,150000,true,true,false)==SF_SCREEN_TODAY);
 assert(sf_schedule_tick(&s,170000,true,true,false)==SF_SCREEN_LIFETIME);
 assert(!s.lifetime_due);
 assert(sf_schedule_tick(&s,209000,true,true,false)==SF_SCREEN_LIFETIME);   /* 40 s */
 assert(sf_schedule_tick(&s,210000,true,true,false)==SF_SCREEN_PHOTOS);
 assert(sf_schedule_tick(&s,270000,true,true,false)==SF_SCREEN_RADAR);
 assert(sf_schedule_tick(&s,390000,true,true,false)==SF_SCREEN_WEATHER);
 assert(sf_schedule_tick(&s,420000,true,true,false)==SF_SCREEN_TODAY);
 assert(sf_schedule_tick(&s,440000,true,true,false)==SF_SCREEN_PHOTOS);   /* shown once */
 sf_schedule_set_today(&s,0);   /* without Today's sky: after the weather */
 sf_schedule_lifetime_due(&s);
 assert(sf_schedule_next(&s,SF_SCREEN_WEATHER)==SF_SCREEN_LIFETIME);
 sf_schedule_jump(&s,SF_SCREEN_LIFETIME,500000);   /* on request: no longer due */
 assert(!s.lifetime_due && sf_schedule_next(&s,SF_SCREEN_LIFETIME)==SF_SCREEN_PHOTOS);
 puts("PASS: ADS-B parsing, BWI landmark position, heading, filtering, scheduler");return 0;
}