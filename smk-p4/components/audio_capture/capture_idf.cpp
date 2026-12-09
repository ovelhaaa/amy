#include "capture_idf.h"

#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"

namespace smk::p4::capture {
namespace {

// One RX channel per controller. A driver cleanup failure must never leave
// the interrupt holding a pointer into an object that can be destroyed.
std::atomic<bool> rx_overflow[I2S_NUM_AUTO]{};

int16_t* allocatePcm(size_t frames) {
    return static_cast<int16_t*>(heap_caps_malloc(frames * sizeof(int16_t),
                                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
}

void releasePcm(int16_t* pcm) { heap_caps_free(pcm); }

} // namespace

Memory psramMemory() { return {allocatePcm, releasePcm}; }
uint64_t clockUs() { return uint64_t(esp_timer_get_time()); }

I2sRx::~I2sRx() {
    const auto error = end();
    if (error != ESP_OK)
        ESP_LOGE("audio_capture", "RX teardown failed: %s", esp_err_to_name(error));
}

esp_err_t I2sRx::end() {
    if (!channel_) return ESP_OK;
    if (!stop()) return error_;
    error_ = i2s_del_channel(channel_);
    if (error_ == ESP_OK) {
        channel_ = nullptr;
        overflow_ = nullptr;
        ready_ = false;
    }
    return error_;
}

esp_err_t I2sRx::begin(i2s_port_t port, i2s_port_t tx_port, const i2s_std_config_t& config, Slot slot) {
    if (channel_) return ESP_ERR_INVALID_STATE;
    if (port < I2S_NUM_0 || port >= I2S_NUM_AUTO || tx_port < I2S_NUM_0 || tx_port >= I2S_NUM_AUTO || port == tx_port ||
        config.slot_cfg.data_bit_width != I2S_DATA_BIT_WIDTH_16BIT ||
        config.slot_cfg.slot_mode != I2S_SLOT_MODE_STEREO ||
        config.slot_cfg.slot_mask != I2S_STD_SLOT_BOTH ||
        config.gpio_cfg.dout != I2S_GPIO_UNUSED || config.gpio_cfg.din == I2S_GPIO_UNUSED ||
        (slot != Slot::Left && slot != Slot::Right))
        return error_ = ESP_ERR_INVALID_ARG;

    i2s_chan_config_t channel_config = I2S_CHANNEL_DEFAULT_CONFIG(port, I2S_ROLE_MASTER);
    channel_config.dma_desc_num = kDmaDescriptors;
    channel_config.dma_frame_num = kBlockFrames;
    error_ = i2s_new_channel(&channel_config, nullptr, &channel_);
    if (error_ != ESP_OK) return error_;

    error_ = i2s_channel_init_std_mode(channel_, &config);
    if (error_ == ESP_OK) {
        i2s_event_callbacks_t callbacks{};
        callbacks.on_recv_q_ovf = onOverflow;
        overflow_ = &rx_overflow[port];
        error_ = i2s_channel_register_event_callback(channel_, &callbacks, overflow_);
    }
    if (error_ != ESP_OK) {
        const auto setup_error = error_;
        if (end() == ESP_OK) error_ = setup_error;
    }
    slot_ = slot;
    ready_ = error_ == ESP_OK;
    return error_;
}

bool IRAM_ATTR I2sRx::onOverflow(i2s_chan_handle_t, i2s_event_data_t*, void* context) {
    static_assert(std::atomic<bool>::is_always_lock_free);
    static_cast<std::atomic<bool>*>(context)->store(true, std::memory_order_relaxed);
    return false;
}

bool I2sRx::start() {
    if (!ready_ || running_) return false;
    overflow_->store(false, std::memory_order_relaxed);
    error_ = i2s_channel_enable(channel_);
    running_ = error_ == ESP_OK;
    return running_;
}

bool I2sRx::stop() {
    if (!running_) return true;
    const auto status = i2s_channel_disable(channel_);
    if (status != ESP_OK) {
        error_ = status;
        return false;
    }
    running_ = false;
    error_ = ESP_OK;
    return true;
}

RxBlock I2sRx::read(int16_t* mono, size_t frames) {
    if (!running_ || !mono || frames == 0 || frames > kBlockFrames) return {RxStatus::Error, 0};
    if (overflow_->load(std::memory_order_relaxed)) return {RxStatus::Overrun, 0};

    constexpr size_t frame_bytes = sizeof(int16_t) * 2;
    size_t bytes_read = 0;
    error_ = i2s_channel_read(channel_, stereo_, frames * frame_bytes, &bytes_read, kTimeoutMs);
    if (overflow_->load(std::memory_order_relaxed)) return {RxStatus::Overrun, 0};
    if (error_ == ESP_ERR_TIMEOUT) return {RxStatus::Timeout, 0};
    if (error_ != ESP_OK || bytes_read % frame_bytes != 0 || bytes_read > frames * frame_bytes)
        return {RxStatus::Error, 0};

    const size_t received = bytes_read / frame_bytes;
    for (size_t i = 0; i < received; ++i) mono[i] = stereo_[2 * i + size_t(slot_)];
    return {RxStatus::Data, received};
}

void report(const Capture& recorder, const char* codec_state, const I2sRx* rx) {
    const auto stats = recorder.telemetry();
    ESP_LOGI("audio_capture",
             "CAPTURE codec=%s rx=%s driver=%s state=%u error=%u frames=%zu blocks=%lu"
             " rms=%.2f peak=%lu dc=%.2f clipped=%lu overruns=%lu timeouts=%lu"
             " buffer_bytes=%zu block_max_us=%lu",
             codec_state, !rx || !rx->available() ? "unbound" : rx->running() ? "running" : "idle",
             esp_err_to_name(rx ? rx->driverError() : ESP_ERR_NOT_SUPPORTED),
             unsigned(recorder.state()), unsigned(recorder.error()), stats.frames,
             static_cast<unsigned long>(stats.blocks), stats.rms, static_cast<unsigned long>(stats.peak),
             stats.dc_offset, static_cast<unsigned long>(stats.clipped), static_cast<unsigned long>(stats.overruns),
             static_cast<unsigned long>(stats.timeouts), stats.buffer_bytes, static_cast<unsigned long>(stats.max_block_us));
}

} // namespace smk::p4::capture
