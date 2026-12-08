#pragma once
#include "pcm_sample.h"
#include "performance_midi.h"

namespace smk::p4::sample {

#ifdef CONFIG_SMKP4_SAMPLE_G2
inline constexpr const char* kKnobNames[] = {
    "Start", "End", "Loop Start", "Loop End", "Pitch", "Root", "Pan", "Gain",
    "Attack", "Decay", "Sustain", "Release", "Crossfade", "Bit Depth", "Sample Rate", "Tone"
};
inline uint8_t knobValue(const Parameters& p, unsigned id) {
    const uint8_t values[]{p.start, p.end, p.loop_start, p.loop_end, p.pitch, p.root, p.pan, p.gain,
        p.attack, p.decay, p.sustain, p.release, p.crossfade, p.bits, p.rate, p.tone};
    return id < sizeof values ? values[id] : 0;
}
#else
inline constexpr const char* kKnobNames[] = {
    "Start", "End", "Pitch", "Root", "Attack", "Release", "Pan", "Gain"
};

inline uint8_t knobValue(const Parameters& p, unsigned id) {
    const uint8_t values[]{p.start, p.end, p.pitch, p.root, p.attack, p.release, p.pan, p.gain};
    return id < sizeof values ? values[id] : 0;
}

#endif

inline constexpr unsigned kKnobCount = sizeof kKnobNames / sizeof *kKnobNames;
inline bool knobAvailable(const Parameters& p, unsigned id) {
#ifdef CONFIG_SMKP4_SAMPLE_G2
    return id < kKnobCount && (id < 13 || p.vintage);
#else
    (void)p;
    return id < kKnobCount;
#endif
}
inline char physical_knob_bank = '?'; // Control task only.

class ContextualMidi {
public:
    void sync(uint32_t engine, uint32_t device, uint32_t usb) {
        if (engine == engine_ && device == device_ && usb == usb_) return;
        reset();
        engine_ = engine; device_ = device; usb_ = usb;
    }
    void reset() { for (unsigned id = 0; id < kKnobCount; ++id) reset(id); }
#ifdef CONFIG_SMKP4_SAMPLE_G2
    void syncMode(const Parameters& parameters) {
        if (vintage_ == parameters.vintage) return;
        vintage_ = parameters.vintage;
        for (unsigned id = 13; id < kKnobCount; ++id) reset(id);
    }
#endif
    void reset(unsigned id) {
        if (id >= kKnobCount) return;
        knobs_[id].reset();
        target_[id] = expected_[id] = 255;
    }
    bool map(uint8_t cable, uint8_t channel, uint8_t cc, uint8_t value,
             const Parameters& applied, unsigned& id, uint8_t& output) {
        if (cable || channel || cc < 21 || cc >= 21 + kKnobCount || value > 127) return false;
        id = cc - 21;
#ifdef CONFIG_SMKP4_SAMPLE_G2
        syncMode(applied);
#endif
        if (!knobAvailable(applied, id)) { reset(id); return false; }
        const auto target = knobValue(applied, id);
        if (target_[id] != target) {
            if (target != expected_[id]) knobs_[id].reset();
            target_[id] = target;
            expected_[id] = 255;
        }
        if (!knobs_[id].update(value, target, output) || output == target) return false;
        expected_[id] = output;
        return true;
    }
private:
    uint32_t engine_ = 0, device_ = 0, usb_ = 0;
#ifdef CONFIG_SMKP4_SAMPLE_G2
    bool vintage_ = false;
#endif
    performance::Pickup knobs_[kKnobCount]{};
    uint8_t target_[kKnobCount]{}, expected_[kKnobCount]{};
};

} // namespace smk::p4::sample
