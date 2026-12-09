#include "control.h"

#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>

using namespace lab;
using smk::p4::sample::View;
#define CHECK(value) do { if (!(value)) { std::cerr << __LINE__ << ": " #value "\n"; std::exit(1); } } while (false)

static void render(Engine& e, unsigned count, unsigned block = 256) {
    std::vector<float> out(block * 2);
    while (count) {
        const auto n = std::min(count, block);
        e.render(out.data(), n);
        for (unsigned i = 0; i < n * 2; ++i) CHECK(std::isfinite(out[i]));
        count -= n;
    }
}

int main() {
    using smk::p4::grain::harmonicDetune;
    constexpr uint16_t c_major = 0xab5;
    constexpr uint16_t c_minor_chord = (1 << 0) | (1 << 3) | (1 << 7);
    CHECK(harmonicDetune(60, 3.2f, 5, c_major) == 4);
    CHECK(harmonicDetune(60, 4.1f, 5, c_minor_chord) == 3);
    CHECK(harmonicDetune(60, -5.2f, 6, c_minor_chord) == -5);
    CHECK(harmonicDetune(60, 7, 0, c_minor_chord) == 0);
    CHECK(harmonicDetune(60, 7, 12, 0) == 0);
    CHECK(harmonicDetune(61, .4f, .5f, c_minor_chord) == 0);
    CHECK(harmonicDetune(60.5f, 2.1f, 5, c_minor_chord) == 2.5f);
    std::vector<int16_t> pcm(12001, 20000);
    const View view{pcm.data(), uint32_t(pcm.size()), 48000, 0, 1, 60};
    Engine a, b;
    CHECK(!a.begin(7999) && !a.begin(48000, 9));
    auto configure = [&](Engine& e, unsigned pool = 16, unsigned voices = 4, unsigned rate = 48000) {
        CHECK(e.begin(rate, pool, voices));
        CHECK(e.bind(view));
        e.seed(83);
    };
    const auto verifyHarmonicGrains = [&](PitchSpread mode, uint16_t scale, uint16_t chord, uint16_t expected) {
        Engine engine;
        configure(engine);
        auto controls = engine.parameters();
        controls.pitch_spread = 12;
        controls.spread = mode;
        controls.size_ms = 400;
        controls.density_hz = 28;
        engine.parameters(controls);
        engine.scaleMask(scale);
        CHECK(engine.note(1, 0, 60, 100, 0, 0, chord));
        render(engine, 10000);
        smk::p4::grain::GrainState grains[16];
        const unsigned count = engine.snapshot(grains, 16);
        CHECK(count > 2);
        for (unsigned i = 0; i < count; ++i) {
            const auto& grain = grains[i];
            const float midi = 60 + 12 * std::log2(grain.distance / grain.duration);
            const int rounded = int(std::lround(midi));
            CHECK(std::abs(midi - rounded) < .001f && expected & (1u << (rounded % 12)));
        }
    };
    verifyHarmonicGrains(PitchSpread::Scale, c_major, 0, c_major);
    verifyHarmonicGrains(PitchSpread::Scale, c_minor_chord, 0, c_minor_chord);
    verifyHarmonicGrains(PitchSpread::Chord, c_major, c_minor_chord, c_minor_chord);

    configure(a);
    configure(b);
    auto p = a.parameters();
    p.window = Window::Triangle;
    p.schedule = Schedule::Jitter;
    p.jitter = 1;
    p.spray = 1;
    p.pitch_spread = 12;
    p.reverse = .7f;
    p.cubic = true;
    p.size_spread = .8f;
    a.parameters(p);
    b.parameters(p);
    for (unsigned n = 0; n < 4; ++n) {
        CHECK(a.note(n, n, 60 + 3 * n, 100));
        CHECK(b.note(n, n, 60 + 3 * n, 100));
    }
    CHECK(!a.note(5, 0, 72, 100));
    std::vector<float> left(98762), right(left.size());
    a.render(left.data(), unsigned(left.size() / 2));
    for (unsigned i = 0; i < right.size() / 2; i += 37)
        b.render(right.data() + 2 * i, std::min(37u, unsigned(right.size() / 2) - i));
    CHECK(left == right);
    CHECK(a.metrics().fired == b.metrics().fired && a.metrics().dropped == b.metrics().dropped);
    CHECK(a.metrics().peak > .05f && a.metrics().clipped == 0);
    a.sustain(1, true);
    a.off(1);
    a.off(0);
    CHECK(a.available() == 1);
    CHECK(a.note(21, 0, 66, 110));
    a.off(0); // stale identity after release stealing
    CHECK(a.available() == 0);
    a.sustain(1, false);
    CHECK(a.available() == 1);
    render(a, 20000);
    CHECK(a.metrics().emitters == 3);
    a.panic();
    render(a, 500);
    CHECK(a.metrics().active == 0 && a.metrics().emitters == 0);
    CHECK(a.metrics().fired == a.metrics().ended);

    configure(a, 8, 1);
    p = a.parameters();
    p.schedule = Schedule::Regular;
    p.size_ms = 5;
    p.density_hz = 10;
    p.size_spread = 0;
    p.pitch_spread = 0;
    p.freeze = true;
    p.reverse = 1;
    p.scan = 0;
    a.parameters(p);
    CHECK(a.note(0, 0, 60, 127));
    render(a, 1);
    GrainState g[64];
    CHECK(a.snapshot(g, 64) == 1 && g[0].age == 1 && g[0].duration == 240 && g[0].direction == -1);
    CHECK(std::abs(g[0].cursor - g[0].start + 1) < .002);
    render(a, 239);
    CHECK(a.metrics().active == 0 && a.metrics().ended == 1);
    render(a, 48000);
    CHECK(a.metrics().fired == 11);

    configure(a, 8, 4);
    p = a.parameters();
    p.schedule = Schedule::Regular;
    p.density_hz = 80;
    p.size_ms = 500;
    p.size_spread = 0;
    a.parameters(p);
    p.allocation = Allocation::Fixed;
    a.parameters(p);
    CHECK(a.note(0, 0, 60, 127));
    render(a, 30000);
    const unsigned before = a.metrics().fired;
    CHECK(a.metrics().dropped && a.metrics().peak_active == 2);
    for (unsigned i = 1; i <= 3; ++i) CHECK(a.note(i, 0, 60 + i, 127));
    render(a, 2000);
    CHECK(a.metrics().fired >= before + 6 && a.metrics().peak_active == 8 && a.metrics().saturated);

    for (auto policy : {Allocation::Fair, Allocation::Reserve}) {
        configure(a);
        p = {};
        p.allocation = policy;
        p.size_ms = 500;
        p.size_spread = 0;
        p.density_hz = 80;
        p.schedule = Schedule::Regular;
        p.release_ms = 35;
        a.parameters(p);
        CHECK(a.note(1, 0, 60, 127));
        render(a, 23500);
        CHECK(a.metrics().active == (policy == Allocation::Fair ? 16u : 13u));
        CHECK(a.note(2, 1, 64, 127));
        render(a, 1000);
        EmitterState voices[8];
        CHECK(a.emitterSnapshot(voices, 8) == 2 && voices[1].fired >= 1);
        CHECK(policy == Allocation::Fair ? voices[1].first_grain_frames > 0 :
              voices[1].first_grain_frames == 0);
        a.sustain(1, true);
        a.off(2);
        a.bendChannel(1, 4096);
        render(a, 2500);
        CHECK(a.emitterSnapshot(voices, 8) == 2);
        CHECK(!voices[1].held && voices[1].bend == 1 && voices[0].bend == 0);
        CHECK(a.metrics().eligible == 2 && voices[1].audible);
        a.sustain(1, false);
        render(a, 50000);
        CHECK(a.metrics().eligible == 1 && a.metrics().emitters == 1);
        CHECK(a.metrics().active == (policy == Allocation::Fair ? 16u : 13u));
        CHECK(a.metrics().dropped == a.metrics().dropped_capacity + a.metrics().dropped_fairness);
        CHECK(a.metrics().clipped == 0 && a.metrics().first_audible_max_frames > 0);
    }

    configure(a);
    configure(b);
    p = a.parameters();
    p.scan = 2;
    a.parameters(p);
    p.pitch = 24;
    b.parameters(p);
    CHECK(a.region(20, 90) && b.region(20, 90));
    CHECK(a.note(0, 0, 30, 127) && b.note(0, 0, 80, 127));
    render(a, 2800, 3);
    render(b, 2800, 256);
    CHECK(a.scanPosition() == b.scanPosition() && a.scanPosition() >= 20 && a.scanPosition() < 90);
    const auto frozen = a.scanPosition();
    p.freeze = true;
    p.position = .99f;
    p.scan = -2;
    a.parameters(p);
    render(a, 4000);
    CHECK(a.scanPosition() > 87 && a.scanPosition() < 90 && a.metrics().fired > 1);
    CHECK(a.scanPosition() != frozen);
    const float edited = a.scanPosition();
    p.freeze = false;
    a.parameters(p);
    render(a, 100);
    CHECK(a.scanPosition() != edited);

    configure(a, 8, 1);
    configure(b, 8, 1);
    p = {};
    p.freeze = true;
    p.size_ms = 500;
    p.density_hz = .5f;
    p.edge = Edge::Clamp;
    p.window = Window::Pluck;
    p.pitch_spread = p.size_spread = p.spray = 0;
    a.parameters(p);
    p.continuous_pitch = true;
    b.parameters(p);
    for (auto* e : {&a, &b}) {
        CHECK(e->note(1, 0, 60, 120));
        e->sustain(0, true);
        e->off(1);
        render(*e, 512);
        e->bendChannel(0, 8191);
        render(*e, 1024);
    }
    GrainState latched[64], continuous[64];
    CHECK(a.snapshot(latched, 64) && b.snapshot(continuous, 64));
    CHECK(continuous[0].cursor > latched[0].cursor + 80);
    CHECK(a.metrics().clipped == 0 && b.metrics().clipped == 0);

    int16_t single[]{32767, -32768};
    for (unsigned edge = 0; edge < 5; ++edge) for (unsigned win = 0; win < 4; ++win) {
        configure(a, 32, 8, 8000);
        CHECK(a.bind({single, 1, 96000, 0, 2, 0}));
        p = {};
        p.edge = Edge(edge);
        p.window = Window(win);
        p.size_ms = 1e30f;
        p.density_hz = 1e30f;
        p.attack_ms = -1000;
        p.pitch = 24;
        p.pitch_spread = 12;
        p.gain = std::numeric_limits<float>::quiet_NaN();
        p.position = std::numeric_limits<float>::infinity();
        p.scan = -2;
        p.spray = 1;
        p.reverse = float(win != 2);
        p.cubic = true;
        a.parameters(p);
        CHECK(a.note(0, 15, 127, 127, 8191));
        render(a, 5000);
        CHECK(a.metrics().fired > 0 && !a.metrics().clipped);
        CHECK(!a.region(0, 2) && !a.region(1, 1));
        CHECK(a.bind(view));
        CHECK(a.metrics().active == 0 && a.metrics().emitters == 0);
        render(a, 1000);
        CHECK(!a.bind({}));
    }

    // Wrapped Hermite and linear use only taps in the selected subregion.
    const int16_t taps[]{-32000, 1000, 3000, 32000};
    const View sub{taps, 4, 48000, 0, 1, 60};
    CHECK(smk::p4::sample::readSample(sub, {1, 3}, 2.5, 0, false, true) == 2000);
    CHECK(smk::p4::sample::readSample(sub, {1, 3}, 2.5, 0, true, true) == 2000);
    CHECK(smk::p4::sample::readSample(sub, {1, 3}, 2.5, 0, true) == 3000);
    std::cout << "Granular DSP regression passed\n";
}
