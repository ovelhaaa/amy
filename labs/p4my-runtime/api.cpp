#include "api.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

#include "amy_runtime.h"
#include "build_info.h"
#include "factory_edit_capabilities.h"
#include "user_presets_v2.h"

extern "C" {
#include "amy.h"
}

namespace {
namespace p4 = smk::p4;
namespace engine = p4::amy;
namespace edit = p4::edit;
namespace fx = p4::fx;

engine::Runtime runtime;
bool started = false;
uint64_t frames = 0;
constexpr unsigned samples_per_block = engine::kBlockFrames * 2;

uint32_t now_ms() { return uint32_t(frames * 1000 / engine::kSampleRateHz); }
bool ready() {
    return started && runtime.snapshot().ready && runtime.snapshot().patch_state == engine::PatchState::Ready;
}

int patch_index(uint32_t id) {
    return id <= UINT16_MAX ? engine::patchIndex(uint16_t(id)) : -1;
}

bool exposed(P4myParam p) {
    return p == P4MY_CUTOFF || p == P4MY_OP_LEVEL_1 || p == P4MY_OP_RATIO_1;
}

static_assert(unsigned(P4MY_CUTOFF) == edit::Cutoff &&
              unsigned(P4MY_OP_LEVEL_1) == edit::OpLevel0 + 1 &&
              unsigned(P4MY_OP_RATIO_1) == edit::OpRatio0 + 1);

edit::Preset probe(uint32_t family) {
    edit::Preset preset;
    preset.sequence = 1;
    preset.family = uint8_t(family);
    preset.patch = family == 1 ? 0 : 128;
    std::strcpy(preset.name, family == 1 ? "E2.1 Juno" : "E2.1 FM");
    if (family == 1) {
        preset.mask = edit::bit(edit::Cutoff) | edit::bit(edit::Resonance);
        preset.values[edit::Cutoff] = 500.125f;
        preset.values[edit::Resonance] = 0.9375f;
    } else {
        auto set = [&](unsigned p, float value) {
            preset.mask |= edit::bit(p);
            preset.values[p] = value;
        };
        // 27 fields exercise the dense V2 path. Times and levels deliberately
        // land between quantization steps. Ratios remain full precision.
        for (unsigned op = 0; op < 6; ++op) {
            set(edit::OpLevel0 + op, 45.123f);
            set(edit::OpRatio0 + op, 2.125f);
            set(edit::OpAttack0 + op, 13.101f);
            set(edit::OpDecay0 + op, 20.0f);
        }
        set(edit::Depth, 0.375f);
        set(edit::PatchLevel, 60.0f);
        set(edit::FmAlgorithm, 18.0f);
    }
    return preset;
}
} // namespace

