#include "es8311_control.h"
#include "es8311_codec.h"
#include "esp_log.h"

namespace smk::p4::capture {
namespace {

constexpr char kTag[] = "capture_codec";
constexpr int kTransferTimeoutMs = 20;
constexpr int kChipId1 = 0xfd;
constexpr int kChipId2 = 0xfe;

} // namespace

Es8311::Es8311() : audio_codec_ctrl_if_t{} {
    is_open = isOpen;
    read_reg = readRegister;
    write_reg = writeRegister;
}

Es8311::~Es8311() { end(); }

esp_err_t Es8311::begin(i2c_master_bus_handle_t bus, uint8_t address,
                       uint32_t rate_hz, uint16_t mclk_multiple, unsigned gain_db) {
    if (device_) return ESP_ERR_INVALID_STATE;
    if (!bus || address > 0x7f) return ESP_ERR_INVALID_ARG;
    auto error = i2c_master_probe(bus, address, kTransferTimeoutMs);
    if (error != ESP_OK) return error;
    i2c_device_config_t config{};
    config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    config.device_address = address;
    config.scl_speed_hz = 100000;
    error = i2c_master_bus_add_device(bus, &config, &device_);
    if (error != ESP_OK) return error;
    bus_error_ = ESP_OK;
    error = configure(rate_hz, mclk_multiple, gain_db);
    if (error != ESP_OK) {
        const auto cleanup = end();
        if (cleanup != ESP_OK) ESP_LOGW(kTag, "Codec cleanup: %s", esp_err_to_name(cleanup));
    }
    return error;
}

esp_err_t Es8311::configure(uint32_t rate_hz, uint16_t mclk_multiple, unsigned gain_db) {
    uint8_t id1 = 0, id2 = 0;
    readRegister(this, kChipId1, 1, &id1, 1);
    readRegister(this, kChipId2, 1, &id2, 1);
    if (bus_error_ != ESP_OK) return bus_error_;
    if (id1 != 0x83 || id2 != 0x11) {
        ESP_LOGW(kTag, "Unexpected codec ID %02x:%02x", unsigned(id1), unsigned(id2));
        return ESP_ERR_INVALID_RESPONSE;
    }

    es8311_codec_cfg_t config{};
    config.ctrl_if = this;
    config.codec_mode = ESP_CODEC_DEV_WORK_MODE_ADC;
    config.pa_pin = -1; // The board owns PA disable.
    config.use_mclk = true;
    config.mclk_div = mclk_multiple;
    config.no_dac_ref = true;
    codec_ = es8311_codec_new(&config);
    if (bus_error_ != ESP_OK) return bus_error_;
    if (!codec_) return ESP_FAIL;
    esp_codec_dev_sample_info_t format{};
    format.sample_rate = rate_hz;
    format.bits_per_sample = 16;
    format.channel = 2;
    const auto format_status = codec_->set_fs(codec_, &format);
    if (bus_error_ != ESP_OK) return bus_error_;
    if (format_status != ESP_CODEC_DEV_OK) return ESP_FAIL;
    const auto enable_status = codec_->enable(codec_, true);
    if (bus_error_ != ESP_OK) return bus_error_;
    if (enable_status != ESP_CODEC_DEV_OK) return ESP_FAIL;

    // ES8311 datasheet rev. 10, sections 8.5 and 10. Verify mode and
    // signal routing before declaring the ADC ready. The SDK owns writes.
    static constexpr struct { int reg; uint8_t mask; uint8_t expected; } checks[] = {
        {0x00, 0x40, 0x00}, // Slave.
        {0x01, 0x80, 0x00}, // External MCLK.
        {0x0a, 0x1f, 0x0c}, // PCM16 Philips serial output.
        {0x12, 0x02, 0x02}, // DAC powered down.
        {0x14, 0x70, 0x10}, // Analog MIC1P/MIC1N.
    };
    for (const auto& check : checks) {
        uint8_t value = 0;
        readRegister(this, check.reg, 1, &value, 1);
        if (bus_error_ != ESP_OK) return bus_error_;
        if ((value & check.mask) != check.expected) {
            ESP_LOGW(kTag, "Codec check failed: reg=%02x value=%02x mask=%02x expected=%02x",
                     unsigned(check.reg), unsigned(value), unsigned(check.mask), unsigned(check.expected));
            return ESP_ERR_INVALID_RESPONSE;
        }
    }
    return setGain(gain_db);
}

esp_err_t Es8311::setGain(unsigned gain_db) {
    if (!codec_) return ESP_ERR_INVALID_STATE;
    if (gain_db > 42 || gain_db % 6 != 0) return ESP_ERR_INVALID_ARG;
    bus_error_ = ESP_OK;
    const auto status = codec_->set_mic_gain(codec_, float(gain_db));
    return bus_error_ != ESP_OK ? bus_error_ : status == ESP_CODEC_DEV_OK ? ESP_OK : ESP_FAIL;
}

esp_err_t Es8311::end() {
    bus_error_ = ESP_OK;
    if (codec_) {
        // Deletion closes and suspends the ADC, even after failed enable.
        const auto close = audio_codec_delete_codec_if(codec_);
        if (close != ESP_CODEC_DEV_OK && bus_error_ == ESP_OK)
            bus_error_ = ESP_FAIL;
        codec_ = nullptr;
    }
    if (device_) {
        const auto error = i2c_master_bus_rm_device(device_);
        if (error != ESP_OK) return error;
        device_ = nullptr;
    }
    return bus_error_;
}

bool Es8311::isOpen(const audio_codec_ctrl_if_t* ctrl) {
    return static_cast<const Es8311*>(ctrl)->device_ != nullptr;
}

int Es8311::track(esp_err_t error, int codec_error) const {
    if (error == ESP_OK) return ESP_CODEC_DEV_OK;
    if (bus_error_ == ESP_OK) bus_error_ = error;
    return codec_error;
}

int Es8311::readRegister(const audio_codec_ctrl_if_t* ctrl, int reg, int reg_len,
                         void* data, int data_len) {
    const auto& self = *static_cast<const Es8311*>(ctrl);
    if (!self.device_ || reg_len != 1 || data_len != 1 || !data)
        return ESP_CODEC_DEV_INVALID_ARG;
    const auto command = uint8_t(reg);
    *static_cast<uint8_t*>(data) = 0;
    return self.track(i2c_master_transmit_receive(self.device_, &command, 1,
                                                 static_cast<uint8_t*>(data), 1,
                                                 kTransferTimeoutMs), ESP_CODEC_DEV_READ_FAIL);
}

int Es8311::writeRegister(const audio_codec_ctrl_if_t* ctrl, int reg, int reg_len,
                          void* data, int data_len) {
    const auto& self = *static_cast<const Es8311*>(ctrl);
    if (!self.device_ || reg_len != 1 || data_len != 1 || !data)
        return ESP_CODEC_DEV_INVALID_ARG;
    const uint8_t command[] = {uint8_t(reg), *static_cast<const uint8_t*>(data)};
    return self.track(i2c_master_transmit(self.device_, command, sizeof(command),
                                         kTransferTimeoutMs), ESP_CODEC_DEV_WRITE_FAIL);
}

} // namespace smk::p4::capture
