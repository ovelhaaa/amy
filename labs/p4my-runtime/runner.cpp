#include "offline.h"
#include "offline_internal.h"
#include "factory_edit_capabilities.h"
#include "user_presets_v2.h"
#include <array>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
using namespace smk::p4;
using Record = std::array<uint8_t, edit::kV2RecordBytes>;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void check(P4myStatus status) {
    if (status != P4MY_OK) throw std::runtime_error("offline API status " + std::to_string(status));
}

void inventory() {
    std::cout << "{\"profile\":[";
    for (int i = P4MY_SAMPLE_RATE; i <= P4MY_ROM_COMPATIBILITY; ++i)
        std::cout << (i ? "," : "") << p4my_profile(P4myProfileField(i));
    std::cout << "],\"patches\":[";
    for (unsigned i = 0; i < amy::kPatchCount; ++i) {
        const auto& p = amy::kPatches[i];
        std::cout << (i ? "," : "") << "{\"id\":" << p.id << ",\"family\":" << unsigned(p.family)
                  << ",\"oscillators\":" << unsigned(p.oscillators)
                  << ",\"editMask\":\"" << edit::kFactoryPatchCapabilities[p.id] << "\"}";
    }
    const auto& fx = p4my_lab::snapshot().fx.config;
    std::cout << "],\"fxDefaults\":[" << unsigned(fx.chorus_mode) << ',' << fx.chorus_depth << ','
              << fx.delay_time_ms << ',' << fx.delay_feedback << ',' << fx.delay_mix << ','
              << fx.reverb_size << ',' << fx.reverb_mix << ',' << fx.master_tone << ','
              << fx.eq_low_db << ',' << fx.eq_mid_db << ',' << fx.eq_high_db << ','
              << fx.bypass_all << ',' << unsigned(fx.delay_mode) << ','
              << unsigned(fx.delay_division) << "],\"runtime\":{";
    const auto& c = amy_global.config;
    std::cout << "\"maxOscillators\":" << c.max_oscs << ",\"maxSynths\":" << unsigned(c.max_synths)
              << ",\"maxVoices\":" << unsigned(c.max_voices) << ",\"ksOscillators\":" << unsigned(c.ks_oscs)
              << ",\"memoryPatches\":" << unsigned(c.max_memory_patches)
              << ",\"sequencerTags\":" << unsigned(c.max_sequencer_tags)
              << ",\"deltaReserve\":" << amy::kDeltaReserve
              << ",\"allocatedBuses\":" << AMY_NUM_BUSES
              << ",\"startupBleep\":" << unsigned(c.features.startup_bleep)
              << ",\"defaultSynths\":" << unsigned(c.features.default_synths)
              << ",\"partials\":" << unsigned(c.features.partials)
              << ",\"custom\":" << unsigned(c.features.custom)
              << ",\"chorus\":" << unsigned(c.features.chorus)
              << ",\"echo\":" << unsigned(c.features.echo)
              << ",\"reverb\":" << unsigned(c.features.reverb)
              << ",\"multicore\":" << unsigned(c.platform.multicore)
              << ",\"multithread\":" << unsigned(c.platform.multithread)
              << "}}\n";
}

void trace(std::ostream& out) {
    const auto& s = p4my_lab::snapshot();
    out << '[' << s.patch_id << ',' << s.active_notes << ',' << s.sustain_active << ','
        << s.generation << ',' << s.patch_changes << ',' << s.polyphony_rejected << ','
        << s.fx.revision << ',' << unsigned(s.fx.applied.chorus_mode) << ','
        << s.edit.revision << ",\"" << s.edit.available << "\",\"" << s.edit.mask << "\"";
    for (auto parameter : {edit::Cutoff, edit::Param(edit::OpRatio0 + 1)}) {
        const auto value = p4my_effective(parameter);
        if (std::isfinite(value)) out << ',' << std::setprecision(9) << value;
        else out << ",null";
    }
    out << "]\n";
}

void event(const std::string& op, int a, int b, int c, float value) {
    if (op == "load") check(p4my_load(a));
    else if (op == "on") check(p4my_note_on(a, b, c));
    else if (op == "off") check(p4my_note_off(a, b));
    else if (op == "sustain") check(p4my_sustain(a, b));
    else if (op == "bend") check(p4my_bend(a, b));
    else if (op == "panic") check(p4my_panic());
    else if (op == "edit") check(p4my_override(a, value));
    else if (op == "chorus") check(p4my_chorus(a));
    else require(false, "unknown event");
}

