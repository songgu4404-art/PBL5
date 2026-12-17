#include "config.h"
#include "shared.h"
#include "tasks.h"
#include <esp_timer.h>
#include <cmath>
#include <ctime>
#include <cstring>

namespace {
struct Hold {
    uint32_t since=0;
    bool active=false;
    bool reached(bool condition, uint32_t now, uint32_t duration) {
        if (!condition) { active=false; return false; }
        if (!active) { since=now; active=true; }
        return elapsed(now,since,duration);
    }
};

float angleDiff(float angle, float base) {
    return remainderf(angle-base,360.0f);
}

struct Motion {
    float roll=0, pitch=0, gravity[3]={};
    bool initialized=false, stationary=false, tiltCandidate=false;
    Hold stopped, started, down, upright;
    Fix anchor{};

    void update(const ImuSample &sample,const Fix &fix,uint64_t us,uint32_t now) {
        const auto &a=sample.axes;
        float gyroSq=0, residualSq=0, normSq=0;
        for (unsigned i=0;i<3;++i) {
            const float g=a[i]/4096.0f;
            if (!initialized) gravity[i]=g;
            const float residual=g-gravity[i];
            gravity[i]+=0.18f*residual;
            residualSq+=residual*residual;
            normSq+=g*g;
            const float gyro=(a[i+3]-calibration.gyro[i])/65.5f;
            gyroSq+=gyro*gyro;
        }
        initialized=true;
        roll=angleDiff(atan2f(gravity[1],gravity[2])*180/PI,calibration.roll);
        pitch=angleDiff(atan2f(-gravity[0],hypotf(gravity[1],gravity[2]))*180/PI,calibration.pitch);
        const float angle=fmaxf(fabsf(roll),fabsf(pitch));
        const bool gpsValid=fresh(fix,us);
        bool displaced=false;
        if (gpsValid) {
            if (!anchor.valid) anchor=fix;
            const double dy=(fix.lat-anchor.lat)*111195.0;
            const double dx=(fix.lon-anchor.lon)*111195.0*cos(anchor.lat*PI/180);
            displaced=dx*dx+dy*dy>144;
            if (displaced || !stationary) anchor=fix;
        } else {
            anchor.valid=false;
        }
        const bool quiet=gyroSq<36 && residualSq<0.0025f && fabsf(normSq-1)<0.25f;
        if (!stationary) {
            stationary=stopped.reached(quiet && (!gpsValid || (fix.kph<1.5f && !displaced)),now,STILL_MS);
            if (stationary) started.active=false;
        } else {
            if (angle>35) tiltCandidate=true;
            if (angle<30) tiltCandidate=false;
            const bool moving=!quiet || (gpsValid && (fix.kph>=3 || displaced));
            if (started.reached(!tiltCandidate && moving,now,800)) {
                stationary=false;
                stopped.active=false;
            }
        }
    }

    void invalidate() {
        initialized=false;
        tiltCandidate=false;
        down.active=upright.active=stopped.active=started.active=false;
    }
};

void timeLabel(char (&out)[24], int64_t stamp) {
    if (stamp <= 0) { strcpy(out,"chua dong bo"); return; }
    const time_t local=stamp+LOCAL_OFFSET_SECONDS;
    struct tm value{};
    if (!gmtime_r(&local,&value) || !strftime(out,sizeof out,"%H:%M %d/%m",&value)) strcpy(out,"chua dong bo");
}

enum class State { Observe, Waiting, Recovery };

struct Controller {
    State state=State::Observe;
    Motion motion;
    uint32_t incident=0, opened=0, restored=0, generation=0, startSequence=0, lastRequested=0;
    bool firstSample=true, aiPending=false, answered=false, confirmed=false, lateOpen=false;
    void sms(SmsKind kind,uint64_t us,const GpsState *gps=nullptr,bool stationary=false,bool manual=false) {
        if (!SMS_ENABLED) return;
        Sms msg{};
        msg.kind=kind;
        msg.incident=incident;
        char time[24];
        timeLabel(time,epochAt(us));
        switch (kind) {
        case SmsKind::Alert: {
            const char *label=manual ? "BAO NGA THU CONG" : stationary ? "NGA XE KHI DUNG IM" : "NGA XE KHI DI CHUYEN";
            if (fresh(gps->current,us)) {
                snprintf(msg.text,sizeof msg.text,"CANH BAO: %s! Luc %s. Vi tri xe:\nhttps://www.google.com/maps/search/?api=1&query=%.6f%%2C%.6f",
                         label,time,gps->current.lat,gps->current.lon);
            } else if (gps->last.valid) {
                char last[24];
                timeLabel(last,gps->last.epoch ? gps->last.epoch : epochAt(gps->last.us));
                snprintf(msg.text,sizeof msg.text,"CANH BAO: %s! Luc %s. Vi tri cuoi %s:\nhttps://www.google.com/maps/search/?api=1&query=%.6f%%2C%.6f",
                         label,time,last,gps->last.lat,gps->last.lon);
            } else {
                snprintf(msg.text,sizeof msg.text,"CANH BAO: %s! Luc %s. Nguoi lai chua phan hoi. Chua co vi tri GPS.",label,time);
            }
            break;
        }
        case SmsKind::NoReply:
            strcpy(msg.text,"CAP NHAT: Sau 2 phut, nguoi dieu khien chua phan hoi. Vui long lien he hoac den ho tro khan cap.");
            break;
        case SmsKind::NotStable:
            snprintf(msg.text,sizeof msg.text,"CAP NHAT: Da nhan phan hoi qua nut luc %s. Xe chua on dinh. Vui long goi lai cho nguoi lai de xac nhan tinh trang.",time);
            break;
        case SmsKind::Confirmed:
            snprintf(msg.text,sizeof msg.text,"CAP NHAT: Nguoi dieu khien da phan hoi va xac nhan an toan luc %s.",time);
            break;
        }
        if (xQueueSend(qSms,&msg,0)!=pdTRUE) ++smsFailed;
    }

