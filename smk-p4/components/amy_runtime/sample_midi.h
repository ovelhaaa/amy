#pragma once
#include "pcm_sample.h"
#include "performance_midi.h"
#ifdef CONFIG_SMKP4_GRANULAR_G3
#include "grain_controls.h"
#endif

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

#ifdef CONFIG_SMKP4_GRANULAR_G3
inline unsigned grain_midi_page = 0; // Control task only. Independent of the visual page.
inline bool grain_pad_controls = false;
inline uint32_t grain_touch_revision[kGrainKnobs * kGrainPages]{};
inline bool selectGrainMidiPage(unsigned page) {
    if (page >= kGrainPages) return false;
    grain_midi_page = page;
    return true;
}
inline bool touchGrainControl(unsigned id, uint8_t value) {
    if (id >= kGrainKnobs * kGrainPages || !request(Action::GrainKnob, value, uint8_t(id))) return false;
    ++grain_touch_revision[id];
    return true;
}

class GrainMidi {
public:
    void sync(uint32_t engine, uint32_t device, uint32_t usb, uint32_t drops) {
        if (engine == engine_ && device == device_ && usb == usb_ && drops == drops_ && page_ == grain_midi_page) return;
        bank_ = '?';
        for (auto& knob : knobs_) knob.reset();
        engine_ = engine;
        device_ = device;
        usb_ = usb;
        drops_ = drops;
        page_ = grain_midi_page;
    }

    bool map(uint8_t cable, uint8_t channel, uint8_t cc, uint8_t value,
             const Status& applied, unsigned& id, uint8_t& output) {
        if (cable || channel || cc < 21 || cc > 36 || value > 127 ||
            applied.engine != Engine::Granular || applied.transitioning || !applied.sample.frames) return false;
        const unsigned physical = cc - 21;
        const char bank = physical < kGrainKnobs ? 'A' : 'B';
        if (bank != bank_) {
            for (auto& knob : knobs_) knob.reset();
            bank_ = bank;
        }
        id = page_ * kGrainKnobs + physical % kGrainKnobs;
        const auto target = applied.grain_controls[id];
        const unsigned knob = physical % kGrainKnobs;
        if (touch_[knob] != grain_touch_revision[id]) {
            reset(knob);
            touch_[knob] = grain_touch_revision[id];
        }
        physical_[knob] = value;
        return knobs_[knob].update(value, target, output) && output != target;
    }

    void reset(unsigned knob) { if (knob < kGrainKnobs) knobs_[knob].reset(); }
    performance::PickupState state(unsigned knob) const { return knobs_[knob].state(); }
    uint8_t physical(unsigned knob) const { return physical_[knob]; }

private:
    uint32_t engine_ = 0, device_ = 0, usb_ = 0, drops_ = 0;
    unsigned page_ = 0;
    char bank_ = '?';
    uint32_t touch_[kGrainKnobs]{};
    uint8_t physical_[kGrainKnobs]{};
    performance::Pickup knobs_[kGrainKnobs]{};
};
inline GrainMidi grain_midi;
#endif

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
