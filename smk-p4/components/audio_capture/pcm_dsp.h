#pragma once
#include "pcm_sample.h"

namespace smk::p4::sample {

// Frame ranges are half open. Interpolation taps stay within this range.
struct Region {
    uint32_t begin = 0, end = 1;
    uint32_t size() const { return end - begin; }
};

inline Region subregion(Region outer, uint8_t start, uint8_t end) {
    const auto point = [&](uint8_t value) {
        return outer.begin + uint32_t(uint64_t(outer.size() - 1) * std::min<unsigned>(value, 127) / 127);
    };
    const auto first = point(start);
    return {first, std::max(first, point(end)) + 1};
}

inline Region playbackRegion(const View& view, const Parameters& p) {
    if (!view.frames) return {};
    const auto begin = std::min(view.start, view.frames - 1);
    const auto end = std::clamp(view.end ? view.end : view.frames, begin + 1, view.frames);
    return subregion({begin, end}, p.start, p.end);
}

inline float readSample(const View& view, Region region, double position, unsigned channel, bool cubic, bool wrap = false) {
    position = std::clamp(position, double(region.begin), wrap ? double(region.end) : double(region.end - 1));
    const auto i = int32_t(position);
    const auto tap = [&](int32_t index) {
        if (wrap) {
            const auto first = int32_t(region.begin), end = int32_t(region.end), size = end - first;
            if (size == 1) index = first;
            else if (index < first) index += size;
            else if (index >= end) index -= size;
        }
        const auto frame = std::clamp(index, int32_t(region.begin), int32_t(region.end - 1));
        return float(view.pcm[size_t(frame) * view.channels + channel]);
    };
    const float t = float(position - i), a = tap(i), b = tap(i + 1);
    if (!cubic) return a + (b - a) * t;
    const float m = (b - tap(i - 1)) * .5f, n = (tap(i + 2) - a) * .5f;
    return std::clamp(a + t * (m + t * (3 * (b - a) - 2 * m - n +
                          t * (2 * (a - b) + m + n))), -32768.f, 32767.f);
}

class Envelope {
public:
    enum class Stage : uint8_t { Idle, Attack, Decay, Sustain, Release };
    void start(unsigned attack, unsigned decay, float sustain, bool curved) {
        decay_ = decay;
        sustain_ = sustain;
        curved_ = curved;
        level_ = 0;
        enter(Stage::Attack, 1, attack);
    }
    void resume(unsigned frames) { enter(Stage::Attack, 1, frames); }
    void release(unsigned time) {
        if (stage_ != Stage::Idle && stage_ != Stage::Release) enter(Stage::Release, 0, time);
    }
    float tick() {
        const float value = level_;
        if (!remaining_) return value;
        --remaining_;
        progress_ += step_;
        const float t = std::min(progress_, 1.f);
        const float shape = !curved_ ? t : stage_ == Stage::Attack ? t * t : t * (2.f - t);
        level_ = from_ + (target_ - from_) * shape;
        if (!remaining_) {
            level_ = target_;
            if (stage_ == Stage::Attack) enter(Stage::Decay, sustain_, decay_);
            else stage_ = stage_ == Stage::Decay ? Stage::Sustain : Stage::Idle;
        }
        return value;
    }
    Stage stage() const { return stage_; }
    float level() const { return level_; }
private:
    void enter(Stage stage, float target, unsigned frames) {
        stage_ = stage;
        remaining_ = std::max(1u, frames);
        from_ = level_;
        target_ = target;
        progress_ = 0;
        step_ = 1.f / remaining_;
    }

    Stage stage_ = Stage::Idle;
    unsigned decay_ = 1, remaining_ = 0;
    float sustain_ = 1, level_ = 0, from_ = 0, target_ = 0, progress_ = 0, step_ = 1;
    bool curved_ = false;
};

#ifdef CONFIG_SMKP4_SAMPLE_G2
inline constexpr unsigned kVintageRates[]{48000, 32000, 22050, 16000, 12000, 9380, 8000, 4000};
inline unsigned vintageRate(uint8_t control) { return kVintageRates[(unsigned(control) * 7 + 63) / 127]; }
inline unsigned vintageBits(uint8_t control) { return 4 + (unsigned(control) * 12 + 63) / 127; }

class LoFiProcessor {
public:
    void configure(const View& view, const Parameters& p) {
        const unsigned rate = std::min<uint32_t>(view.rate, vintageRate(p.rate));
        stride_ = double(view.rate) / std::max(1u, rate);
        bins_per_frame_ = 1 / stride_;
        quantum_ = float(1u << (16 - vintageBits(p.bits)));
        mix_ = p.tone / 127.f;
        alpha_ = 1.f - mix_ * .86f;
        dither_ = p.dither;
        saturation_ = p.saturation;
    }
    float read(const View& view, Region region, double position, unsigned channel, bool cubic) const {
        // Source-coordinate grid. Its effective output rate follows chromatic pitch.
        const auto index = uint32_t(std::max(0., position - region.begin) * bins_per_frame_);
        const double source = region.begin + index * stride_;
        float x = readSample(view, region, source, channel, cubic);
        if (mix_ > 0 && stride_ > 1) {
            const float neighbors = readSample(view, region, source - stride_ / 3, channel, false) +
                                    readSample(view, region, source + stride_ / 3, channel, false);
            x += mix_ * ((x + neighbors) / 3 - x);
        }
        if (dither_ && quantum_ > 1) {
            // Deterministic per virtual frame, including when played in reverse.
            uint32_t state = index * 747796405u + region.begin * 2891336453u + channel;
            const float first = random(state);
            x += quantum_ * (first - random(state));
        }
        if (quantum_ > 1) {
            const float codes = 32768.f / quantum_ - 1;
            const float magnitude = std::floor(std::abs(x) / quantum_ + .5f);
            x = std::copysign(std::min(magnitude, codes) * quantum_, x);
        }
        return x;
    }
    float smooth(float value, unsigned channel) {
        auto& y = previous_[channel];
        y += alpha_ * (value - y);
        if (!saturation_) return y;
        const float x = std::clamp(y / 32768.f, -1.f, 1.f);
        return 32768.f * x * (1.f - x * x / 3.f);
    }
private:
    static float random(uint32_t& state) {
        state = state * 1664525u + 1013904223u;
        return float(state >> 16) / 65536.f;
    }

    double stride_ = 1, bins_per_frame_ = 1;
    float quantum_ = 1, mix_ = 0, alpha_ = 1, previous_[2]{};
    bool dither_ = false, saturation_ = false;
};

#endif

} // namespace smk::p4::sample
