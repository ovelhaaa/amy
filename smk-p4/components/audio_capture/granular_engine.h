#pragma once

#include "pcm_dsp.h"
#include <array>

namespace smk::p4::grain {

enum class Window : uint8_t { Hann, Triangle, Trapezoid, Pluck };
enum class Schedule : uint8_t { Regular, Random, Jitter };
enum class Edge : uint8_t { Wrap, Clamp, Reflect, Fade, SmoothWrap };
enum class PitchSpread : uint8_t { Continuous, Semitone, Octave, FifthOctave, Unison, Fifth, Scale, Chord };
enum class Energy : uint8_t { Fixed, Estimated, Measured, Dynamics };
enum class Allocation : uint8_t { Fixed, Fair, Reserve };
enum class Distribution : uint8_t { Uniform, Triangle, Centered };

// A bounded pitch-class set supplied by the caller. Zero means no context.
float harmonicDetune(float note, float proposed, float limit, uint16_t mask);

struct Parameters {
    float position = .35f, size_ms = 105, density_hz = 21, spray = .08f;
    float pitch = 0, pitch_spread = .13f, size_spread = .1f, stereo_spread = .8f;
    float scan = .06f, reverse = 0, jitter = .15f, attack_ms = 35, release_ms = 300, gain = .65f;
    Window window = Window::Hann;
    Schedule schedule = Schedule::Jitter;
    Edge edge = Edge::Wrap;
    PitchSpread spread = PitchSpread::Continuous;
    Energy energy = Energy::Dynamics;
    Allocation allocation = Allocation::Reserve;
    Distribution distribution = Distribution::Uniform;
    bool freeze = false, cubic = false, legacy_position = false, continuous_pitch = false;
};

struct Metrics {
    uint64_t frames = 0, fired = 0, ended = 0, dropped = 0, clipped = 0;
    uint64_t saturated = 0, rejected_notes = 0, dropped_capacity = 0, dropped_fairness = 0;
    uint64_t grain_frames = 0, guard_frames = 0;
    unsigned eligible = 0, first_grain_max_frames = 0, first_audible_max_frames = 0;
    unsigned active = 0, peak_active = 0, emitters = 0;
    float peak = 0, power = 0, compensation = 1;
    float peak_guard = 1, minimum_guard = 1, estimated_energy = 0, observed_energy = 0;
};

struct GrainState {
    float start, cursor, distance;
    int direction;
    uint32_t age, duration;
    unsigned emitter;
};

struct EmitterState {
    uint64_t identity;
    unsigned slot;
    uint8_t midi, channel;
    sample::Envelope::Stage stage;
    bool held;
    float envelope, bend;
    bool audible;
    unsigned grains, first_grain_frames, first_audible_frames;
    uint64_t fired, grain_frames, age_frames;
};

class Engine {
public:
#ifdef ESP_PLATFORM
    static constexpr unsigned kMaxGrains = 32;
#else
    static constexpr unsigned kMaxGrains = 64;
#endif
    static constexpr unsigned kMaxEmitters = 8;

    bool begin(unsigned rate_hz, unsigned capacity = 16, unsigned emitters = 4);
    void reset();
    // Single render owner. Caller retains immutable PCM until the next bind.
    bool bind(sample::View view);
    bool region(uint32_t begin, uint32_t end);
    void root(uint8_t note) { if (note < 128) sample_.root = note; }
    sample::Region region() const { return region_; }
    void parameters(Parameters p);
    const Parameters& parameters() const { return params_; }
    void seed(uint32_t value);
    void scaleMask(uint16_t mask) { scale_mask_ = mask & 0xfff; }
    bool note(uint64_t identity, uint8_t channel, uint8_t midi, uint8_t velocity, int16_t bend = 0,
              uint32_t source = 0, uint16_t chord_mask = 0);
    void off(uint64_t identity, bool hold = false);
    void bend(uint64_t identity, int16_t value);
    void bendChannel(uint8_t channel, int16_t value, uint32_t source = 0);
    void sustain(uint8_t channel, bool down);
    void panic(bool fade = true);
    // Interleaved stereo. Both formats use the same renderer and frame clock.
    void render(float* output, unsigned frames);
    void render(int16_t* output, unsigned frames);
    unsigned capacity() const { return capacity_; }
    unsigned emitterCapacity() const { return emitter_limit_; }
    unsigned available() const;
    float scanPosition() const;
    const Metrics& metrics() const { return metrics_; }
    unsigned snapshot(GrainState* grains, unsigned limit) const;
    unsigned emitterSnapshot(EmitterState* states, unsigned limit) const;

private:
    struct Emitter {
        uint64_t id = 0;
        uint32_t source = 0;
        double next = 0;
        uint64_t started_at = 0, fired = 0, grain_frames = 0;
        unsigned first_grain_frames = 0, first_audible_frames = 0;
        bool audible = false;
        float velocity = 0, bend = 0, envelope = 0;
        double pitch_ratio = 1, pitch_step = 0;
        float last_l = 0, last_r = 0, tail_l = 0, tail_r = 0, tail = 0;
        unsigned grains = 0, continuous_grains = 0;
        uint16_t chord_mask = 0;
        uint8_t channel = 0, midi = 0;
        bool active = false, held = false, releasing = false;
        sample::Envelope shape;
    };
    struct Grain {
        double phase = 0, step = 0, period = 1, base_step = 0;
        sample::Region region{};
        float start = 0, rate = 0, left = 0, right = 0, window_step = 0;
        unsigned age = 0, duration = 0, emitter = 0;
        Window window = Window::Hann;
        Edge edge = Edge::Wrap;
        bool active = false, cubic = false, continuous_pitch = false;
        int direction = 1;
    };
    template<class Output> void renderBlock(Output* output, unsigned frames);
    void clearVoices();
    void release(Emitter& emitter);
    bool fire(unsigned emitter, unsigned reserved, unsigned share);
    void tick(float& left, float& right);
    float window(const Grain& grain) const;
    double cursor(const Grain& grain) const;
    float uniform();
    float spread();
    unsigned milliseconds(float value) const;

    sample::View sample_{};
    sample::Region region_{};
    Parameters params_{};
    Metrics metrics_{};
    std::array<Emitter, kMaxEmitters> emitters_{};
    std::array<Grain, kMaxGrains> grains_{};
    std::array<float, 257> hann_{};
    std::array<bool, 16> sustain_{};
    unsigned rate_ = 0, attack_ = 1, release_ = 1, capacity_ = 0, emitter_limit_ = 0, rotation_ = 0;
    uint32_t seed_ = 1, random_ = 1;
    uint16_t scale_mask_ = 0;
    float smoothing_ = 0, energy_alpha_ = 0, position_ = 0, scan_ = 0, density_ = 0, gain_ = 0, pitch_ = 0;
    float guard_ = 1, energy_ = 0, hold_l_ = 0, hold_r_ = 0, last_l_ = 0, last_r_ = 0, tail_ = 0, tail_step_ = 0;
    double scan_offset_ = 0, source_ratio_ = 1;
};

} // namespace smk::p4::grain
