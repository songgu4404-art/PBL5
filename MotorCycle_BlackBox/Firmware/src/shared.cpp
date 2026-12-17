#include "shared.h"
#include "config.h"
#include <cstring>

EventGroupHandle_t boot;
QueueHandle_t qLog, qSms, qSmsResult, qAi, qAiResult, qLatest;
SemaphoreHandle_t gpsMutex, buttonSem;
std::atomic<bool> fallLock{false};
std::atomic<uint32_t> imuMiss{0}, logDrop{0}, logWritten{0}, sdErrors{0}, smsFailed{0}, maxImuGapUs{0}, maxAiUs{0};
std::atomic<uint32_t> imuReadErrors{0};
Calibration calibration{};

namespace {
struct RingItem { uint32_t sequence; int16_t axes[6]; };
constexpr uint32_t ringSize = 4096;
RingItem ring[ringSize];
portMUX_TYPE ringMux = portMUX_INITIALIZER_UNLOCKED;
GpsState gps{};
std::atomic<uint32_t> clockVersion{0}, utcSeconds{0}, clockLowUs{0}, clockHighUs{0};
}

bool initShared() {
    boot = xEventGroupCreate();
    gpsMutex = xSemaphoreCreateMutex();
    buttonSem = xSemaphoreCreateBinary();
    qLog = xQueueCreate(SAMPLE_QUEUE_LENGTH, sizeof(LogItem));
    qSms = xQueueCreate(16, sizeof(Sms));
    qSmsResult = xQueueCreate(16, sizeof(SmsResult));
    qAi = xQueueCreate(1, sizeof(AiJob));
    qAiResult = xQueueCreate(1, sizeof(AiResult));
    qLatest = xQueueCreate(1, sizeof(ImuSample));
    return boot && gpsMutex && buttonSem && qLog && qSms && qSmsResult && qAi && qAiResult && qLatest;
}

void publishFix(const Fix &fix) {
    if (fix.epoch > 0) {
        clockVersion.fetch_add(1);
        utcSeconds.store(uint32_t(fix.epoch));
        clockLowUs.store(uint32_t(fix.us));
        clockHighUs.store(uint32_t(fix.us >> 32));
        clockVersion.fetch_add(1);
    }
    xSemaphoreTake(gpsMutex, portMAX_DELAY);
    gps.current = fix;
    if (fix.valid) gps.last = fix;
    xSemaphoreGive(gpsMutex);
    if (fix.valid) xEventGroupSetBits(boot, GPS_READY);
}

GpsState gpsSnapshot() {
    xSemaphoreTake(gpsMutex, portMAX_DELAY);
    const GpsState result = gps;
    xSemaphoreGive(gpsMutex);
    return result;
}

int64_t epochAt(uint64_t us) {
    for (int i=0; i<3; ++i) {
        const uint32_t version = clockVersion.load();
        if (version & 1) continue;
        const uint32_t epoch = utcSeconds.load();
        const uint64_t anchor = (uint64_t(clockHighUs.load()) << 32) | clockLowUs.load();
        if (version == clockVersion.load()) {
            const int64_t delta = int64_t(us) - int64_t(anchor);
            return epoch ? epoch + (delta >= 0 ? delta/1000000 : (delta-999999)/1000000) : 0;
        }
    }
    return 0;
}

bool fresh(const Fix &fix, uint64_t now) {
    return fix.valid && now >= fix.us && now-fix.us <= 1000ULL*GPS_MAX_AGE_MS;
}

void storeImu(const ImuSample &sample) {
    portENTER_CRITICAL(&ringMux);
    auto &item = ring[sample.seq % ringSize];
    item.sequence = sample.seq;
    memcpy(item.axes, sample.axes, sizeof item.axes);
    portEXIT_CRITICAL(&ringMux);
}

bool copyWindow(uint32_t last, fall_model::Window &window) {
    const uint32_t first = last - (fall_model::sample_count-1);
    for (unsigned i=0; i<fall_model::sample_count; ++i) {
        portENTER_CRITICAL(&ringMux);
        const auto item = ring[(first+i) % ringSize];
        portEXIT_CRITICAL(&ringMux);
        if (item.sequence != first+i) return false;
        memcpy(window[i], item.axes, sizeof item.axes);
    }
    return true;
}

void note(LogKind kind, uint32_t incident, uint64_t us) {
    LogItem row{};
    row.imu.us = us;
    row.imu.fall = fallLock.load(std::memory_order_relaxed);
    row.kind = kind;
    row.incident = incident;
    if (xQueueSend(qLog, &row, 0) != pdTRUE) ++logDrop;
}

void setOutputs(bool green, bool red, bool buzzer) {
    if (GREEN_LED_PIN >= 0) digitalWrite(GREEN_LED_PIN, green != LED_ACTIVE_LOW ? HIGH : LOW);
    if (RED_LED_PIN >= 0) digitalWrite(RED_LED_PIN, red != LED_ACTIVE_LOW ? HIGH : LOW);
    if (BUZZER_PIN >= 0) digitalWrite(BUZZER_PIN, buzzer ? HIGH : LOW);
}

void setSdFull(bool full) {
    if (YELLOW_LED_PIN >= 0) digitalWrite(YELLOW_LED_PIN, full != LED_ACTIVE_LOW ? HIGH : LOW);
}
