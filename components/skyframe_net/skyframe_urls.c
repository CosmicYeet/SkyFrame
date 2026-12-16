#include "skyframe_urls.h"
#include <math.h>
#include <stdio.h>
static bool valid(double lat,double lon){return isfinite(lat)&&isfinite(lon)&&fabs(lat)<=90&&fabs(lon)<=180;}
static bool aircraft_url(char *out,size_t cap,const char *base,double lat,double lon,double miles){
 if(!out||cap==0||!valid(lat,lon)||!isfinite(miles)||miles<1||miles>100)return false;
 /* Both take nautical miles in the dist path, and only whole ones: the fraction is
    dropped (0.9 returns nothing at all, 8.7 means 8). So round up; the parser then keeps
    exactly the radius asked for. */
 int nautical=(int)ceil(miles/1.150779448-1e-9);
 int n=snprintf(out,cap,"%s/lat/%.5f/lon/%.5f/dist/%d",base,lat,lon,nautical);
 return n>=0&&(size_t)n<cap;
}
bool sf_aircraft_url(char *out,size_t cap,double lat,double lon,double miles){
 return aircraft_url(out,cap,"https://opendata.adsb.fi/api/v3",lat,lon,miles);
}
bool sf_aircraft_backup_url(char *out,size_t cap,double lat,double lon,double miles){
 return aircraft_url(out,cap,"https://api.adsb.lol/v2",lat,lon,miles);
}
float sf_aircraft_retry_miles(float miles,float floor_miles){
 if(!isfinite(miles))return 0;
 if(!isfinite(floor_miles)||floor_miles<1)floor_miles=1;
 float next=miles/2;
 if(next<floor_miles)next=floor_miles;
 /* The same request again (whole nautical miles): nothing smaller. */
 return ceilf(next/1.150779448f-1e-6f)<ceilf(miles/1.150779448f-1e-6f)?next:0;
}
bool sf_satellite_url(char *out,size_t cap,double lat,double lon,double half_miles,int size){
 if(!out||cap==0||!valid(lat,lon)||fabs(lat)>80||!isfinite(half_miles)||half_miles<0.5||half_miles>200||
    size<16||size>2048)return false;
 const double R=6378137.0,PI=3.14159265358979323846;   /* Web Mercator (EPSG:3857) */
 double x=R*lon*PI/180, y=R*log(tan(PI/4+lat*PI/360));
 double h=half_miles*1609.344/cos(lat*PI/180);          /* Mercator stretches by 1/cos(lat) */
 int n=snprintf(out,cap,"https://basemap.nationalmap.gov/arcgis/rest/services/USGSImageryOnly/MapServer/export"
   "?bbox=%.0f,%.0f,%.0f,%.0f&bboxSR=3857&imageSR=3857&size=%d,%d&format=jpg&f=image",x-h,y-h,x+h,y+h,size,size);
 return n>=0&&(size_t)n<cap;
}
bool sf_weather_url(char *out,size_t cap,double lat,double lon){
 if(!out||cap==0||!valid(lat,lon))return false;
 int n=snprintf(out,cap,"https://api.open-meteo.com/v1/forecast?latitude=%.5f&longitude=%.5f"
   "&current=temperature_2m,apparent_temperature,relative_humidity_2m,wind_speed_10m,wind_direction_10m,weather_code,is_day"
   "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,precipitation_sum,"
   "wind_gusts_10m_max,uv_index_max,sunrise,sunset,cloud_cover_mean"
   "&hourly=temperature_2m,weather_code,is_day,precipitation_probability,cloud_cover"
   /* forecast_hours counts from the current hour: it and the 24 after it */
   "&temperature_unit=fahrenheit&wind_speed_unit=mph&precipitation_unit=inch&timezone=auto"
   "&forecast_days=7&forecast_hours=25",lat,lon);
 return n>=0&&(size_t)n<cap;
}
