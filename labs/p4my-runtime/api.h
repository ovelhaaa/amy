#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    P4MY_OK, P4MY_STATE, P4MY_ARGUMENT, P4MY_UNAVAILABLE, P4MY_ENGINE, P4MY_CAPACITY, P4MY_RECORD
};
typedef uint32_t P4myStatus;

enum {
    P4MY_RATE, P4MY_FRAMES, P4MY_CHANNELS, P4MY_VOICES, P4MY_OSCS_PER_VOICE,
    P4MY_PATCH_COUNT, P4MY_ROM_COMPAT, P4MY_PARAM_COUNT, P4MY_V2_BYTES, P4MY_ROM_COUNT
};
typedef uint32_t P4myProfile;

enum {
    P4MY_ID, P4MY_FAMILY, P4MY_PATCH_STATE, P4MY_ACTIVE, P4MY_SUSTAIN,
    P4MY_EDIT_REVISION, P4MY_FX_REVISION, P4MY_CLIPPED, P4MY_OOM, P4MY_GENERATION, P4MY_PATCH_REVISION
};
typedef uint32_t P4myState;

enum { P4MY_ON, P4MY_OFF, P4MY_PEDAL, P4MY_BEND, P4MY_PANIC, P4MY_ALL_OFF, P4MY_SOUND_OFF, P4MY_MOD };
typedef uint32_t P4myEvent;
enum { P4MY_CUTOFF = 0, P4MY_OP_LEVEL_1 = 5, P4MY_OP_RATIO_1 = 11 };
typedef uint32_t P4myParam;

// Additive discovery contract. Catalog indices enumerate stable, possibly sparse IDs.
enum { P4MY_DELAY_TIME = 64, P4MY_DELAY_FEEDBACK = 65, P4MY_DELAY_MIX = 66 };
typedef struct {
    float original, applied, manual;
    uint32_t overridden, options;
} P4myParameterState;

uint32_t p4my_parameter_version(void);
uint32_t p4my_parameter_count(void);
int32_t p4my_parameter_id(uint32_t index);
// Descriptor JSON is copied into caller memory. Available before begin().
P4myStatus p4my_parameter_descriptor(P4myParam id, char* json, size_t bytes);
// Returns P4MY_UNAVAILABLE when the materialized patch lacks the parameter.
P4myStatus p4my_parameter_state(P4myParam id, P4myParameterState* out);
// Clears the current patch editor mask. Session FX has independent individual resets.
P4myStatus p4my_clear_overrides(void);
// V2 editor snapshot. Restore requires the matching materialized factory patch.
P4myStatus p4my_save_overrides_v2(uint8_t* record, size_t size);
P4myStatus p4my_restore_overrides_v2(const uint8_t* record, size_t size);

P4myStatus p4my_begin(void);
P4myStatus p4my_end(void);
uint32_t p4my_profile(P4myProfile key);
int32_t p4my_patch_id(uint32_t index);
const char* p4my_patch_name(uint32_t id);
int32_t p4my_patch_family(uint32_t id);
int32_t p4my_patch_editable(uint32_t id, uint32_t parameter);
int32_t p4my_state(P4myState key);
P4myStatus p4my_load(uint32_t id);
P4myStatus p4my_event(P4myEvent kind, int32_t channel, int32_t note, int32_t value);
P4myStatus p4my_override(P4myParam parameter, float value);
P4myStatus p4my_clear_override(P4myParam parameter);
P4myStatus p4my_effective(P4myParam parameter, float* value);
P4myStatus p4my_echo(float time_ms, float feedback, float mix);
// DSP delay time followed by applied feedback and mix.
P4myStatus p4my_echo_state(float* values, size_t count);
P4myStatus p4my_render(int16_t* pcm, size_t samples);

// Copy a NUL-terminated JSON build identity into caller memory.
P4myStatus p4my_build_info(char* json, size_t bytes);
// V2 proof of concept. Generate a known record and verify the caller's bytes
// using P4my's codecs. The returned bytes are an existing firmware record.
P4myStatus p4my_encode_probe(uint32_t family, uint8_t* record, size_t size);
P4myStatus p4my_decode_probe(uint32_t family, const uint8_t* record, size_t size);

#ifdef __cplusplus
}
#endif
