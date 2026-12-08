#pragma once
#include "pcm_dsp.h"
#include <array>

namespace smk::p4::sample {

class PolyphonicPlayer {
public:
    static constexpr unsigned kRate = 48000, kFade = 64, kMaxVoices = 8;
    explicit PolyphonicPlayer(unsigned capacity) :
        capacity_(capacity == 1 || capacity == 8 ? capacity : 4) {}

    void bind(View view) {
        stop();
        sample_ = view;
        parameters_.root = view.root;
        parameters_.start = parameters_.loop_start = 0;
        parameters_.end = parameters_.loop_end = 127;
    }
    const Parameters& parameters() const { return parameters_; }
    void parameters(Parameters value) {
        for (auto* control : {&value.start, &value.end, &value.loop_start, &value.loop_end,
                              &value.pitch, &value.root, &value.pan, &value.gain, &value.attack,
                              &value.decay, &value.sustain, &value.release, &value.crossfade,
                              &value.bits, &value.rate, &value.tone})
            *control = std::min<uint8_t>(*control, 127);
        const bool retune = value.pitch != parameters_.pitch || value.root != parameters_.root;
        const bool gain_changed = value.pan != parameters_.pan || value.gain != parameters_.gain;
        parameters_ = value;
        for (unsigned i = 0; i < capacity_; ++i) {
            auto& voice = voices_[i];
            if (!voice.active()) continue;
            if (retune) tune(voice);
            if (gain_changed) gains(voice, true);
        }
    }
    unsigned capacity() const { return capacity_; }
    unsigned count() const {
        unsigned active = 0;
        for (unsigned i = 0; i < capacity_; ++i) active += voices_[i].active();
        return active;
    }
    unsigned steals() const { return steals_; }
    bool active() const { return representative() != nullptr; }
    uint64_t identity() const { const auto* v = representative(); return v ? v->id : 0; }
    uint8_t midiNote() const { const auto* v = representative(); return v ? v->note : 0; }
    double position() const { const auto* v = representative(); return v ? v->position : 0; }
    double ratio() const { const auto* v = representative(); return v ? v->ratio : 1; }
    void clear() { voices_ = {}; steals_ = 0; }
    void stop() {
        for (unsigned i = 0; i < capacity_; ++i) retire(voices_[i]);
    }
    void note(uint64_t id, uint8_t note, uint8_t velocity, int16_t bend = 0,
              bool audition = false, uint8_t channel = 0) {
        if (!sample_ || note > 127 || !velocity || velocity > 127) return;
        auto* selected = allocate(id);
        if (selected->active() && selected->id != id) ++steals_;
        retire(*selected);
        const auto tail = selected->tail;
        const auto tail_left = selected->tail_left;
        *selected = {};
        auto& v = *selected;
        v.tail = tail;
        v.tail_left = tail_left;
        v.id = id;
        v.owned = !audition;
        v.age = ++age_;
        v.note = note;
        v.channel = channel;
        v.velocity = velocity;
        v.bend = bend;
        v.audition = audition;
        v.shape = parameters_;
        v.region = playbackRegion(sample_, v.shape);
        v.loop = subregion(v.region, v.shape.loop_start, v.shape.loop_end);
        v.reverse = v.shape.reverse;
        v.position = v.reverse ? v.region.end - 1 : v.region.begin;
        v.crossfade = v.shape.loop == LoopMode::Forward ?
            std::min(double(sample_.rate) * v.shape.crossfade / 2540., (v.loop.size() - 1) * .5) : 0;
        v.loop_entered = looping(v) && v.position >= v.loop.begin && v.position <= v.loop.end - 1;
        tune(v);
        v.step = v.ratio;
        gains(v, false);
        if (v.shape.vintage) v.lofi.configure(sample_, v.shape);
        unsigned attack = kFade + unsigned(v.shape.attack) * 48;
        if (!looping(v))
            attack = unsigned(std::clamp(v.region.size() / v.ratio / 2, 1., double(attack)));
        v.single_frame = !looping(v) && v.ratio >= v.region.size();
        v.envelope.start(attack, 1 + unsigned(v.shape.decay) * 192,
                         v.shape.sustain / 127.f, v.shape.curved);
    }
    void off(uint64_t id) {
        if (auto* v = owned(id)) {
            v->owned = false;
            if (!v->shape.one_shot)
                v->envelope.release(kFade + unsigned(v->shape.release) * 192);
        }
    }
    void bendTo(uint64_t id, int16_t value) {
        if (auto* v = owned(id)) { v->bend = value; tune(*v); }
    }
    void render(int16_t* output, size_t frames) {
        // Frame-local accumulation needs no intermediary PCM copies or per-voice clipping.
        for (size_t frame = 0; frame < frames; ++frame) {
            std::array<float, 2> mix{};
            for (unsigned i = 0; i < capacity_; ++i) {
                auto& v = voices_[i];
                const float weight = float(v.tail_left) / kFade;
                if (v.tail_left) --v.tail_left;
                if (!v.active()) {
                    mix[0] += v.tail[0] * weight;
                    mix[1] += v.tail[1] * weight;
                    continue;
                }
                renderVoice(v, mix, weight);
            }
            output[2 * frame] = int16_t(std::clamp(mix[0], -32768.f, 32767.f));
            output[2 * frame + 1] = int16_t(std::clamp(mix[1], -32768.f, 32767.f));
        }
    }

private:
    using Stage = Envelope::Stage;
    struct Voice {
        Parameters shape;
        Envelope envelope;
        LoFiProcessor lofi;
        Region region, loop;
        uint64_t id = 0, age = 0;
        uint8_t note = 0, velocity = 0, channel = 0;
        int16_t bend = 0;
        double position = 0, ratio = 1, step = 1, crossfade = 0;
        std::array<float, 2> gain{}, target{}, last{}, tail{};
        unsigned tail_left = 0;
        bool owned = false, audition = false, reverse = false, loop_entered = false, single_frame = false;
        bool active() const { return envelope.stage() != Stage::Idle; }
    };
    const Voice* representative() const {
        const Voice* latest = nullptr;
        for (unsigned i = 0; i < capacity_; ++i) {
            const auto& v = voices_[i];
            if (v.active() && (!latest || v.age > latest->age)) latest = &v;
        }
        return latest;
    }
    Voice* owned(uint64_t id) {
        for (unsigned i = 0; i < capacity_; ++i) {
            auto& v = voices_[i];
            if (v.active() && v.owned && v.id == id) return &v;
        }
        return nullptr;
    }
    static float amplitude(const Voice& v) {
        return v.envelope.level() * std::max(v.gain[0], v.gain[1]);
    }
    Voice* allocate(uint64_t id) {
        if (auto* v = owned(id)) return v;
        Voice* best = nullptr;
        for (unsigned i = 0; i < capacity_; ++i) {
            auto& v = voices_[i];
            if (!v.active()) return &v;
            // The Audio Owner encodes the group above the slot byte.
            if (v.owned && v.id >> 8 && (v.id >> 8) == (id >> 8)) continue;
            if (!best) { best = &v; continue; }
            const bool releasing = v.envelope.stage() == Stage::Release;
            const bool best_releasing = best->envelope.stage() == Stage::Release;
            if (releasing != best_releasing ? releasing :
                amplitude(v) < amplitude(*best) ||
                (amplitude(v) == amplitude(*best) && v.age < best->age))
                best = &v;
        }
        return best ? best : &voices_[0];
    }
    static void retire(Voice& v) {
        if (!v.active()) return;
        v.tail = v.last;
        v.tail_left = kFade;
        v.owned = false;
        v.envelope = {};
    }
    static bool looping(const Voice& v) {
        return !v.audition && !v.shape.one_shot && v.shape.loop != LoopMode::Off;
    }
    void tune(Voice& v) const {
        const float pitch = (int(parameters_.pitch) - 64) * (12.f / 64);
        const float semitones = v.audition ? 0.f : int(v.note) - int(parameters_.root) +
            pitch + std::clamp<int>(v.bend, -8192, 8191) * (2.f / 8192);
        v.ratio = (double(sample_.rate) / kRate) * std::exp2(semitones / 12.f);
    }
    void gains(Voice& v, bool slew) const {
        const auto pan = (int(parameters_.pan) - 64) / (parameters_.pan < 64 ? 64.f : 63.f);
        const auto level = (0.8f / capacity_) * (v.velocity / 127.f) * (parameters_.gain / 127.f);
        v.target = {level * (1.f - std::max(0.f, pan)), level * (1.f + std::min(0.f, pan))};
        if (!slew) v.gain = v.target;
    }
    float read(Voice& v, Region region, double position, unsigned channel) const {
        return v.shape.vintage ? v.lofi.read(sample_, region, position, channel, v.shape.cubic) :
                                readSample(sample_, region, position, channel, v.shape.cubic);
    }
    void renderVoice(Voice& v, std::array<float, 2>& mix, float tail_weight) {
        const bool loop = looping(v);
        const auto range = v.loop_entered ? v.loop : v.region;
        const double distance = v.reverse ? v.position - v.loop.begin : v.loop.end - v.position;
        const bool blend = loop && v.crossfade > 0 && distance >= 0 && distance < v.crossfade;
        const float weight = blend ? float(1 - distance / v.crossfade) : 0;
        const double wrapped = v.reverse ? v.loop.end - (v.crossfade - distance) :
                                          v.loop.begin + v.crossfade - distance;
        const float envelope = v.envelope.tick();
        const float shape = v.single_frame ? .125f : envelope;
        for (unsigned ch = 0; ch < 2; ++ch) {
            const unsigned input = std::min<unsigned>(ch, sample_.channels - 1);
            float value = read(v, range, v.position, input);
            if (blend) value += weight * (read(v, v.loop, wrapped, input) - value);
            if (v.shape.vintage) value = v.lofi.smooth(value, ch);
            v.gain[ch] += (v.target[ch] - v.gain[ch]) * (1.f / kFade);
            v.last[ch] = value * shape * v.gain[ch] * (1 - tail_weight) + v.tail[ch] * tail_weight;
            mix[ch] += v.last[ch];
        }
        v.step += (v.ratio - v.step) * (1. / kFade);
        advance(v, loop);
    }
    static void advance(Voice& v, bool loop) {
        v.position += v.reverse ? -v.step : v.step;
        if (!loop) {
            if (v.position < v.region.begin || v.position >= v.region.end) retire(v);
            return;
        }
        const double first = v.loop.begin;
        const double last = v.loop.end - 1;
        if (!v.loop_entered && (v.reverse ? v.position <= last : v.position >= first))
            v.loop_entered = true;
        if (!v.loop_entered) return;
        if (first == last) { v.position = first; return; }
        if (v.shape.loop == LoopMode::PingPong) {
            if (v.position >= first && v.position <= last) return;
            const double length = last - first;
            const double overshoot = v.reverse ? first - v.position : v.position - last;
            const double folded = std::fmod(overshoot, 2 * length);
            if (folded < length) v.reverse = !v.reverse;
            const double distance = folded < length ? folded : 2 * length - folded;
            v.position = (v.reverse == (folded < length)) ? last - distance : first + distance;
            return;
        }
        // Advance by the non-overlapped part of the loop, including large steps.
        if (v.reverse && v.position < first) {
            const double length = v.loop.size() - v.crossfade;
            v.position = v.loop.end - v.crossfade - std::fmod(first - v.position, length);
            // With no overlap, the exclusive end belongs to the previous cycle.
            if (v.position >= v.loop.end) v.position = first;
        } else if (!v.reverse && v.position >= v.loop.end) {
            const double length = v.loop.size() - v.crossfade;
            v.position = first + v.crossfade + std::fmod(v.position - v.loop.end, length);
        }
    }

    View sample_{};
    Parameters parameters_{};
    std::array<Voice, kMaxVoices> voices_{};
    uint64_t age_ = 0;
    unsigned steals_ = 0;
    const unsigned capacity_;
};

} // namespace smk::p4::sample

