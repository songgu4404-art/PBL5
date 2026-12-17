#include "config.h"
#include "shared.h"
#include "tasks.h"
#include <esp_timer.h>

namespace {
void IRAM_ATTR buttonISR() {
    BaseType_t wake=pdFALSE;
    xSemaphoreGiveFromISR(buttonSem,&wake);
    if (wake) portYIELD_FROM_ISR();
}
void bootFault() {
    Serial.println("BOOT ERROR: check IMU, SD and FreeRTOS resources");
    for (;;) {
        setOutputs(false,true,false);
        delay(250);
        setOutputs(false,false,false);
        delay(250);
    }
}
bool start(TaskFunction_t fn, const char *name, uint32_t stack, UBaseType_t priority, BaseType_t core) {
    if (xTaskCreatePinnedToCore(fn,name,stack,nullptr,priority,nullptr,core)==pdPASS) return true;
    Serial.printf("BOOT: cannot create task %s\n",name);
    return false;
}
}

void setup() {
    Serial.begin(115200);
    for (int pin : {GREEN_LED_PIN,RED_LED_PIN,YELLOW_LED_PIN,BUZZER_PIN}) if (pin>=0) pinMode(pin,OUTPUT);
    setOutputs(true,false,false);
    setSdFull(false);
    if (!initShared()) {
        Serial.println("BOOT: cannot allocate queues and locks");
        bootFault();
    }
    pinMode(BTN_PIN,INPUT_PULLUP);
    attachInterrupt(BTN_PIN,buttonISR,FALLING);
    if (!start(TaskIMU,"imu",4096,6,1) || !start(TaskControl,"control",6144,5,0) ||
        !start(TaskSD,"sd",6144,3,0) ||
        ((SMS_ENABLED || GPS_ON_MODEM) && !start(TaskSIM,"sim",6144,2,0)) ||
        !start(TaskAI,"ai",8192,2,1) ||
        (!GPS_ON_MODEM && GPS_RX_PIN>=0 && !start(TaskGPS,"gps",4096,3,0))) bootFault();

    const uint32_t begin=millis();
    constexpr EventBits_t required=IMU_READY|SD_READY;
    for (;;) {
        const auto bits=xEventGroupGetBits(boot);
        if (bits & ERROR_BOOT) bootFault();
        if ((bits & required)==required &&
            (!GPS_ENABLED || (bits & GPS_READY) || elapsed(millis(),begin,GPS_BOOT_MS))) break;
        setOutputs(((millis()/250)&1)==0,false,false);
        delay(25);
    }
    setOutputs(true,false,false);
    xEventGroupSetBits(boot,RUN);
    Serial.println("RUN: IMU logging started");
}

void loop() {
    if (xEventGroupGetBits(boot)&ERROR_BOOT) bootFault();
    Serial.printf("imu_miss=%lu imu_read_err=%lu max_imu_gap_us=%lu log_drop=%lu written=%lu sd_err=%lu max_ai_us=%lu sms_fail=%lu\n",
                  (unsigned long)imuMiss.load(),(unsigned long)imuReadErrors.load(),
                  (unsigned long)maxImuGapUs.load(),(unsigned long)logDrop.load(),
                  (unsigned long)logWritten.load(),(unsigned long)sdErrors.load(),
                  (unsigned long)maxAiUs.load(),(unsigned long)smsFailed.load());
    if (GPS_ENABLED) {
        const Fix fix = gpsSnapshot().current;
        if (fresh(fix, esp_timer_get_time())) {
            Serial.printf("GPS: VALID | Lat: %.6f | Lon: %.6f | %.1f km/h\n"
                          "Google Maps: https://www.google.com/maps/search/?api=1&query=%.6f%%2C%.6f\n",
                          fix.lat, fix.lon, fix.kph, fix.lat, fix.lon);
        } else {
            Serial.println("GPS: Dang cho dinh vi...");
        }
    }
    delay(5000);
}
