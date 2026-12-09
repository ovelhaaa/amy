#pragma once
#include "pcm_sample.h"
#ifdef CONFIG_SMKP4_SAMPLE_G2
#include "polyphonic_player.h"
#endif
#ifdef CONFIG_SMKP4_GRANULAR_G3
#include "grain_controls.h"
#endif

namespace smk::p4::sample {

// The runtime calls beginBlock, dispatches its existing note policy, renders
// one engine, then calls finishBlock. No callback runs on the output task.
class Router {
public:
    explicit Router(Samples& bank) : bank_(bank) {
#ifdef CONFIG_SMKP4_GRANULAR_G3
        grain_.begin(Player::kRate, kGrainPool, kGrainEmitters);
        syncGrainControls();
#endif
    }
    ~Router() { bank_.returnActive(); }
    Router(const Router&) = delete;
    Router& operator=(const Router&) = delete;

    void reset() {
        bank_.returnActive();
        view_ = {};
        player_.bind({});
        player_.clear();
#ifdef CONFIG_SMKP4_GRANULAR_G3
        grain_.reset();
        grain_render_count_ = 0;
#endif
        const auto generation = state_.generation;
        state_ = {};
        state_.generation = generation;
#ifdef CONFIG_SMKP4_GRANULAR_G3
        syncGrainControls();
        grain_visual_frames_ = 0;
#endif
        panic();
        faded_out_ = false;
        fade_in_ = false;
    }

    bool beginBlock() {
        View next;
        const bool replaced = bank_.acquire(next);
        if (replaced) {
            audition_ = false;
            view_ = next;
            player_.bind(view_);
#ifdef CONFIG_SMKP4_GRANULAR_G3
            grain_.bind(view_);
            if (view_) {
                state_.grain_root = view_.root;
                state_.grain_controls[12] = view_.root;
                syncGrainRegion();
            }
            state_.grain_holding = state_.grain_audition = false;
#endif
            state_.sample = view_;
            state_.sample.pcm = nullptr;
            if (++state_.generation == 0) ++state_.generation;
            if (!view_ && sampled()) state_.requested = Engine::Amy;
        }
        if (!faded_out_) return replaced && sampled();
        faded_out_ = false;
        if (state_.requested != Engine::Amy && !view_) state_.requested = Engine::Amy;
#ifdef CONFIG_SMKP4_GRANULAR_G3
        if (granular() && state_.requested != Engine::Granular) {
            grain_.panic(false);
            state_.grain_holding = state_.grain_audition = false;
        }
#endif
        state_.engine = state_.requested;
        if (++state_.generation == 0) ++state_.generation;
        fade_in_ = true;
        return true;
    }

