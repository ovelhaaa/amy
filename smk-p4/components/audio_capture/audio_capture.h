#pragma once

#include <cstddef>
#include <cstdint>

namespace smk::p4::capture {

enum class State { Unavailable, Idle, Recording, Complete, Failed, Armed };
enum class Error { None, InvalidArgument, InvalidState, Unavailable, NoMemory, Start, Stop, Read, Timeout, Overrun };
enum class RxStatus { Data, Error, Timeout, Overrun };

struct RxBlock {
    RxStatus status;
    size_t frames;
};

// One worker owns the source, recorder, telemetry and PCM until it hands off
// a completed recording. Source reads are bounded and produce signed PCM16.
class Source {
public:
    virtual ~Source() = default;
    virtual bool available() const = 0;
    virtual bool start() = 0;
    virtual bool stop() = 0; // Failure retains ownership so stop can be retried.
    virtual RxBlock read(int16_t* mono, size_t frames) = 0;
};

struct Memory {
    int16_t* (*allocate)(size_t frames);
    void (*release)(int16_t*);
};

struct Telemetry {
    size_t frames = 0;
    size_t buffer_bytes = 0;
    uint32_t blocks = 0;
    uint32_t timeouts = 0;
    uint32_t overruns = 0;
    uint32_t clipped = 0;
    uint32_t max_block_us = 0;
    uint32_t peak = 0;
    uint32_t input_peak = 0;
    uint32_t input_clipped = 0;
    double input_rms = 0;
    double rms = 0;       // PCM16 units, including DC
    double dc_offset = 0; // PCM16 units
};

class Capture {
public:
    static constexpr size_t kMaxSeconds = 5;
    static constexpr unsigned kAbsoluteMaxSeconds = 30;
    using Clock = uint64_t (*)();

    Capture(Memory memory, Clock clock, unsigned max_seconds = kMaxSeconds)
        : memory_(memory), clock_(clock),
          max_seconds_(max_seconds <= kAbsoluteMaxSeconds ? max_seconds : kAbsoluteMaxSeconds) {}
    ~Capture();
    Capture(const Capture&) = delete;
    Capture& operator=(const Capture&) = delete;

    Error begin(Source* source, uint32_t rate_hz, size_t block_frames);
    // The source must outlive this recorder and must not retain read buffers.
    Error start(unsigned seconds, uint16_t threshold = 0);
    Error service();
    Error stop();
    Error reset();
    size_t read(size_t offset, int16_t* destination, size_t frames) const;
    const int16_t* completedData() const { return state_ == State::Complete ? pcm_ : nullptr; }
    bool available() const { return source_ && source_->available(); }
    State state() const { return state_; }
    Error error() const { return error_; }
    Telemetry telemetry() const;

private:
    Error finish(Error error);
    void release();

    Memory memory_;
    Clock clock_;
    unsigned max_seconds_;
    uint16_t threshold_ = 0;
    unsigned loud_blocks_ = 0;
    Source* source_ = nullptr;
    int16_t* pcm_ = nullptr;
    uint32_t rate_hz_ = 0;
    size_t block_frames_ = 0;
    size_t target_ = 0;
    bool running_ = false;
    State state_ = State::Unavailable;
    Error error_ = Error::None;
    Telemetry stats_{};
    int64_t sum_ = 0;
    uint64_t squares_ = 0;
};

} // namespace smk::p4::capture
