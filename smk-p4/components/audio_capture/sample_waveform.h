#pragma once
#include "pcm_sample.h"

namespace smk::p4::sample {

struct Waveform {
    static constexpr unsigned kBins = 160;
    struct Peak { int16_t low, high; };
    Peak peaks[kBins]{};
    uint32_t generation = 0;
};

inline void summarize(const View& view, Waveform& waveform) {
    if (!view) { waveform = {}; return; }
    for (unsigned bin = 0; bin < Waveform::kBins; ++bin) {
        const unsigned begin = unsigned(uint64_t(view.frames) * bin / Waveform::kBins);
        const unsigned end = unsigned(uint64_t(view.frames) * (bin + 1) / Waveform::kBins);
        int16_t lo = INT16_MAX, hi = INT16_MIN;
        for (unsigned frame = begin; frame < std::max(begin + 1, end); ++frame) {
            for (unsigned ch = 0; ch < view.channels; ++ch) {
                const auto value = view.pcm[size_t(frame) * view.channels + ch];
                lo = std::min(lo, value);
                hi = std::max(hi, value);
            }
        }
        waveform.peaks[bin] = {lo, hi};
    }
}

} // namespace smk::p4::sample

