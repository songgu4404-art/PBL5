#include <SD.h>
#include <SPI.h>
#include "config.h"
#include "shared.h"
#include "tasks.h"

namespace {
char buffer[SD_BUFFER_BYTES];
size_t used=0;
uint32_t pending=0;
File file;
uint64_t bytesLeft=UINT64_MAX;
bool sdFull=false;
void updateFull(bool full) {
    if (full!=sdFull) { sdFull=full; setSdFull(full); }
}
// Free space is measured once per (re)mount; afterwards it is tracked from the bytes written.
void measureFree() {
    const uint64_t total=SD.totalBytes(), usedBytes=SD.usedBytes();
    bytesLeft=total ? (total>usedBytes ? total-usedBytes : 0) : UINT64_MAX;
    updateFull(bytesLeft<=SD_FULL_MARGIN_BYTES);
}
bool flushBlock() {
    if (!used) return true;
    const size_t n=file.write(reinterpret_cast<const uint8_t *>(buffer),used);
    if (n!=used) {
        // The last CSV row may be partial. Start a new file before recording again.
        Serial.printf("SD: short write (%u/%u bytes)\n",unsigned(n),unsigned(used));
        ++sdErrors;
        logDrop+=pending;
        file.close();
    } else {
        logWritten+=pending;
        bytesLeft=bytesLeft>used ? bytesLeft-used : 0;
        updateFull(bytesLeft<=SD_FULL_MARGIN_BYTES);
    }
    pending=0;
    used=0;
    return bool(file);
}

bool openLog() {
    constexpr char header[]="t_us,utc_epoch,seq,ax,ay,az,gx,gy,gz,lat,lon,gps_valid,gps_fix_us,fall_lock,event,incident\n";
    char path[24];
    for (unsigned i=1;i<100000;++i) {
        snprintf(path,sizeof path,"/log_%05u.csv",i);
        if (SD.exists(path)) continue;
        file=SD.open(path,FILE_WRITE);
        if (!file || file.write(reinterpret_cast<const uint8_t *>(header),sizeof header-1)!=sizeof header-1) {
            Serial.printf("SD: cannot open or write header to %s\n",path);
            file.close();
            return false;
        }
        file.flush();
        Serial.printf("SD: logging to %s\n",path);
        return true;
    }
    Serial.println("SD: no available log filename");
    return false;
}

bool mountCard() {
    if (!SD.begin(SD_CS,SPI,SD_SPI_HZ)) {
        Serial.printf("SD: mount failed (CS=%d SCK=%d MISO=%d MOSI=%d, %lu Hz)\n",
                      SD_CS,SD_SCK,SD_MISO,SD_MOSI,(unsigned long)SD_SPI_HZ);
        return false;
    }
    measureFree();
    return true;
}
const char *event(LogKind kind) {
    switch (kind) {
    case LogKind::MovingFall: return "fall_moving";
    case LogKind::StaticFall: return "fall_static";
    case LogKind::Button: return "button";
    case LogKind::Timeout: return "timeout";
    case LogKind::Recovered: return "recovered";
    case LogKind::LateButton: return "late_button";
    case LogKind::ManualFall: return "fall_manual";
    default: return "";
    }
}
}

void TaskSD(void *) {
    SPI.begin(SD_SCK,SD_MISO,SD_MOSI,SD_CS);
    if (!mountCard()) {
        ++sdErrors;
        xEventGroupSetBits(boot,ERROR_BOOT);
        vTaskDelete(nullptr);
        return;
    }
    xEventGroupSetBits(boot,SD_READY);
    xEventGroupWaitBits(boot,RUN,pdFALSE,pdTRUE,portMAX_DELAY);
    // Wait for a record before creating the file. Leave it queued for the normal writer.
    LogItem first{};
    xQueuePeek(qLog,&first,portMAX_DELAY);
    if (!openLog()) {
        ++sdErrors;
        xEventGroupSetBits(boot,ERROR_BOOT);
        vTaskDelete(nullptr);
        return;
    }
    uint32_t lastFlush=millis(), lastReopen=lastFlush;
    GpsState old{}, gps=gpsSnapshot();
    for (;;) {
        if (!file && elapsed(millis(),lastReopen,1000)) {
            lastReopen=millis();
            SD.end();
            if (!mountCard() || !openLog()) ++sdErrors;
        }
        LogItem row{};
        if (xQueueReceive(qLog,&row,pdMS_TO_TICKS(25))==pdTRUE) {
            if (!file) { ++logDrop; continue; }
            const auto snapshot=gpsSnapshot();
            if (snapshot.current.us!=gps.current.us) { old=gps; gps=snapshot; }
            const auto &state=gps.current.us<=row.imu.us ? gps : old;
            const auto &position=state.last;
            const auto &s=row.imu;
            const auto &axes=s.axes;
            char lat[20]="",lon[20]="",stamp[24]="";
            if (position.valid && position.us<=s.us) {
                snprintf(lat,sizeof lat,"%.7f",position.lat);
                snprintf(lon,sizeof lon,"%.7f",position.lon);
                snprintf(stamp,sizeof stamp,"%llu",(unsigned long long)position.us);
            }
            char line[224];
            const int len=snprintf(line,sizeof line,"%llu,%lld,%lu,%d,%d,%d,%d,%d,%d,%s,%s,%u,%s,%u,%s,%lu\n",
              (unsigned long long)s.us,(long long)epochAt(s.us),(unsigned long)s.seq,
              axes[0],axes[1],axes[2],axes[3],axes[4],axes[5],lat,lon,
              unsigned(fresh(state.current,s.us)),stamp,unsigned(s.fall),event(row.kind),(unsigned long)row.incident);
            if (len<=0 || size_t(len)>=sizeof line || (used+len>sizeof buffer && !flushBlock())) { ++logDrop; continue; }
            memcpy(buffer+used,line,len);
            used+=len;
            ++pending;
        }
        if (elapsed(millis(),lastFlush,SD_FLUSH_MS)) {
            if (flushBlock()) file.flush();
            lastFlush=millis();
        }
    }
}