    void command(Command c) {
        if (c.generation != state_.generation && c.action != Action::Stop) {
            ++state_.rejected;
            return;
        }
        auto p = player_.parameters();
        switch (c.action) {
            case Action::Amy: state_.requested = Engine::Amy; audition_ = false; break;
            case Action::Pcm:
            case Action::Play:
                if (!view_) { ++state_.rejected; return; }
                state_.requested = Engine::Pcm;
                audition_ = c.action == Action::Play;
                break;
#ifdef CONFIG_SMKP4_GRANULAR_G3
            case Action::Granular:
                if (!view_) { ++state_.rejected; return; }
                state_.requested = Engine::Granular;
                audition_ = false;
                break;
            case Action::GrainFreeze: {
                if (!granular()) { ++state_.rejected; return; }
                auto gp = grain_.parameters();
                gp.freeze = c.value != 0;
                grain_.parameters(gp);
                break;
            }
            case Action::GrainKnob:
                if (!granular() || !grainKnob(c.id, c.value)) ++state_.rejected;
                return;
            case Action::GrainHold:
                if (granular()) state_.grain_holding = c.value != 0;
                else ++state_.rejected;
                return;
            case Action::GrainReverse:
                if (!granular()) { ++state_.rejected; return; }
                if (grain_.parameters().reverse < 1) {
                    previous_reverse_ = state_.grain_controls[13];
                    grainKnob(13, 127);
                } else grainKnob(13, previous_reverse_);
                return;
            case Action::GrainPlay:
                if (!granular() || (!state_.grain_audition && !grain_.available())) {
                    ++state_.rejected;
                    return;
                }
                state_.grain_audition = !state_.grain_audition;
                if (state_.grain_audition) {
                    state_.grain_audition = grain_.note(kAudition, 0, state_.grain_root, 100);
                } else grain_.off(kAudition);
                return;
#endif
            case Action::Stop:
                if (audition_ && !pcm()) state_.requested = state_.engine;
                audition_ = false;
                silenceVoice();
                if (++state_.generation == 0) ++state_.generation;
                break;
            case Action::Reverse: p.reverse = c.value != 0; break;
            case Action::Root: p.root = c.value; break;
            case Action::Gate: p.one_shot = c.value == 0; break;
#ifdef CONFIG_SMKP4_SAMPLE_G2
            case Action::Loop:
                if (c.value > unsigned(LoopMode::PingPong)) { ++state_.rejected; return; }
                p.loop = static_cast<LoopMode>(c.value);
                if (p.loop != LoopMode::Off) p.one_shot = false;
                break;
            case Action::Playback:
                if (c.value > 3) { ++state_.rejected; return; }
                p.one_shot = c.value == 1;
                p.loop = c.value < 2 ? LoopMode::Off : static_cast<LoopMode>(c.value - 1);
                break;
            case Action::Vintage: p.vintage = c.value != 0; break;
            case Action::Cubic: p.cubic = c.value != 0; break;
            case Action::Curve: p.curved = c.value != 0; break;
            case Action::Dither: p.dither = c.value != 0; break;
            case Action::Saturation: p.saturation = c.value != 0; break;
#else
            case Action::Loop: case Action::Vintage: case Action::Cubic:
            case Action::Curve: case Action::Dither: case Action::Saturation: case Action::Playback:
                ++state_.rejected;
                return;
#endif
            case Action::Knob:
                switch (c.id) {
                    case 0: p.start = std::min(c.value, p.end); break;
                    case 1: p.end = std::max(c.value, p.start); break;
#ifdef CONFIG_SMKP4_SAMPLE_G2
                    case 2: p.loop_start = std::min(c.value, p.loop_end); break;
                    case 3: p.loop_end = std::max(c.value, p.loop_start); break;
                    case 4: p.pitch = c.value; break;
                    case 5: p.root = c.value; break;
                    case 8: p.attack = c.value; break;
                    case 9: p.decay = c.value; break;
                    case 10: p.sustain = c.value; break;
                    case 11: p.release = c.value; break;
                    case 12: p.crossfade = c.value; break;
                    case 13: if (p.vintage) p.bits = c.value; break;
                    case 14: if (p.vintage) p.rate = c.value; break;
                    case 15: if (p.vintage) p.tone = c.value; break;
#else
                    case 2: p.pitch = c.value; break;
                    case 3: p.root = c.value; break;
                    case 4: p.attack = c.value; break;
                    case 5: p.release = c.value; break;
#endif
                    case 6: p.pan = c.value; break;
                    case 7: p.gain = c.value; break;
                    default: ++state_.rejected; return;
                }
                break;
        }
        player_.parameters(p);
    }
    void playRequested() {
        if (audition_ && pcm() && state_.requested == state_.engine) {
            player_.note(kAudition, player_.parameters().root, 127, 0, true);
            audition_ = false;
        }
    }
    bool pcm() const { return state_.engine == Engine::Pcm; }
    bool sampled() const { return state_.engine != Engine::Amy; }
#ifdef CONFIG_SMKP4_GRANULAR_G3
    bool granular() const { return state_.engine == Engine::Granular; }
    unsigned available() const { return granular() ? grain_.available() : player_.capacity(); }
    bool grainHolding() const { return granular() && state_.grain_holding; }
    void grainScaleMask(uint16_t mask) { grain_.scaleMask(mask); }
    void publishGrainVisual(unsigned frames) {
        if (!granular()) { grain_visual_frames_ = 0; return; }
        if (grain_visual_frames_ && grain_visual_frames_ + frames < Player::kRate / 10) {
            grain_visual_frames_ += frames;
            return;
        }
        grain_visual_frames_ = frames;
        if (!view_) return;
        GrainVisual visual;
        visual.generation = state_.generation;
        grain::GrainState grains[kGrainPool];
        visual.count = uint8_t(grain_.snapshot(grains, kGrainPool));
        const auto pack = [&](float frame) {
            return uint16_t(std::clamp(frame / view_.frames, 0.f, 1.f) * 65535);
        };
        for (unsigned i = 0; i < visual.count; ++i) {
            const auto& g = grains[i];
            visual.markers[i] = {pack(g.start), pack(g.cursor), uint8_t(g.emitter),
                uint8_t(std::min(255u, unsigned(uint64_t(g.age) * 255 / g.duration))), g.direction < 0};
        }
        if (!grain_visuals.push(visual)) ++state_.grain_visual_drops;
    }
    void grainRenderTime(uint32_t elapsed_us) {
        state_.grain_render_max_us = std::max(state_.grain_render_max_us, elapsed_us);
        if (grain_render_count_ < UINT32_MAX) ++grain_render_count_;
        state_.grain_render_mean_us += (elapsed_us - state_.grain_render_mean_us) / grain_render_count_;
    }
#endif
#ifdef CONFIG_SMKP4_SAMPLE_G2
    void note(uint64_t identity, uint8_t note, uint8_t velocity, int16_t bend, uint8_t channel = 0
#ifdef CONFIG_SMKP4_GRANULAR_G3
              , uint16_t chord_mask = 0
#endif
    ) {
#ifdef CONFIG_SMKP4_GRANULAR_G3
        if (granular()) {
            grain_.note(identity, channel, note, velocity, bend, 0, chord_mask);
            return;
        }
#endif
        if (velocity) player_.note(identity, note, velocity, bend, false, channel);
        else player_.off(identity);
    }
    unsigned capacity() const {
#ifdef CONFIG_SMKP4_GRANULAR_G3
        if (granular()) return grain_.emitterCapacity();
#endif
        return player_.capacity();
    }
    void bend(uint64_t identity, int16_t value) {
#ifdef CONFIG_SMKP4_GRANULAR_G3
        if (granular()) { grain_.bend(identity, value); return; }
#endif
        player_.bendTo(identity, value);
    }
#else
    void note(unsigned slot, uint8_t note, uint8_t velocity, int16_t bend) {
        if (velocity) player_.note(slot, note, velocity, bend);
        else player_.off(slot);
    }
    void bend(unsigned slot, int16_t value) { player_.bendTo(slot, value); }
#endif
    void panic() {
        audition_ = false;
        silenceVoice();
        state_.requested = state_.engine;
        if (++state_.generation == 0) ++state_.generation;
    }
    void silenceVoice() {
        player_.stop();
#ifdef CONFIG_SMKP4_GRANULAR_G3
        grain_.panic();
        state_.grain_holding = state_.grain_audition = false;
        grain_visual_frames_ = 0;
#endif
    }
    void render(int16_t* pcm, unsigned frames) {
#ifdef CONFIG_SMKP4_GRANULAR_G3
        if (granular()) { grain_.render(pcm, frames); return; }
#endif
        player_.render(pcm, frames);
    }
    void finishBlock(int16_t* pcm, unsigned frames) {
        if (fade_in_) applyRamp(pcm, frames, true);
        fade_in_ = false;
        if (state_.requested != state_.engine) {
            applyRamp(pcm, frames, false);
            faded_out_ = true;
        }
    }
    Status status() const {
        auto result = state_;
        result.parameters = player_.parameters();
        result.transitioning = faded_out_ || fade_in_;
        result.playing = player_.active();
#ifdef CONFIG_SMKP4_SAMPLE_G2
        result.active_voices = player_.count();
        result.capacity = player_.capacity();
        result.steals = player_.steals();
#endif
        result.position = player_.position();
        result.ratio = player_.ratio();
        result.note_identity = result.playing ? player_.identity() : 0;
        result.midi_note = result.playing ? player_.midiNote() : 0;
#ifdef CONFIG_SMKP4_GRANULAR_G3
        const auto& m = grain_.metrics();
        result.grain_fired = m.fired;
        result.grain_dropped = m.dropped;
        result.grain_saturated = m.saturated;
        result.grain_clipped = m.clipped;
        result.grain_capacity_drops = m.dropped_capacity;
        result.grain_fairness_drops = m.dropped_fairness;
        result.grain_first_max_frames = m.first_grain_max_frames;
        result.grains = m.active;
        result.grain_peak = m.peak_active;
        result.grain_pool = grain_.capacity();
        result.grain_rms = std::sqrt(m.power);
        result.grain_pcm_peak = m.peak;
        result.grain_gain = m.compensation;
        result.frozen = grain_.parameters().freeze;
        result.grain_guard = m.peak_guard;
        result.grain_frames = m.frames;
        result.grain_density_hz = grain_.parameters().density_hz;
        if (granular()) {
            result.position = grain_.scanPosition();
            result.active_voices = m.emitters;
            result.capacity = grain_.emitterCapacity();
            result.playing = m.emitters != 0;
        }
#endif
        return result;
    }

private:
#ifdef CONFIG_SMKP4_GRANULAR_G3
    void syncGrainRegion() {
        const auto region = grain_.region();
        state_.grain_region_start = region.begin;
        state_.grain_region_end = region.end;
        state_.grain_controls[8] = grainUnit(float(region.begin) / view_.frames);
        state_.grain_controls[9] = grainUnit(float(region.end) / view_.frames);
    }

