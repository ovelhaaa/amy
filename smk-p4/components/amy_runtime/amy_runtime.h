#pragma once
#include "usb_input.h"
#include "output_context.h"
#include "harmony.h"
#include "juno_components.h"
#include "performance_lock.h"
#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
#include "engine_router.h"
#endif
#ifdef SMKP4_SOUND_EDITOR
#include "arpeggiator.h"
#endif
namespace smk::p4::amy {
enum class PatchState : uint8_t { Ready, Requested, Loading, Verifying, Failed };
struct Snapshot {
#ifdef SMKP4_SOUND_EDITOR
    edit::State edit;
    arp::Status arp;
    seq::Status sequencer;
    seq::Pattern sequencer_pattern;
    scene::RecallStatus scene;
    uint32_t arp_service_max_us=0;
    bool storage_quiet=false;
#endif
    pads::State pads;
    fx::FxState fx;
    harmony::Config harmony;
    uint32_t harmony_revision=0,harmony_errors=0,groups_admitted=0,groups_rejected=0;
    uint32_t last_group=0,transform_max_us=0,admission_max_us=0;
    uint8_t last_notes[4]{},last_count=0,last_input=0,last_result=0;
    bool last_admitted=false;
    bool ready=false;
    uint16_t patch_id=kPatches[0].id;
    uint8_t master=64;
    uint32_t active_notes=0, blocks=0, peak=0, clipped=0, queue_high_water=0;
    bool sustain_active=false;
    uint32_t generation=0, invalid_commands=0, expired_notes=0, command_latency_max_ms=0;
    uint32_t oom_count=0;
    uint32_t polyphony_rejected=0;
    PatchState patch_state=PatchState::Ready;
    uint16_t requested_patch_id=kPatches[0].id;
    int32_t patch_error=0;
    uint32_t patch_changes=0, patch_failures=0;
#ifdef CONFIG_SMKP4_HARDWARE_017B_TELEMETRY
    uint32_t bench_load_attempts=0,bench_global_panics=0,bench_usb_invalidations=0;
#endif
    uint8_t preserve_mask=0;
#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
    sample::Status sample_engine;
#endif
};
// All methods except commands() are called only by the owner. No I2S/LVGL here.
class Runtime {
public:
    ~Runtime() { end(); }
    static size_t bootFreeInternalBytes();
    static bool hasBootMemory(size_t free_internal_bytes,size_t largest_internal_bytes);
    bool begin(uint32_t sample_rate_hz=kSampleRateHz);
    void end();
    void apply(uint32_t now_ms);
    // Synthesis worker only; may parse/allocate. NEVER call from DMA output.
    void loadPendingPatch();
    const int16_t* render();
    Commands& commands() { return commands_; }
    UsbInput& usbInput() { return usb_; }
    const Snapshot& snapshot() const { return state_; }
private:
    void applyFx(uint32_t now_ms);
#ifdef SMKP4_SOUND_EDITOR
    void applyArp(const Command& c,bool usb,uint32_t now_ms);
    void serviceArp();
    void releaseArp();
    arp::Engine arp_;
    tempo::Clock tempo_;
    seq::Engine sequencer_;
    enum class UsbNoteRoute : uint8_t { None, Captured, Direct, Arp };
    // Four channel/pitch routes per byte. Only the audio owner accesses these.
    uint8_t usb_note_routes_[16][32]{};
    uint32_t sequencer_device_generation_=0;
    unsigned sequencer_group_=kVoices;
    void applySequencer(const seq::Request& request,uint32_t now_ms);
    void releaseSequencer();
    void serviceSequencer();
    void stopSequencer();
    void serviceScene(uint32_t now_ms);
    void cancelScene();
    void finishScene(scene::RecallPhase phase,scene::RecallError error);
    uint32_t scene_patch_started_ms_=0;
    void publishSequencer() {
        state_.sequencer=sequencer_.status();
        state_.sequencer.bpm=tempo_.position().bpm;
    }
    void publishArp() {
        state_.arp=arp_.status();
        state_.arp.tempo=tempo_.position();
    }
    uint32_t arp_identity_=0,arp_started_block_=0,arp_gate_blocks_=0;
    void captureEdit();
    void applyEdit(uint32_t now_ms);
    void applyEdit(const edit::Request& request);
    void applyPerformanceFx();
    void resolveDelay();
    void serviceDelay(bool immediate=false);
    float echo_time_ms_=350.0f,echo_mix_=0.0f,echo_feedback_=0.0f;
    float last_sync_ms_=0.0f;
    bool echo_sync_=false;
    void updateModWheelFilter();
    bool updateFmAlgorithmTopology(unsigned algorithm);
    struct EditOsc {
        uint16_t wave=0;
        float cutoff=0,resonance=0,amp=0,ratio=0,filter_env=0,filter_note=0;
        uint32_t attack_samples=0,decay_samples=0,release_samples=0;
        uint32_t op_attack_samples=0,op_decay_samples=0;
        float sustain=0,freq=0,duty=0,pan=0,velocity=0,feedback=0;
        float freq_mod=0,filter_mod=0,amp_mod=0,duty_mod=0,amp_eg0=0;
        uint8_t release_index=0,filter_env_coef=0,op_decay_index=0;
        bool envelope=false,op_attack_valid=false;
    } edit_oscs_[8]{};
    uint16_t edit_map_[kVoices][8]{};
    uint8_t edit_count_=0,edit_ops_[6]{},edit_env_=255,edit_lfo_=255,edit_filter_=255;
    bool edit_modulators_[6]{};
    edit::JunoComponents edit_components_;
    float edit_instrument_levels_[kVoices]{};
#endif
    void silence();
#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
    sample::Router router_{sample::samples};
    int16_t sample_pcm_[kBlockFrames * 2]{};
    void serviceEngine();
#endif
    void publishOutput(OutputReason reason) { commands_.output_context.store(outputContext(state_.generation,reason,state_.active_notes!=0),std::memory_order_release); }
    void note(unsigned slot,uint8_t velocity);
    void release(unsigned slot);
    void cancelUsb();
    enum class NoteOrigin : uint8_t { Touch, UsbDirect, Arpeggiator, Sequencer, HarmonicPad };
    unsigned findGroup(NoteOrigin origin,uint8_t channel,uint8_t input) const;
    void releaseGroup(unsigned group);
    unsigned startGroup(NoteOrigin origin,const Command& c,uint32_t now_ms);
    void applyUsb(uint32_t now_ms);
    void tune(unsigned slot);
    bool loadReusable(uint16_t patch_id);
    void requestPatch(uint16_t patch_id,uint8_t preserve_mask);
    bool verifyReusable(uint16_t patch_id);
    void failRendering();
    Commands commands_;
    UsbInput usb_;
    Snapshot state_;
    bool started_=false;
    uint8_t bank_=0;
    struct Voice {
        bool used=false, usb=false, held=false;
        uint8_t pitch=0, channel=0, input=0, group=0;
        uint32_t token=0, started_ms=0;
    } voices_[kVoices]{};
    struct Group {
        bool used=false,held=false,sustained=false;
        NoteOrigin origin=NoteOrigin::Touch;
        uint8_t channel=0,input=0,count=0,notes[4]{},slots[4]{};
        uint16_t live=0;
        uint32_t identity=0,token=0,generation=0,started_ms=0;
        harmony::Config configuration;
    } groups_[kVoices]{};
    uint32_t next_group_=0,pad_expired_before_ms_=0;
    bool pad_expiry_seen_=false;
    uint32_t usb_generation_=0;
    bool sustain_[16]{};
    int16_t bend_[16]{};
    uint8_t modulation_[16]{};
    uint32_t vibrato_frame_=0;
    int32_t gain_q16_=0;
#ifdef SMKP4_UNIFIED_ENGINE
    int16_t silent_pcm_[kBlockFrames*2]{};
#endif
    uint32_t load_oom_baseline_=0;
    uint8_t requested_preserve_mask_=0;
};
}
