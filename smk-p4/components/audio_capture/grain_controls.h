#pragma once
#include "granular_engine.h"

namespace smk::p4::sample {

inline constexpr const char* kGrainPageNames[]{"GRAIN", "SAMPLE", "SHAPE"};
inline constexpr const char* kGrainControlNames[]{
    "Position", "Size", "Density", "Spray", "Pitch Spread", "Scan Speed", "Stereo Spread", "Texture",
    "Region Start", "Region End", "Pitch", "Size Spread", "Root Note", "Reverse Probability", "Edge Mode", "Interpolation",
    "Attack", "Release", "Jitter", "Spread Mode", "Scheduler", "Pitch Mode", "Gain", "Energy"
};

inline uint8_t grainUnit(float unit) {
    return uint8_t(std::lround(std::clamp(unit, 0.f, 1.f) * 127));
}

inline unsigned grainChoices(unsigned id) {
    switch (id) {
        case 7: case 23: return 4;
        case 14: return 5;
        case 15: case 21: return 2;
        case 19: return 8;
        case 20: return 3;
        default: return 0;
    }
}

inline unsigned grainChoice(unsigned count, uint8_t value) { return unsigned(value) * count / 128; }

inline uint8_t grainChoiceTarget(unsigned count, unsigned choice) {
    return uint8_t((choice * 128 + 64) / count);
}

inline unsigned grainDiscrete(unsigned count, uint8_t value, unsigned current) {
    const unsigned candidate = grainChoice(count, value);
    if (candidate == current) return current;
    constexpr int margin = 2;
    const int physical = value;
    const int lower = int((current * 128 + count - 1) / count);
    const int upper = int(((current + 1) * 128 + count - 1) / count);
    return physical >= lower - margin && physical < upper + margin ? current : candidate;
}

inline const char* grainChoiceName(unsigned id, unsigned choice) {
    static constexpr const char* windows[]{"Hann", "Triangular", "Trapezoidal", "Pluck"};
    static constexpr const char* edges[]{"Wrap", "Clamp", "Reflect", "Fade", "Smooth Wrap"};
    static constexpr const char* quality[]{"Linear", "Hermite"};
    static constexpr const char* spread[]{"Free", "Chromatic", "Octaves", "Fifths + Octaves", "Unison", "Fifths", "Scale", "Chord"};
    static constexpr const char* scheduler[]{"Regular", "Random", "Jitter"};
    static constexpr const char* pitch[]{"Latch", "Continuous"};
    static constexpr const char* energy[]{"Fixed", "Estimated", "Measured", "Dynamics"};
    switch (id) {
        case 7: return windows[choice];
        case 14: return edges[choice];
        case 15: return quality[choice];
        case 19: return spread[choice];
        case 20: return scheduler[choice];
        case 21: return pitch[choice];
        case 23: return energy[choice];
        default: return "";
    }
}

} // namespace smk::p4::sample
