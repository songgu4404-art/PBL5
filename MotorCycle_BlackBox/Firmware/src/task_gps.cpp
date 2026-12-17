#include "config.h"
#include "gps.h"
#include "shared.h"
#include "tasks.h"
#include <esp_timer.h>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <cctype>

namespace {
int pair(const char *s) { return (s[0]-'0')*10+s[1]-'0'; }
int digit(int c) {
    if (c>='0' && c<='9') return c-'0';
    if (c>='A' && c<='F') return c-'A'+10;
    if (c>='a' && c<='f') return c-'a'+10;
    return -1;
}
double coordinate(const char *number, char hemisphere,bool latitude) {
    char *end=nullptr;
    const double raw=strtod(number,&end);
    if (end==number || *end || !std::isfinite(raw) || raw<0 || raw>18000) return NAN;
    const int degrees=int(raw/100);
    const double minutes=raw-degrees*100;
    if (minutes>=60 || degrees+minutes/60>(latitude?90:180)) return NAN;
    if (hemisphere==(latitude?'N':'E')) return degrees+minutes/60;
    if (hemisphere==(latitude?'S':'W')) return -degrees-minutes/60;
    return NAN;
}

bool parseRmc(char *line,Fix &f) {
    if (line[0]!='$' || strlen(line)<10 || strncmp(line+3,"RMC,",4)!=0) return false;
    char *checksum=strchr(line,'*');
    if (!checksum || strlen(checksum)!=3 || digit(checksum[1])<0 || digit(checksum[2])<0) return false;
    uint8_t actual=0;
    for (char *p=line+1;p<checksum;++p) actual^=uint8_t(*p);
    if (actual!=16*digit(checksum[1])+digit(checksum[2])) return false;
    *checksum=0;
    char *field[14];
    if (csvFields(line,field,14)<10) return false;
    f={};
    f.us=esp_timer_get_time();
    f.epoch=gpsEpoch(field[9],field[1]);
    if (strcmp(field[2],"A")==0) {
        f.lat=coordinate(field[3],field[4][0],true);
        f.lon=coordinate(field[5],field[6][0],false);
        f.kph=atof(field[7])*1.852;
        f.valid=std::isfinite(f.lat) && std::isfinite(f.lon) && f.kph>=0;
    }
    return true;
}
}

int64_t gpsEpoch(const char *date,const char *time) {
    if (strlen(date)!=6 || strlen(time)<6) return 0;
    for (int i=0;i<6;++i) if (!isdigit((unsigned char)date[i]) || !isdigit((unsigned char)time[i])) return 0;
    const int year=2000+pair(date+4), month=pair(date+2), day=pair(date);
    const int hour=pair(time), minute=pair(time+2), sec=pair(time+4);
    if (month<1 || month>12 || day<1 || hour>23 || minute>59 || sec>60) return 0;
    const auto leap=[](int y){ return y%4==0 && (y%100!=0 || y%400==0); };
    const int middle[]={31,28+int(leap(year)),31,30,31,30,31,31,30,31,30,31};
    if (day>middle[month-1]) return 0;
    int days=day-1;
    for (int y=1970;y<year;++y) days+=365+leap(y);
    for (int m=1;m<month;++m) days+=middle[m-1];
    return int64_t(days)*86400+hour*3600+minute*60+sec;
}
unsigned csvFields(char *line,char **fields,unsigned capacity) {
    if (!capacity) return 0;
    unsigned count=1;
    fields[0]=line;
    for (auto p=line;*p && count<capacity;++p) {
        if (*p==',') { *p=0; fields[count++]=p+1; }
    }
    return count;
}

void TaskGPS(void *) {
    if (GPS_RX_PIN<0) {
        Serial.println("GPS UART not configured");
        vTaskDelete(nullptr);
        return;
    }
    Serial2.begin(GPS_BAUD,SERIAL_8N1,GPS_RX_PIN,-1);
    char line[128]{};
    size_t length=0;
    uint32_t lastPublish=millis()-GPS_PERIOD_MS;
    Fix latest{};
    bool pending=false;
    for (;;) {
        while (Serial2.available()) {
            const int c=Serial2.read();
            if (c=='$') length=0;
            if (c=='\r') continue;
            if (c=='\n') {
                line[length]=0;
                if (parseRmc(line,latest)) pending=true;
                length=0;
            } else if (length<sizeof line-1) {
                line[length++]=char(c);
            }
        }
        const uint32_t now=millis();
        if (pending && elapsed(now,lastPublish,GPS_PERIOD_MS)) {
            publishFix(latest);
            pending=false;
            lastPublish=now;
        }
        vTaskDelay(1);
    }
}
