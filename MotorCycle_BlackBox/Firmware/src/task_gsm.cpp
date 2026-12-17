#include "config.h"
#include "gps.h"
#include "shared.h"
#include "tasks.h"
#include <esp_timer.h>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace {
enum class Reply { Ok, Error, Timeout };
enum class Delivery { Sent, Retry, Uncertain };

Reply response(uint32_t limit,bool prompt=false,char *fixLine=nullptr,bool expectedCmgs=false) {
    char line[192]{};
    size_t used=0;
    bool gotCmgs=false;
    const uint32_t start=millis();
    for (;;) {
        while (Serial1.available()) {
            int c=Serial1.read();
            if (prompt && c=='>') return Reply::Ok;
            if (c=='\r') continue;
            if (c=='\n') {
                line[used]=0;
                if (fixLine && strncmp(line,"+QGPSLOC: ",10)==0) snprintf(fixLine,192,"%s",line+10);
                if (strncmp(line,"+CMGS:",6)==0) gotCmgs=true;
                if (!prompt && strcmp(line,"OK")==0 && (!expectedCmgs || gotCmgs)) return Reply::Ok;
                if (strstr(line,"ERROR")) return Reply::Error;
                used=0;
            } else if (used<sizeof line-1) {
                line[used++]=char(c);
            }
        }
        if (elapsed(millis(),start,limit)) return Reply::Timeout;
        vTaskDelay(1);
    }
}
Reply command(const char *s,uint32_t limit=1500,char *fix=nullptr) {
    Serial1.println(s);
    const Reply result=response(limit,false,fix);
    if (result!=Reply::Ok && !fix)
        Serial.printf("Modem: %s -> %s\n",s,result==Reply::Timeout ? "timeout" : "ERROR");
    return result;
}

bool configure() {
    return command("AT")==Reply::Ok && command("ATE0")==Reply::Ok && command("AT+CMGF=1")==Reply::Ok &&
           command("AT+CSCS=\"GSM\"")==Reply::Ok;
}

void modemFix() {
    Fix fix{};
    char responseLine[192]="";
    if (command("AT+QGPSLOC=2",850,responseLine)==Reply::Ok && *responseLine) {
        char *fields[12];
        if (csvFields(responseLine,fields,12)>=11) {
            char *endLat=nullptr,*endLon=nullptr;
            fix.lat=strtod(fields[1],&endLat);
            fix.lon=strtod(fields[2],&endLon);
            fix.kph=atof(fields[7]);
            fix.epoch=gpsEpoch(fields[9],fields[0]);
            fix.valid=endLat!=fields[1] && *endLat==0 && endLon!=fields[2] && *endLon==0 &&
                      fabs(fix.lat)<=90 && fabs(fix.lon)<=180 && fix.kph>=0 && atoi(fields[5])>=2;
        }
    }
    fix.us=esp_timer_get_time();
    static int lastValid=-1;
    if (lastValid!=int(fix.valid)) {
        Serial.println(fix.valid ? "GNSS: valid position" : "GNSS: no valid position");
        lastValid=int(fix.valid);
    }
    publishFix(fix);
}

bool hasNumber() {
    const char *p=SMS_NUMBER;
    if (*p=='+') ++p;
    size_t n=0;
    for (;*p;++p,++n) if (*p<'0'||*p>'9') return false;
    return n>=7 && n<=15;
}

Delivery send(const Sms &sms) {
    if (!hasNumber() || strlen(sms.text)>160) return Delivery::Uncertain;
    Serial1.printf("AT+CMGS=\"%s\"\r",SMS_NUMBER);
    if (response(4000,true)!=Reply::Ok) {
        Serial1.write(uint8_t(27));
        response(350);
        return Delivery::Retry;
    }
    Serial1.print(sms.text);
    Serial1.write(uint8_t(26));
    const auto result=response(60000,false,nullptr,true);
    if (result==Reply::Ok) return Delivery::Sent;
    // A timeout after Ctrl-Z leaves delivery unknown and retrying can duplicate a message.
    return result==Reply::Error ? Delivery::Retry : Delivery::Uncertain;
}
}

void TaskSIM(void *) {
    Serial1.begin(GSM_BAUD,SERIAL_8N1,GSM_RX_PIN,GSM_TX_PIN);
    while (!configure()) {
        Serial.println("Waiting for modem AT/SMS mode");
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    if (SMS_ENABLED && !hasNumber()) Serial.println("Invalid SMS destination");
    Serial.println("Modem: AT/SMS ready");
    if (GPS_ON_MODEM && command("AT+QGPS=1")==Reply::Ok) Serial.println("GNSS: start OK");
    uint32_t gpsTick=millis()-GPS_PERIOD_MS;
    for (;;) {
        if (GPS_ON_MODEM && elapsed(millis(),gpsTick,GPS_PERIOD_MS)) {
            gpsTick=millis();
            modemFix();
        }
        Sms sms{};
        if (xQueueReceive(qSms,&sms,pdMS_TO_TICKS(100))!=pdTRUE) continue;
        Delivery result=Delivery::Retry;
        for (int attempt=0;attempt<3 && result==Delivery::Retry;++attempt) {
            if (attempt) {
                if (GPS_ON_MODEM) modemFix();
                vTaskDelay(pdMS_TO_TICKS(1000));
            }
            result=send(sms);
        }
        const SmsResult report{sms.incident,sms.kind,result==Delivery::Sent};
        xQueueSend(qSmsResult,&report,0);
    }
}
