#pragma once

#include "sample_store.h"

namespace smk::p4::capture {

// Mutating calls and synchronous readers are confined to the capture owner.
class RecordingSession {
public:
    RecordingSession(Memory memory, Capture::Clock clock, uint32_t rate_hz,
                     size_t block_frames, unsigned max_seconds)
        : recorder_(memory, clock, max_seconds), samples_(recorder_, rate_hz),
          rate_hz_(rate_hz), block_frames_(block_frames) {}

    Error begin(Source* source);
    Error record(unsigned seconds, uint16_t threshold, uint8_t root_note);
    Error service();
    Error stop();
    Error discard();

    bool active() const;
    const Capture& recorder() const { return recorder_; }
    const SampleStore& samples() const { return samples_; }

private:
    Capture recorder_;
    SampleStore samples_;
    uint32_t rate_hz_;
    size_t block_frames_;
    uint8_t root_note_ = 60;
};

} // namespace smk::p4::capture
