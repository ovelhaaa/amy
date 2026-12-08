#include "engine_router.h"
#include "sample_midi.h"
#include "wave_import.h"

#include <array>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <thread>

using namespace smk::p4::sample;

namespace {

int16_t* allocate(size_t bytes) { return static_cast<int16_t*>(std::malloc(bytes)); }
int16_t* noMemory(size_t) { return nullptr; }
unsigned freed = 0;
void release(const int16_t* pointer) { ++freed; std::free(const_cast<int16_t*>(pointer)); }

void wave(const char* prefix) {
    const char* names[] = {"impulse", "sine", "ramp", "noise", "percussion", "stereo", "odd-order"};
    const unsigned rates[] = {48000, 44100, 22050, 48000, 48000, 44100, 22050};
    const unsigned counts[] = {1, 1, 1, 1, 1, 2, 1};
    for (unsigned i = 0; i < std::size(names); ++i) {
        char path[300];
        std::snprintf(path, sizeof path, "%s/%s.wav", prefix, names[i]);
        auto* file = std::fopen(path, "rb");
        assert(file);
        View sample;
        assert(loadWave(file, sample, 8, allocate, release) == WaveError::TooLarge);
        assert(loadWave(file, sample, 2880000, noMemory, release) == WaveError::NoMemory);
        assert(loadWave(file, sample, 2880000, allocate, release) == WaveError::None);
        assert(sample && sample.rate == rates[i] && sample.channels == counts[i] && sample.frames == 1024);
        if (i == 0) {
            assert(sample.pcm[0] == 0 && sample.pcm[128] == 30000);
            Player impulse;
            impulse.bind(sample);
            impulse.note(1, 60, 127);
            int16_t output[512]{};
            impulse.render(output, 256);
            assert(output[254] == 0 && output[256] > 0 &&
                   output[256] == output[257] && output[258] == 0);
        }
        if (i == 5) {
            assert(sample.pcm[0] == 12000 && sample.pcm[1] == -6000);
            assert(sample.peak == 12000);
        }
        release(sample.pcm);
        std::fclose(file);
    }
    for (const char* name : {"truncated", "wrong-align", "empty", "wrong-format", "bad-size"}) {
        char path[300];
        std::snprintf(path, sizeof path, "%s/%s.wav", prefix, name);
        auto* file = std::fopen(path, "rb");
        assert(file);
        View sample;
        assert(loadWave(file, sample, 2880000, allocate, release) != WaveError::None);
        assert(!sample);
        std::fclose(file);
    }
}

void player() {
    std::array<int16_t, 2048> samples{};
    for (unsigned i=0; i<1024; ++i) {
        samples[2*i] = int16_t(3200 + i * 20);
        samples[2*i+1] = int16_t(-int(i * 10));
    }
    View v{samples.data(), 1024, 48000, 0, 2};
    Player p;
    p.bind(v);
    Parameters settings;
    settings.gain = 127;
    settings.release = 0;
    p.parameters(settings);
    std::array<int16_t, 512> block{}, duplicate{};
    p.note(1, 60, 127);
    assert(p.ratio() == 1);
    p.render(block.data(), 256);
    assert(block[0] == 0 && block[200] == 4160 && block[201] == -800);
    p.clear();
    p.note(1, 60, 127);
    p.render(duplicate.data(), 256);
    assert(block == duplicate);
    p.off(2);
    assert(p.active());
    p.off(1);
    p.render(block.data(), 256);
    assert(!p.active() && block[510] == 0);
    for (uint8_t note : {48, 67, 72}) {
        p.note(1, note, 127);
        assert(std::abs(p.ratio() - std::exp2((int(note) - 60) / 12.0)) < 1e-6);
        p.bendTo(1, 4096);
        assert(std::abs(p.ratio() - std::exp2((int(note) - 59) / 12.0)) < 1e-6);
        p.clear();
    }
    v.rate = 22050;
    p.bind(v);
    p.note(1, 60, 90);
    assert(p.ratio() == 22050. / 48000.);
    p.render(block.data(), 256);
    assert(std::isfinite(p.position()));
    const auto expected = int16_t((3200.f + 20.f * 120 * 22050 / 48000) * 0.8f * 90 / 127 * 100 / 127);
    assert(std::abs(block[240] - expected) <= 1);
    p.stop();
    p.render(block.data(), 256);
    assert(block[0] && block[128] == 0);
    settings.reverse = true;
    settings.one_shot = true;
    settings.start = 32;
    settings.end = 96;
    settings.pan = 127;
    p.parameters(settings);
    p.note(7, 60, 58);
    const auto pos = p.position();
    p.off(7);
    p.render(block.data(), 256);
    assert(p.active() && p.position() < pos && block[200] == 0 && block[201] < 0);
    for (unsigned i=0; i<12; ++i) p.render(block.data(), 256);
    assert(!p.active() && block[0] == 0);
}

void routing() {
    Samples bank;
    Router router(bank);
    std::array<int16_t, 512> pcm;
    pcm.fill(1000);
    router.command({Action::Pcm,0,0,1});
    assert(router.status().requested == Engine::Amy && router.status().rejected == 1);
    auto* data = allocate(2048);
    std::fill_n(data, 1024, int16_t(1200));
    assert(bank.offer({data,1024,48000},release));
    assert(!router.beginBlock() && bank.pins(data));
    const auto generation = router.status().generation;
    router.command({Action::Play,0,0,generation});
    router.finishBlock(pcm.data(), 256);
    assert(router.status().transitioning && pcm.back() == 0);
    assert(router.beginBlock() && router.pcm());
    router.playRequested();
    router.render(pcm.data(), 256);
    router.finishBlock(pcm.data(), 256);
    assert(router.status().playing && pcm.front() == 0 && pcm.back() != 0);
    router.command({Action::Root,0,100,generation});
    assert(router.status().parameters.root == 60);
    router.note(1, 72, 100, 0);
    router.note(2, 60, 100, 0);
    router.note(1, 72, 0, 0);
    assert(router.status().note_identity == 2);
    const auto before = freed;
    assert(bank.offer({}));
    assert(bank.pins(data) && freed == before);
    router.beginBlock();
    assert(!bank.pins(data) && freed == before);
    bank.reap();
    assert(freed == before + 1);
    router.render(pcm.data(), 256);
    router.finishBlock(pcm.data(), 256);
    assert(router.beginBlock() && !router.pcm());
    router.panic();

    Pipe<Command, 4> mailbox;
    for (unsigned i=0;i<3;++i) assert(mailbox.push({Action::Knob,0,uint8_t(i)}));
    assert(!mailbox.push({Action::Stop}));
    for (unsigned i=0;i<3;++i) {
        Command item{};
        assert(mailbox.pop(item) && item.value == i);
    }
    Command empty{};
    assert(!mailbox.pop(empty));
    for (unsigned i = 0; i < 16; ++i) assert(request(Action::Knob));
    assert(!request(Action::Knob));
    assert(request(Action::Stop) && stop_requested.exchange(false));
    for (unsigned i = 0; i < 16; ++i) assert(commands.pop(empty));
}

void concurrentOwnership() {
    Samples bank;
    std::atomic<bool> done{false};
    const unsigned before = freed;
    std::thread audio([&] {
        View current;
        while (!done.load(std::memory_order_acquire)) {
            bank.acquire(current);
            if (current) {
                const auto marker = current.pcm[0];
                for (unsigned i = 0; i < current.frames; ++i) assert(current.pcm[i] == marker);
            }
            std::this_thread::yield();
        }
        bank.acquire(current);
        bank.returnActive();
    });
    for (int16_t i = 0; i < 500; ++i) {
        auto* pcm = allocate(64);
        assert(pcm);
        std::fill_n(pcm, 32, i);
        while (!bank.offer({pcm,32,48000}, release)) {
            bank.reap();
            std::this_thread::yield();
        }
        bank.reap();
    }
    done.store(true, std::memory_order_release);
    audio.join();
    bank.reap();
    assert(freed == before + 500 && bank.references() == 0);
}

void midi() {
    ContextualMidi m;
    Parameters p;
    unsigned id{};
    uint8_t output{};
    m.sync(1,1,1);
    assert(!m.map(0,0,29,64,p,id,output));
    assert(!m.map(0,1,27,64,p,id,output));
    assert(!m.map(0,0,27,20,p,id,output));
    assert(!m.map(0,0,27,90,p,id,output));
    assert(m.map(0,0,27,93,p,id,output) && id == 6 && output == 93);
    m.sync(2,1,1);
    assert(!m.map(0,0,27,100,p,id,output));
    m.sync(2,2,2);
    assert(!m.map(0,0,27,40,p,id,output));
}

} // namespace

int main(int argc, char** argv) {
    assert(argc == 2);
    wave(argv[1]);
    player();
    routing();
    concurrentOwnership();
    midi();
    std::array<int16_t, 4096> pcm{};
    std::array<int16_t, 512> output{};
    for (unsigned i=0; i<pcm.size(); ++i) pcm[i] = int16_t(int(i%1024)*30-15000);
    Player bench;
    bench.bind({pcm.data(), 4096, 44100});
    using Clock = std::chrono::steady_clock;
    int64_t total = 0, peak = 0;
    for (unsigned i=0; i<10000; ++i) {
        bench.note(1, 64, 100);
        const auto start = Clock::now();
        bench.render(output.data(), 256);
        const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count();
        total += ns;
        peak = std::max<int64_t>(peak, ns);
    }
    assert(output.back() != 0);
    std::printf("PASS G1 RIFF, PCM, router, retention, bounded mailbox and MIDI pickup. Host PCM block mean=%lld ns peak=%lld ns\n",
                static_cast<long long>(total/10000), static_cast<long long>(peak));
}
