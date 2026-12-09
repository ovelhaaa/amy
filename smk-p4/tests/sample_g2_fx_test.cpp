#include "sample_external_fx.h"
#include "sample_test_wave.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>

using smk::p4::sample::ExternalFx;
using Block = std::array<int16_t, AMY_BLOCK_SIZE * 2>;
namespace {

void begin() {
    auto config = amy_default_config();
    config.features.default_synths = config.features.startup_bleep = 0;
    config.features.reverb = config.features.chorus = config.features.echo = 1;
    config.platform.multicore = config.platform.multithread = 0;
    config.max_oscs = 2;
    config.max_voices = 1;
    config.ks_oscs = 0;
    amy_start(config);
    assert(ExternalFx::reserve(0));
}

Block render(Block* input) {
    ExternalFx::input(input ? input->data() : nullptr);
    amy_render(0, AMY_OSCS, 0);
    Block result{};
    std::copy_n(amy_fill_buffer(), result.size(), result.begin());
    return result;
}
int peak(const Block& b) {
    int value = 0;
    for (auto s : b) value = std::max(value, std::abs(int(s)));
    return value;
}

} // namespace

int main(int argc, char** argv) {
    assert(argc == 2);
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    begin();
    Block zero{}, stimulus{};
    assert(peak(render(&zero)) == 0);
    for (unsigned channel = 0; channel < 2; ++channel) {
        stimulus = {};
        stimulus[128 + channel] = 16000;
        const auto output = render(&stimulus);
        assert(output[128 + channel] > 0);
        for (unsigned i = 0; i < output.size(); ++i)
            if (i != 128 + channel) assert(std::abs(output[i]) <= 1);
        std::printf("FX dry calibration channel=%u input=%d output=%d same_frame=64\n",
                    channel, stimulus[128 + channel], output[128 + channel]);
    }
    for (const int amplitude : {8, 14000, 32767}) {
        for (unsigned i = 0; i < stimulus.size() / 2; ++i) {
            const auto x = int16_t(amplitude * std::sin(6.283185307179586 * i / 71));
            stimulus[2*i] = x;
            stimulus[2*i+1] = x;
        }
        const auto output = render(&stimulus);
        const auto measured = peak(output);
        std::printf("FX dry calibration sine=%d output_peak=%d\n", amplitude, measured);
        assert(amplitude <= 8 ? measured <= 1 : measured > 0 && measured < INT16_MAX);
        assert(std::abs(output[36] - output[37]) <= 1);
    }
    assert(peak(render(nullptr)) <= 1); // No re-use of the last external block.
    assert(peak(render(&zero)) <= 1);

    config_echo(0, .35f, 96, 1400, .72f, .1f);
    config_reverb(0, .45f, .8f, .6f, 4000);
    config_chorus(0, .25f, 80, .5f, .4f);
    auto eq = amy_default_event();
    eq.eq_l = 3;
    amy_add_event(&eq);
    amy_execute_deltas();
    uint32_t seed = 12345;
    for (auto& s : stimulus) {
        seed = seed * 1664525u + 1013904223u;
        s = int16_t(int(seed >> 18) - 8192);
    }
    const int noise = peak(render(&stimulus));
    for (unsigned enabled : {0u, 1u}) {
        std::vector<int16_t> audio;
        for (unsigned block = 0; block < 500; ++block) {
            stimulus = {};
            if (block < 80) {
                for (unsigned frame = 0; frame < 256; ++frame) {
                    const auto t = (block * 256 + frame) / 48000.;
                    const auto env = std::min(1., std::min(t, 80 * 256 / 48000. - t) * 300.);
                    stimulus[frame * 2] = int16_t(env * 8000 * std::sin(6.28318530718 * 440 * t));
                    stimulus[frame * 2 + 1] = int16_t(env * 7000 * std::sin(6.28318530718 * 659 * t));
                }
            }
            const auto out = enabled ? render(&stimulus) : stimulus;
            audio.insert(audio.end(), out.begin(), out.end());
        }
        sample_test::wave(argv[1], enabled ? "sampler-shared-fx" : "sampler-dry", audio);
    }
    stimulus = {};
    stimulus[0] = stimulus[1] = 16000;
    assert(peak(render(&stimulus)) > 0 && noise > 0);
    int tail = 0;
    unsigned last_nonzero = 0;
    const auto start = std::chrono::steady_clock::now();
    for (unsigned i = 0; i < 3000; ++i) {
        const int current = peak(render(i % 2 ? &zero : nullptr));
        if (current > 2) last_nonzero = i;
        tail = std::max(tail, current);
    }
    const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now() - start).count();
    assert(tail > 2 && last_nonzero > 18 && last_nonzero < 2999);
    amy_stop();
    begin();
    assert(peak(render(&zero)) == 0);
    amy_stop();
    std::printf("PASS shared FX silence, impulses, sine, noise, chorus/EQ and tails; peak=%d last_block=%u mean_ns=%lld\n",
                tail, last_nonzero, (long long)(elapsed / 3000));
}