    void syncGrainControls() {
        const auto& p = grain_.parameters();
        const uint8_t initial[]{
            grainUnit(p.position), grainUnit(std::log(p.size_ms / 5) / std::log(100.f)),
            grainUnit(std::sqrt((p.density_hz - .5f) / 79.5f)),
            grainUnit(p.spray), grainUnit(p.pitch_spread / 12),
            uint8_t(64 + std::lround(std::copysign(std::sqrt(std::abs(p.scan) / 2), p.scan) * (p.scan < 0 ? 64 : 63))),
            grainUnit(p.stereo_spread), grainChoiceTarget(4, unsigned(p.window)),
            0, 127, grainUnit((p.pitch + 24) / 48), grainUnit(p.size_spread), 60,
            grainUnit(p.reverse), grainChoiceTarget(5, unsigned(p.edge)), grainChoiceTarget(2, p.cubic),
            grainUnit(std::log(p.attack_ms) / std::log(2000.f)), grainUnit(std::log(p.release_ms) / std::log(3000.f)),
            grainUnit(p.jitter), grainChoiceTarget(8, unsigned(p.spread)), grainChoiceTarget(3, unsigned(p.schedule)),
            grainChoiceTarget(2, p.continuous_pitch), grainUnit(p.gain), grainChoiceTarget(4, unsigned(p.energy))
        };
        std::copy(std::begin(initial), std::end(initial), state_.grain_controls);
        state_.grain_position = p.position;
        state_.grain_spray = p.spray;
        previous_reverse_ = 0;
    }

