#include "granular_engine.h"

#include <type_traits>

namespace smk::p4::grain {
namespace {
constexpr float kHeadroom = .7f;
constexpr float kWindowRms[] = {.6123724f, .5773503f, .9128709f, .4564355f};

float bounded(float value, float low, float high, float fallback) {
    return std::isfinite(value) ? std::clamp(value, low, high) : fallback;
}

template<class E> E choice(E value, E last) {
    return value <= last ? value : E{};
}

bool wraps(Edge edge) {
    return edge == Edge::Wrap || edge == Edge::SmoothWrap;
}

double wrap(double value, double period) {
    // Callers pre-reduce large steps before entering the sample loop.
    if (value < 0) value += period;
    if (value >= period) value -= period;
    return value;
}

double reduce(double value, double period) {
    return wrap(std::fmod(value, period), period);
}
}

bool Engine::begin(unsigned rate_hz, unsigned capacity, unsigned emitters) {
    if (rate_hz < 8000 || rate_hz > 192000 || capacity > kMaxGrains ||
        (capacity != 8 && capacity != 16 && capacity != 32 && capacity != 64) ||
        (emitters != 1 && emitters != 4 && emitters != 8)) return false;
    rate_ = rate_hz;
    capacity_ = capacity;
    emitter_limit_ = emitters;
    smoothing_ = 1.f - std::exp(-1.f / (.020f * rate_));
    energy_alpha_ = 1.f - std::exp(-1.f / (.100f * rate_));
    tail_step_ = 1.f / milliseconds(3);
    for (unsigned i = 1; i < 256; ++i)
        hann_[i] = .5f - .5f * std::cos(6.283185307179586f * i / 256);
    hann_[0] = hann_[256] = 0;
    reset();
    return true;
}

void Engine::reset() {
    clearVoices();
    sample_ = {};
    region_ = {};
    params_ = {};
    parameters(params_);
    metrics_ = {};
    random_ = seed_;
    position_ = params_.position;
    density_ = params_.density_hz;
    pitch_ = params_.pitch;
    scan_ = params_.scan;
    gain_ = params_.gain;
    scan_offset_ = 0;
    tail_ = last_l_ = last_r_ = energy_ = 0;
    rotation_ = 0;
    guard_ = 1;
}

void Engine::clearVoices() {
    metrics_.ended += metrics_.active;
    metrics_.active = metrics_.emitters = 0;
    for (auto& emitter : emitters_) emitter = {};
    for (auto& grain : grains_) grain.active = false;
    sustain_.fill(false);
}

void Engine::panic(bool fade) {
    if (!fade) tail_ = last_l_ = last_r_ = 0;
    if (fade && (metrics_.active || metrics_.emitters)) {
        hold_l_ = last_l_;
        hold_r_ = last_r_;
        tail_ = 1;
    }
    clearVoices();
}

bool Engine::bind(sample::View view) {
    panic();
    sample_ = view ? view : sample::View{};
    region_ = sample_ ? sample::playbackRegion(sample_, {}) : sample::Region{};
    source_ratio_ = rate_ && sample_ ? double(sample_.rate) / rate_ : 1;
    scan_offset_ = 0;
    return bool(sample_);
}

bool Engine::region(uint32_t begin, uint32_t end) {
    if (!sample_ || begin >= end || end > sample_.frames) return false;
    region_ = {begin, end};
    scan_offset_ = 0;
    return true;
}

unsigned Engine::milliseconds(float value) const {
    return std::max(1u, unsigned(value * rate_ / 1000.f + .5f));
}

void Engine::parameters(Parameters p) {
    const Parameters defaults;
    p.position = bounded(p.position, 0, 1, defaults.position);
    p.size_ms = bounded(p.size_ms, 5, 500, defaults.size_ms);
    p.density_hz = bounded(p.density_hz, .5f, 80, defaults.density_hz);
    p.spray = bounded(p.spray, 0, 1, defaults.spray);
    p.pitch = bounded(p.pitch, -24, 24, defaults.pitch);
    p.pitch_spread = bounded(p.pitch_spread, 0, 12, defaults.pitch_spread);
    p.size_spread = bounded(p.size_spread, 0, 1, defaults.size_spread);
    p.stereo_spread = bounded(p.stereo_spread, 0, 1, defaults.stereo_spread);
    p.scan = bounded(p.scan, -2, 2, defaults.scan);
    p.reverse = bounded(p.reverse, 0, 1, defaults.reverse);
    p.jitter = bounded(p.jitter, 0, 1, defaults.jitter);
    p.attack_ms = bounded(p.attack_ms, 1, 2000, defaults.attack_ms);
    p.release_ms = bounded(p.release_ms, 1, 3000, defaults.release_ms);
    p.gain = bounded(p.gain, 0, 1, defaults.gain);
    p.window = choice(p.window, Window::Pluck);
    p.schedule = choice(p.schedule, Schedule::Jitter);
    p.edge = choice(p.edge, Edge::SmoothWrap);
    p.spread = choice(p.spread, PitchSpread::Chord);
    p.energy = choice(p.energy, Energy::Dynamics);
    p.allocation = choice(p.allocation, Allocation::Reserve);
    if (!p.legacy_position && p.position != params_.position && region_.size() > 1) {
        // Anchor the edit at the current cursor, then approach the requested absolute position.
        const double length = region_.size();
        position_ = float(wrap(scan_offset_ + position_ * (length - 1), length) / (length - 1));
        scan_offset_ = 0;
    }
    p.distribution = choice(p.distribution, Distribution::Centered);
    params_ = p;
    attack_ = milliseconds(p.attack_ms);
    release_ = milliseconds(p.release_ms);
}

void Engine::seed(uint32_t value) {
    seed_ = value ? value : 1;
    random_ = seed_;
}

float Engine::uniform() {
    random_ ^= random_ << 13;
    random_ ^= random_ >> 17;
    random_ ^= random_ << 5;
    return float(random_ >> 8) * 0x1p-24f;
}

float Engine::spread() {
    const float first = uniform() * 2 - 1;
    if (params_.distribution == Distribution::Uniform) return first;
    const float second = uniform() * 2 - 1;
    if (params_.distribution == Distribution::Triangle) return (first + second) * .5f;
    return first * second;
}

float harmonicDetune(float note, float proposed, float limit, uint16_t mask) {
    if (!mask || !std::isfinite(note) || !std::isfinite(proposed) || !std::isfinite(limit) ||
        note < -24 || note > 151 || limit <= 0) return 0;
    limit = std::min(limit, 12.f);
    const int first = std::max(0, int(std::ceil(note - limit)));
    const int last = std::min(127, int(std::floor(note + limit)));
    float best = 0, distance = 32;
    for (int candidate = first; candidate <= last; ++candidate) {
        if (!(mask & (1u << (candidate % 12)))) continue;
        const float detune = candidate - note;
        const float difference = std::abs(detune - proposed);
        if (difference < distance) { best = detune; distance = difference; }
    }
    return best;
}

bool Engine::note(uint64_t id, uint8_t channel, uint8_t midi, uint8_t velocity, int16_t bend_value,
                  uint32_t source, uint16_t chord_mask) {
    if (!sample_ || !rate_ || channel >= 16 || midi >= 128 || velocity >= 128) return false;
    if (!velocity) {
        off(id);
        return true;
    }
    Emitter* slot = nullptr;
    Emitter* fading = nullptr;
    for (unsigned i = 0; i < emitter_limit_; ++i) {
        auto& emitter = emitters_[i];
        if (emitter.active && emitter.id == id) {
            // Existing grains keep their current envelope when retransmitted.
            emitter.held = true;
            if (emitter.releasing) {
                emitter.releasing = false;
                emitter.shape.resume(attack_);
            }
            bend(id, bend_value);
            return true;
        }
        if (!emitter.active && !slot) slot = &emitter;
        if (emitter.releasing && (!fading || emitter.envelope < fading->envelope)) fading = &emitter;
    }
    if (!slot && fading) {
        slot = fading;
        const auto index = unsigned(slot - emitters_.data());
        for (auto& grain : grains_) if (grain.active && grain.emitter == index) grain.active = false;
        metrics_.active -= slot->grains;
        metrics_.ended += slot->grains;
        --metrics_.emitters;
    }
    if (!slot) {
        ++metrics_.rejected_notes;
        return false;
    }
    const float tail_l = slot->active ? slot->last_l + slot->tail * slot->tail_l : 0;
    const float tail_r = slot->active ? slot->last_r + slot->tail * slot->tail_r : 0;
    *slot = {};
    slot->tail_l = tail_l;
    slot->tail_r = tail_r;
    slot->tail = 1;
    slot->id = id;
    slot->source = source;
    slot->started_at = metrics_.frames;
    slot->channel = channel;
    slot->midi = midi;
    slot->chord_mask = chord_mask & 0xfff;
    slot->velocity = velocity / 127.f;
    slot->bend = std::clamp<int>(bend_value, -8192, 8191) / 4096.f;
    slot->active = slot->held = true;
    slot->shape.start(attack_, 1, 1, false);
    ++metrics_.emitters;
    return true;
}

unsigned Engine::available() const {
    unsigned count = 0;
    for (unsigned i = 0; i < emitter_limit_; ++i)
        if (!emitters_[i].active || emitters_[i].releasing) ++count;
    return count;
}

void Engine::release(Emitter& emitter) {
    emitter.releasing = true;
    emitter.shape.release(release_);
}

void Engine::off(uint64_t id, bool hold) {
    for (auto& emitter : emitters_) {
        if (!emitter.active || emitter.id != id) continue;
        emitter.held = false;
        if (!hold && !sustain_[emitter.channel] && !emitter.releasing) release(emitter);
        return;
    }
}

void Engine::sustain(uint8_t channel, bool down) {
    if (channel >= sustain_.size()) return;
    sustain_[channel] = down;
    if (!down)
        for (auto& emitter : emitters_)
            if (emitter.active && emitter.channel == channel && !emitter.held && !emitter.releasing) release(emitter);
}

void Engine::bend(uint64_t id, int16_t value) {
    for (auto& emitter : emitters_)
        if (emitter.active && emitter.id == id)
            emitter.bend = std::clamp<int>(value, -8192, 8191) / 4096.f;
}

void Engine::bendChannel(uint8_t channel, int16_t value, uint32_t source) {
    for (auto& emitter : emitters_)
        if (emitter.active && emitter.channel == channel && emitter.source == source && !emitter.releasing)
            emitter.bend = std::clamp<int>(value, -8192, 8191) / 4096.f;
}

float Engine::scanPosition() const {
    const auto length = region_.size();
    if (!length) return 0;
    return float(region_.begin + wrap(scan_offset_ + position_ * (length - 1), length));
}

bool Engine::fire(unsigned index, unsigned reserved, unsigned share) {
    auto& emitter = emitters_[index];
    if (metrics_.active == capacity_) {
        ++metrics_.saturated;
        ++metrics_.dropped_capacity;
        ++metrics_.dropped;
        return false;
    }
    if (emitter.grains >= share ||
        (params_.allocation == Allocation::Reserve && emitter.fired && metrics_.active >= capacity_ - reserved)) {
        ++metrics_.dropped_fairness;
        ++metrics_.dropped;
        return false;
    }
    unsigned slot = 0;
    while (slot < capacity_ && grains_[slot].active) ++slot;
    auto& grain = grains_[slot];
    grain = {};
    grain.emitter = index;
    grain.region = region_;
    grain.edge = params_.edge;
    grain.window = params_.window;
    grain.cubic = params_.cubic;

    const auto length = region_.size();
    grain.phase = reduce(scan_offset_ + position_ * (length - 1) + spread() * params_.spray * (length - 1), length);
    grain.start = float(region_.begin + grain.phase);
    float detune = spread() * params_.pitch_spread;
    if (params_.spread == PitchSpread::Semitone) detune = std::round(detune);
    if (params_.spread == PitchSpread::Octave)
        detune = params_.pitch_spread >= 12 && std::abs(detune) >= 6 ? std::copysign(12.f, detune) : 0;
    if (params_.spread == PitchSpread::FifthOctave) {
        const float distance = std::abs(detune);
        detune = distance >= 9.5f && params_.pitch_spread >= 12 ? std::copysign(12.f, detune) :
                 distance >= 3.5f && params_.pitch_spread >= 7 ? std::copysign(7.f, detune) : 0;
    }

    if (params_.spread == PitchSpread::Unison) detune = 0;
    if (params_.spread == PitchSpread::Fifth)
        detune = params_.pitch_spread >= 7 && std::abs(detune) >= 3.5f ? std::copysign(7.f, detune) : 0;

    if (params_.spread == PitchSpread::Scale || params_.spread == PitchSpread::Chord) {
        const auto mask = params_.spread == PitchSpread::Scale ? scale_mask_ : emitter.chord_mask;
        detune = harmonicDetune(emitter.midi + pitch_, detune, params_.pitch_spread, mask);
    }
    grain.direction = uniform() < params_.reverse ? -1 : 1;
    const float semitones = emitter.midi - sample_.root + pitch_ + emitter.bend + detune;
    grain.step = grain.direction * source_ratio_ * std::exp2(semitones / 12);
    // Fade captures its boundary-derived duration at onset and keeps a latched rate.
    grain.continuous_pitch = params_.continuous_pitch && grain.edge != Edge::Fade;
    if (grain.continuous_pitch) {
        grain.base_step = grain.direction * source_ratio_ * std::exp2((emitter.midi - sample_.root + detune) / 12);
        grain.step = grain.base_step * emitter.pitch_ratio;
    }
    grain.rate = float(std::abs(grain.step));
    const float size = params_.size_ms * (1 + spread() * params_.size_spread * .9f);
    grain.duration = milliseconds(std::clamp(size, 5.f, 500.f));
    if (grain.edge == Edge::Fade) {
        const double room = grain.direction > 0 ? std::max(0., length - 1 - grain.phase) : grain.phase;
        grain.duration = unsigned(std::min(double(grain.duration), 1 + std::floor(room / grain.rate)));
    }

    const float pan = spread() * params_.stereo_spread;
    if (sample_.channels == 1) {
        grain.left = std::sqrt((1 - pan) * .5f);
        grain.right = std::sqrt((1 + pan) * .5f);
    } else {
        grain.left = 1 - std::max(0.f, pan);
        grain.right = 1 + std::min(0.f, pan);
    }
    grain.period = grain.edge == Edge::Reflect ? 2 * std::max<uint32_t>(1, length - 1) : length;
    if (wraps(grain.edge) || grain.edge == Edge::Reflect)
        grain.step = std::fmod(grain.step, grain.period);
    if (length == 1) grain.phase = grain.step = 0;
    grain.window_step = 1.f / std::max(1u, grain.duration - 1);
    grain.active = true;
    ++emitter.grains;
    emitter.continuous_grains += grain.continuous_pitch;
    if (!emitter.fired++) {
        emitter.first_grain_frames = unsigned(std::min<uint64_t>(UINT32_MAX, metrics_.frames - emitter.started_at));
        metrics_.first_grain_max_frames = std::max(metrics_.first_grain_max_frames, emitter.first_grain_frames);
    }
    ++metrics_.fired;
    metrics_.peak_active = std::max(++metrics_.active, metrics_.peak_active);
    return true;
}

float Engine::window(const Grain& grain) const {
    if (!grain.age || grain.age + 1 >= grain.duration) return 0;
    const float phase = grain.age * grain.window_step;
    const float edge = std::min(phase, 1 - phase);
    if (grain.window == Window::Pluck) {
        const float decay = (1 - phase) * (16.f / 15.f);
        return phase < 1.f / 16.f ? 16 * phase : decay * decay;
    }
    if (grain.window == Window::Triangle) return 2 * edge;
    if (grain.window == Window::Trapezoid) return std::min(1.f, 8 * edge);
    const float table_position = phase * 256;
    const auto i = std::min(255u, unsigned(table_position));
    return hann_[i] + (hann_[i + 1] - hann_[i]) * (table_position - i);
}

double Engine::cursor(const Grain& grain) const {
    const double phase = grain.edge == Edge::Reflect ? std::min(grain.phase, grain.period - grain.phase) : grain.phase;
    return grain.region.begin + phase;
}

void Engine::tick(float& left, float& right) {
    unsigned eligible = 0, reserved = 0;
    if (metrics_.emitters) {
        for (unsigned i = 0; i < emitter_limit_; ++i) {
            const auto& emitter = emitters_[i];
            eligible += emitter.active && !emitter.releasing;
            reserved += !emitter.active || emitter.releasing || !emitter.fired;
        }
        const bool fixed = params_.allocation == Allocation::Fixed;
        const unsigned share = fixed ? capacity_ / emitter_limit_ :
            (capacity_ + std::max(1u, eligible) - 1) / std::max(1u, eligible);
        for (unsigned offset = 0; offset < emitter_limit_; ++offset) {
            const auto index = (rotation_ + offset) & (emitter_limit_ - 1);
            auto& emitter = emitters_[index];
            if (!emitter.active) continue;
            if (params_.continuous_pitch || emitter.continuous_grains) {
                constexpr unsigned interval = 32;
                if ((metrics_.frames & (interval - 1)) == 0 || emitter.started_at == metrics_.frames) {
                    const double target = std::exp2((pitch_ + emitter.bend) / 12);
                    if (emitter.started_at == metrics_.frames) emitter.pitch_ratio = target;
                    emitter.pitch_step = (target - emitter.pitch_ratio) / interval;
                }
                emitter.pitch_ratio += emitter.pitch_step;
            }
            emitter.envelope = emitter.shape.tick();
            emitter.last_l = emitter.last_r = 0;
            if (emitter.releasing) continue;
            emitter.next -= density_ / rate_;
            // A missed attack can use the next free slot instead of waiting another grain interval.
            const bool waiting = !fixed && !emitter.fired && metrics_.active < capacity_;
            if (emitter.next > 0 && !waiting) continue;
            if (fire(index, reserved, share) && waiting) --reserved;
            float interval = 1;
            if (params_.schedule == Schedule::Random) interval = .125f + uniform() * 1.75f;
            if (params_.schedule == Schedule::Jitter) interval += (uniform() * 2 - 1) * params_.jitter * .875f;
            emitter.next = std::min(0., emitter.next) + interval;
        }
        rotation_ = (rotation_ + 1) & (emitter_limit_ - 1);
    }

    metrics_.eligible = eligible;
    const bool dynamics = params_.energy == Energy::Dynamics;
    float weights = 0, squared_weights = 0, energy_l = 0, energy_r = 0;
    if (metrics_.active) for (unsigned i = 0; i < capacity_; ++i) {
        auto& grain = grains_[i];
        if (!grain.active) continue;
        auto& emitter = emitters_[grain.emitter];
        const float w = window(grain);
        const float amp = w * emitter.envelope * emitter.velocity;
        if (amp > 0) {
            const auto position = cursor(grain);
            const auto read = [&](unsigned ch) {
                const float value = sample::readSample(sample_, grain.region, position, ch, grain.cubic,
                                                       wraps(grain.edge));
                if (grain.edge != Edge::SmoothWrap || grain.region.size() < 4) return value;
                const double length = grain.region.size();
                const double distance = std::min(grain.phase, length - grain.phase);
                const double width = std::min(32., length * .25);
                if (distance >= width) return value;
                const float first = sample_.pcm[size_t(grain.region.begin) * sample_.channels + ch];
                const float last = sample_.pcm[size_t(grain.region.end - 1) * sample_.channels + ch];
                const float t = float(distance / width);
                return value + ((first + last) * .5f - value) * (1 - t * t * (3 - 2 * t));
            };
            const float l = read(0);
            const float r = sample_.channels == 2 ? read(1) : l;
            emitter.last_l += l * amp * grain.left;
            emitter.last_r += r * amp * grain.right;
            const float peak_weight = w * std::max(grain.left, grain.right);
            if (dynamics) {
                const float wl = amp * grain.left, wr = amp * grain.right;
                energy_l += wl * wl;
                energy_r += wr * wr;
            } else {
                weights += peak_weight;
                squared_weights += peak_weight * peak_weight;
            }
        }
        if (++grain.age >= grain.duration || emitter.shape.stage() == sample::Envelope::Stage::Idle) {
            grain.active = false;
            --emitter.grains;
            emitter.continuous_grains -= grain.continuous_pitch;
            --metrics_.active;
            ++metrics_.ended;
            continue;
        }
        const bool periodic = wraps(grain.edge) || grain.edge == Edge::Reflect;
        double step = grain.step;
        if (grain.continuous_pitch && grain.region.size() > 1) {
            step = grain.base_step * emitter.pitch_ratio;
            if (periodic && std::abs(step) >= grain.period) step = std::fmod(step, grain.period);
        }
        const double next = grain.phase + step;
        grain.phase = periodic ? wrap(next, grain.period) :
            std::clamp(next, 0., double(grain.region.size() - 1));
    }
    metrics_.grain_frames += metrics_.active;
    float tail_l = 0, tail_r = 0;
    if (metrics_.emitters) for (auto& emitter : emitters_) {
        if (!emitter.active) continue;
        emitter.grain_frames += emitter.grains;
        // An isolated emitter crosses -60 dBFS before the mixed output guard.
        if (!emitter.audible && std::max(std::abs(emitter.last_l), std::abs(emitter.last_r)) *
            gain_ * kHeadroom >= 32.768f) {
            emitter.audible = true;
            emitter.first_audible_frames = unsigned(std::min<uint64_t>(UINT32_MAX, metrics_.frames - emitter.started_at));
            metrics_.first_audible_max_frames = std::max(metrics_.first_audible_max_frames, emitter.first_audible_frames);
        }
        left += emitter.last_l;
        right += emitter.last_r;
        tail_l += emitter.tail_l * emitter.tail;
        tail_r += emitter.tail_r * emitter.tail;
        emitter.tail = std::max(0.f, emitter.tail - tail_step_);
        if (emitter.releasing && !emitter.grains && emitter.tail == 0 &&
            emitter.shape.stage() == sample::Envelope::Stage::Idle) {
            emitter.active = false;
            --metrics_.emitters;
        }
    }

    const float estimate = density_ * params_.size_ms * .001f * metrics_.emitters *
                           kWindowRms[unsigned(params_.window)];
    metrics_.estimated_energy = estimate * kWindowRms[unsigned(params_.window)];
    metrics_.observed_energy = dynamics ? std::max(energy_l, energy_r) : squared_weights;
    const float target = dynamics || params_.energy == Energy::Measured ? metrics_.observed_energy :
                         params_.energy == Energy::Estimated ? metrics_.estimated_energy : 0;
    energy_ += energy_alpha_ * (target - energy_);
    const float root = std::sqrt(std::max(1.f, energy_));
    metrics_.compensation = 1.f / (dynamics ? std::sqrt(root) : root);
    float scale;
    if (dynamics) {
        const float base = gain_ * (kHeadroom / 32768.f) * metrics_.compensation;
        const float candidate = base * std::max(std::abs(left + tail_l), std::abs(right + tail_r));
        const float instant = candidate > .95f ? .95f / candidate : 1.f;
        guard_ = std::min(instant, guard_ + smoothing_ * (1.f - guard_));
        metrics_.peak_guard = guard_;
        scale = base * guard_;
    } else {
        const float faded_peak = std::max(std::abs(tail_l), std::abs(tail_r)) / 32768.f;
        const float legacy = 1.f / metrics_.compensation;
        const float denominator = std::max(legacy, (weights + faded_peak) * kHeadroom);
        metrics_.peak_guard = legacy / denominator;
        scale = gain_ * (kHeadroom / 32768.f) / denominator;
        guard_ = 1;
    }
    metrics_.guard_frames += metrics_.peak_guard < .9999f;
    metrics_.minimum_guard = std::min(metrics_.minimum_guard, metrics_.peak_guard);
    left = (left + tail_l) * scale * (1 - tail_) + hold_l_ * tail_;
    right = (right + tail_r) * scale * (1 - tail_) + hold_r_ * tail_;
    tail_ = std::max(0.f, tail_ - tail_step_);
    last_l_ = left;
    last_r_ = right;
}

template<class Output> void Engine::renderBlock(Output* output, unsigned frames) {
    for (unsigned i = 0; i < frames; ++i) {
        float l = 0, r = 0;
        if (sample_ || tail_ > 0) {
            if (!params_.freeze || !params_.legacy_position) position_ += smoothing_ * (params_.position - position_);
            scan_ += smoothing_ * (params_.scan - scan_);
            density_ += smoothing_ * (params_.density_hz - density_);
            gain_ += smoothing_ * (params_.gain - gain_);
            pitch_ += smoothing_ * (params_.pitch - pitch_);
            tick(l, r);
            if (!params_.freeze && metrics_.emitters && region_.size() > 1) {
                const double step = scan_ * source_ratio_;
                const double length = region_.size();
                scan_offset_ = std::abs(step) < length ? wrap(scan_offset_ + step, length) :
                               reduce(scan_offset_ + step, length);
            }
        }
        const float peak = std::max(std::abs(l), std::abs(r));
        metrics_.peak = std::max(metrics_.peak, peak);
        metrics_.power += energy_alpha_ * (.5f * (l * l + r * r) - metrics_.power);
        metrics_.clipped += unsigned(l < -1 || l > 1) + unsigned(r < -1 || r > 1);
        if constexpr (std::is_same_v<Output, float>) {
            output[2 * size_t(i)] = std::clamp(l, -1.f, 1.f);
            output[2 * size_t(i) + 1] = std::clamp(r, -1.f, 1.f);
        } else {
            output[2 * size_t(i)] = int16_t(std::clamp(l * 32768, -32768.f, 32767.f));
            output[2 * size_t(i) + 1] = int16_t(std::clamp(r * 32768, -32768.f, 32767.f));
        }
        ++metrics_.frames;
    }
}

void Engine::render(float* output, unsigned frames) { renderBlock(output, frames); }
void Engine::render(int16_t* output, unsigned frames) { renderBlock(output, frames); }

unsigned Engine::snapshot(GrainState* output, unsigned limit) const {
    unsigned written = 0;
    for (unsigned i = 0; i < capacity_ && written < limit; ++i) {
        const auto& grain = grains_[i];
        if (!grain.active) continue;
        const bool reflected = grain.edge == Edge::Reflect && grain.phase > grain.period * .5;
        output[written++] = {grain.start, float(cursor(grain)), grain.rate * grain.duration,
                             reflected ? -grain.direction : grain.direction,
                             grain.age, grain.duration, grain.emitter};
    }
    return written;
}

unsigned Engine::emitterSnapshot(EmitterState* output, unsigned limit) const {
    unsigned written = 0;
    for (unsigned i = 0; i < emitter_limit_ && written < limit; ++i) {
        const auto& e = emitters_[i];
        if (!e.active) continue;
        output[written++] = {e.id, i, e.midi, e.channel, e.shape.stage(), e.held, e.envelope, e.bend, e.audible,
                             e.grains, e.first_grain_frames, e.first_audible_frames,
                             e.fired, e.grain_frames, metrics_.frames - e.started_at};
    }
    return written;
}

} // namespace smk::p4::grain
