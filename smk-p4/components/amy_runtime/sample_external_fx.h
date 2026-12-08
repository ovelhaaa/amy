#pragma once

extern "C" {
#include "amy.h"
}

namespace smk::p4::sample {

// Reserve a voice in AMY's patch allocator without creating a MIDI instrument.
// Only Audio Owner uses the two oscillators; all allocation occurs at boot.
class ExternalFx {
public:
    static constexpr unsigned kOscillators = 2;
    static constexpr unsigned kVoices = 1;

    static bool reserve(unsigned voice) {
        if (!voice_to_base_osc || !osc_to_voice || voice >= amy_global.config.max_voices ||
            AMY_OSCS < 2 || AMY_OSCS % 2) return false;
        voice_to_base_osc[voice] = oscillator(0);
        for (unsigned channel = 0; channel < kOscillators; ++channel) {
            const unsigned osc = oscillator(channel);
            if (!ensure_osc_allocd(osc, nullptr) || AMY_IS_SET(osc_to_voice[osc])) return false;
            osc_to_voice[osc] = uint16_t(voice);
            auto e = amy_default_event();
            e.osc = uint16_t(osc);
            e.wave = channel ? AUDIO_EXT1 : AUDIO_EXT0;
            e.bus = 0;
            e.pan_coefs[0] = float(channel);
            e.amp_coefs[0] = 1.f;
            amy_add_event(&e);
        }
        amy_execute_deltas();
        return !amy_get_oom_count();
    }

    static void input(int16_t* pcm) {
        if (!pcm) {
            for (unsigned i = 0; i < kOscillators; ++i)
                synth[oscillator(i)]->status = SYNTH_INAUDIBLE;
            return;
        }
        amy_set_external_input_buffer(pcm);
        bool queued = false;
        for (unsigned i = 0; i < kOscillators; ++i) {
            const auto osc = oscillator(i);
            if (synth[osc]->status == SYNTH_AUDIBLE) continue;
            auto e = amy_default_event();
            e.osc = osc;
            e.velocity = 1;
            amy_add_event(&e);
            queued = true;
        }
        if (queued) amy_execute_deltas();
    }

private:
    static uint16_t oscillator(unsigned channel) {
        // The patch allocator starts alternating voices at 0 and AMY_OSCS/2.
        // Reserve the last index in each half before allocating any preset.
        return uint16_t((channel ? AMY_OSCS : AMY_OSCS / 2) - 1);
    }
};

} // namespace smk::p4::sample

