#include "recording_session.h"

namespace smk::p4::capture {

Error RecordingSession::begin(Source* source) {
    if (active() || samples_.info().valid) return Error::InvalidState;
    return recorder_.begin(source, rate_hz_, block_frames_);
}

Error RecordingSession::record(unsigned seconds, uint16_t threshold, uint8_t root_note) {
    if (samples_.info().valid) return Error::InvalidState;
    if (root_note > 127) return Error::InvalidArgument;
    const auto result = recorder_.start(seconds, threshold);
    if (result == Error::None) root_note_ = root_note;
    return result;
}

Error RecordingSession::service() {
    const auto result = recorder_.service();
    if (result == Error::None) samples_.publish(root_note_);
    return result;
}

Error RecordingSession::stop() {
    const auto result = recorder_.stop();
    if (result == Error::None) samples_.publish(root_note_);
    return result;
}

Error RecordingSession::discard() {
    samples_.discard();
    return recorder_.reset();
}

bool RecordingSession::active() const {
    return recorder_.state() == State::Armed || recorder_.state() == State::Recording;
}

} // namespace smk::p4::capture
