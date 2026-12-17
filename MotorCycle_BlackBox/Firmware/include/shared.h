#pragma once
#include <Arduino.h>
#include <atomic>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/event_groups.h>
#include <fall_model.h>

struct ImuSample {
    uint64_t us;
    uint32_t seq;
    int16_t axes[6];
    bool fall;
};

struct Fix {
    double lat, lon;
    float kph;
    int64_t epoch;
    uint64_t us;
    bool valid;
};
struct GpsState { Fix current, last; };
struct Calibration { float roll, pitch, gyro[3]; };

enum class LogKind : uint8_t { Sample, MovingFall, StaticFall, Button, Timeout, Recovered, LateButton, ManualFall };
struct LogItem {
    ImuSample imu;
    uint32_t incident;
    LogKind kind;
};
enum class SmsKind : uint8_t { Alert, NoReply, NotStable, Confirmed };
struct Sms {
    uint32_t incident;
    SmsKind kind;
    char text[240];
};
struct SmsResult { uint32_t incident; SmsKind kind; bool sent; };
struct AiJob { uint32_t sequence, generation; };
struct AiResult { AiJob job; bool valid, fall; };

constexpr EventBits_t IMU_READY=BIT0, SD_READY=BIT1;
constexpr EventBits_t GPS_READY=BIT3, RUN=BIT4, ERROR_BOOT=BIT5;
extern EventGroupHandle_t boot;
extern QueueHandle_t qLog, qSms, qSmsResult, qAi, qAiResult, qLatest;
extern SemaphoreHandle_t gpsMutex, buttonSem;
extern std::atomic<bool> fallLock;
extern std::atomic<uint32_t> imuMiss, logDrop, logWritten, sdErrors, smsFailed, maxImuGapUs, maxAiUs;
extern std::atomic<uint32_t> imuReadErrors;
extern Calibration calibration;

bool initShared();
void publishFix(const Fix &fix);
GpsState gpsSnapshot();
int64_t epochAt(uint64_t us);
bool fresh(const Fix &fix, uint64_t now);
void storeImu(const ImuSample &sample);
bool copyWindow(uint32_t last, fall_model::Window &window);
void note(LogKind kind, uint32_t incident, uint64_t us);
void setOutputs(bool green, bool red, bool buzzer);
void setSdFull(bool full);
