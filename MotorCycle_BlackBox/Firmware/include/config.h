#pragma once
#include <cstdint>

#define SDA_PIN 16
#define SCL_PIN 17
#define SD_CS 39
#define SD_SCK 40
#define SD_MISO 42
#define SD_MOSI 41
#ifndef SD_SPI_HZ
#define SD_SPI_HZ 10000000
#endif
#ifndef BTN_PIN
#define BTN_PIN 7   // nut bam: GPIO7 <-> GND, INPUT_PULLUP, canh xuong
#endif
#define GSM_RX_PIN 11  // ESP32 RX <- modem TX
#define GSM_TX_PIN 10  // ESP32 TX -> modem RX
#define GSM_BAUD 115200

// Override with PlatformIO build flags or edit for the assembled board.
// A negative pin disables the output/input. An empty destination disables SMS.
#ifndef GREEN_LED_PIN
#define GREEN_LED_PIN 5    // xanh: binh thuong
#endif
#ifndef RED_LED_PIN
#define RED_LED_PIN 4      // do: canh bao nga
#endif
#ifndef YELLOW_LED_PIN
#define YELLOW_LED_PIN 6   // vang: the nho day
#endif
#ifndef LED_ACTIVE_LOW
#define LED_ACTIVE_LOW 0
#endif
#ifndef BUZZER_PIN
#define BUZZER_PIN -1
#endif
#ifndef GPS_RX_PIN
#define GPS_RX_PIN -1
#endif
#ifndef GPS_BAUD
#define GPS_BAUD 9600
#endif
#ifndef GPS_ON_MODEM
#define GPS_ON_MODEM 1
#endif
#if __has_include("sms_local.h")
#include "sms_local.h"
#endif
#ifndef SMS_NUMBER
#define SMS_NUMBER ""
#endif
constexpr bool SMS_ENABLED = SMS_NUMBER[0] != '\0';
constexpr bool GPS_ENABLED = GPS_ON_MODEM || GPS_RX_PIN >= 0;

constexpr unsigned SAMPLE_US = 1000;
constexpr unsigned CTRL_MS = 20;
constexpr unsigned GPS_PERIOD_MS = 1000;
constexpr unsigned GPS_MAX_AGE_MS = 4000;
constexpr unsigned GPS_BOOT_MS = 15000;
constexpr unsigned STILL_MS = 3000;
constexpr unsigned TILT_MS = 4000;
constexpr unsigned RECOVER_MS = 7000;
constexpr unsigned REPLY_MS = 120000;
constexpr unsigned AI_HOP_SAMPLES = 500;
constexpr unsigned SAMPLE_QUEUE_LENGTH = 768;
constexpr unsigned SD_BUFFER_BYTES = 8192;
constexpr unsigned SD_FLUSH_MS = 1000;
constexpr uint64_t SD_FULL_MARGIN_BYTES = 8ull*1024*1024;  // con <= 8 MB thi sang den vang
constexpr int LOCAL_OFFSET_SECONDS = 7 * 3600;

inline bool elapsed(uint32_t now, uint32_t since, uint32_t interval) {
    return uint32_t(now - since) >= interval;
}
