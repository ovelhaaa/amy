#include "engine_router.h"
#include "sample_midi.h"
#include "sample_waveform.h"
#include "sample_test_wave.h"

#include <cassert>
#include <chrono>
#include <cstdio>
#include <vector>

using namespace smk::p4::sample;
namespace {

using Block = std::array<int16_t, 512>;
using Clock = std::chrono::steady_clock;
constexpr unsigned kFrames = 4096;
constexpr double kTau = 6.283185307179586;
std::array<int16_t, kFrames> pcm;

View sampleView() { return {pcm.data(), kFrames, 48000}; }

Parameters sustained() {
    Parameters p;
    p.loop = LoopMode::Forward;
    p.decay = 0;
    p.sustain = p.gain = 127;
    p.release = 0;
    return p;
}

void envelopes() {
    Envelope env;
    for (bool curved : {false, true}) {
        env.start(4, 4, .25f, curved);
        assert(env.tick() == 0);
        assert(env.level() == (curved ? .0625f : .25f));
        const auto attack = env.level();
        env.release(4);
        assert(env.tick() == attack);
        for (unsigned i = 0; i < 3; ++i) env.tick();
        assert(env.stage() == Envelope::Stage::Idle && env.level() == 0);
        env.start(1, 2, .25f, curved);
        assert(env.tick() == 0 && env.stage() == Envelope::Stage::Decay);
        assert(env.tick() == 1);
        env.tick();
        assert(env.stage() == Envelope::Stage::Sustain && env.tick() == .25f);
        env.release(24448);
        for (unsigned i = 0; i < 24448; ++i) assert(std::isfinite(env.tick()));
        assert(env.stage() == Envelope::Stage::Idle && env.level() == 0);
    }
}

void polyphony() {
    pcm.fill(20000);
    Block output{};
    for (const unsigned capacity : {1u, 4u, 8u}) {
        PolyphonicPlayer player(capacity);
        player.bind(sampleView());
        auto p = sustained();
        player.parameters(p);
        for (unsigned i = 0; i < capacity; ++i) player.note(256 + i, 60, 127);
        assert(player.count() == capacity);
        player.render(output.data(), 256);
        assert(output.back() >= 15999 && output.back() <= 16001);
        if (capacity > 1) player.off(257); // Released voice wins over an older held voice.
        player.note(512, 60, 127, 0, false, 1);
        assert(player.count() == capacity && player.steals() == 1);
        player.off(capacity > 1 ? 257 : 256);
        player.render(output.data(), 256);
        assert(player.count() == capacity);
        player.note(512, 60, 127);
        player.render(output.data(), 256);
        assert(player.count() == capacity && player.steals() == 1);
        player.stop();
        player.render(output.data(), 256);
        assert(!player.active() && output[0] && !output.back());
    }
    PolyphonicPlayer chord(4);
    chord.bind(sampleView());
    chord.parameters(sustained());
    for (unsigned i = 0; i < 4; ++i) chord.note(256 + i, 60, 127);
    chord.render(output.data(), 256);
    for (unsigned i = 0; i < 4; ++i) chord.note(512 + i, 61, 127);
    for (unsigned i = 0; i < 4; ++i) chord.off(256 + i);
    chord.render(output.data(), 256);
    assert(chord.count() == 4 && chord.steals() == 4);
}

void boundaries() {
    const int16_t tiny[]{5000, -7000, 15000};
    View view{tiny, 3, 96000};
    Block block{};
    PolyphonicPlayer player(1);
    for (unsigned size : {1u, 2u, 3u}) {
        view.frames = size;
        for (bool reverse : {false, true}) {
            for (auto mode : {LoopMode::Forward, LoopMode::PingPong, LoopMode::Off}) {
                player.bind(view);
                auto p = sustained();
                p.root = 0;
                p.reverse = reverse;
                p.loop = mode;
                p.cubic = true;
                p.crossfade = 127;
                player.parameters(p);
                player.note(300, 127, 125, 8191);
                player.render(block.data(), 256);
                assert(player.active() == (mode != LoopMode::Off));
                if (player.active())
                    assert(std::isfinite(player.position()) && player.position() >= 0 && player.position() < size);
                assert(std::any_of(block.begin(), block.end(), [](int16_t x) { return x != 0; }));
                player.stop();
                player.render(block.data(), 256);
            }
        }
    }
    view = {tiny, 3, 48000};
    for (bool reverse : {false, true}) {
        player.bind(view);
        auto p = sustained();
        p.loop = LoopMode::PingPong;
        p.reverse = reverse;
        player.parameters(p);
        player.note(301, 60, 127);
        for (unsigned expected : {1, 2, 1, 0, 1, 2, 1}) {
            player.render(block.data(), 1);
            assert(player.position() == (reverse ? 2 - expected : expected));
        }
    }
    assert(readSample(view, {1, 2}, 999., 0, true) == -7000);
}

int loopJump(bool reverse, unsigned fade) {
    for (unsigned i = 0; i < pcm.size(); ++i) pcm[i] = int16_t(-20000 + i * 9);
    PolyphonicPlayer p(1);
    p.bind(sampleView());
    auto settings = sustained();
    settings.reverse = reverse;
    settings.crossfade = uint8_t(fade);
    p.parameters(settings);
    p.note(1, 60, 127);
    int maximum = 0, prior = 0;
    Block b{};
    for (unsigned n = 0; n < 36; ++n) {
        p.render(b.data(), 256);
        for (unsigned i = 0; i < 256; ++i) {
            if (n > 0) maximum = std::max(maximum, std::abs(b[2*i] - prior));
            prior = b[2*i];
        }
    }
    return maximum;
}

void vintage() {
    LoFiProcessor sk;
    auto p = sustained();
    const int16_t segment[]{10000, -10000, 12, -12, 10000, -10000, 30000, -30000};
    const View view{segment, 8, 48000};
    for (unsigned bits : {4u, 8u, 12u, 16u}) {
        p.bits = uint8_t((bits - 4) * 127 / 12);
        p.rate = p.tone = 0;
        sk.configure(view, p);
        const auto positive = sk.read(view, {0,8}, 0, 0, false);
        assert(positive == -sk.read(view, {0,8}, 1, 0, false));
        assert(std::fmod(positive, float(1u << (16 - bits))) == 0);
        if (bits == 16) assert(positive == 10000);
    }
    p.rate = 127;
    sk.configure(view, p);
    assert(sk.read(view, {0,8}, 6, 0, false) == 10000);
    p.tone = 127;
    p.saturation = true;
    sk.configure(view, p);
    assert(sk.smooth(12000, 0) > 0 && sk.smooth(12000, 0) < 12000);
    p.dither = true;
    p.bits = 0;
    p.rate = 0;
    sk.configure(view, p);
    assert(sk.read(view, {0,8}, 1, 0, false) == sk.read(view, {0,8}, 1, 0, false));
    assert(segment[0] == 10000);
}

void publicationAndMidi() {
    Samples store;
    Router router(store);
    uint32_t generation = 0;
    assert(store.offer(sampleView(), nullptr, &generation) && generation);
    assert(!router.beginBlock());
    const auto epoch = router.status().generation;
    router.command({Action::Stop});
    router.command({Action::Play,0,0,epoch});
    Block b{};
    router.finishBlock(b.data(), 256);
    assert(!router.status().transitioning);
    router.command({Action::Play,0,0,router.status().generation});
    router.finishBlock(b.data(), 256);
    router.panic();
    router.beginBlock();
    router.playRequested();
    assert(!router.pcm() && !router.status().playing);
    const View view{pcm.data(), 1, 48000};
    Waveform wave;
    summarize(view, wave);
    for (const auto& peak : wave.peaks) assert(peak.low == pcm[0] && peak.high == pcm[0]);

    ContextualMidi midi;
    Parameters p;
    unsigned id = 0;
    uint8_t output = 0;
    midi.sync(1, 1, 1);
    assert(!midi.map(0,0,29,127,p,id,output)); // Arm Attack pickup on the high side.
    assert(!midi.map(0,0,29,0,p,id,output));   // Cross at target without a jump.
    assert(midi.map(0,0,29,60,p,id,output) && id == 8 && output == 60);
    assert(!midi.map(0,0,34,42,p,id,output));
    p.vintage = true;
    assert(!midi.map(0,0,34,0,p,id,output));
    assert(!midi.map(0,0,34,70,p,id,output));
    assert(midi.map(0,0,34,80,p,id,output) && id == 13 && output == 80);
    midi.sync(2, 1, 1);
    assert(!midi.map(0,0,34,90,p,id,output));
}

void fixture(const char* folder, const char* name, Parameters config, unsigned count, bool benchmark) {
    PolyphonicPlayer player(count);
    player.bind(sampleView());
    player.parameters(config);
    constexpr uint8_t notes[]{60,64,67,71,48,52,55,59};
    for (unsigned i = 0; i < count; ++i) player.note(i+1, notes[i], 127);
    constexpr unsigned blocks = 10000, fixture_blocks = 320;
    Block output{};
    std::vector<int16_t> audio;
    std::vector<int64_t> times;
    int max = 0;
    uint64_t energy = 0, clips = 0;
    for (unsigned i = 0; i < (benchmark ? blocks : fixture_blocks); ++i) {
        if (i == 240 && !benchmark)
            for (unsigned n = 0; n < count; ++n) player.off(n+1);
        const auto start = Clock::now();
        player.render(output.data(), 256);
        if (benchmark) times.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count());
        else audio.insert(audio.end(), output.begin(), output.end());
        for (const auto s : output) {
            max = std::max(max, std::abs(int(s)));
            energy += uint64_t(int(s) * int(s));
            clips += s == INT16_MIN || s == INT16_MAX;
        }
    }
    if (benchmark) {
        int64_t total = 0;
        for (auto t : times) total += t;
        std::sort(times.begin(), times.end());
        const auto rms = std::sqrt(double(energy) / (blocks * output.size()));
        std::printf("%s voices=%u mean_ns=%lld p99_ns=%lld max_ns=%lld peak=%d rms=%.1f crest=%.2f clips=%llu\n",
                    name, count, (long long)(total/blocks), (long long)times[blocks*99/100],
                    (long long)times.back(), max, rms, max/rms, (unsigned long long)clips);
    } else sample_test::wave(folder, name, audio);
    assert(max && !clips);
}

} // namespace

