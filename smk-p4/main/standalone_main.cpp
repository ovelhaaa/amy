#include "sdkconfig.h"
#include "app_config.h"
#include "gate0_diagnostics.h"
#include "display_test.h"
#include "pcm5102_output.h"
#if defined(CONFIG_SMKP4_CAPTURE_GUITION_JC4880P443C_I_W)
#include "guition_board.h"
#include "recording_worker.h"
#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
#include "sample_panel.h"
#endif
#elif defined(CONFIG_SMKP4_AUDIO_CAPTURE)
#include "capture_idf.h"
#endif
#include "pcm_test.h"
#include "amy_runtime.h"
#ifdef SMKP4_UNIFIED_ENGINE
#include "unified_output.h"
#endif
#include "self_test.h"
#include "local_performance_backend.h"
#ifdef SMKP4_SOUND_EDITOR
#include "user_preset_nvs.h"
#include "user_preset_fx_nvs.h"
#include "controller_profile_nvs.h"
#include "global_tempo_nvs.h"
#include "pattern_nvs.h"
#include "performance_scene_nvs.h"
#include "nvs.h"
#endif
#if defined(CONFIG_SMKP4_UI_BLUEPRINT)
#include "ui_blueprint.h"
#ifdef CONFIG_SMKP4_BOOT_SPLASH
#include "p4my_splash.h"
#endif
#include "ui_blueprint_performance_adapter.h"
#else
#include "performance_ui.h"
#endif
#include "usb_midi_host.h"
#include "standalone_boot.h"
#include "esp_heap_caps.h"
#ifdef CONFIG_SMKP4_HARDWARE_017B_TELEMETRY
#include "esp_app_desc.h"
#include "esp_memory_utils.h"
#include "esp_system.h"
#include <atomic>
#endif
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include <cinttypes>
#include <new>

#if defined(CONFIG_SMK_LINK_ENABLED)
#error "Standalone must not initialize the S3 UART bridge"
#endif

