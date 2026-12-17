#include "config.h"
#include "shared.h"
#include "tasks.h"
#include "mpu6050.h"
#include <esp_timer.h>
#include <cmath>

namespace {
void wakeSample(void *task) { xTaskNotifyGive(static_cast<TaskHandle_t>(task)); }

void calibrate() {
    ImuSample sample{};
    unsigned count=0;
    float sums[6]{};
    for (unsigned i=0;i<200;++i) {
        if (mpuRead(sample)) {
            auto &a = sample.axes;
            const float g = sqrtf(float(a[0])*a[0]+float(a[1])*a[1]+float(a[2])*a[2])/4096;
            if (fabsf(g-1)<0.1f && abs(a[3])<250 && abs(a[4])<250 && abs(a[5])<250) {
                for (unsigned j=0;j<6;++j) sums[j]+=a[j];
                ++count;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(5) ? pdMS_TO_TICKS(5) : 1);
    }
    if (count < 180) return;
    const float roll = atan2f(sums[1],sums[2])*180/PI;
    const float pitch = atan2f(-sums[0],hypotf(sums[1],sums[2]))*180/PI;
    // Do not zero the angle of a bike which is already lying on its side.
    if (fabsf(roll)>20 || fabsf(pitch)>20) return;
    calibration.roll=roll;
    calibration.pitch=pitch;
    for (int i=0;i<3;++i) calibration.gyro[i]=sums[i+3]/count;
}
}

void TaskIMU(void *) {
    ImuSample first{};
    if (!mpuInit() || !mpuRead(first)) {
        Serial.println("IMU: init or first sample failed");
        xEventGroupSetBits(boot, ERROR_BOOT);
        vTaskDelete(nullptr);
        return;
    }
    calibrate();
    const esp_timer_create_args_t cfg{wakeSample, xTaskGetCurrentTaskHandle(), ESP_TIMER_TASK, "imu_1k"};
    esp_timer_handle_t timer{};
    if (esp_timer_create(&cfg,&timer)!=ESP_OK) {
        Serial.println("IMU: cannot create sample timer");
        xEventGroupSetBits(boot, ERROR_BOOT);
        vTaskDelete(nullptr);
        return;
    }
    const auto &axes=first.axes;
    Serial.printf("IMU: sample read OK (ax=%d ay=%d az=%d gx=%d gy=%d gz=%d)\n",
                  axes[0],axes[1],axes[2],axes[3],axes[4],axes[5]);
    xEventGroupSetBits(boot,IMU_READY);
    xEventGroupWaitBits(boot,RUN,pdFALSE,pdTRUE,portMAX_DELAY);
    if (esp_timer_start_periodic(timer,SAMPLE_US)!=ESP_OK) {
        Serial.println("IMU: cannot start sample timer");
        esp_timer_delete(timer);
        xEventGroupSetBits(boot, ERROR_BOOT);
        vTaskDelete(nullptr);
        return;
    }

    uint32_t sequence=0;
    uint64_t previous=0;
    for (;;) {
        const uint32_t ticks=ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        const uint64_t now=esp_timer_get_time();
        sequence+=ticks;
        imuMiss+=ticks-1;
        if (previous && ticks==1 && now-previous>1600) { ++sequence; ++imuMiss; }
        if (previous) {
            const uint32_t gap=now-previous;
            if (gap>maxImuGapUs.load(std::memory_order_relaxed)) maxImuGapUs.store(gap,std::memory_order_relaxed);
        }
        previous=now;
        ImuSample item{now,sequence,{},fallLock.load(std::memory_order_relaxed)};
        if (!mpuRead(item)) { ++imuMiss; ++imuReadErrors; continue; }
        if (uint64_t(esp_timer_get_time())-now>SAMPLE_US) { ++imuMiss; continue; }
        storeImu(item);
        xQueueOverwrite(qLatest,&item);
        LogItem log{item,0,LogKind::Sample};
        if (xQueueSend(qLog,&log,0)!=pdTRUE) ++logDrop;
    }
}
