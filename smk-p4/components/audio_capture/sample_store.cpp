#include "sample_store.h"

namespace smk::p4::capture {

void SampleStore::publish(uint8_t root_note) {
    if (take_.valid || recorder_.state() != State::Complete || !rate_hz_ || root_note > 127) return;
    const auto stats = recorder_.telemetry();
    take_.handle.id = 1;
    ++take_.handle.generation;
    take_.rate_hz = rate_hz_;
    take_.root_note = root_note;
    take_.frames = stats.frames;
    take_.duration_us = uint64_t(stats.frames) * 1000000 / rate_hz_;
    take_.peak = stats.peak;
    take_.rms = stats.rms;
    take_.valid = true;
}

size_t SampleStore::read(TakeHandle handle, size_t offset, int16_t* pcm, size_t frames) const {
    if (!take_.valid || handle.id != take_.handle.id || handle.generation != take_.handle.generation)
        return 0;
    return recorder_.read(offset, pcm, frames);
}

} // namespace smk::p4::capture
