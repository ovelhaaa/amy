#pragma once

#include "audio_capture.h"

namespace smk::p4::capture {

struct TakeHandle {
    uint32_t id = 0;
    uint64_t generation = 0;
};

struct TakeInfo {
    TakeHandle handle;
    uint32_t rate_hz = 0;
    uint8_t channels = 1;
    uint8_t bits_per_sample = 16;
    uint8_t root_note = 60;
    size_t frames = 0;
    uint64_t duration_us = 0;
    uint32_t peak = 0;
    double rms = 0;
    bool valid = false;
};

// One task owns both objects. Consumers run synchronously on that task and
// read through a checked handle. No pointer into the recorder escapes.
class SampleStore {
public:
    SampleStore(const Capture& recorder, uint32_t rate_hz)
        : recorder_(recorder), rate_hz_(rate_hz) {}

    void publish(uint8_t root_note);
    void discard() { take_.valid = false; }
    TakeInfo info() const { return take_; }
    size_t read(TakeHandle handle, size_t offset, int16_t* pcm, size_t frames) const;

private:
    const Capture& recorder_;
    uint32_t rate_hz_;
    TakeInfo take_{};
};

} // namespace smk::p4::capture