extern "C" {
P4myStatus p4my_begin() {
    if (started) return P4MY_STATE;
    frames = 0;
    started = runtime.begin();
    return started ? P4MY_OK : P4MY_ENGINE;
}

P4myStatus p4my_end() {
    if (!started) return P4MY_STATE;
    runtime.end();
    started = false;
    return P4MY_OK;
}

uint32_t p4my_profile(P4myProfile key) {
    switch (key) {
    case P4MY_RATE: return engine::kSampleRateHz;
    case P4MY_FRAMES: return engine::kBlockFrames;
    case P4MY_CHANNELS: return 2;
    case P4MY_VOICES: return engine::kVoices;
    case P4MY_OSCS_PER_VOICE: return engine::kOscillatorsPerVoice;
    case P4MY_PATCH_COUNT: return engine::kPatchCount;
    case P4MY_ROM_COMPAT: return edit::kRomCompatibility;
    case P4MY_PARAM_COUNT: return edit::Count;
    case P4MY_V2_BYTES: return edit::kV2RecordBytes;
    case P4MY_ROM_COUNT: return std::size(p4::library::kFactory);
    }
    return 0;
}

int32_t p4my_patch_id(uint32_t index) {
    return index < engine::kPatchCount ? engine::kPatches[index].id : -1;
}

const char* p4my_patch_name(uint32_t id) {
    const auto index = patch_index(id);
    return index < 0 ? nullptr : engine::kPatches[index].name;
}

int32_t p4my_patch_family(uint32_t id) {
    const auto index = patch_index(id);
    return index < 0 ? -1 : int32_t(engine::kPatches[index].family);
}

int32_t p4my_patch_editable(uint32_t id, uint32_t parameter) {
    if (patch_index(id) < 0 || parameter >= edit::Count) return -1;
    return bool(edit::factoryPatchCapabilities(uint16_t(id)) & edit::bit(parameter));
}

int32_t p4my_state(P4myState key) {
    if (!started) return -1;
    const auto& state = runtime.snapshot();
    switch (key) {
    case P4MY_ID: return state.patch_id;
    case P4MY_FAMILY: return state.edit.family;
    case P4MY_PATCH_STATE: return int32_t(state.patch_state);
    case P4MY_ACTIVE: return state.active_notes;
    case P4MY_SUSTAIN: return state.sustain_active;
    case P4MY_EDIT_REVISION: return state.edit.revision;
    case P4MY_FX_REVISION: return state.fx.revision;
    case P4MY_CLIPPED: return std::min(state.clipped, uint32_t(INT32_MAX));
    case P4MY_OOM: return std::min(state.oom_count, uint32_t(INT32_MAX));
    case P4MY_GENERATION: return state.generation;
    }
    return -1;
}

P4myStatus p4my_load(uint32_t id) {
    if (!started) return P4MY_STATE;
    if (patch_index(id) < 0) return P4MY_UNAVAILABLE;
    engine::Command command{};
    command.type = engine::CommandType::Patch;
    command.id = uint16_t(id);
    command.timestamp_ms = now_ms();
    command.preserve_mask = p4::perf_lock::kDefaultLockMask;
    if (!runtime.commands().push(command)) return P4MY_CAPACITY;
    runtime.apply(now_ms());
    runtime.loadPendingPatch();
    if (!ready() || runtime.snapshot().patch_id != id) return P4MY_ENGINE;
    return P4MY_OK;
}

P4myStatus p4my_event(P4myEvent kind, int32_t channel, int32_t note, int32_t value) {
    if (!ready()) return P4MY_STATE;
    if (channel < 0 || channel > 15 || note < 0 || note > 127) return P4MY_ARGUMENT;
    auto& queue = runtime.usbInput().commands;
    engine::Command command{};
    command.channel = uint8_t(channel);
    command.timestamp_ms = now_ms();
    switch (kind) {
    case P4MY_ON:
        if (value < 0 || value > 127) return P4MY_ARGUMENT;
        command.type = value ? engine::CommandType::NoteOn : engine::CommandType::NoteOff;
        command.id = uint16_t(note);
        command.value = uint8_t(value);
        break;
    case P4MY_OFF:
        command.type = engine::CommandType::NoteOff;
        command.id = uint16_t(note);
        break;
    case P4MY_PEDAL:
        if (value != 0 && value != 1) return P4MY_ARGUMENT;
        command.type = engine::CommandType::Control;
        command.id = 64;
        command.value = value ? 127 : 0;
        break;
    case P4MY_ALL_OFF:
    case P4MY_SOUND_OFF:
    case P4MY_MOD:
        if (value < 0 || value > 127) return P4MY_ARGUMENT;
        command.type = engine::CommandType::Control;
        command.id = kind == P4MY_ALL_OFF ? 123 : kind == P4MY_SOUND_OFF ? 120 : 1;
        command.value = uint8_t(value);
        break;
    case P4MY_BEND:
        if (value < -8192 || value > 8191) return P4MY_ARGUMENT;
        command.type = engine::CommandType::Bend;
        command.id = uint16_t(value + 8192);
        break;
    case P4MY_PANIC:
        runtime.commands().panic();
        runtime.apply(now_ms());
        return P4MY_OK;
    default:
        return P4MY_ARGUMENT;
    }
    // One offline owner. Commit at this block boundary, preserving call order
    // for note, sustain, bend, patch and Panic without a second event queue.
    if (!queue.push(command)) return P4MY_CAPACITY;
    runtime.apply(now_ms());
    return P4MY_OK;
}

static P4myStatus apply_override(P4myParam parameter, float value, bool clear) {
    if (!ready()) return P4MY_STATE;
    if (!exposed(parameter) || (!clear && !edit::valid(parameter, value))) return P4MY_ARGUMENT;
    const auto& state = runtime.snapshot();
    const auto& editor = state.edit;
    if (!(editor.available & edit::bit(parameter))) return P4MY_UNAVAILABLE;
    edit::Request request;
    request.patch = state.patch_id;
    request.generation = state.generation;
    request.request = editor.request + 1;
    request.mask = clear ? editor.mask & ~edit::bit(parameter) : editor.mask | edit::bit(parameter);
    std::copy_n(editor.manual, edit::Count, request.values);
    request.values[parameter] = value;
    const auto errors = editor.errors;
    if (!runtime.commands().edits.push(request)) return P4MY_CAPACITY;
    runtime.apply(now_ms());
    return editor.errors == errors && editor.request == request.request ? P4MY_OK : P4MY_ENGINE;
}

P4myStatus p4my_override(P4myParam parameter, float value) {
    return apply_override(parameter, value, false);
}

P4myStatus p4my_clear_override(P4myParam parameter) {
    return apply_override(parameter, 0, true);
}

P4myStatus p4my_effective(P4myParam parameter, float* value) {
    if (!ready()) return P4MY_STATE;
    if (!value || !exposed(parameter)) return P4MY_ARGUMENT;
    const auto& editor = runtime.snapshot().edit;
    if (!(editor.available & edit::bit(parameter))) return P4MY_UNAVAILABLE;
    *value = editor.applied[parameter];
    return P4MY_OK;
}

P4myStatus p4my_echo(float time_ms, float feedback, float mix) {
    if (!ready()) return P4MY_STATE;
    const auto& state = runtime.snapshot();
    fx::FxRequest request;
    request.config = state.fx.config;
    request.config.delay_time_ms = time_ms;
    request.config.delay_feedback = feedback;
    request.config.delay_mix = mix;
    request.generation = state.generation;
    request.request = state.fx.request + 1;
    if (!fx::valid(request.config)) return P4MY_ARGUMENT;
    const auto errors = state.fx.errors;
    if (!runtime.commands().fx.push(request)) return P4MY_CAPACITY;
    runtime.apply(now_ms());
    return state.fx.request == request.request && state.fx.errors == errors ? P4MY_OK : P4MY_ENGINE;
}

P4myStatus p4my_echo_state(float* values, size_t count) {
    if (!ready()) return P4MY_STATE;
    if (!values || count != 3) return P4MY_ARGUMENT;
    const auto& state = runtime.snapshot().fx;
    values[0] = state.delay_dsp_ms;
    values[1] = state.applied.delay_feedback;
    values[2] = state.applied.delay_mix;
    return P4MY_OK;
}

P4myStatus p4my_render(int16_t* pcm, size_t samples) {
    if (!ready()) return P4MY_STATE;
    if (!pcm || samples != samples_per_block) return P4MY_ARGUMENT;
    runtime.apply(now_ms());
    const auto* block = runtime.render();
    if (!block || !ready()) return P4MY_ENGINE;
    std::copy_n(block, samples_per_block, pcm);
    frames += engine::kBlockFrames;
    return P4MY_OK;
}

P4myStatus p4my_build_info(char* json, size_t bytes) {
    if (!ready()) return P4MY_STATE;
    if (!json || !bytes) return P4MY_ARGUMENT;
    const auto& config = amy_global.config;
    const auto& delay = *amy_global.bus[0]->echo.echo_delay_lines[0];
    constexpr char format[] = R"({"revision":")" P4MY_REVISION
        R"(","sourceSha256":")" P4MY_SOURCE_SHA256 R"(","romSha256":")" P4MY_ROM_SHA256 R"(","compilerC":")" P4MY_COMPILER_C
        R"(","compilerCxx":")" P4MY_COMPILER_CXX R"(","buildType":")" P4MY_BUILD_TYPE
        R"(","definitions":")" P4MY_DEFINITIONS R"(","options":")" P4MY_COMPILE_OPTIONS
        R"(","cFlags":")" P4MY_C_FLAGS R"(","cxxFlags":")" P4MY_CXX_FLAGS
        R"(","emccVersion":")" P4MY_EMCC_VERSION R"(","linkFlags":")" P4MY_LINK_FLAGS
        R"(","platformDefinition":")" P4MY_PLATFORM_DEFINITION R"(","linkOptions":")" P4MY_LINK_OPTIONS
        R"(","amyConfig":{"fixedPoint":%s,"maxOscillators":%u,"maxSynths":%u,)"
        R"("maxMemoryPatches":%u,"maxSequencerTags":%u,"ksOscs":%u,"echoAllocationSamples":%d,)"
        R"("echo":%s,"chorus":%s,"reverb":%s,"partials":%s,"custom":%s,"startupBleep":%s,)"
        R"("defaultSynths":%s,"multicore":%s,"multithread":%s}})";
    const auto json_bool = [](bool state) { return state ? "true" : "false"; };
#ifdef AMY_USE_FIXEDPOINT
    constexpr bool fixed_point = true;
#else
    constexpr bool fixed_point = false;
#endif
    const int length = std::snprintf(json, bytes, format, json_bool(fixed_point),
        unsigned(config.max_oscs), unsigned(config.max_synths), unsigned(config.max_memory_patches),
        unsigned(config.max_sequencer_tags), unsigned(config.ks_oscs), delay.len,
        json_bool(config.features.echo), json_bool(config.features.chorus), json_bool(config.features.reverb),
        json_bool(config.features.partials), json_bool(config.features.custom),
        json_bool(config.features.startup_bleep), json_bool(config.features.default_synths),
        json_bool(config.platform.multicore), json_bool(config.platform.multithread));
    return length >= 0 && size_t(length) < bytes ? P4MY_OK : P4MY_ARGUMENT;
}

