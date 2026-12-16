#include "gain_probe.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <ostream>

namespace {
constexpr const char* stages[] = {
    "preFilter", "postFilter", "voiceSum", "postEffects", "prePcm16",
    "amyPcm16", "p4myMasterOut", "voiceToMixer"
};
struct Stats {
    double peak = 0, squares = 0;
    uint64_t count = 0, soft = 0, hard = 0, rails = 0, run = 0, longest = 0, events = 0;
};
std::array<std::array<Stats, 2>, std::size(stages)> measurements{};
}

extern "C" void amy_gain_probe(unsigned stage, unsigned channel, double sample,
                               unsigned shaped, unsigned hard, unsigned rail) {
    auto& s = measurements[stage][channel];
    s.peak = std::max(s.peak, std::fabs(sample));
    s.squares += sample * sample;
    ++s.count;
    s.soft += shaped && !hard;
    s.hard += hard;
    s.rails += rail;
    if (hard && !s.run) ++s.events;
    s.run = hard ? s.run + 1 : 0;
    s.longest = std::max(s.longest, s.run);
}

void reset_gain_probe() { measurements = {}; }

void write_gain_report(std::ostream& out, int max_active, int runtime_rails, int oom) {
    out << "{\"maxActive\":" << max_active << ",\"runtimeRails\":" << runtime_rails
        << ",\"oom\":" << oom << ",\"stages\":{";
    for (unsigned i = 0; i < std::size(stages); ++i) {
        if (i) out << ',';
        out << '"' << stages[i] << "\":[";
        const unsigned channels = (i < 2 || i == 7) ? 1 : 2;
        for (unsigned channel = 0; channel < channels; ++channel) {
            if (channel) out << ',';
            const auto& s = measurements[i][channel];
            const double rms = s.count ? std::sqrt(s.squares / double(s.count)) : 0;
            out << "{\"samples\":" << s.count << ",\"peak\":" << s.peak << ",\"rms\":" << rms
                << ",\"soft\":" << s.soft << ",\"hard\":" << s.hard << ",\"rails\":" << s.rails
                << ",\"hardEvents\":" << s.events << ",\"longestHardFrames\":" << s.longest << '}';
        }
        out << ']';
    }
    out << "}}\n";
}
