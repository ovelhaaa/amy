#pragma once
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace smk::p4::sample {

enum class Origin : uint8_t { Recording, File, Fixture };
struct View {
    const int16_t* pcm = nullptr;
    uint32_t frames = 0, rate = 0, generation = 0;
    uint8_t channels = 1, root = 60;
    Origin origin = Origin::Fixture;
    char name[64]{};
    uint32_t id = 0, start = 0, end = 0, loop_start = 0, loop_end = 0;
    uint32_t peak = 0;
    float rms = 0;
    explicit operator bool() const {
        return pcm && frames && frames <= 2880000 && rate >= 8000 && rate <= 96000 &&
               (channels == 1 || channels == 2) && root < 128;
    }
};

// Storage owns slot construction and reclamation. The audio owner exclusively
// consumes the publication and returns the prior slot with release ordering.
class Samples {
public:
    using Free = void (*)(const int16_t*);
    bool offer(View view, Free release = nullptr, uint32_t* generation = nullptr) {
        for (unsigned i = 0; i < 3; ++i) {
            auto& slot = slots_[i];
            if (slot.state.load(std::memory_order_acquire) != FreeSlot) continue;
            if (++generation_ == 0) ++generation_;
            view.generation = generation_;
            view.id = i + 1;
            if (!view.end) view.end = view.frames;
            slot.view = view;
            slot.free = release;
            slot.state.store(Occupied, std::memory_order_relaxed);
            const auto old = pending_.exchange(i + 1, std::memory_order_acq_rel);
            if (old) slots_[old - 1].state.store(Returned, std::memory_order_release);
            if (generation) *generation = view.generation;
            return true;
        }
        return false;
    }
    bool acquire(View& view) {
        const auto index = pending_.exchange(0, std::memory_order_acq_rel);
        if (!index) return false;
        returnActive();
        active_ = index;
        view = slots_[index - 1].view;
        return true;
    }
    void returnActive() {
        if (active_) slots_[active_ - 1].state.store(Returned, std::memory_order_release);
        active_ = 0;
    }
    void reap() {
        for (auto& slot : slots_) {
            if (slot.state.load(std::memory_order_acquire) != Returned) continue;
            if (slot.free) slot.free(slot.view.pcm);
            slot.view = {};
            slot.free = nullptr;
            slot.state.store(FreeSlot, std::memory_order_relaxed);
        }
    }
    unsigned references() const {
        unsigned count = 0;
        for (const auto& slot : slots_)
            if (slot.state.load(std::memory_order_acquire) == Occupied) ++count;
        return count;
    }
    bool pins(const int16_t* pcm) const {
        if (!pcm) return false;
        for (const auto& slot : slots_)
            if (slot.state.load(std::memory_order_acquire) == Occupied && slot.view.pcm == pcm)
                return true;
        return false;
    }

private:
    enum { FreeSlot, Occupied, Returned };
    struct Slot { View view; Free free = nullptr; std::atomic<unsigned> state{FreeSlot}; };
    Slot slots_[3]{};
    std::atomic<unsigned> pending_{0};
    uint32_t generation_ = 0;
    unsigned active_ = 0;
};
static_assert(std::atomic<unsigned>::is_always_lock_free);

enum class LoopMode : uint8_t { Off, Forward, PingPong };

struct Parameters {
    uint8_t start = 0, end = 127, pitch = 64, root = 60;
    uint8_t attack = 0, release = 15, pan = 64, gain = 100;
    bool reverse = false, one_shot = false;
#ifdef CONFIG_SMKP4_SAMPLE_G2
    uint8_t loop_start = 0, loop_end = 127, decay = 12, sustain = 110, crossfade = 25;
    uint8_t bits = 42, rate = 91, tone = 48;
    LoopMode loop = LoopMode::Off;
    bool curved = false, cubic = false, vintage = false, dither = false, saturation = false;
#endif
};

class Player {
public:
    static constexpr unsigned kRate = 48000;
    void bind(View view) {
        stop();
        sample_ = view;
        parameters_ = {};
        parameters_.root = view.root;
    }
    const Parameters& parameters() const { return parameters_; }
    void parameters(Parameters value) {
        for (auto* parameter : {&value.start, &value.end, &value.pitch, &value.root,
                                &value.attack, &value.release, &value.pan, &value.gain})
            *parameter = std::min<uint8_t>(*parameter, 127);
        parameters_ = value;
        if (active_) {
            voice_.gain = value.gain;
            voice_.pan = value.pan;
            if (voice_.pitch != value.pitch || voice_.root != value.root) {
                voice_.pitch = value.pitch;
                voice_.root = value.root;
                bendTo(identity_, bend_);
            }
        }
    }
    bool active() const { return active_; }
    unsigned identity() const { return identity_; }
    uint8_t midiNote() const { return note_; }
    double position() const { return position_; }
    double ratio() const { return ratio_; }
    void clear() { active_ = false; tail_frames_ = 0; last_[0] = last_[1] = 0; }
    void stop() {
        if (active_) {
            tail_frames_ = kFade;
            tail_[0] = last_[0];
            tail_[1] = last_[1];
        }
        active_ = false;
    }
    void note(unsigned identity, uint8_t note, uint8_t velocity, int16_t bend = 0,
              bool audition = false) {
        if (!sample_ || note > 127 || !velocity || velocity > 127) return;
        if (active_) stop();
        identity_ = identity;
        voice_ = parameters_;
        const uint32_t start = std::min(sample_.start, sample_.frames - 1);
        const uint32_t end = std::clamp(sample_.end ? sample_.end : sample_.frames, start + 1, sample_.frames);
        const uint32_t width = end - start;
        first_ = start + uint32_t(uint64_t(width - 1) * voice_.start / 127);
        last_frame_ = start + uint32_t(uint64_t(width - 1) * voice_.end / 127);
        last_frame_ = std::max(first_, last_frame_);
        position_ = voice_.reverse ? last_frame_ : first_;
        note_ = note;
        audition_ = audition;
        bendTo(identity, bend);
        level_ = velocity * (0.8f / 127.f);
        attack_frames_ = kFade + unsigned(voice_.attack) * 48;
        release_frames_ = kFade + unsigned(voice_.release) * 96;
        age_ = 0;
        release_left_ = 0;
        fresh_gain_ = true;
        active_ = true;
    }
    void bendTo(unsigned identity, int16_t bend) {
        if (identity != identity_) return;
        bend_ = bend;
        const float pitch = (int(voice_.pitch) - 64) * (12.f / 64);
        const float semitones = audition_ ? 0.f : int(note_) - int(voice_.root) +
            pitch + std::clamp<int>(bend, -8192, 8191) * (2.f / 8192);
        ratio_ = (double(sample_.rate) / kRate) * std::exp2(semitones / 12.f);
    }
    void off(unsigned identity) {
        if (active_ && identity == identity_ && !voice_.one_shot && !audition_ && !release_left_) {
            release_level_ = std::min(1.f, float(age_) / attack_frames_);
            release_left_ = release_frames_;
        }
    }
    void render(int16_t* output, size_t frames) {
        const float pan = (int(voice_.pan) - 64) / (voice_.pan < 64 ? 64.f : 63.f);
        const float left_gain = level_ * (voice_.gain / 127.f) * (1.f - std::max(pan, 0.f));
        const float right_gain = level_ * (voice_.gain / 127.f) * (1.f + std::min(pan, 0.f));
        const float inv_attack = 1.f / attack_frames_;
        const float inv_release = 1.f / release_frames_;
        const double edge_step = 1.0 / (ratio_ * kFade);
        const size_t slew_frames = std::min<size_t>(frames, kFade);
        float left_level = fresh_gain_ ? left_gain : last_gain_[0];
        float right_level = fresh_gain_ ? right_gain : last_gain_[1];
        const float left_step = slew_frames ? (left_gain - left_level) / slew_frames : 0;
        const float right_step = slew_frames ? (right_gain - right_level) / slew_frames : 0;
        fresh_gain_ = false;
        last_gain_[0] = left_gain;
        last_gain_[1] = right_gain;
        for (size_t i = 0; i < frames; ++i) {
            float left = 0, right = 0;
            if (active_) {
                if (i < slew_frames) {
                    left_level += left_step;
                    right_level += right_step;
                } else {
                    left_level = left_gain;
                    right_level = right_gain;
                }
                const auto index = uint32_t(position_);
                const auto next = std::min(index + 1, last_frame_);
                const float fraction = float(position_ - index);
                const double distance = voice_.reverse ? position_ - first_ : last_frame_ - position_;
                const float edge = std::min(1.f, float(distance * edge_step));
                const float shape = release_left_ ? release_level_ * float(release_left_) * inv_release :
                    std::min(1.f, float(age_) * inv_attack);
                left = interpolate(index, next, 0, fraction) * (shape * edge * left_level);
                right = interpolate(index, next, sample_.channels - 1, fraction) * (shape * edge * right_level);
                position_ += voice_.reverse ? -ratio_ : ratio_;
                if (age_ < attack_frames_) ++age_;
                if ((release_left_ && --release_left_ == 0) || position_ < first_ || position_ > last_frame_)
                    active_ = false;
            }
            last_[0] = left;
            last_[1] = right;
            if (tail_frames_) {
                const float fade = float(tail_frames_--) / kFade;
                left += tail_[0] * fade;
                right += tail_[1] * fade;
            }
            output[2*i] = int16_t(std::clamp(left, -32768.f, 32767.f));
            output[2*i+1] = int16_t(std::clamp(right, -32768.f, 32767.f));
        }
    }

private:
    static constexpr unsigned kFade = 64;
    float interpolate(uint32_t index, uint32_t next, uint8_t channel, float fraction) const {
        const float a = sample_.pcm[size_t(index) * sample_.channels + channel];
        const float b = sample_.pcm[size_t(next) * sample_.channels + channel];
        return a + (b - a) * fraction;
    }
    View sample_{};
    Parameters parameters_{}, voice_{};
    unsigned identity_ = 0, age_ = 0, attack_frames_ = kFade, release_frames_ = kFade;
    unsigned release_left_ = 0, tail_frames_ = 0;
    float level_ = 0, release_level_ = 0, last_[2]{}, tail_[2]{}, last_gain_[2]{};
    uint8_t note_ = 0;
    int16_t bend_ = 0;
    uint32_t first_ = 0, last_frame_ = 0;
    double position_ = 0, ratio_ = 1;
    bool active_ = false, audition_ = false, fresh_gain_ = true;
};

enum class Engine : uint8_t { Amy, Pcm
#ifdef CONFIG_SMKP4_GRANULAR_G3
    , Granular
#endif
};
enum class Action : uint8_t { Amy, Pcm, Play, Stop, Reverse, Root, Knob, Gate,
                              Loop, Vintage, Cubic, Curve, Dither, Saturation, Playback
#ifdef CONFIG_SMKP4_GRANULAR_G3
    , Granular, GrainFreeze, GrainKnob, GrainReverse, GrainPlay, GrainHold
#endif
};
#ifdef CONFIG_SMKP4_GRANULAR_G3
inline constexpr unsigned kGrainPool = 16, kGrainEmitters = 4, kGrainKnobs = 8, kGrainPages = 3;
struct GrainMarker {
    uint16_t start = 0, cursor = 0;
    uint8_t emitter = 0, life = 0;
    bool reverse = false;
};
struct GrainVisual {
    uint32_t generation = 0;
    uint8_t count = 0;
    GrainMarker markers[kGrainPool]{};
};
#endif
struct Command { Action action; uint8_t id = 0, value = 0; uint32_t generation = 0; };
struct Status {
    Engine engine = Engine::Amy, requested = Engine::Amy;
    View sample;
    Parameters parameters;
    uint32_t generation = 1, rejected = 0;
    bool transitioning = false, playing = false;
#ifdef CONFIG_SMKP4_SAMPLE_G2
    uint64_t note_identity = 0;
    unsigned active_voices = 0, capacity = 0, steals = 0;
#else
    unsigned note_identity = 0;
#endif
#ifdef CONFIG_SMKP4_GRANULAR_G3
    uint64_t grain_fired = 0, grain_dropped = 0, grain_saturated = 0, grain_clipped = 0;
    uint64_t grain_capacity_drops = 0, grain_fairness_drops = 0;
    uint32_t grain_render_max_us = 0, grain_first_max_frames = 0, grain_visual_drops = 0;
    uint64_t grain_frames = 0;
    float grain_density_hz = 0;
    unsigned grains = 0, grain_peak = 0, grain_pool = 0;
    float grain_rms = 0, grain_pcm_peak = 0, grain_gain = 1, grain_render_mean_us = 0;
    uint8_t grain_controls[kGrainKnobs * kGrainPages]{};
    uint8_t grain_root = 60;
    uint32_t grain_region_start = 0, grain_region_end = 0;
    float grain_position = 0, grain_spray = 0, grain_guard = 1;
    bool frozen = false, grain_holding = false, grain_sustain = false, grain_audition = false;
#endif
    uint8_t midi_note = 0;
    double position = 0, ratio = 1;
};

template<class T, unsigned N>
class Pipe {
public:
    bool push(const T& item) {
        const auto write = write_.load(std::memory_order_relaxed);
        const auto next = (write + 1) % N;
        if (next == read_.load(std::memory_order_acquire)) return false;
        items_[write] = item;
        write_.store(next, std::memory_order_release);
        return true;
    }
    bool pop(T& item) {
        const auto read = read_.load(std::memory_order_relaxed);
        if (read == write_.load(std::memory_order_acquire)) return false;
        item = items_[read];
        read_.store((read + 1) % N, std::memory_order_release);
        return true;
    }
private:
    std::atomic<unsigned> read_{0}, write_{0};
    T items_[N]{};
};

inline Samples samples;
inline Pipe<Command, 17> commands;
#ifdef CONFIG_SMKP4_GRANULAR_G3
inline Pipe<GrainVisual, 3> grain_visuals;
#endif
inline std::atomic<bool> stop_requested{false};
inline Status confirmed; // Control task only. Updated from the Audio Owner snapshot.
inline unsigned command_drops = 0; // Control task only.
inline bool request(Action action, uint8_t value = 0, uint8_t id = 0) {
    if (action == Action::Stop) {
        stop_requested.store(true, std::memory_order_release);
        return true;
    }
    if (commands.push({action, id, value, confirmed.generation})) return true;
    ++command_drops;
    return false;
}

} // namespace smk::p4::sample