P4myStatus p4my_encode_probe(uint32_t family, uint8_t* record, size_t size) {
    if (family > 1 || !record || size != edit::kV2RecordBytes) return P4MY_ARGUMENT;
    const auto preset = probe(family);
    if (preset.mask & ~edit::factoryPatchCapabilities(preset.patch)) return P4MY_UNAVAILABLE;
    return edit::encodeV2(preset, record) ? P4MY_OK : P4MY_RECORD;
}

P4myStatus p4my_decode_probe(uint32_t family, const uint8_t* record, size_t size) {
    if (family > 1 || !record || size != edit::kV2RecordBytes) return P4MY_ARGUMENT;
    const auto expected = probe(family);
    edit::Preset result;
    if (!edit::decodeV2(record, unsigned(size), result) ||
        result.patch != expected.patch || result.family != expected.family ||
        result.mask != expected.mask || result.sequence != expected.sequence ||
        std::strcmp(result.name, expected.name) != 0) return P4MY_RECORD;
    for (unsigned p = 0; p < edit::Count; ++p) {
        if (!(result.mask & edit::bit(p))) continue;
        float value = expected.values[p];
        if (family == 0 && p >= edit::OpLevel0 && p <= edit::OpLevel5) value = 45.12f;
        if (family == 0 && p >= edit::OpAttack0 && p <= edit::OpAttack5) value = 13.125f;
        if (result.values[p] != value) return P4MY_RECORD;
    }
    return P4MY_OK;
}
} // extern "C"