void render(const char* input, const char* audio, const char* state) {
    std::ifstream events(input);
    std::ofstream pcm(audio, std::ios::binary);
    std::ofstream states(state);
    unsigned blocks = 0, next = 0;
    require(events && pcm && states && bool(events >> blocks) && blocks > 0 && blocks <= 10000,
            "invalid input, output, or block count");
    if (events >> next) require(next < blocks, "event outside fixture");
    for (unsigned block = 0; block < blocks; ++block) {
        while (events && next == block) {
            int a, b, c;
            float value;
            std::string op;
            require(bool(events >> op >> a >> b >> c >> value), "invalid event arguments");
            event(op, a, b, c, value);
            if (events >> next) require(next >= block && next < blocks, "event out of order or bounds");
        }
        check(p4my_render());
        char bytes[amy::kBlockFrames * AMY_NCHANS * 2];
        for (unsigned i = 0; i < sizeof(bytes) / 2; ++i) {
            const auto sample = uint16_t(p4my_sample(i));
            bytes[i * 2] = char(sample & 255);
            bytes[i * 2 + 1] = char(sample >> 8);
        }
        pcm.write(bytes, sizeof(bytes));
        trace(states);
    }
    require(events.eof() && pcm && states, "render I/O error");
}

edit::Preset preset(unsigned patch) {
    require(patch == 4 || patch == 135, "codec fixture expects patch 4 or 135");
    check(p4my_load(patch));
    const auto& state = p4my_lab::snapshot().edit;
    require(state.available == edit::kFactoryPatchCapabilities[patch], "materialized capabilities drifted");
    edit::Preset p;
    p.patch = uint16_t(patch);
    p.sequence = 1;
    p.family = state.family;
    std::strcpy(p.name, patch == 4 ? "E2 Juno" : "E2 FM");
    if (patch == 4) {
        p.mask = edit::bit(edit::Cutoff) | edit::bit(edit::Resonance);
        p.values[edit::Cutoff] = 500.125f;
        p.values[edit::Resonance] = 1.25f;
    } else {
        // 26 fields exercise the codec's packed mode, including float, centesimal
        // level and 1/16 ms envelope values. Use actual materialized capabilities.
        for (unsigned id = edit::OpLevel0; id <= edit::OpVel5 && edit::maskPopcount(p.mask) < 26; ++id) {
            if (!(state.available & edit::bit(id))) continue;
            p.mask |= edit::bit(id);
            p.values[id] = edit::continuousDomain(id).minimum;
        }
        require(edit::maskPopcount(p.mask) == 26, "FM packed fixture needs 26 available parameters");
        p.values[edit::OpLevel0] = 57.124f;
        p.values[edit::OpRatio0] = 2.125f;
        p.values[edit::OpAttack0] = 3.138f;
    }
    require((p.mask & ~state.available) == 0, "codec fixture uses unavailable parameters");
    return p;
}