namespace {
using namespace smk::p4::audio;
constexpr const char* kTag = "P4_AMY";
smk::p4::amy::Runtime runtime;
smk::p4::usb::Host usb_host(runtime.usbInput());
struct Snapshot {
#ifdef SMKP4_UNIFIED_ENGINE
    UnifiedOutput::Metrics output;
    uint32_t swap_free_before=0,swap_largest_before=0,swap_psram_before=0,swap_psram_largest_before=0;
    uint32_t swap_free_after=0,swap_largest_after=0,swap_psram_after=0,swap_psram_largest_after=0;
    uint32_t swap_last_us=0,swap_max_us=0,swap_generation_before=0,swap_generation_after=0;
#endif
#ifdef CONFIG_SMKP4_HARDWARE_017B_TELEMETRY
    uint64_t apply_total_us=0;
    uint32_t apply_count=0, apply_max_us=0;
#endif
    smk::p4::amy::Snapshot engine;
    uint64_t frames = 0, render_total_us = 0, command_total_us = 0, dma_total_us = 0;
    uint32_t command_max_us = 0, dma_max_us = 0, patch_max_us = 0, service_deadlines = 0;
    bool physical = false;
#ifdef CONFIG_SMKP4_CAPTURE_GUITION_JC4880P443C_I_W
    i2s_port_t tx_port = I2S_NUM_AUTO;
#endif
    uint32_t blocks = 0, render_max_us = 0, render_deadlines = 0;
    uint32_t service_max_us = 0, refill_risks = 0, write_errors = 0, timeouts = 0;
    unsigned stack_free_bytes = 0;
    esp_err_t error = ESP_OK;
    bool running = false;
    bool owner_initialized = false, boot_admitted = false;
    uint32_t boot_free = 0, boot_largest = 0, engine_free = 0, engine_largest = 0;
};
StaticQueue_t snapshot_control;
uint8_t snapshot_storage[sizeof(Snapshot)];
QueueHandle_t snapshots = nullptr;

#ifdef CONFIG_SMKP4_HARDWARE_017B_TELEMETRY
std::atomic<uint32_t> allocation_failures{0};
static_assert(decltype(allocation_failures)::is_always_lock_free);

void countAllocationFailure(size_t, uint32_t, const char*) {
    allocation_failures.fetch_add(1, std::memory_order_relaxed);
}

void reportHeap(const char* stage) {
    multi_heap_info_t internal{}, dma{}, psram{};
    heap_caps_get_info(&internal, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    heap_caps_get_info(&dma, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    heap_caps_get_info(&psram, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    ESP_LOGI(kTag, "BOOT_HEAP stage=%s internal=%zu largest=%zu min=%zu blocks=%zu"
                  " dma=%zu dma_largest=%zu dma_min=%zu"
                  " psram=%zu psram_largest=%zu psram_min=%zu psram_blocks=%zu alloc_failures=%" PRIu32,
             stage, internal.total_free_bytes, internal.largest_free_block,
             internal.minimum_free_bytes, internal.allocated_blocks,
             dma.total_free_bytes, dma.largest_free_block, dma.minimum_free_bytes,
             psram.total_free_bytes, psram.largest_free_block, psram.minimum_free_bytes,
             psram.allocated_blocks, allocation_failures.load(std::memory_order_relaxed));
}

void checkBootHeap(const char* stage) {
    const bool intact = heap_caps_check_integrity_all(true);
    ESP_LOGI(kTag, "HEAP_INTEGRITY stage=%s ok=%d", stage, intact);
    if (!intact) esp_system_abort("Audio boot heap corruption");
}
#endif

void runAudio() {
#ifdef SMKP4_UNIFIED_ENGINE
    UnifiedOutput output(runtime.commands());
#else
    Pcm5102Output output;
#endif
    TestTone tone;
    auto* state_storage = static_cast<Snapshot*>(heap_caps_malloc(sizeof(Snapshot), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!state_storage)
        state_storage = static_cast<Snapshot*>(heap_caps_malloc(sizeof(Snapshot), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    if (!state_storage) {
        ESP_LOGE(kTag, "AUDIO FAIL: cannot allocate audio state snapshot (%u bytes)", unsigned(sizeof(Snapshot)));
        return;
    }
    Snapshot& state = *new (state_storage) Snapshot{};
#if defined(CONFIG_SMKP4_PCM_DIAGNOSTIC)
    int16_t pcm[kBlockSamples]{};
#else
    const int16_t* pcm = nullptr;
#endif
#if !defined(CONFIG_SMKP4_PCM_DIAGNOSTIC)
#if defined(CONFIG_SMKP4_AMY_RAM_SELF_TEST)
    const size_t internal_before=heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
#endif
    // Boot admission before LVGL starts allocating. Upstream amy_start is void
    // and still contains unchecked boot allocations; fail before entering it
    // when the conservative internal reserve is absent.
#ifdef CONFIG_SMKP4_HARDWARE_017B_TELEMETRY
    checkBootHeap("before_amy");
    reportHeap("before_amy");
    ESP_LOGI(kTag, "BOOT_SNAPSHOT bytes=%zu memory=%s", sizeof(Snapshot),
             esp_ptr_external_ram(state_storage) ? "PSRAM" : "internal");
#endif
    state.boot_free=heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    state.boot_largest=heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    state.boot_admitted=smk::p4::amy::Runtime::hasBootMemory(state.boot_free,state.boot_largest);
    if(!state.boot_admitted || !runtime.begin()) state.error=ESP_ERR_NO_MEM;
    state.engine_free=heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    state.engine_largest=heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
#ifdef CONFIG_SMKP4_HARDWARE_017B_TELEMETRY
    if (state.boot_admitted) checkBootHeap("after_amy");
    reportHeap(state.boot_admitted ? "after_amy" : "admission_rejected");
#endif
    if(smk::p4::amy::kVoices>4 && state.error==ESP_OK &&
       (heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)<smk::p4::amy::kPostBootFreeInternalBytes ||
        heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT)<smk::p4::amy::kPostBootLargestInternalBytes)) {
        runtime.end(); state.error=ESP_ERR_NO_MEM;
    }
#if defined(CONFIG_SMKP4_AMY_RAM_SELF_TEST)
    smk::p4::amy::PcmMetrics metrics[smk::p4::amy::kPatchCount];
    bool passed=state.error==ESP_OK && smk::p4::amy::selfTest(runtime,metrics,[] { vTaskDelay(1); },
        []() -> uint32_t { return static_cast<uint32_t>(esp_timer_get_time()); });
    runtime.end();
    const size_t internal_after=heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    const bool integrity=heap_caps_check_integrity_all(true);
    // Measure before any float-formatted owner log (newlib can allocate
    // task-local printf state). A second lifecycle distinguishes one-time
    // platform initialization from a repeated engine leak.
    const bool second_begin=passed && integrity && runtime.begin();
    if(second_begin) runtime.render();
    runtime.end();
    const size_t internal_second=heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    ESP_LOGI(kTag,"RAM_SELF_TEST heap_before=%u heap_after_end=%u heap_after_second=%u integrity=%d",
             unsigned(internal_before),unsigned(internal_after),unsigned(internal_second),integrity);
    for(size_t p=0;p<smk::p4::amy::kPatchCount;++p)
        ESP_LOGI(kTag,"RAM_SELF_TEST patch=%u peak=%lu rms=%.4f clipped=%lu release=%d panic=%d dsp_avg_us=%lu dsp_max_us=%lu",
            smk::p4::amy::kPatches[p].id,(unsigned long)metrics[p].peak,metrics[p].rms,
            (unsigned long)metrics[p].clipped,metrics[p].release,metrics[p].panic,
            (unsigned long)metrics[p].dsp_avg_us,(unsigned long)metrics[p].dsp_max_us);
    passed=passed && integrity && second_begin && runtime.begin();
    ESP_LOGI(kTag,"RAM_SELF_TEST result=%s I2S=DISABLED restarted=%d",passed?"PASS":"FAIL",runtime.snapshot().ready);
    if(!passed) state.error=ESP_FAIL;
#endif
#endif
#if defined(CONFIG_SMKP4_PCM_WIRING_CONFIRMED)
    state.physical=true;
    if(state.error==ESP_OK) state.error=output.begin(CONFIG_SMKP4_PCM_BCLK, CONFIG_SMKP4_PCM_WS, CONFIG_SMKP4_PCM_DATA);
    if(state.error==ESP_OK) state.error=output.start();
#ifdef CONFIG_SMKP4_CAPTURE_GUITION_JC4880P443C_I_W
    if(state.error==ESP_OK) state.tx_port=output.controller();
#endif
#endif
    if(!tone.configure(CONFIG_SMKP4_PCM_TEST_HZ,kTestAmplitude)) state.error=ESP_ERR_INVALID_ARG;
    state.running=state.error==ESP_OK;
    state.engine=runtime.snapshot();
    state.owner_initialized=true;
    xQueueOverwrite(snapshots, &state);
    int64_t previous_start = 0;
    while (state.running) {
        const int64_t start = esp_timer_get_time();
        if (previous_start && start - previous_start >
            static_cast<int64_t>(kDmaDescriptors * kBlockFrames * 1000000ULL / kSampleRateHz))
            ++state.refill_risks; // Scheduling risk, not a measured analog dropout.
        previous_start = start;
#if defined(CONFIG_SMKP4_PCM_TEST_SEQUENCE)
        constexpr bool sequence = true;
#else
        constexpr bool sequence = false;
#endif
        const int16_t* samples=pcm;
        const uint16_t previous_patch=runtime.snapshot().patch_id;
        const int64_t command_start=esp_timer_get_time();
        runtime.apply(static_cast<uint32_t>(command_start/1000));
#ifdef CONFIG_SMKP4_HARDWARE_017B_TELEMETRY
        const auto apply_us=static_cast<uint32_t>(esp_timer_get_time()-command_start);
        state.apply_total_us+=apply_us;
        ++state.apply_count;
        if(apply_us>state.apply_max_us)state.apply_max_us=apply_us;
#endif
#ifdef SMKP4_UNIFIED_ENGINE
        const bool loading=runtime.snapshot().patch_state==smk::p4::amy::PatchState::Requested;
        if(loading) {
            state.swap_free_before=heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
            state.swap_largest_before=heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
            state.swap_psram_before=heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
            state.swap_psram_largest_before=heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
            state.engine=runtime.snapshot();xQueueOverwrite(snapshots,&state);
        }
        const auto load_start=loading?esp_timer_get_time():0;
#endif
        runtime.loadPendingPatch(); // No-op in legacy profiles; worker-only in0.8.
#ifdef SMKP4_UNIFIED_ENGINE
        if(loading) {
            state.swap_last_us=static_cast<uint32_t>(esp_timer_get_time()-load_start);
            if(state.swap_last_us>state.swap_max_us)state.swap_max_us=state.swap_last_us;
            state.swap_generation_before=state.engine.generation;
            state.swap_generation_after=runtime.snapshot().generation;
            state.swap_free_after=heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
            state.swap_largest_after=heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
            state.swap_psram_after=heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
            state.swap_psram_largest_after=heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        }
#endif
        const uint32_t command_us=static_cast<uint32_t>(esp_timer_get_time()-command_start);
        state.command_total_us+=command_us;
        if(command_us>state.command_max_us) state.command_max_us=command_us;
        if((previous_patch!=runtime.snapshot().patch_id ||
            state.engine.patch_changes!=runtime.snapshot().patch_changes ||
            state.engine.patch_failures!=runtime.snapshot().patch_failures) && command_us>state.patch_max_us) state.patch_max_us=command_us;
        const int64_t dsp_start=esp_timer_get_time();
#if defined(CONFIG_SMKP4_PCM_DIAGNOSTIC)
        if(!tone.render(pcm,kBlockFrames,sequence)) { state.error=ESP_FAIL; break; }
#else
        (void)sequence;
        samples=runtime.render();
#ifdef SMKP4_UNIFIED_ENGINE
        if(!samples) { state.error=ESP_FAIL; break; }
#else
        if(!samples || runtime.snapshot().oom_count) { state.error=ESP_FAIL; break; }
#endif
#endif
        const uint32_t render_us = static_cast<uint32_t>(esp_timer_get_time() - dsp_start);
        state.render_total_us += render_us;
        ++state.blocks; // Includes generated blocks whose subsequent I2S write fails.
        if (render_us > state.render_max_us) state.render_max_us = render_us;
        if (render_us * static_cast<uint64_t>(kSampleRateHz) > kBlockFrames * 1000000ULL)
            ++state.render_deadlines;
        const int64_t dma_start=esp_timer_get_time();
        if(state.physical) {
#ifdef SMKP4_UNIFIED_ENGINE
            state.error=output.write(samples,kBlockFrames,runtime.snapshot().generation);
#else
            state.error=output.write(samples,kBlockFrames);
#endif
        }
        const uint32_t dma_us=state.physical?static_cast<uint32_t>(esp_timer_get_time()-dma_start):0;
        state.dma_total_us+=dma_us;
        if(dma_us>state.dma_max_us) state.dma_max_us=dma_us;
        const uint32_t service_us = static_cast<uint32_t>(esp_timer_get_time() - start);
        if (service_us > state.service_max_us) state.service_max_us = service_us;
        if (state.error != ESP_OK) {
            ++state.write_errors;
            if (state.error == ESP_ERR_TIMEOUT) ++state.timeouts;
            break; // Stop clocks; never loop rapidly on a failed DMA channel.
        }
        if(state.physical) {
#ifdef SMKP4_UNIFIED_ENGINE
            state.output=output.metrics();state.frames=state.output.frames;
#else
            state.frames += kBlockFrames;
#endif
        }
        state.engine=runtime.snapshot();
        state.stack_free_bytes = uxTaskGetStackHighWaterMark(nullptr);
        xQueueOverwrite(snapshots, &state); // Fixed single-element mailbox, no waiting.
        const uint32_t total_service_us=static_cast<uint32_t>(esp_timer_get_time()-start);
        if(total_service_us>state.service_max_us) state.service_max_us=total_service_us;
        // Include housekeeping/mailbox in the compute budget, excluding only
        // the measured I2S write. Published maxima can lag by one block.
        if((total_service_us-dma_us)*static_cast<uint64_t>(kSampleRateHz)>kBlockFrames*1000000ULL)
            ++state.service_deadlines;
        // Software-only sink is explicitly not a sample-rate/latency qualification.
        // Hardware production is paced solely by the I2S DMA write.
        if(!state.physical) vTaskDelay(pdMS_TO_TICKS(6)+1);
    }
    const esp_err_t stop_error = output.stop();
    if (state.error == ESP_OK) state.error = stop_error;
#if defined(CONFIG_SMKP4_PCM_WIRING_CONFIRMED) && defined(SMKP4_UNIFIED_ENGINE)
    state.output=output.metrics();
    state.frames=state.output.frames;
#endif
    runtime.end(); state.engine=runtime.snapshot();
#ifdef CONFIG_SMKP4_HARDWARE_017B_TELEMETRY
    reportHeap("owner_stopped");
#endif
    state.running = false;
    xQueueOverwrite(snapshots, &state);
    heap_caps_free(state_storage);
}
void audioTask(void*) {
    runAudio(); // RAII releases the driver before deleting the FreeRTOS task.
    vTaskDelete(nullptr);
}
}

extern "C" void app_main() {
#ifdef CONFIG_SMKP4_HARDWARE_017B_TELEMETRY
    const esp_err_t hook_error = heap_caps_register_failed_alloc_callback(countAllocationFailure);
    if (hook_error != ESP_OK) ESP_LOGE(kTag, "Allocation failure counter: %s", esp_err_to_name(hook_error));
    reportHeap("app_main");
#endif
    if (!smk::p4::reportHardware()) return;
#ifdef SMKP4_SOUND_EDITOR
    // This backend belongs to the control task. Reserve its preset and edit
    // state before AMY admission so any internal fallback is accounted for.
    using Backend = smk::p4::LocalAmyPerformanceBackend;
    void* backend_storage = heap_caps_malloc(sizeof(Backend), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    const bool backend_in_psram = backend_storage != nullptr;
    if (!backend_storage)
        backend_storage = heap_caps_malloc(sizeof(Backend), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!backend_storage) {
        ESP_LOGE(kTag, "Cannot allocate control backend (%u bytes)", unsigned(sizeof(Backend)));
        return;
    }
    ESP_LOGI(kTag, "Control backend: %u bytes in %s", unsigned(sizeof(Backend)),
             backend_in_psram ? "PSRAM" : "internal RAM");
    auto& backend = *new (backend_storage) Backend(runtime.commands());
#endif
    ESP_LOGI(kTag, "Standalone local AMY; USB opt-in; no UART, ES8311 or NS4150");
    ESP_LOGI(kTag, "PCM=%" PRIu32 "Hz signed16 stereo Philips; block=%u DMA=%ux%u MCLK=unused",
             kSampleRateHz, unsigned(kBlockFrames), kDmaDescriptors, unsigned(kBlockFrames));
    ESP_LOGI(kTag,"AMY capacity voices=%u oscs=%u amy_voices=%u synths=%u delta_reserve=%u admission_free=%u admission_largest=%u post_free=%u post_largest=%u",
             smk::p4::amy::kVoices,smk::p4::amy::kOscillators,smk::p4::amy::kAmyVoices,smk::p4::amy::kSynthCount,
             smk::p4::amy::kDeltaReserve,unsigned(smk::p4::amy::Runtime::bootFreeInternalBytes()),unsigned(smk::p4::amy::kBootLargestInternalBytes),unsigned(smk::p4::amy::kPostBootFreeInternalBytes),
             unsigned(smk::p4::amy::kPostBootLargestInternalBytes));
    snapshots = xQueueCreateStatic(1, sizeof(Snapshot), snapshot_storage, &snapshot_control);
    ESP_LOGI(kTag, "Candidate I2S (driven only when wiring confirmed) BCLK=%d WS=%d DATA=%d test_sequence=%d frequency=%dHz peak=%.2f",
             CONFIG_SMKP4_PCM_BCLK, CONFIG_SMKP4_PCM_WS, CONFIG_SMKP4_PCM_DATA,
#if defined(CONFIG_SMKP4_PCM_TEST_SEQUENCE)
             1,
#else
             0,
#endif
             CONFIG_SMKP4_PCM_TEST_HZ, double(kTestAmplitude));
    if (!snapshots) ESP_LOGE(kTag,"Snapshot mailbox creation failed; diagnostics continue without audio/USB");
#ifdef CONFIG_SMKP4_HARDWARE_017B_TELEMETRY
    reportHeap("before_owner");
#endif
    const bool owner_started=snapshots && xTaskCreate(audioTask, "amy_owner", smk::p4::amy::kOwnerStackBytes, nullptr,
                                  smk::p4::amy::kOwnerPriority, nullptr) == pdPASS;
    if (!owner_started) {
        ESP_LOGE(kTag, "AUDIO FAIL: task/mailbox creation failed");
    }
    // Let the boot owner finish before display allocations. A failed display
    // never stops the independent audio owner. No serial upload in this task.
    Snapshot initial{};
#if defined(CONFIG_SMKP4_AMY_RAM_SELF_TEST)
    constexpr unsigned boot_polls=12000; // Explicit diagnostic can render long ROM releases.
#else
    constexpr unsigned boot_polls=200;
#endif
    const bool snapshot_received=smk::p4::boot::awaitSnapshot(snapshots!=nullptr,owner_started,initial,boot_polls,
        [](Snapshot& value) { return xQueuePeek(snapshots,&value,0)==pdTRUE; },
        [] { vTaskDelay(pdMS_TO_TICKS(10)); });
    if(!snapshot_received) ESP_LOGE(kTag,"Initial audio snapshot unavailable: %s; diagnostics continue; no automatic restart",
        !snapshots?"mailbox unavailable":owner_started?"timeout":"owner task not started");
#ifdef CONFIG_SMKP4_HARDWARE_017B_TELEMETRY
    reportHeap("after_owner");
#endif
#if defined(CONFIG_SMKP4_USB_WIRING_CONFIRMED)
    // This opt-in config records operator electrical qualification and enables
    // USB mode. Compilation never supplies that qualification.
    constexpr bool usb_enabled_and_qualified=true;
#else
    constexpr bool usb_enabled_and_qualified=false;
#endif
    const auto usb_start=smk::p4::boot::usbStart(usb_enabled_and_qualified,snapshots!=nullptr,
        owner_started,snapshot_received,initial);
    ESP_LOGI(kTag,"USB boot gate: %s",smk::p4::boot::reason(usb_start));
#if defined(CONFIG_SMKP4_PCM_DIAGNOSTIC)
    constexpr bool diagnostic=true;
#else
    constexpr bool diagnostic=false;
#endif
#ifdef SMKP4_SOUND_EDITOR
    static smk::p4::NvsUserPresets user_presets;
    const bool presets_ready=user_presets.begin();
    if(!presets_ready)ESP_LOGE(kTag,"User Presets unavailable: %s; factory audio continues",esp_err_to_name(user_presets.error()));
    static smk::p4::fx::NvsFxPresets fx_presets;
    const bool fx_ready=fx_presets.begin();
    if(!fx_ready)ESP_LOGE(kTag,"User FX Presets unavailable: %s; live FX continues without persistence",esp_err_to_name(fx_presets.error()));
#endif
#ifndef SMKP4_SOUND_EDITOR
    static smk::p4::LocalAmyPerformanceBackend backend(runtime.commands());
#endif
#ifdef SMKP4_SOUND_EDITOR
    if(presets_ready)backend.presetStore(&user_presets);
    if(fx_ready)backend.fxPresetStore(&fx_presets);
#endif
    #if defined(CONFIG_SMKP4_UI_BLUEPRINT)
    if(snapshot_received) backend.publish(initial.engine,initial.running && initial.physical,initial.render_max_us,initial.render_deadlines);
    static smk::p4::UiBlueprintPerformanceAdapter adapter(backend);
    adapter.setMidiInput(runtime.usbInput());
#ifdef SMKP4_SOUND_EDITOR
    static smk::p4::performance::NvsControllerProfile controller_profile;
    adapter.setControllerProfileStore(controller_profile);
    // Open at boot, before a control-task transaction can require storage quiet.
    static smk::p4::NvsPatternStore patterns;
    if(patterns.begin()) adapter.setPatternStore(patterns);
    else ESP_LOGE(kTag,"Pattern library NVS unavailable");
    static smk::p4::NvsSceneStore scenes;
    if(scenes.begin()) adapter.setSceneStore(scenes);
    else ESP_LOGE(kTag,"Scene library NVS unavailable");
    const unsigned boot_bpm=smk::p4::tempo::NvsTempo{}.load();
    if(boot_bpm!=smk::p4::tempo::kDefaultBpm &&
       !backend.setArp(smk::p4::arp::Action::Bpm,uint8_t(boot_bpm),uint32_t(esp_timer_get_time()/1000)))
        ESP_LOGW(kTag,"Saved global tempo could not be queued");
    adapter.setTempoSaver([](unsigned bpm){ return smk::p4::tempo::NvsTempo{}.save(bpm); });
#endif
    adapter.service(static_cast<uint32_t>(esp_timer_get_time()/1000));
    static smk::p4::ui::UiBlueprint ui(adapter);
#else
    static smk::p4::PerformanceUi ui(backend);
#endif
#if defined(CONFIG_SMKP4_USB_WIRING_CONFIRMED)
#ifdef CONFIG_SMKP4_HARDWARE_017B_TELEMETRY
    reportHeap("before_usb");
#endif
#if defined(CONFIG_SMKP4_USB_MIDI_TRACE)
    runtime.usbInput().enableTrace();
#endif
    if(usb_start==smk::p4::boot::UsbStart::Ready) {
#if defined(SMKP4_SOUND_EDITOR) && defined(CONFIG_SMKP4_UI_BLUEPRINT)
        runtime.usbInput().enableControls();
#endif
        ESP_LOGI(kTag,"Starting qualified USB Host controller=%d",CONFIG_SMKP4_USB_CONTROLLER);
        if(!usb_host.begin(CONFIG_SMKP4_USB_CONTROLLER)) ESP_LOGE(kTag,"USB Host initialization failed; Touch remains available");
    } else ESP_LOGE(kTag,"USB Host not started: %s",smk::p4::boot::reason(usb_start));
#endif
#ifdef CONFIG_SMKP4_HARDWARE_017B_TELEMETRY
    reportHeap("before_display");
#endif
    const bool display_ready = smk::p4::beginDisplayTest(diagnostic);
    const bool ui_ready=display_ready && !diagnostic && ui.begin();
#ifdef CONFIG_SMKP4_BOOT_SPLASH
    static smk::p4::ui::P4mySplash splash;
    const uint32_t boot_note_on_baseline=runtime.usbInput().note_on_events.load(std::memory_order_relaxed);
    bool splash_metrics_logged=false;
    if(ui_ready) {
        smk::p4::ui::P4mySplash::Config splash_config;
        splash_config.fps=CONFIG_SMKP4_SPLASH_FPS<=20 ? 20 : 30;
        if(!splash.begin(lv_screen_active(),uint32_t(esp_timer_get_time()/1000),splash_config))
            ESP_LOGE(kTag,"P4my splash unavailable; Performance continues");
    }
#endif
    if(!display_ready || (!diagnostic && !ui_ready)) ESP_LOGE(kTag,"Display/UI failed; audio owner continues");
#ifdef CONFIG_SMKP4_HARDWARE_017B_TELEMETRY
    reportHeap("after_display");
#endif
#if defined(CONFIG_SMKP4_CAPTURE_GUITION_JC4880P443C_I_W)
    if (const auto bus_error = guition::i2c_begin(); bus_error != ESP_OK)
        ESP_LOGW(kTag, "Shared I2C unavailable: %s", esp_err_to_name(bus_error));
    const auto capture_error = smk::p4::capture::startWorker(
        guition::i2c_bus(), initial.tx_port, smk::p4::amy::kPostBootFreeInternalBytes,
        smk::p4::amy::kPostBootLargestInternalBytes);
    if (capture_error != ESP_OK)
        ESP_LOGW(kTag, "Capture worker unavailable: %s", esp_err_to_name(capture_error));
#elif defined(CONFIG_SMKP4_AUDIO_CAPTURE)
    {
        using namespace smk::p4::capture;
        Capture capture(psramMemory(), clockUs);
        capture.begin(nullptr, smk::p4::audio::kSampleRateHz, I2sRx::kBlockFrames);
        report(capture, "unverified_board", nullptr);
    }
#endif
#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
    if (ui_ready) smk::p4::sample::beginSamplePanel(capture_error == ESP_OK, [] {
        runtime.commands().panic();
    });
#endif
    TickType_t last_report = xTaskGetTickCount();
    for (;;) {
#ifdef CONFIG_SMKP4_CAPTURE_GUITION_JC4880P443C_I_W
        smk::p4::capture::serviceCaptureConsole();
#endif
        Snapshot current{};
        if(snapshots && xQueuePeek(snapshots,&current,0)==pdTRUE)
            backend.publish(current.engine,current.running && current.physical,current.render_max_us,current.render_deadlines);
#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
        smk::p4::sample::confirmed = current.engine.sample_engine;
#endif
        backend.publishMidi(usb_host.state()==smk::p4::usb::Host::State::Connected,
            usb_host.state()==smk::p4::usb::Host::State::Error,runtime.usbInput().events.load());
#ifdef CONFIG_SMKP4_BOOT_SPLASH
        if(splash.active()) {
            const uint32_t splash_now_ms=uint32_t(esp_timer_get_time()/1000);
            // Only the control/LVGL owner touches the overlay. Readiness is real.
            splash.setEngineReady(current.engine.ready,splash_now_ms);
            if(current.error!=ESP_OK) splash.setEngineError(true,splash_now_ms);
            if(runtime.usbInput().note_on_events.load(std::memory_order_relaxed)!=boot_note_on_baseline) {
                splash.requestDismiss(smk::p4::ui::P4mySplash::DismissReason::MidiNoteOn,splash_now_ms);
            }
            splash.service(splash_now_ms);
            if(!splash.active() && !splash_metrics_logged) {
                splash_metrics_logged=true;
                const auto& m=splash.metrics();
                ESP_LOGI(kTag,"SPLASH_DONE dur_ms=%lu ready_ms=%lu reason=%u frames=%lu waves=%lu render_avg_us=%lu render_max_us=%lu",
                    (unsigned long)m.effective_duration_ms,(unsigned long)m.engine_ready_ms,
                    unsigned(m.dismiss_reason),(unsigned long)m.frames_rendered,(unsigned long)m.wave_updates,
                    (unsigned long)(m.frames_rendered?m.render_total_us/m.frames_rendered:0),
                    (unsigned long)m.render_max_us);
            }
        }
#endif
        if (display_ready) smk::p4::serviceDisplayTest();
        if(ui_ready) ui.service(static_cast<uint32_t>(esp_timer_get_time()/1000));
#ifdef CONFIG_SMKP4_SAMPLE_ENGINE
        if (ui_ready) smk::p4::sample::serviceSamplePanel();
#endif
        if (xTaskGetTickCount() - last_report >= pdMS_TO_TICKS(smk::p4::config::kDiagnosticsIntervalMs)) {
            last_report = xTaskGetTickCount();
#ifdef CONFIG_SMKP4_HARDWARE_017B_TELEMETRY
            reportHeap("steady");
            ESP_LOGI(kTag, "BOOT_STACK control_free=%u", unsigned(uxTaskGetStackHighWaterMark(nullptr)));
#endif
            Snapshot state{};
            if (snapshots && xQueuePeek(snapshots, &state, 0) == pdTRUE) {
#if !defined(CONFIG_SMKP4_PCM_DIAGNOSTIC)
                ESP_LOGI(kTag,"ADMISSION free=%lu largest=%lu required=%u admitted=%d engine_free=%lu engine_largest=%lu",
                    (unsigned long)state.boot_free,(unsigned long)state.boot_largest,
                    unsigned(smk::p4::amy::Runtime::bootFreeInternalBytes()),state.boot_admitted,
                    (unsigned long)state.engine_free,(unsigned long)state.engine_largest);
#endif
                ESP_LOGI(kTag, "AUDIO %s frames_written=%" PRIu64 " blocks_rendered=%" PRIu32
                         " render_avg_us=%" PRIu64 " render_max_us=%" PRIu32
                         " render_deadlines=%" PRIu32 " service_max_us=%" PRIu32
                         " refill_risks=%" PRIu32 " write_errors=%" PRIu32 " timeouts=%" PRIu32
                         " stack_free_bytes=%u error=%s DMA_underruns=UNMEASURED",
                         state.running ? (state.physical?"I2S_PRODUCING":"RAM_ONLY") : "FAIL", state.frames, state.blocks,
                         state.blocks ? state.render_total_us / state.blocks : 0, state.render_max_us,
                         state.render_deadlines, state.service_max_us, state.refill_risks,
                         state.write_errors, state.timeouts, state.stack_free_bytes, esp_err_to_name(state.error));
                ESP_LOGI(kTag,"ENGINE ready=%d patch=%u notes=%lu peak=%lu clipped=%lu oom=%lu queue=%lu high=%lu overflow=%lu expired=%lu latency_max_ms=%lu cmd_avg/max=%llu/%lu dsp_avg/max=%llu/%lu compute_deadlines=%lu patch_max_us=%lu dma_avg/max=%llu/%lu",
                    state.engine.ready,state.engine.patch_id,(unsigned long)state.engine.active_notes,
                    (unsigned long)state.engine.peak,(unsigned long)state.engine.clipped,(unsigned long)state.engine.oom_count,
                    (unsigned long)runtime.commands().depth(),(unsigned long)state.engine.queue_high_water,(unsigned long)runtime.commands().overflows(),
                    (unsigned long)state.engine.expired_notes,(unsigned long)state.engine.command_latency_max_ms,
                    (unsigned long long)(state.blocks?state.command_total_us/state.blocks:0),(unsigned long)state.command_max_us,
                    (unsigned long long)(state.blocks?state.render_total_us/state.blocks:0),(unsigned long)state.render_max_us,
                    (unsigned long)state.service_deadlines,(unsigned long)state.patch_max_us,
                    (unsigned long long)(state.blocks?state.dma_total_us/state.blocks:0),(unsigned long)state.dma_max_us);
#ifdef SMKP4_UNIFIED_ENGINE
                ESP_LOGI(kTag,"PATCH08 state=%u requested=%u confirmed=%u error=%ld changes=%lu failures=%lu; worker dma_* above=enqueue pacing, not physical I2S",
                    unsigned(state.engine.patch_state),state.engine.requested_patch_id,state.engine.patch_id,
                    long(state.engine.patch_error),(unsigned long)state.engine.patch_changes,(unsigned long)state.engine.patch_failures);
#ifdef SMKP4_HARMONY
#ifdef SMKP4_SOUND_EDITOR
                const auto& scene=state.engine.scene;
                ESP_LOGI(kTag,"SCENE token=%lu generation=%lu phase=%u requested_slot=%u active_slot=%u effective=%x applied=%x error=%u patch_error=%ld",
                    (unsigned long)scene.token,(unsigned long)scene.generation,unsigned(scene.phase),
                    unsigned(scene.pending),unsigned(scene.active),unsigned(scene.effective),unsigned(scene.applied_domains),
                    unsigned(scene.error),long(scene.patch_error));
#ifdef CONFIG_SMKP4_HARDWARE_017B_TELEMETRY
                ESP_LOGI(kTag,"BENCH_SCENE token=%lu due_phase=%llu applied_phase=%llu units_per_frame=%lu request_ms=%lu start_ms=%lu elapsed_us=%lu",
                    (unsigned long)scene.token,(unsigned long long)scene.due_phase,(unsigned long long)scene.applied_phase,
                    (unsigned long)scene.bench_units_per_frame,(unsigned long)scene.bench_request_ms,
                    (unsigned long)scene.bench_start_ms,(unsigned long)scene.bench_elapsed_us);
#endif
                const auto& arp=state.engine.arp;
                ESP_LOGI(kTag,"ARP015 enabled=%d armed=%d gate=%d bpm=%u inputs=%u steps=%u rejected=%lu service_max_us=%lu",
                    arp.config.enabled,arp.armed,arp.sounding,arp.tempo.bpm,arp.held_count,arp.length,
                    (unsigned long)arp.rejected,(unsigned long)state.engine.arp_service_max_us);
                const auto& sequencer=state.engine.sequencer;
                ESP_LOGI(kTag,"SEQ016C playing=%d step=%u length=%u mode=%u cursor=%u live=%d transpose=%d smk25=%d cmd_errors=%lu routing_errors=%lu overflow=%lu voice_drops=%lu",
                    sequencer.playing,unsigned(sequencer.current_step),unsigned(sequencer.pattern_length),
                    unsigned(sequencer.midi.mode),unsigned(sequencer.midi.selected),sequencer.midi.live,
                    sequencer.midi.effective,sequencer.midi.smk_connected,(unsigned long)sequencer.errors,
                    (unsigned long)sequencer.midi.routing_errors,(unsigned long)runtime.commands().sequencer.overflows(),
                    (unsigned long)sequencer.voice_drops);
                const auto& fx=state.engine.fx;
                ESP_LOGI(kTag,"TEMPO0151 tick=%llu revision=%lu mode=%u division=%u manual_ms=%.2f target_ms=%.2f dsp_ms=%.2f out_of_range=%d snapshot_bytes=%u command_bytes=%u fx_request_bytes=%u",
                    (unsigned long long)arp.tempo.tick(),(unsigned long)arp.tempo.revision,
                    unsigned(fx.config.delay_mode),unsigned(fx.config.delay_division),double(fx.config.delay_time_ms),
                    double(fx.delay_target_ms),double(fx.delay_dsp_ms),fx.delay_out_of_range,
                    unsigned(sizeof(state.engine)),unsigned(sizeof(smk::p4::amy::Command)),unsigned(sizeof(smk::p4::fx::FxRequest)));
                ESP_LOGI(kTag,"EDIT011 patch=%u epoch=%lu revision=%lu request=%lu mask=%lx compare=%d dirty=%d available=%lx errors=%lu apply_max_us=%lu quiet=%d coalesced=%lu",
                    state.engine.edit.patch,(unsigned long)state.engine.edit.epoch,(unsigned long)state.engine.edit.revision,
                    (unsigned long)state.engine.edit.request,(unsigned long)state.engine.edit.mask,state.engine.edit.compare,state.engine.edit.dirty,
                    (unsigned long)state.engine.edit.available,(unsigned long)state.engine.edit.errors,(unsigned long)state.engine.edit.apply_max_us,
                    state.engine.storage_quiet,(unsigned long)backend.editCoalesced());
#endif
                ESP_LOGI(kTag,"HARMONY09 revision=%lu groups=%lu rejected=%lu errors=%lu transform_max_us=%lu admission_max_us=%lu",
                    (unsigned long)state.engine.harmony_revision,(unsigned long)state.engine.groups_admitted,
                    (unsigned long)state.engine.groups_rejected,(unsigned long)state.engine.harmony_errors,
                    (unsigned long)state.engine.transform_max_us,(unsigned long)state.engine.admission_max_us);
#endif
                ESP_LOGI(kTag,"GAP09 boot=%lu patch=%lu panic=%lu stale=%lu unexpected_active=%lu other=%lu stale_discarded=%lu",
                    (unsigned long)state.output.gaps.boot,(unsigned long)state.output.gaps.patch,
                    (unsigned long)state.output.gaps.panic,(unsigned long)state.output.gaps.stale,
                    (unsigned long)state.output.gaps.unexpected_active,(unsigned long)state.output.gaps.other,
                    (unsigned long)state.output.stale_discarded);
                ESP_LOGI(kTag,"OUTPUT08 frames=%llu blocks=%lu gaps=%lu barriers=%lu write_avg/max_us=%llu/%lu errors=%lu timeouts=%lu refill_risks=%lu stack_free=%lu underruns=UNMEASURED refill_gap_max_us=%lu",
                    (unsigned long long)state.output.frames,(unsigned long)state.output.blocks,(unsigned long)state.output.silence_blocks,
                    (unsigned long)state.output.barriers,(unsigned long long)(state.output.blocks?state.output.write_total_us/state.output.blocks:0),
                    (unsigned long)state.output.write_max_us,(unsigned long)state.output.write_errors,(unsigned long)state.output.timeouts,
                    (unsigned long)state.output.refill_risks,(unsigned long)state.output.stack_free,
                    (unsigned long)state.output.refill_gap_max_us);
#ifdef CONFIG_SMKP4_HARDWARE_017B_TELEMETRY
                ESP_LOGI(kTag,"BENCH_AUDIO apply_count=%lu apply_avg_us=%llu apply_max_us=%lu generation=%lu ramps=%lu patch_gap_blocks=%lu patch_gap_max_blocks=%lu loads=%lu global_panics=%lu usb_invalidations=%lu",
                    (unsigned long)state.apply_count,
                    (unsigned long long)(state.apply_count?state.apply_total_us/state.apply_count:0),
                    (unsigned long)state.apply_max_us,(unsigned long)state.engine.generation,
                    (unsigned long)state.output.ramps,(unsigned long)state.output.patch_gap_blocks,
                    (unsigned long)state.output.patch_gap_max_blocks,
                    (unsigned long)state.engine.bench_load_attempts,(unsigned long)state.engine.bench_global_panics,
                    (unsigned long)state.engine.bench_usb_invalidations);
#endif
                ESP_LOGI(kTag,"PATCH_LOAD last_us=%lu max_us=%lu generation_before=%lu generation_after=%lu",
                    (unsigned long)state.swap_last_us,(unsigned long)state.swap_max_us,
                    (unsigned long)state.swap_generation_before,(unsigned long)state.swap_generation_after);
                ESP_LOGI(kTag,"SWAP08 changes=%lu failures=%lu internal_before/free_largest=%lu/%lu after=%lu/%lu psram_before/free_largest=%lu/%lu after=%lu/%lu",
                    (unsigned long)state.engine.patch_changes,(unsigned long)state.engine.patch_failures,
                    (unsigned long)state.swap_free_before,(unsigned long)state.swap_largest_before,
                    (unsigned long)state.swap_free_after,(unsigned long)state.swap_largest_after,
                    (unsigned long)state.swap_psram_before,(unsigned long)state.swap_psram_largest_before,
                    (unsigned long)state.swap_psram_after,(unsigned long)state.swap_psram_largest_after);
#endif
            }
#ifdef CONFIG_SMKP4_HARDWARE_017B_TELEMETRY
            char elf_sha[65]{};
            const auto* descriptor=esp_app_get_description();
            constexpr char hex[]="0123456789abcdef";
            for(unsigned i=0;i<32;++i) {
                const auto byte=descriptor->app_elf_sha256[i];
                elf_sha[2*i]=hex[byte>>4];
                elf_sha[2*i+1]=hex[byte&15];
            }
            ESP_LOGI(kTag,"BENCH_ID schema=1 version=0.17B profile=guition-editor-8-bench elf_sha256=%s",elf_sha);
#endif
            smk::p4::reportMemory();
#if defined(SMKP4_SOUND_EDITOR) && defined(CONFIG_SMKP4_PCM_WIRING_CONFIRMED)
            nvs_stats_t nvs{};
            const auto nvs_error=nvs_get_stats(nullptr,&nvs);
            ESP_LOGI(kTag,"NVS status=%s used_entries=%u free_entries=%u total_entries=%u",
                esp_err_to_name(nvs_error),unsigned(nvs.used_entries),unsigned(nvs.free_entries),
                unsigned(nvs.total_entries));
#endif
#if defined(CONFIG_SMKP4_UI_BLUEPRINT)
            if(ui_ready) {
                lv_mem_monitor_t memory{}; lv_mem_monitor(&memory);
                auto& d=adapter.model().diagnostics();
                d.memory_valid=true;
                d.lvgl_free_bytes=memory.free_size; d.lvgl_largest_block=memory.free_biggest_size;
                d.lvgl_peak_used=memory.max_used; d.lvgl_frag_pct=memory.frag_pct;
                d.free_internal_ram=heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
                d.free_psram=heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
                ESP_LOGI(kTag,"UI_BLUEPRINT stack_free_bytes=%u screen_switches=%lu lvgl_free=%u lvgl_largest=%u lvgl_peak_used=%u",
                    unsigned(uxTaskGetStackHighWaterMark(nullptr)),(unsigned long)d.screen_switches,
                    unsigned(memory.free_size),unsigned(memory.free_biggest_size),unsigned(memory.max_used));
                adapter.model().bumpRevision();
            }
#endif
#if defined(CONFIG_SMKP4_USB_MIDI_TRACE)
            smk::p4::amy::UsbInput::Trace trace;
            for(unsigned i=0;i<4 && runtime.usbInput().popTrace(trace);++i)
                ESP_LOGI(kTag,"MIDI_TRACE t_ms=%lu bytes=%u cable=%u channel=%u packet=%02x %02x %02x %02x trace_dropped=%lu",
                    (unsigned long)trace.timestamp_ms,unsigned(trace.valid_bytes),unsigned(trace.packet[0]>>4),unsigned((trace.packet[1]&15)+1),
                    trace.packet[0],trace.packet[1],trace.packet[2],trace.packet[3],(unsigned long)runtime.usbInput().trace_dropped.load());
#endif
            ESP_LOGI(kTag,"USB state=%u connects=%lu disconnects=%lu errors=%lu events=%lu parse_errors=%lu ignored_cable_packets=%lu dropped=%lu queue=%lu overflow=%lu control_dropped=%lu stack_free=%lu polyphony_rejected=%lu",
                unsigned(usb_host.state()),(unsigned long)usb_host.connects(),(unsigned long)usb_host.disconnects(),
                (unsigned long)usb_host.errors(),(unsigned long)runtime.usbInput().events.load(),
                (unsigned long)runtime.usbInput().parse_errors.load(),(unsigned long)runtime.usbInput().ignored_cable_packets.load(),
                (unsigned long)runtime.usbInput().dropped.load(),
                (unsigned long)runtime.usbInput().commands.depth(),(unsigned long)runtime.usbInput().commands.overflows(),
                (unsigned long)runtime.usbInput().controlDrops(),
                (unsigned long)usb_host.stackFree(),(unsigned long)state.engine.polyphony_rejected);
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
