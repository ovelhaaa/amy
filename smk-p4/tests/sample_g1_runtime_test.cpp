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

void send(sample::Action action, uint8_t value = 0, uint8_t id = 0) {
    sample::confirmed = runtime.snapshot().sample_engine;
    assert(sample::request(action, value, id));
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
#ifdef CONFIG_SMKP4_SAMPLE_G2
    for (unsigned i=0; i<16; ++i) block();
#else
    for (unsigned i=0; i<8; ++i) block();
#endif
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
#ifdef CONFIG_SMKP4_SAMPLE_G2
    midi(0x90, 60, 100);
    midi(0x90, 64, 100);
    midi(0x90, 67, 100);
    midi(0x90, 71, 100);
    assert(block().active_voices == 4);
    send(sample::Action::Vintage, 1);
    assert(block().parameters.vintage && block().active_voices == 4);
    send(sample::Action::Loop, 1);
    assert(block().parameters.loop == sample::LoopMode::Forward && block().active_voices == 4);
    midi(0xe0, 127, 127);
    assert(block().ratio > 2.0);
    commands.pad_heartbeat_ms.store(tick);
    pad.token = commands.nextToken();
    pad.timestamp_ms = tick;
    assert(commands.push(pad));
    assert(block().steals >= 3 && runtime.snapshot().pads.pads[0].active_token == pad.token);
    assert(sample::samples.offer({pcm.data(), uint32_t(pcm.size() / 2), 44100}));
    assert(!block().playing && runtime.snapshot().sample_engine.sample.rate == 44100);
    assert(!runtime.snapshot().active_notes && !runtime.snapshot().pads.pads[0].active_token);
    runtime.commands().panic();
    assert(!block().playing);
    send(sample::Action::Play);
    midi(0x90, 62, 100);
    send(sample::Action::Stop);
    assert(!block().playing && runtime.snapshot().active_notes == 0);
    send(sample::Action::Play);
    assert(block().playing);
    arp_on.value = 1;
    arp_on.token = commands.nextToken();
    arp_on.timestamp_ms = tick;
    assert(commands.push(arp_on));
    midi(0x90, 65, 100);
    bool heard_arp = false;
    for (unsigned i = 0; i < 32; ++i)
        heard_arp |= block().midi_note == 65;
    assert(runtime.snapshot().arp.config.enabled && heard_arp);
    runtime.commands().panic();
    assert(!block().playing);
#endif
    for (unsigned i=0; i<30; ++i) {
        send(sample::Action::Amy);
        assert(block().transitioning);
        assert(block().engine == sample::Engine::Amy && runtime.snapshot().patch_id == patch);
        send(sample::Action::Pcm);
        assert(block().transitioning);
        assert(block().engine == sample::Engine::Pcm);
    }
#ifdef CONFIG_SMKP4_GRANULAR_G3
    // Exercise mode changes while a sample and musical ownership are live.
    arp_on.value = 0;
    arp_on.token = commands.nextToken();
    arp_on.timestamp_ms = tick;
    assert(commands.push(arp_on));
    block();
    midi(0x90, 60, 100);
    assert(block().active_voices == 1);
    send(sample::Action::Granular);
    assert(block().transitioning);
    assert(block().engine == sample::Engine::Granular && runtime.snapshot().active_notes == 0);
    assert(block().sample.pcm == nullptr && sample::samples.pins(pcm.data()));
    for (uint8_t pitch : {60, 64, 67, 71}) midi(0x90, pitch, 100);
    assert(block().active_voices == 4 && block().grains > 0);
    midi(0x90, 74, 100);
    assert(block().active_voices == 4 && runtime.snapshot().active_notes == 4);
    send(sample::Action::GrainFreeze, 1);
    const auto frozen_position = block().position;
    assert(block().frozen && block().position == frozen_position);
    midi(0xb0, 64, 127);
    midi(0x80, 60, 0);
    assert(block().active_voices == 4);
    midi(0xb0, 64, 0);
    block();
    assert(runtime.snapshot().active_notes == 3);
    midi(0x90, 76, 100);
    assert(block().active_voices == 4 && runtime.snapshot().active_notes == 4);
    midi(0x80, 60, 0);
    assert(block().active_voices == 4 && runtime.snapshot().active_notes == 4);
    assert(sample::samples.offer({pcm.data(), uint32_t(pcm.size()), 32000}));
    assert(!block().playing && block().grains == 0 && runtime.snapshot().active_notes == 0);
    midi(0x90, 66, 100);
    assert(block().playing);
    runtime.usbInput().commands.panic();
    assert(!block().playing && block().grains == 0);
    send(sample::Action::GrainHold, 1);
    assert(block().grain_holding);
    midi(0x90, 60, 100);
    midi(0xb0, 64, 127);
    midi(0x80, 60, 0);
    block();
    assert(runtime.snapshot().active_notes == 1);
    midi(0xb0, 64, 0);
    assert(!block().grain_sustain && runtime.snapshot().active_notes == 1);
    send(sample::Action::GrainHold, 0);
    assert(!block().grain_holding && runtime.snapshot().active_notes == 0);
    send(sample::Action::GrainHold, 1);
    midi(0x90, 62, 100);
    midi(0xb0, 64, 127);
    midi(0x80, 62, 0);
    assert(block().grain_sustain && runtime.snapshot().active_notes == 1);
    send(sample::Action::GrainHold, 0);
    assert(!block().grain_holding && runtime.snapshot().active_notes == 1);
    midi(0xb0, 64, 0);
    block();
    assert(runtime.snapshot().active_notes == 0);
    send(sample::Action::GrainKnob, 45, 13);
    assert(block().grain_controls[13] == 45);
    send(sample::Action::GrainReverse);
    assert(block().grain_controls[13] == 127);
    send(sample::Action::GrainReverse);
    assert(block().grain_controls[13] == 45);
    send(sample::Action::GrainHold, 1);
    assert(block().grain_holding);
    for (unsigned i = 0; i < 16; ++i) send(sample::Action::GrainHold, 1);
    assert(!sample::request(sample::Action::GrainHold, 1));
    runtime.commands().panic();
    assert(!block().grain_holding && !block().playing && block().grains == 0);
    midi(0x90, 67, 100);
    assert(block().playing);
    send(sample::Action::Amy);
    assert(block().transitioning);
    assert(block().engine == sample::Engine::Amy && runtime.snapshot().active_notes == 0);
    midi(0x90, 60, 100);
    assert(block().engine == sample::Engine::Amy && runtime.snapshot().active_notes == 1);
    send(sample::Action::Granular);
    assert(block().transitioning);
    assert(block().engine == sample::Engine::Granular && !block().playing);
    // This host has no recording worker; returned slots remain occupied until reaped.
    assert(!sample::samples.offer({}));
    assert(block().engine == sample::Engine::Granular);
    sample::samples.reap();
    assert(sample::samples.offer({}));
    assert(block().transitioning);
    assert(block().engine == sample::Engine::Amy && !sample::samples.pins(pcm.data()));
    std::puts("PASS Audio Owner PCM/GRANULAR/AMY, Freeze, allocation probe, retrigger, sustain, sample retirement and USB recovery");
#endif
    runtime.end();
    assert(!sample::samples.pins(pcm.data()));
    std::puts("PASS real Audio Owner AMY/PCM switching, generations, sustain, Panic and retained sample release");
}