int main(int argc, char** argv) {
    assert(argc == 2);
    envelopes();
    polyphony();
    boundaries();
    vintage();
    publicationAndMidi();
    for (bool reverse : {false,true}) {
        const int dry = loopJump(reverse, 0), blended = loopJump(reverse, 127);
        std::printf("%s loop jump %d -> %d PCM16\n", reverse ? "reverse" : "forward", dry, blended);
        assert(blended < dry / 4);
    }
    for (unsigned i = 0; i < pcm.size(); ++i) {
        const auto t = i / 48000.;
        pcm[i] = int16_t(13500 * std::sin(t * 261.6256 * kTau) + 3500 * std::sin(t * 1921 * kTau));
    }
    auto p = sustained();
    p.crossfade = 0;
    fixture(argv[1], "loop-no-fade", p, 1, false);
    fixture(argv[1], "classic-no-crossfade", p, 4, true);
    p.crossfade = 30;
    fixture(argv[1], "loop-fade", p, 1, false);
    fixture(argv[1], "four-voices", p, 4, false);
    fixture(argv[1], "eight-voices", p, 8, false);
    fixture(argv[1], "classic-linear", p, 1, true);
    fixture(argv[1], "classic-linear", p, 4, true);
    fixture(argv[1], "classic-linear", p, 8, true);
    p.cubic = true;
    fixture(argv[1], "classic-cubic", p, 4, true);
    fixture(argv[1], "cubic", p, 1, false);
    p.cubic = false;
    p.vintage = true;
    p.tone = 0;
    fixture(argv[1], "sk-rough", p, 1, false);
    p.tone = 110;
    fixture(argv[1], "sk-soft", p, 1, false);
    fixture(argv[1], "sk-soft", p, 4, true);
    p.vintage = false;
    p.loop = LoopMode::Off;
    p.one_shot = true;
    fixture(argv[1], "clean", p, 1, false);
    p.pitch = 127;
    fixture(argv[1], "chromatic", p, 1, false);
    p.pitch = 64;
    p.reverse = true;
    fixture(argv[1], "reverse", p, 1, false);
    Waveform waveform;
    const auto began = Clock::now();
    for (unsigned i = 0; i < 500; ++i) summarize(sampleView(), waveform);
    const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-began).count();
    assert(waveform.peaks[0].high > 0);
    std::printf("DSP state_bytes=%zu waveform_bytes=%zu waveform_4096_mean_ns=%lld\n",
                sizeof(PolyphonicPlayer), sizeof(Waveform), (long long)(elapsed / 500));
    std::puts("PASS G2 DSP, loop boundaries, ownership, waveform, pickup and fixtures");
}
