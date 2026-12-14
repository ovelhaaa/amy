#include "offline.h"
#include "offline_internal.h"
#include "user_presets.h"
#include <algorithm>
#include <limits>
#include <optional>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#define P4MY_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define P4MY_EXPORT
#endif

namespace {
using namespace smk::p4;
std::optional<amy::Runtime> runtime;
uint64_t frames = 0;
int16_t output_pcm[amy::kBlockFrames * AMY_NCHANS];
bool rendered = false;

uint32_t nowMs() {
    return uint32_t(frames * 1000 / amy::kSampleRateHz);
}

bool ready() {
    return runtime && runtime->snapshot().ready &&
        runtime->snapshot().patch_state == amy::PatchState::Ready;
}

P4myStatus send(amy::CommandType type, uint32_t channel, uint32_t id, uint32_t value) {
    if (!ready()) return P4MY_BAD_STATE;
    amy::Command command{};
    command.type = type;
    command.id = uint16_t(id);
    command.channel = uint8_t(channel);
    command.value = uint8_t(value);
    command.timestamp_ms = nowMs();
    auto& queue = runtime->usbInput().commands;
    if (queue.push(command)) return P4MY_OK;
    if (type == amy::CommandType::NoteOff || type == amy::CommandType::Control) queue.panic();
    return P4MY_QUEUE_FULL;
}

bool editable(uint32_t parameter) {
    return parameter == edit::Cutoff ||
        (parameter >= edit::OpLevel0 && parameter <= edit::OpRatio5);
}
}

const amy::Snapshot& p4my_lab::snapshot() { return runtime->snapshot(); }

P4MY_EXPORT P4myStatus p4my_begin() {
    if (runtime) return P4MY_BAD_STATE;
    runtime.emplace();
    if (!runtime->begin()) {
        runtime.reset();
        return P4MY_ENGINE_ERROR;
    }
    frames = 0;
    rendered = false;
    return P4MY_OK;
}

P4MY_EXPORT P4myStatus p4my_end() {
    if (!runtime) return P4MY_BAD_STATE;
    runtime.reset();
    rendered = false;
    return P4MY_OK;
}

P4MY_EXPORT int32_t p4my_profile(P4myProfileField field) {
    switch (field) {
    case P4MY_SAMPLE_RATE: return amy::kSampleRateHz;
    case P4MY_BLOCK_FRAMES: return amy::kBlockFrames;
    case P4MY_CHANNELS: return AMY_NCHANS;
    case P4MY_VOICES: return amy::kVoices;
    case P4MY_OSCILLATORS_PER_VOICE: return amy::kOscillatorsPerVoice;
    case P4MY_PATCH_COUNT: return amy::kPatchCount;
    case P4MY_ROM_COMPATIBILITY: return edit::kRomCompatibility;
    }
    return -1;
}

P4MY_EXPORT int32_t p4my_patch(uint32_t index, P4myPatchField field) {
    if (index >= amy::kPatchCount) return -1;
    const auto& patch = amy::kPatches[index];
    switch (field) {
    case P4MY_PATCH_ID: return patch.id;
    case P4MY_PATCH_FAMILY: return int32_t(patch.family);
    case P4MY_PATCH_OSCILLATORS: return patch.oscillators;
    }
    return -1;
}

P4MY_EXPORT P4myStatus p4my_load(uint32_t patch) {
    if (!ready()) return P4MY_BAD_STATE;
    if (patch > UINT16_MAX || amy::patchIndex(uint16_t(patch)) < 0) return P4MY_UNSUPPORTED;
    if (!runtime->commands().push({amy::CommandType::Patch, uint16_t(patch)})) return P4MY_QUEUE_FULL;
    runtime->apply(nowMs());
    runtime->loadPendingPatch();
    return ready() && runtime->snapshot().patch_id == patch ? P4MY_OK : P4MY_ENGINE_ERROR;
}

