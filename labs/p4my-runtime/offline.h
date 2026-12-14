#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    P4MY_OK, P4MY_BAD_STATE, P4MY_BAD_ARGUMENT, P4MY_UNSUPPORTED,
    P4MY_QUEUE_FULL, P4MY_ENGINE_ERROR
} P4myStatus;

typedef enum {
    P4MY_SAMPLE_RATE, P4MY_BLOCK_FRAMES, P4MY_CHANNELS, P4MY_VOICES,
    P4MY_OSCILLATORS_PER_VOICE, P4MY_PATCH_COUNT, P4MY_ROM_COMPATIBILITY
} P4myProfileField;

typedef enum {
    P4MY_PATCH_ID, P4MY_PATCH_FAMILY, P4MY_PATCH_OSCILLATORS
} P4myPatchField;

P4myStatus p4my_begin(void);
P4myStatus p4my_end(void);
int32_t p4my_profile(P4myProfileField field);
int32_t p4my_patch(uint32_t index, P4myPatchField field);
P4myStatus p4my_load(uint32_t patch);
P4myStatus p4my_note_on(uint32_t channel, uint32_t note, uint32_t velocity);
P4myStatus p4my_note_off(uint32_t channel, uint32_t note);
P4myStatus p4my_sustain(uint32_t channel, uint32_t enabled);
P4myStatus p4my_bend(uint32_t channel, int32_t bend);
P4myStatus p4my_panic(void);
P4myStatus p4my_override(uint32_t parameter, float value);
float p4my_effective(uint32_t parameter);
P4myStatus p4my_chorus(uint32_t mode);
P4myStatus p4my_render(void);
int32_t p4my_sample(uint32_t index);

#ifdef __cplusplus
}
#endif
