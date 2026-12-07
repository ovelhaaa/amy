#pragma once

#include "audio_capture.h"
#include "driver/i2s_std.h"
#include <atomic>

namespace smk::p4::capture {

Memory psramMemory();
uint64_t clockUs();

enum class Slot : size_t { Left, Right };

// The board owns codec configuration, including mute and power. Only bind
// this RX after confirming clocks, pins and a controller separate from TX.
class I2sRx final : public Source {
public:
    static constexpr size_t kBlockFrames = 256;
    static constexpr unsigned kDmaDescriptors = 4;
    static constexpr uint32_t kTimeoutMs = 25;

    I2sRx() = default;
    ~I2sRx() override;
    I2sRx(const I2sRx&) = delete;
    I2sRx& operator=(const I2sRx&) = delete;

    esp_err_t begin(i2s_port_t port, i2s_port_t tx_port, const i2s_std_config_t& config, Slot slot);
    esp_err_t end();
    bool available() const override { return ready_; }
    bool running() const { return running_; }
    esp_err_t driverError() const { return error_; }
    bool start() override;
    bool stop() override;
    RxBlock read(int16_t* mono, size_t frames) override;

private:
    static bool onOverflow(i2s_chan_handle_t, i2s_event_data_t*, void* context);

    i2s_chan_handle_t channel_ = nullptr;
    esp_err_t error_ = ESP_OK;
    Slot slot_ = Slot::Left;
    alignas(4) int16_t stereo_[2 * kBlockFrames]{};
    std::atomic<bool>* overflow_ = nullptr;
    bool ready_ = false;
    bool running_ = false;
};

void report(const Capture& recorder, const char* codec_state, const I2sRx* rx);

} // namespace smk::p4::capture
