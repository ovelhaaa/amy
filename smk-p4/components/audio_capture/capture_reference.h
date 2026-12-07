#pragma once
#include "driver/gpio.h"

namespace smk::p4::capture::reference {

// Guition JC4880P443C_I_W only. Touch and codec share the board I2C bus.
constexpr uint8_t kCodecAddress = 0x18;
constexpr gpio_num_t kMclk = GPIO_NUM_13, kBclk = GPIO_NUM_12, kWs = GPIO_NUM_10,
                     kAdcData = GPIO_NUM_9, kPa = GPIO_NUM_11;
constexpr unsigned kMclkMultiple = 256;
constexpr unsigned kRateHz = 48000;

constexpr gpio_num_t kSdClk = GPIO_NUM_43, kSdCmd = GPIO_NUM_44, kSdD0 = GPIO_NUM_39,
                     kSdD1 = GPIO_NUM_40, kSdD2 = GPIO_NUM_41, kSdD3 = GPIO_NUM_42;
constexpr unsigned kSdLdo = 4;
constexpr unsigned kSdWidth = 4;

constexpr bool conflictsWithReference(int gpio) {
    return gpio == kMclk || gpio == kBclk || gpio == kWs || gpio == kAdcData || gpio == kPa ||
           gpio == kSdClk || gpio == kSdCmd || gpio == kSdD0 || gpio == kSdD1 ||
           gpio == kSdD2 || gpio == kSdD3;
}

} // namespace smk::p4::capture::reference
