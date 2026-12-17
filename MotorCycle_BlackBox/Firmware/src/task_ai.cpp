#include "shared.h"
#include "tasks.h"
#include <esp_timer.h>

void TaskAI(void *) {
    static fall_model::Window input;
    AiJob job{};
    for (;;) {
        xQueueReceive(qAi,&job,portMAX_DELAY);
        const uint64_t start=esp_timer_get_time();
        const bool valid=copyWindow(job.sequence,input);
        const AiResult result{job,valid,valid && fall_model::predict(input)};
        const uint32_t duration=esp_timer_get_time()-start;
        if (duration>maxAiUs.load(std::memory_order_relaxed)) maxAiUs.store(duration,std::memory_order_relaxed);
        xQueueOverwrite(qAiResult,&result);
    }
}
