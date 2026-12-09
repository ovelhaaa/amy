#include "control.h"
#include <emscripten/emscripten.h>

namespace {
lab::Engine engine;
constexpr unsigned kPcmSamples = 5760000, kBlock = 1024;
int16_t pcm[2][kPcmSamples];
float output[2 * kBlock];
double snapshot[lab::kSnapshotSize];
unsigned active_bank = 0;
}

extern "C" {
EMSCRIPTEN_KEEPALIVE int initialize(unsigned rate, unsigned pool, unsigned emitters) {
    return engine.begin(rate, pool, emitters);
}
EMSCRIPTEN_KEEPALIVE int16_t* input_buffer() { return pcm[1 - active_bank]; }
EMSCRIPTEN_KEEPALIVE int commit_sample(unsigned frames, unsigned rate, unsigned channels, unsigned root) {
    if ((channels != 1 && channels != 2) || root > 127 || frames > kPcmSamples / channels) return 0;
    const smk::p4::sample::View view{input_buffer(), frames, rate, 0, uint8_t(channels), uint8_t(root)};
    if (!view) return 0;
    engine.bind(view);
    active_bank = 1 - active_bank;
    return 1;
}
EMSCRIPTEN_KEEPALIVE int region(unsigned begin, unsigned end) { return engine.region(begin, end); }
EMSCRIPTEN_KEEPALIVE void seed(unsigned value) { engine.seed(value); }
EMSCRIPTEN_KEEPALIVE void param(unsigned id, float value) { lab::parameter(engine, id, value); }
EMSCRIPTEN_KEEPALIVE int note(unsigned id, unsigned channel, unsigned pitch, unsigned velocity, int bend_value, unsigned source) {
    return channel < 16 && pitch < 128 && velocity < 128 && engine.note(id, channel, pitch, velocity, std::clamp(bend_value, -8192, 8191), source);
}
EMSCRIPTEN_KEEPALIVE void off(unsigned id, int hold) { engine.off(id, hold != 0); }
EMSCRIPTEN_KEEPALIVE void bend(unsigned id, int value) { engine.bend(id, std::clamp(value, -8192, 8191)); }
EMSCRIPTEN_KEEPALIVE void bend_channel(unsigned ch, int value, unsigned source) {
    if (ch < 16) engine.bendChannel(ch, std::clamp(value, -8192, 8191), source);
}
EMSCRIPTEN_KEEPALIVE unsigned snapshot_capacity() { return lab::kSnapshotSize; }
EMSCRIPTEN_KEEPALIVE unsigned voice_stride() { return lab::kVoiceSize; }
EMSCRIPTEN_KEEPALIVE unsigned diagnostics_size() { return lab::kDiagnosticsSize; }
EMSCRIPTEN_KEEPALIVE void sustain(unsigned ch, int down) { if (ch < 16) engine.sustain(ch, down != 0); }
EMSCRIPTEN_KEEPALIVE void panic() { engine.panic(); }
EMSCRIPTEN_KEEPALIVE float* render(unsigned frames) {
    engine.render(output, std::min(frames, kBlock));
    return output;
}
EMSCRIPTEN_KEEPALIVE double* inspect() {
    lab::state(engine, snapshot);
    return snapshot;
}
}
