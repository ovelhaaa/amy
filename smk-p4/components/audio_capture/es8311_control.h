#pragma once

#include "audio_codec_ctrl_if.h"
#include "audio_codec_if.h"
#include "driver/i2c_master.h"

namespace smk::p4::capture {

class Es8311 final : private audio_codec_ctrl_if_t {
public:
    Es8311();
    ~Es8311();
    Es8311(const Es8311&) = delete;
    Es8311& operator=(const Es8311&) = delete;

    esp_err_t begin(i2c_master_bus_handle_t bus, uint8_t address,
                    uint32_t rate_hz, uint16_t mclk_multiple, unsigned gain_db);
    esp_err_t setGain(unsigned gain_db);
    esp_err_t end();

private:
    static bool isOpen(const audio_codec_ctrl_if_t* ctrl);
    static int readRegister(const audio_codec_ctrl_if_t* ctrl, int reg, int reg_len,
                            void* data, int data_len);
    static int writeRegister(const audio_codec_ctrl_if_t* ctrl, int reg, int reg_len,
                             void* data, int data_len);
    esp_err_t configure(uint32_t rate_hz, uint16_t mclk_multiple, unsigned gain_db);
    int track(esp_err_t error, int codec_error) const;

    i2c_master_dev_handle_t device_ = nullptr;
    const audio_codec_if_t* codec_ = nullptr;
    mutable esp_err_t bus_error_ = ESP_OK;
};

} // namespace smk::p4::capture
