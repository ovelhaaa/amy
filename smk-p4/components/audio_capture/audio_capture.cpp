#include "audio_capture.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace smk::p4::capture {

Capture::~Capture() {
    if (running_) source_->stop();
    release();
}

Error Capture::begin(Source* source, uint32_t rate_hz, size_t block_frames) {
    if (running_) return Error::InvalidState;
    if (!memory_.allocate || !memory_.release || !clock_ ||
        rate_hz == 0 || rate_hz > 48000 || block_frames == 0 || block_frames > rate_hz)
        return Error::InvalidArgument;

    source_ = nullptr;
    reset();
    source_ = source;
    rate_hz_ = rate_hz;
    block_frames_ = block_frames;
    if (!available()) {
        state_ = State::Unavailable;
        return error_ = Error::Unavailable;
    }
    state_ = State::Idle;
    return error_ = Error::None;
}

Error Capture::start(unsigned seconds, uint16_t threshold) {
    if (running_) return Error::InvalidState;
    if (seconds == 0 || seconds > max_seconds_ || threshold > INT16_MAX) return Error::InvalidArgument;
    if (reset() != Error::None) return error_;

    target_ = seconds * rate_hz_;
    pcm_ = memory_.allocate(target_);
    if (!pcm_) return finish(Error::NoMemory);
    stats_.buffer_bytes = target_ * sizeof(*pcm_);
    if (!source_->start()) {
        release();
        return finish(Error::Start);
    }

    running_ = true;
    threshold_ = threshold;
    loud_blocks_ = 0;
    state_ = threshold ? State::Armed : State::Recording;
    return Error::None;
}

Error Capture::service() {
    if (state_ != State::Recording && state_ != State::Armed) return Error::InvalidState;

    const auto start_us = clock_();
    const auto want = std::min(block_frames_, target_ - stats_.frames);
    auto* block = pcm_ + stats_.frames;
    const auto result = source_->read(block, want);
    Error error = Error::None;
    if (result.status == RxStatus::Overrun || result.frames > want) {
        ++stats_.overruns;
        error = Error::Overrun;
    } else if (result.status == RxStatus::Timeout) {
        ++stats_.timeouts;
        error = Error::Timeout;
    } else if (result.status != RxStatus::Data || result.frames == 0) {
        error = Error::Read;
    } else {
        uint64_t block_squares = 0;
        int64_t block_sum = 0;
        uint32_t block_peak = 0;
        uint32_t block_clipped = 0;
        size_t above_threshold = 0;
        for (size_t i = 0; i < result.frames; ++i) {
            const int32_t sample = block[i];
            const auto magnitude = uint32_t(sample < 0 ? -sample : sample);
            block_sum += sample;
            block_squares += uint64_t(sample * sample);
            block_peak = std::max(block_peak, magnitude);
            if (magnitude > threshold_) ++above_threshold;
            if (sample == INT16_MIN || sample == INT16_MAX) ++block_clipped;
        }
        stats_.input_peak = block_peak;
        stats_.input_clipped = block_clipped;
        stats_.input_rms = std::sqrt(double(block_squares) / double(result.frames));
        if (state_ == State::Armed) {
            // Mean-centered energy rejects a DC offset. Require two full windows
            // above threshold so a single transient or short read cannot arm it.
            const auto n = int64_t(result.frames);
            const auto energy = int64_t(block_squares) * n - block_sum * block_sum;
            const auto limit = int64_t(threshold_) * threshold_ * n * n;
            const bool loud = result.frames == block_frames_ && energy > limit &&
                              above_threshold >= (result.frames + 7) / 8;
            loud_blocks_ = loud ? loud_blocks_ + 1 : 0;
            if (loud_blocks_ == 2) state_ = State::Recording;
        }
        if (state_ == State::Recording) {
            sum_ += block_sum;
            squares_ += block_squares;
            stats_.peak = std::max(stats_.peak, block_peak);
            stats_.clipped += block_clipped;
            stats_.frames += result.frames;
            ++stats_.blocks;
        }
    }
    const auto elapsed_us = std::min<uint64_t>(clock_() - start_us, UINT32_MAX);
    stats_.max_block_us = std::max(stats_.max_block_us, uint32_t(elapsed_us));
    if (error != Error::None || stats_.frames == target_) return finish(error);
    return Error::None;
}

Error Capture::stop() {
    if (!running_) return error_;
    return finish(error_);
}

Error Capture::reset() {
    if (running_ && !source_->stop()) {
        state_ = State::Failed;
        return error_ = Error::Stop;
    }

    running_ = false;
    release();
    stats_ = {};
    sum_ = 0;
    squares_ = 0;
    const bool ready = available();
    state_ = ready ? State::Idle : State::Unavailable;
    return error_ = ready ? Error::None : Error::Unavailable;
}

Error Capture::finish(Error error) {
    if (running_ && !source_->stop()) {
        state_ = State::Failed;
        return error_ = Error::Stop;
    }

    running_ = false;
    error_ = error;
    state_ = error != Error::None ? State::Failed : stats_.frames ? State::Complete : State::Idle;
    if (state_ != State::Complete) release();
    return error_;
}

void Capture::release() {
    if (pcm_) memory_.release(pcm_);
    pcm_ = nullptr;
    stats_.buffer_bytes = 0;
}

size_t Capture::read(size_t offset, int16_t* destination, size_t frames) const {
    if (state_ != State::Complete || !destination || offset >= stats_.frames) return 0;
    frames = std::min(frames, stats_.frames - offset);
    std::memcpy(destination, pcm_ + offset, frames * sizeof(*pcm_));
    return frames;
}

Telemetry Capture::telemetry() const {
    auto result = stats_;
    if (result.frames != 0) {
        result.rms = std::sqrt(double(squares_) / double(result.frames));
        result.dc_offset = double(sum_) / double(result.frames);
    }
    return result;
}

} // namespace smk::p4::capture
