#include "skyframe_urls.h"
#include <assert.h>
#include <math.h>
#include <string.h>
#include <stdio.h>
int main(void){
 char b[1024];
 assert(sf_aircraft_url(b,sizeof(b),39.1,-76.6,10.0));
 assert(strstr(b,"/dist/9")!=NULL);   /* 8.7 nm, rounded up: adsb.fi drops fractions */
 { const char *e;   /* the URL ends with the distance */
   assert(sf_aircraft_url(b,sizeof(b),39.1,-76.6,1.0)&&(e=strstr(b,"/dist/"))&&!strcmp(e,"/dist/1")); }   /* 0.87 nm: not 0 */
 assert(sf_aircraft_url(b,sizeof(b),39.1,-76.6,5.0)&&strstr(b,"/dist/5")!=NULL);   /* 4.3 nm */
 assert(sf_aircraft_url(b,sizeof(b),39.1,-76.6,1.150779448*3)&&strstr(b,"/dist/3")!=NULL);   /* exactly 3 */
 assert(strstr(b,"/lat/39.10000/lon/-76.60000/")!=NULL);
 /* The backup (adsb.lol): the same request, the same rounding. */
 assert(sf_aircraft_backup_url(b,sizeof(b),39.1,-76.6,10.0));
 assert(!strcmp(b,"https://api.adsb.lol/v2/lat/39.10000/lon/-76.60000/dist/9"));
 assert(!sf_aircraft_backup_url(b,sizeof(b),100,-76,10)&&!sf_aircraft_backup_url(b,sizeof(b),39,-76,0));
 assert(sf_weather_url(b,sizeof(b),39.1,-76.6));
 assert(strstr(b,"temperature_unit=fahrenheit")!=NULL);
 assert(strstr(b,"timezone=auto")!=NULL&&strstr(b,"forecast_days=7")&&strstr(b,"forecast_hours=25")&&strstr(b,"uv_index_max"));
 assert(strlen(b)<768);   /* skyframe_net's buffer */
 assert(!sf_aircraft_url(b,15,39,-76,10));
 assert(!sf_aircraft_url(b,sizeof(b),100,-76,10));
 assert(!sf_aircraft_url(b,sizeof(b),39,-76,0));
 /* A reply too big to take: ask for half as far, down to the counting radius. */
 assert(sf_aircraft_retry_miles(100,10)==50&&sf_aircraft_retry_miles(50,10)==25&&sf_aircraft_retry_miles(25,10)==12.5f);
 assert(sf_aircraft_retry_miles(12.5f,10)==10);
 assert(sf_aircraft_retry_miles(10,10)==0);               /* already at the floor */
 assert(sf_aircraft_retry_miles(10.2f,10)==0);            /* 10 mi is the same 9 nm request */
 assert(sf_aircraft_retry_miles(1.5f,0)==1&&sf_aircraft_retry_miles(1,1)==0);   /* floor at least 1 */
 assert(sf_aircraft_retry_miles(NAN,10)==0);
 assert(!sf_weather_url(b,sizeof(b),39,200));
 /* Satellite backdrop: 39.15,-76.70, 11.76 mi to each edge (the 10 mi radar's 480 px). */
 assert(sf_satellite_url(b,sizeof(b),39.15,-76.70,10.0*240/204,480));
 assert(strstr(b,"https://basemap.nationalmap.gov/arcgis/rest/services/USGSImageryOnly/MapServer/export?")==b);
 assert(strstr(b,"bbox=-8562620,4718766,-8513790,4767595&")!=NULL);
 assert(strstr(b,"&size=480,480&format=jpg&f=image")!=NULL);
 assert(!sf_satellite_url(b,sizeof(b),85,0,10,480));      /* Mercator breaks down near the poles */
 assert(!sf_satellite_url(b,sizeof(b),39,-76,0,480));
 assert(!sf_satellite_url(b,40,39,-76,10,480));
 puts("PASS: API URLs, miles->nautical miles, bounds and buffer safety");return 0;
}