    bool grainKnob(unsigned id, uint8_t value) {
        if (!view_ || id >= sizeof state_.grain_controls || value > 127) return false;
        auto p = grain_.parameters();
        const float u = value / 127.f;
        const unsigned choices = grainChoices(id);
        const unsigned choice = choices ? grainDiscrete(choices, value, grainChoice(choices, state_.grain_controls[id])) : 0;
        switch (id) {
            case 0: p.position = u; break;
            case 1: p.size_ms = 5 * std::pow(100.f, u); break;
            case 2: p.density_hz = .5f + 79.5f * u * u; break;
            case 3: p.spray = u; break;
            case 4: p.pitch_spread = 12 * u; break;
            case 5: {
                const float bipolar = (int(value) - 64) / (value < 64 ? 64.f : 63.f);
                p.scan = 2 * bipolar * std::abs(bipolar);
                break;
            }
            case 6: p.stereo_spread = u; break;
            case 7: p.window = grain::Window(choice); break;
            case 8: case 9: {
                auto region = grain_.region();
                const uint32_t frame = (view_.frames * value + 63) / 127;
                if (id == 8) region.begin = std::min(frame, region.end - 1);
                else region.end = std::max(frame, region.begin + 1);
                if (region.begin != state_.grain_region_start || region.end != state_.grain_region_end) {
                    grain_.region(region.begin, region.end);
                    syncGrainRegion();
                }
                return true;
            }
            case 10: p.pitch = 48 * u - 24; break;
            case 11: p.size_spread = u; break;
            case 12: grain_.root(value); state_.grain_root = value; break;
            case 13: p.reverse = u; break;
            case 14: p.edge = grain::Edge(choice); break;
            case 15: p.cubic = choice != 0; break;
            case 16: p.attack_ms = std::pow(2000.f, u); break;
            case 17: p.release_ms = std::pow(3000.f, u); break;
            case 18: p.jitter = u; break;
            case 19: p.spread = grain::PitchSpread(choice); break;
            case 20: p.schedule = grain::Schedule(choice); break;
            case 21: p.continuous_pitch = choice != 0; break;
            case 22: p.gain = u; break;
            case 23: p.energy = grain::Energy(choice); break;
            default: return false;
        }
        state_.grain_controls[id] = choices ? grainChoiceTarget(choices, choice) : value;
        state_.grain_position = p.position;
        state_.grain_spray = p.spray;
        grain_.parameters(p);
        return true;
    }