void codec(const std::string& op, unsigned patch, const char* path) {
    const auto expected = preset(patch);
    Record bytes{};
    if (op == "encode") {
        require(edit::encodeV2(expected, bytes.data()), "V2 encode failed");
        std::ofstream out(path, std::ios::binary);
        require(bool(out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size())), "V2 output failed");
        return;
    }
    std::ifstream in(path, std::ios::binary);
    require(bool(in.read(reinterpret_cast<char*>(bytes.data()), bytes.size())) && in.peek() == EOF,
            "invalid V2 record size");
    edit::Preset decoded;
    require(edit::decodeV2(bytes.data(), bytes.size(), decoded), "V2 decode failed");
    require(decoded.patch == expected.patch && decoded.sequence == expected.sequence &&
            decoded.family == expected.family && decoded.mask == expected.mask &&
            !std::strcmp(decoded.name, expected.name), "V2 identity changed");
    for (unsigned id = 0; id < edit::Count; ++id) {
        if (!(decoded.mask & edit::bit(id))) continue;
        float value = expected.values[id];
        if (patch == 135 && id == edit::OpLevel0) value = 57.12f;
        if (patch == 135 && id == edit::OpAttack0) value = 3.125f;
        require(decoded.values[id] == value, "unexpected V2 value or quantization");
    }
    require(edit::get32(bytes.data() + 152) == edit::kRomCompatibility &&
            edit::get32(bytes.data() + 156) == edit::crc(bytes.data(), 156), "wrong ROM or CRC");
    Record reencoded{};
    require(edit::encodeV2(decoded, reencoded.data()) && reencoded == bytes, "V2 canonical bytes changed");
    auto damaged = bytes;
    damaged[54] ^= 1;
    require(!edit::decodeV2(damaged.data(), damaged.size(), decoded), "bad CRC accepted");
    damaged = bytes;
    damaged[152] ^= 1;
    edit::put32(damaged.data() + 156, edit::crc(damaged.data(), 156));
    require(!edit::decodeV2(damaged.data(), damaged.size(), decoded), "wrong ROM with valid CRC accepted");
    require(!edit::decodeV2(bytes.data(), bytes.size() - 1, decoded), "truncated V2 accepted");
    // Confirm that the values decoded from the other target reach the real editor.
    for (auto parameter : {edit::Cutoff, edit::OpLevel0, edit::OpRatio0}) {
        if (!(decoded.mask & edit::bit(parameter))) continue;
        check(p4my_override(parameter, decoded.values[parameter]));
        require(p4my_effective(parameter) == decoded.values[parameter], "codec value was not applied");
    }
}

void lifecycle() {
    require(p4my_begin() == P4MY_BAD_STATE, "duplicate begin");
    require(p4my_patch(10000, P4MY_PATCH_ID) == -1, "invalid patch index accepted");
    require(p4my_load(65536 + 4) == P4MY_UNSUPPORTED, "narrowed patch ID");
    require(p4my_load(6) == P4MY_UNSUPPORTED, "excluded patch accepted");
    require(p4my_note_on(16, 60, 100) == P4MY_BAD_ARGUMENT, "invalid channel");
    require(p4my_note_off(0, 128) == P4MY_BAD_ARGUMENT, "invalid pitch");
    require(p4my_sustain(0, 2) == P4MY_BAD_ARGUMENT, "invalid sustain");
    require(p4my_bend(0, -8193) == P4MY_BAD_ARGUMENT, "invalid bend");
    require(p4my_sample(0) == INT32_MIN, "stale PCM");
    check(p4my_load(4));
    require(p4my_override(edit::OpLevel0, 45) == P4MY_UNSUPPORTED, "unavailable edit accepted");
    require(p4my_override(edit::Cutoff, NAN) == P4MY_BAD_ARGUMENT, "NaN accepted");
    check(p4my_note_on(0, 60, 100));
    check(p4my_render());
    require(p4my_lab::snapshot().active_notes == 1, "note did not activate");
    check(p4my_note_on(0, 60, 0));
    check(p4my_render());
    require(p4my_lab::snapshot().active_notes == 0, "velocity zero did not release");
    for (unsigned i = 0; i < amy::kUsbCommandCapacity; ++i) check(p4my_note_on(0, 60, 100));
    require(p4my_note_off(0, 60) == P4MY_QUEUE_FULL, "overflow release status");
    check(p4my_render());
    require(p4my_lab::snapshot().active_notes == 0, "overflow left active notes");
    check(p4my_end());
    require(p4my_render() == P4MY_BAD_STATE && p4my_end() == P4MY_BAD_STATE, "closed lifecycle accepted");
    check(p4my_begin());
    check(p4my_render());
    require(p4my_lab::snapshot().active_notes == 0, "restart retained notes");
}
}

int main(int argc, char** argv) {
    try {
        require(argc >= 2, "usage: inventory | lifecycle | render EVENTS PCM TRACE | encode/decode PATCH RECORD");
        check(p4my_begin());
        const std::string op = argv[1];
        if (op == "inventory" && argc == 2) inventory();
        else if (op == "lifecycle" && argc == 2) lifecycle();
        else if (op == "render" && argc == 5) render(argv[2], argv[3], argv[4]);
        else if ((op == "encode" || op == "decode") && argc == 4) codec(op, std::stoul(argv[2]), argv[3]);
        else require(false, "invalid runner arguments");
        check(p4my_end());
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
