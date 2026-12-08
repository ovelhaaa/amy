#pragma once
#include "pcm_sample.h"
#include "performance_midi.h"

namespace smk::p4::sample {

inline constexpr const char* kKnobNames[] = {
    "Start", "End", "Pitch", "Root", "Attack", "Release", "Pan", "Gain"
};

inline uint8_t knobValue(const Parameters& p, unsigned id) {
    const uint8_t values[]{p.start, p.end, p.pitch, p.root, p.attack, p.release, p.pan, p.gain};
    return id < sizeof values ? values[id] : 0;
}

class ContextualMidi {
public:
    void sync(uint32_t engine, uint32_t device, uint32_t usb) {
        if (engine == engine_ && device == device_ && usb == usb_) return;
        reset();
        engine_ = engine; device_ = device; usb_ = usb;
    }
    void reset() { for (unsigned id = 0; id < 8; ++id) reset(id); }
    void reset(unsigned id) {
        if (id >= 8) return;
        knobs_[id].reset();
        target_[id] = expected_[id] = 255;
    }
    bool map(uint8_t cable, uint8_t channel, uint8_t cc, uint8_t value,
             const Parameters& applied, unsigned& id, uint8_t& output) {
        if (cable || channel || cc < 21 || cc > 28 || value > 127) return false;
        id = cc - 21;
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
    performance::Pickup knobs_[8]{};
    uint8_t target_[8]{}, expected_[8]{};
};

} // namespace smk::p4::sample