    grain::Engine grain_;
    uint32_t grain_render_count_ = 0, grain_visual_frames_ = 0;
    uint8_t previous_reverse_ = 0;
#endif
#ifdef CONFIG_SMKP4_SAMPLE_G2
    static constexpr uint64_t kAudition = UINT64_MAX;
#else
    static constexpr unsigned kAudition = UINT32_MAX;
#endif
    static constexpr unsigned kTransitionFrames = 128;
    static void applyRamp(int16_t* pcm, unsigned frames, bool in) {
        const unsigned count = std::min(kTransitionFrames, frames);
        if (count < 2) return;
        for (unsigned i = 0; i < count; ++i) {
            const auto frame = (in ? 0 : frames - count) + i;
            const auto gain = int32_t(in ? i : count - 1 - i);
            for (unsigned ch = 0; ch < 2; ++ch)
                pcm[frame * 2 + ch] = int16_t(int32_t(pcm[frame * 2 + ch]) * gain / int32_t(count - 1));
        }
    }

    Samples& bank_;
#ifdef CONFIG_SMKP4_SAMPLE_G2
#ifndef CONFIG_SMKP4_SAMPLE_VOICES
#define CONFIG_SMKP4_SAMPLE_VOICES 4
#endif
    PolyphonicPlayer player_{CONFIG_SMKP4_SAMPLE_VOICES};
#else
    Player player_;
#endif
    View view_{};
    Status state_{};
    bool faded_out_ = false, fade_in_ = false, audition_ = false;
};

} // namespace smk::p4::sample
