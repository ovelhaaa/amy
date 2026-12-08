#include "amy_runtime.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>

extern "C" void probe_realtime(bool);

using namespace smk::p4;

namespace {

amy::Runtime runtime;
uint32_t tick = 0;

const sample::Status& block() {
    probe_realtime(true);
    runtime.apply(tick += 5);
    assert(runtime.render());
    probe_realtime(false);
    return runtime.snapshot().sample_engine;
}

void send(sample::Action action) {
    sample::confirmed = runtime.snapshot().sample_engine;
    assert(sample::request(action));
}

void midi(uint8_t status, uint8_t id, uint8_t value) {
    const uint8_t packet[]{uint8_t(status >> 4), status, id, value};
    assert(runtime.usbInput().packet(packet, tick));
}

} // namespace

int main() {
    std::array<int16_t, 8192> pcm;
    std::fill(pcm.begin(), pcm.end(), 16000);
    assert(runtime.begin());
    block();
    const auto patch = runtime.snapshot().patch_id;
    send(sample::Action::Pcm);
    assert(block().engine == sample::Engine::Amy);
    assert(sample::samples.offer({pcm.data(), uint32_t(pcm.size()), 48000}));
    assert(block().sample.frames == pcm.size());
    auto& commands = runtime.commands();
    amy::Command arp_on{amy::CommandType::Arp, uint16_t(arp::Action::Enable), 1,
                        0, commands.nextToken(), tick};
    arp_on.version = arp::kProtocolVersion;
    assert(commands.push(arp_on));
    midi(0x90, 61, 100);
    block();
    assert(runtime.snapshot().arp.config.enabled && runtime.snapshot().active_notes);
    auto chord = runtime.snapshot().harmony;
    chord.chord_on = true;
    chord.chord = 12;
    commands.pad_heartbeat_ms.store(tick);
    amy::Command pad{};
    pad.type = amy::CommandType::PadOn;
    pad.id = 60;
    pad.value = 100;
    pad.timestamp_ms = tick;
    pad.token = commands.nextToken();
    pad.pad_config = harmony::pack(chord);
    assert(commands.push(pad));
    block();
    assert(runtime.snapshot().pads.pads[0].active_token == pad.token);
    send(sample::Action::Pcm);
    assert(block().transitioning);
    assert(block().engine == sample::Engine::Pcm && runtime.snapshot().active_notes == 0);
    assert(!runtime.snapshot().pads.pads[0].active_token);
    // Switching clears Arp-held notes but keeps its settings, including Enable.
    assert(runtime.snapshot().arp.config.enabled);
    arp_on.value = 0;
    arp_on.token = commands.nextToken();
    arp_on.timestamp_ms = tick;
    assert(commands.push(arp_on));
    block();
    midi(0x90, 72, 99);
    midi(0xb0, 64, 127);
    assert(block().ratio > 1.9);
    midi(0x80, 61, 0); // Off from the preceding engine.
    midi(0x80, 72, 0);
    assert(block().playing);
    midi(0xb0, 64, 0);
    for (unsigned i=0; i<8; ++i) block();
    assert(!runtime.snapshot().sample_engine.playing);
    send(sample::Action::Play);
    assert(block().playing && block().ratio == 1);
    send(sample::Action::Stop);
    assert(!block().playing);
    send(sample::Action::Play);
    assert(block().playing);
    runtime.commands().panic();
    assert(!block().playing);
    midi(0x90, 60, 100);
    assert(block().playing);
    runtime.usbInput().commands.panic();
    assert(!block().playing);
    for (unsigned i=0; i<30; ++i) {
        send(sample::Action::Amy);
        assert(block().transitioning);
        assert(block().engine == sample::Engine::Amy && runtime.snapshot().patch_id == patch);
        send(sample::Action::Pcm);
        assert(block().transitioning);
        assert(block().engine == sample::Engine::Pcm);
    }
    runtime.end();
    assert(!sample::samples.pins(pcm.data()));
    std::puts("PASS real Audio Owner AMY/PCM switching, generations, sustain, Panic and retained sample release");
}
