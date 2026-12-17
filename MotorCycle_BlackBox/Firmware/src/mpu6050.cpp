#include <Wire.h>
#include "config.h"
#include "mpu6050.h"

namespace {
constexpr int mpu6050Id=0x68;
constexpr int mpu6515Id=0x74;
uint8_t mpuAddress=0x68;

bool writeReg(uint8_t reg, uint8_t value) {
    Wire.beginTransmission(mpuAddress);
    Wire.write(reg);
    Wire.write(value);
    return Wire.endTransmission() == 0;
}

bool readReg(uint8_t reg, uint8_t length) {
    Wire.beginTransmission(mpuAddress);
    Wire.write(reg);
    return Wire.endTransmission(false)==0 && Wire.requestFrom(mpuAddress,length)==length;
}
}
bool mpuInit() {
    if (!Wire.begin(SDA_PIN,SCL_PIN,400000)) {
        Serial.printf("IMU: I2C init failed (SDA=%d SCL=%d)\n",SDA_PIN,SCL_PIN);
        return false;
    }
    Wire.setTimeOut(2);
    delay(100);
    int modelId=0;
    for (unsigned attempt=0; attempt<3 && !modelId; ++attempt) {
        if (attempt) delay(50);
        for (uint8_t address : {0x68,0x69}) {
            mpuAddress=address;
            if (!readReg(0x75,1)) continue;
            const int id=Wire.read();
            if (id==mpu6050Id || id==mpu6515Id) {
                modelId=id;
                break;
            }
            Serial.printf("IMU: unexpected WHO_AM_I=0x%02X at 0x%02X (attempt %u)\n",
                          unsigned(id),unsigned(address),attempt+1);
        }
    }
    if (!modelId) {
        Serial.printf("IMU: probe failed at 0x68/0x69 (SDA=%d SCL=%d)\n",SDA_PIN,SCL_PIN);
        return false;
    }
    Serial.printf("IMU: %s (WHO_AM_I=0x%02X, address=0x%02X)\n",
                  modelId==mpu6515Id ? "MPU6515-compatible" : "MPU6050",
                  unsigned(modelId),unsigned(mpuAddress));
    if (!writeReg(0x6B,0x01)) return false;
    delay(100);
    // The MPU6515 uses the MPU6500 register map with a separate accelerometer DLPF.
    if (modelId==mpu6515Id && !writeReg(0x1D,0x03)) return false;
    return writeReg(0x1A,0x03) && writeReg(0x19,0x00) &&
           writeReg(0x1B,0x08) && writeReg(0x1C,0x10);
}
bool mpuRead(ImuSample &sample) {
    if (!readReg(0x3B,14)) return false;
    auto readWord = [] { const auto high = uint16_t(Wire.read()); return int16_t((high << 8) | uint16_t(Wire.read())); };
    for (int i=0; i<3; ++i) sample.axes[i] = readWord();
    readWord();
    for (int i=3; i<6; ++i) sample.axes[i] = readWord();
    return true;
}