    void alert(bool stationary,uint64_t us,uint32_t now,const GpsState &gps,bool manual=false) {
        ++incident; ++generation;
        answered=confirmed=lateOpen=false;
        motion.upright.active=false;
        opened=now;
        state=State::Waiting;
        fallLock.store(true);
        setOutputs(false,true,true);
        note(manual ? LogKind::ManualFall : stationary ? LogKind::StaticFall : LogKind::MovingFall,incident,us);
        sms(SmsKind::Alert,us,&gps,stationary,manual);
    }

    void close(uint64_t us,uint32_t now,uint32_t seq) {
        state=State::Observe;
        fallLock.store(false);
        setOutputs(true,false,false);
        lateOpen=!confirmed;
        restored=now;
        startSequence=lastRequested=seq;
        motion.down.active=false;
        ++generation;
        note(LogKind::Recovered,incident,us);
    }

    void confirm(uint64_t us) {
        confirmed=true;
        sms(SmsKind::Confirmed,us);
    }

    // A button press while a fall is open: back to normal at once.
    void respond(uint64_t us,uint32_t now,uint32_t seq) {
        answered=true;
        note(state==State::Waiting ? LogKind::Button : LogKind::LateButton,incident,us);
        confirm(us);
        close(us,now,seq);
    }

    void step(const ImuSample &imu,bool valid,const GpsState &gps,bool press,uint64_t us,uint32_t now) {
        if (firstSample && valid) {
            startSequence=lastRequested=imu.seq-1;
            firstSample=false;
        }
        if (valid) motion.update(imu,gps.current,us,now);
        else motion.invalidate();
        const bool level=valid && fabsf(motion.roll)<30 && fabsf(motion.pitch)<30;
        const bool recovered=motion.upright.reached(level,now,RECOVER_MS);
        AiResult result{};
        const bool aiResult=xQueueReceive(qAiResult,&result,0)==pdTRUE;
        if (aiResult) aiPending=false;

        if (state==State::Observe) {
            if (lateOpen && elapsed(now,restored,REPLY_MS)) lateOpen=false;
            if (press) {
                if (lateOpen && recovered) {
                    note(LogKind::LateButton,incident,us);
                    confirm(us);
                    lateOpen=false;
                } else {
                    alert(false,us,now,gps,true);   // manual fall: red on, green off
                }
                return;
            }
            if (valid && motion.stationary) {
                const bool down=fabsf(motion.roll)>65 || fabsf(motion.pitch)>65;
                if (motion.down.reached(down,now,TILT_MS)) { alert(true,us,now,gps); return; }
            } else if (valid) {
                motion.down.active=false;
                if (aiResult && result.valid && result.fall && result.job.generation==generation) {
                    alert(false,us,now,gps); return;
                }
                if (!aiPending && uint32_t(imu.seq-startSequence)>=fall_model::sample_count &&
                    uint32_t(imu.seq-lastRequested)>=AI_HOP_SAMPLES) {
                    const AiJob job{imu.seq,generation};
                    if (xQueueSend(qAi,&job,0)==pdTRUE) {
                        aiPending=true;
                        lastRequested=imu.seq;
                    }
                }
            }
            return;
        }
        if (state==State::Waiting) {
            setOutputs(false,true,true);
            if (press) { respond(us,now,imu.seq); return; }
            if (elapsed(now,opened,REPLY_MS)) {
                note(LogKind::Timeout,incident,us);
                sms(SmsKind::NoReply,us);
                state=State::Recovery;
            }
        }
        if (state==State::Recovery) {
            setOutputs(false,true,false);
            if (press) { respond(us,now,imu.seq); return; }
            if (recovered) close(us,now,imu.seq);
        }
    }
};
}

void TaskControl(void *) {
    xEventGroupWaitBits(boot,RUN,pdFALSE,pdTRUE,portMAX_DELAY);
    Controller ctl;
    ImuSample sample{};
    TickType_t tick=xTaskGetTickCount();
    bool pendingPress=false, held=false;
    Hold stableDown, stableUp;
    for (;;) {
        const uint32_t now=millis();
        if (xSemaphoreTake(buttonSem,0)==pdTRUE && !held) pendingPress=true;
        const bool low=digitalRead(BTN_PIN)==LOW;
        if (!low) pendingPress=false;
        if (stableUp.reached(!low,now,30)) held=false;
        const bool press=stableDown.reached(pendingPress && low && !held,now,30);
        if (press) { pendingPress=false; held=true; }
        const bool present=xQueuePeek(qLatest,&sample,0)==pdTRUE;
        const uint64_t us=esp_timer_get_time();
        const bool valid=present && us>=sample.us && us-sample.us<=50000;
        const auto gps=gpsSnapshot();
        ctl.step(sample,valid,gps,press,us,now);
        SmsResult result{};
        while (xQueueReceive(qSmsResult,&result,0)==pdTRUE) {
            if (!result.sent) ++smsFailed;
        }
        vTaskDelayUntil(&tick,pdMS_TO_TICKS(CTRL_MS));
    }
}
