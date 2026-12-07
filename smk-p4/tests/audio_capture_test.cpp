#include "audio_capture.h"
#include "capture_idf.h"
#include "esp_heap_caps.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <cstring>

using namespace smk::p4::capture;

namespace {

size_t allocated = 0;
bool fail_allocation = false;
uint64_t now_us = 0;
int16_t* alloc(size_t frames) {
    assert(!allocated);
    if (fail_allocation) return nullptr;
    allocated = frames;
    return static_cast<int16_t*>(std::malloc(frames * sizeof(int16_t)));
}
void release(int16_t* pcm) {
    assert(pcm && allocated);
    allocated = 0;
    std::free(pcm);
}
uint64_t clockUsTest() { return now_us; }

struct TestSource : Source {
    bool present = true, started = false, start_ok = true, stop_ok = true;
    RxStatus status = RxStatus::Data;
    bool oversized = false;
    unsigned reads = 0;
    bool available() const override { return present; }
    bool start() override { return started = start_ok; }
    bool stop() override {
        if (stop_ok) started = false;
        return stop_ok;
    }
    RxBlock read(int16_t* dest, size_t frames) override {
        assert(started && frames <= 3);
        now_us += 13;
        ++reads;
        if (oversized) return {RxStatus::Data, frames + 1};
        if (status != RxStatus::Data) return {status, 0};
        constexpr int16_t waveform[] = {INT16_MIN, INT16_MAX, 1000};
        std::copy_n(waveform, frames, dest);
        return {RxStatus::Data, frames};
    }
};

void recorderTest() {
    TestSource source;
    Capture recorder({alloc, release}, clockUsTest);
    assert(recorder.begin(nullptr, 5, 3) == Error::Unavailable);
    assert(recorder.state() == State::Unavailable && !recorder.available());
    assert(recorder.start(1) == Error::Unavailable && allocated == 0);
    source.present = false;
    assert(recorder.begin(&source, 5, 3) == Error::Unavailable);
    source.present = true;
    assert(recorder.begin(&source, 5, 3) == Error::None);
    assert(recorder.state() == State::Idle && recorder.available() && recorder.error() == Error::None);
    assert(recorder.service() == Error::InvalidState);
    assert(recorder.start(0) == Error::InvalidArgument);
    assert(recorder.start(6) == Error::InvalidArgument);
    fail_allocation = true;
    assert(recorder.start(1) == Error::NoMemory && !source.started);
    fail_allocation = false;
    source.start_ok = false;
    assert(recorder.start(1) == Error::Start && allocated == 0);
    source.start_ok = true;
    assert(recorder.start(1) == Error::None && allocated == 5);
    assert(recorder.start(1) == Error::InvalidState);
    std::array<int16_t, 6> pcm{};
    assert(recorder.service() == Error::None);
    assert(recorder.read(0, pcm.data(), pcm.size()) == 0);
    assert(recorder.service() == Error::None);
    assert(recorder.state() == State::Complete && !source.started && source.reads == 2);
    assert(recorder.read(0, pcm.data(), pcm.size()) == 5 && pcm[5] == 0);
    assert((pcm == std::array<int16_t, 6>{INT16_MIN, INT16_MAX, 1000, INT16_MIN, INT16_MAX, 0}));
    assert(recorder.read(4, pcm.data(), 2) == 1 && pcm[0] == INT16_MAX);
    assert(recorder.read(5, pcm.data(), 1) == 0);
    const auto stats = recorder.telemetry();
    assert(stats.peak == 32768 && stats.clipped == 4 && stats.buffer_bytes == 10);
    assert(stats.frames == 5 && stats.blocks == 2 && stats.max_block_us == 13);
    assert(std::abs(stats.dc_offset - 199.6) < 0.0001);
    assert(std::abs(stats.rms - std::sqrt((32768.0 * 32768 + 32767.0 * 32767) * 0.4 + 200000)) < 0.0001);
    assert(recorder.reset() == Error::None && allocated == 0);
    assert(recorder.begin(&source, 48000, 3) == Error::None);
    assert(recorder.start(5) == Error::None && allocated == 240000);
    assert(recorder.service() == Error::None && recorder.stop() == Error::None);
    assert(recorder.state() == State::Complete && recorder.telemetry().frames == 3);

    for (auto status : {RxStatus::Timeout, RxStatus::Overrun, RxStatus::Error}) {
        source.status = status;
        assert(recorder.start(1) == Error::None);
        const auto expected = status == RxStatus::Timeout ? Error::Timeout :
                              status == RxStatus::Overrun ? Error::Overrun : Error::Read;
        assert(recorder.service() == expected && !source.started);
        assert(recorder.state() == State::Failed);
        assert(recorder.telemetry().timeouts == unsigned(status == RxStatus::Timeout));
        assert(recorder.telemetry().overruns == unsigned(status == RxStatus::Overrun));
        assert(recorder.read(0, pcm.data(), 1) == 0);
    }
    source.status = RxStatus::Data;
    source.oversized = true;
    assert(recorder.start(1) == Error::None);
    assert(recorder.service() == Error::Overrun);
    source.oversized = false;
    assert(recorder.start(1) == Error::None);
    source.stop_ok = false;
    assert(recorder.reset() == Error::Stop && source.started && allocated);
    assert(recorder.start(1) == Error::InvalidState);
    source.stop_ok = true;
    assert(recorder.reset() == Error::None && !source.started && allocated == 0);
}

bool rx_reserved = false, rx_running = false;
i2s_event_callbacks_t callbacks{};
void* irq_context = nullptr;
esp_err_t read_status = ESP_OK;
esp_err_t init_status = ESP_OK;
bool bad_size = false, overflow_in_read = false;

void rxTest() {
    i2s_std_config_t config{};
    config.slot_cfg = {I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO};
    config.gpio_cfg.dout = I2S_GPIO_UNUSED;
    config.gpio_cfg.din = 9;
    for (auto slot : {Slot::Left, Slot::Right}) {
        I2sRx rx;
        assert(rx.begin(0, 0, config, slot) == ESP_ERR_INVALID_ARG && !rx_reserved);
        init_status = ESP_FAIL;
        assert(rx.begin(1, 0, config, slot) == ESP_FAIL && !rx_reserved);
        init_status = ESP_OK;
        assert(rx.begin(1, 0, config, slot) == ESP_OK && rx.available());
        Capture recorder(psramMemory(), clockUsTest);
        assert(recorder.begin(&rx, 48000, I2sRx::kBlockFrames) == Error::None);
        assert(recorder.start(1) == Error::None && rx.running());
        assert(mock_heap_caps == (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        assert(recorder.service() == Error::None && recorder.stop() == Error::None);
        std::array<int16_t, 2> pcm{};
        assert(recorder.read(0, pcm.data(), pcm.size()) == 2);
        assert(pcm[0] == (slot == Slot::Left ? INT16_MIN : INT16_MAX));
        assert(pcm[1] == pcm[0]);

        assert(recorder.start(5) == Error::None);
        constexpr size_t frames = 5 * 48000;
        constexpr size_t blocks = (frames + I2sRx::kBlockFrames - 1) / I2sRx::kBlockFrames;
        for (size_t i = 0; i < blocks; ++i) {
            assert(recorder.state() == State::Recording);
            assert(recorder.service() == Error::None);
        }
        assert(recorder.state() == State::Complete && !rx.running());
        assert(recorder.telemetry().frames == frames && recorder.telemetry().blocks == blocks);
        assert(recorder.read(frames - 1, pcm.data(), pcm.size()) == 1);

        assert(recorder.start(1) == Error::None);
        callbacks.on_recv_q_ovf(nullptr, nullptr, irq_context);
        assert(recorder.service() == Error::Overrun && !rx.running());
        assert(recorder.start(1) == Error::None);
        overflow_in_read = true;
        assert(recorder.service() == Error::Overrun && !rx.running());
        overflow_in_read = false;
        assert(recorder.start(1) == Error::None);
        read_status = ESP_ERR_TIMEOUT;
        assert(recorder.service() == Error::Timeout && !rx.running());
        read_status = ESP_OK;
        assert(recorder.start(1) == Error::None);
        bad_size = true;
        assert(recorder.service() == Error::Read && !rx.running());
        bad_size = false;
        assert(recorder.reset() == Error::None);
        assert(rx.end() == ESP_OK && !rx.available() && !rx_reserved);
        assert(rx.begin(1, 0, config, slot) == ESP_OK && rx.available());
    }
    assert(!rx_reserved);
}

} // namespace

esp_err_t i2s_new_channel(const i2s_chan_config_t* config, i2s_chan_handle_t* tx, void* rx) {
    assert(!tx && !rx_reserved && config->id == 1 && config->role == I2S_ROLE_MASTER);
    assert(config->dma_desc_num == 4 && config->dma_frame_num == 256);
    rx_reserved = true;
    *static_cast<i2s_chan_handle_t*>(rx) = &rx_reserved;
    return ESP_OK;
}
esp_err_t i2s_del_channel(i2s_chan_handle_t) {
    assert(rx_reserved && !rx_running);
    rx_reserved = false;
    return ESP_OK;
}
esp_err_t i2s_channel_init_std_mode(i2s_chan_handle_t, const i2s_std_config_t*) { return init_status; }
esp_err_t i2s_channel_register_event_callback(i2s_chan_handle_t, const i2s_event_callbacks_t* handlers, void* context) {
    callbacks = *handlers;
    irq_context = context;
    return ESP_OK;
}
esp_err_t i2s_channel_enable(i2s_chan_handle_t) {
    assert(!rx_running);
    rx_running = true;
    return ESP_OK;
}
esp_err_t i2s_channel_disable(i2s_chan_handle_t) {
    assert(rx_running);
    rx_running = false;
    return ESP_OK;
}
esp_err_t i2s_channel_read(i2s_chan_handle_t, void* output, size_t bytes, size_t* read, uint32_t timeout) {
    assert(rx_running && (bytes == 1024 || bytes == 512) && timeout == 25);
    if (overflow_in_read) callbacks.on_recv_q_ovf(nullptr, nullptr, irq_context);
    if (read_status != ESP_OK) return read_status;
    auto* pcm = static_cast<int16_t*>(output);
    for (size_t i = 0; i < bytes / 4; ++i) {
        pcm[2 * i] = INT16_MIN;
        pcm[2 * i + 1] = INT16_MAX;
    }
    *read = bad_size ? bytes - 1 : bytes;
    return ESP_OK;
}

int main() {
    recorderTest();
    assert(allocated == 0);
    rxTest();
}