P4MY_EXPORT P4myStatus p4my_note_on(uint32_t channel, uint32_t note, uint32_t velocity) {
    if (channel > 15 || note > 127 || velocity > 127) return P4MY_BAD_ARGUMENT;
    return send(velocity ? amy::CommandType::NoteOn : amy::CommandType::NoteOff, channel, note, velocity);
}

P4MY_EXPORT P4myStatus p4my_note_off(uint32_t channel, uint32_t note) {
    return p4my_note_on(channel, note, 0);
}

P4MY_EXPORT P4myStatus p4my_sustain(uint32_t channel, uint32_t enabled) {
    if (channel > 15 || enabled > 1) return P4MY_BAD_ARGUMENT;
    return send(amy::CommandType::Control, channel, 64, enabled ? 127 : 0);
}

P4MY_EXPORT P4myStatus p4my_bend(uint32_t channel, int32_t bend) {
    if (channel > 15 || bend < -8192 || bend > 8191) return P4MY_BAD_ARGUMENT;
    return send(amy::CommandType::Bend, channel, uint32_t(bend + 8192), 0);
}

P4MY_EXPORT P4myStatus p4my_panic() {
    if (!ready()) return P4MY_BAD_STATE;
    runtime->commands().panic();
    runtime->apply(nowMs());
    return P4MY_OK;
}

P4MY_EXPORT P4myStatus p4my_override(uint32_t parameter, float value) {
    if (!ready()) return P4MY_BAD_STATE;
    if (!editable(parameter)) return P4MY_UNSUPPORTED;
    if (!edit::valid(parameter, value)) return P4MY_BAD_ARGUMENT;
    const auto& state = runtime->snapshot();
    if (!(state.edit.available & edit::bit(parameter))) return P4MY_UNSUPPORTED;
    edit::Request request;
    request.patch = state.patch_id;
    request.generation = state.generation;
    request.request = state.edit.request + 1;
    request.mask = state.edit.mask | edit::bit(parameter);
    std::copy_n(state.edit.manual, edit::Count, request.values);
    std::copy_n(state.edit.macros, 3, request.macros);
    request.performance_macros = state.edit.performance_macros;
    request.performance_routes = state.edit.performance_routes;
    request.values[parameter] = value;
    if (!runtime->commands().edits.push(request)) return P4MY_QUEUE_FULL;
    runtime->apply(nowMs());
    return state.edit.request == request.request ? P4MY_OK : P4MY_ENGINE_ERROR;
}

P4MY_EXPORT float p4my_effective(uint32_t parameter) {
    if (!ready() || !editable(parameter) || !(runtime->snapshot().edit.available & edit::bit(parameter)))
        return std::numeric_limits<float>::quiet_NaN();
    return runtime->snapshot().edit.applied[parameter];
}

P4MY_EXPORT P4myStatus p4my_chorus(uint32_t mode) {
    if (!ready()) return P4MY_BAD_STATE;
    if (mode >= unsigned(fx::ChorusMode::Count)) return P4MY_BAD_ARGUMENT;
    const auto& state = runtime->snapshot();
    fx::FxRequest request;
    request.config = state.fx.config;
    request.config.chorus_mode = uint8_t(mode);
    request.generation = state.generation;
    request.request = state.fx.request + 1;
    if (!runtime->commands().fx.push(request)) return P4MY_QUEUE_FULL;
    runtime->apply(nowMs());
    return state.fx.request == request.request ? P4MY_OK : P4MY_ENGINE_ERROR;
}

P4MY_EXPORT P4myStatus p4my_render() {
    if (!ready()) return P4MY_BAD_STATE;
    rendered = false;
    runtime->apply(nowMs());
    const auto* block = runtime->render();
    if (!block || !ready()) return P4MY_ENGINE_ERROR;
    std::copy_n(block, amy::kBlockFrames * AMY_NCHANS, output_pcm);
    frames += amy::kBlockFrames;
    rendered = true;
    return P4MY_OK;
}

P4MY_EXPORT int32_t p4my_sample(uint32_t index) {
    if (!rendered || index >= amy::kBlockFrames * AMY_NCHANS) return INT32_MIN;
    return output_pcm[index];
}
