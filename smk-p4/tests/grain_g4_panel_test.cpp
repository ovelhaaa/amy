#include "lvgl.h"
#include "engine_router.h"
#include "sample_midi.h"
#include "sample_panel.h"
#include "sample_library.h"
#include "usb_input.h"

#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace smk::p4;
namespace {

constexpr unsigned kWidth = 800, kHeight = 480, kFrames = 48000;
std::array<uint16_t, kWidth * kHeight> framebuffer;
std::array<int16_t, kFrames> fixture_pcm;
sample::Router router(sample::samples);
capture::Catalog catalog;
sample::Waveform waveform;
capture::LibraryAction last_library{};
capture::RecordingControls recording{5, 30, 0, 0, 0, 0, true};
capture::Command last_recording;
bool panic_called = false;

lv_obj_t* find(lv_obj_t* root, const char* text) {
    if (lv_obj_check_type(root, &lv_label_class) && !std::strcmp(lv_label_get_text(root), text)) return root;
    for (unsigned i = 0; i < lv_obj_get_child_count(root); ++i)
        if (auto* child = find(lv_obj_get_child(root, int32_t(i)), text)) return child;
    return nullptr;
}

lv_obj_t* findDropdown(lv_obj_t* root, const char* options) {
    if (lv_obj_check_type(root, &lv_dropdown_class) && !std::strcmp(lv_dropdown_get_options(root), options)) return root;
    for (unsigned i = 0; i < lv_obj_get_child_count(root); ++i)
        if (auto* child = findDropdown(lv_obj_get_child(root, int32_t(i)), options)) return child;
    return nullptr;
}

lv_obj_t* button(const char* text) {
    auto* label = find(lv_layer_top(), text);
    assert(label);
    return lv_obj_get_parent(label);
}

void press(const char* text) {
    auto* object = button(text);
    assert(!lv_obj_has_state(object, LV_STATE_DISABLED));
    assert(!lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN));
    lv_obj_send_event(object, LV_EVENT_CLICKED, nullptr);
}

void choose(const char* options, unsigned index) {
    auto* dropdown = findDropdown(lv_layer_top(), options);
    assert(dropdown && !lv_obj_has_flag(dropdown, LV_OBJ_FLAG_HIDDEN));
    lv_dropdown_set_selected(dropdown, index);
    lv_obj_send_event(dropdown, LV_EVENT_VALUE_CHANGED, nullptr);
}

void audio(unsigned blocks = 1) {
    int16_t output[256 * 2];
    for (unsigned i = 0; i < blocks; ++i) {
        router.beginBlock();
        sample::Command command{};
        while (sample::commands.pop(command)) router.command(command);
        router.render(output, 256);
        router.finishBlock(output, 256);
        router.publishGrainVisual(256);
    }
    sample::confirmed = router.status();
}

void refresh() {
    lv_tick_inc(130);
    sample::serviceSamplePanel();
    lv_timer_handler();
}

void captureScreen(const char* name) {
    char path[128];
    std::snprintf(path, sizeof path, "build/g1/%s.ppm", name);
    auto* output = std::fopen(path, "wb");
    assert(output);
    std::fprintf(output, "P6\n%u %u\n255\n", kWidth, kHeight);
    for (const auto color : framebuffer) {
        const uint8_t rgb[]{uint8_t(((color >> 11) & 31) * 255 / 31),
                            uint8_t(((color >> 5) & 63) * 255 / 63), uint8_t((color & 31) * 255 / 31)};
        assert(std::fwrite(rgb, sizeof rgb, 1, output) == 1);
    }
    assert(std::fclose(output) == 0);
}

void verifyMidi() {
    using namespace sample;
    GrainMidi mapper;
    unsigned id = 0;
    uint8_t output = 0;
    const auto status = router.status();
    for (unsigned page = 0; page < kGrainPages; ++page) {
        assert(selectGrainMidiPage(page));
        mapper.sync(status.generation, 1, 1, 0);
        for (const auto base : {21u, 29u}) {
            for (unsigned i = 0; i < kGrainKnobs; ++i) {
                const auto target = status.grain_controls[page * kGrainKnobs + i];
                const auto cc = uint8_t(base + i);
                assert(!mapper.map(0, 0, cc, target, status, id, output));
                assert(mapper.map(0, 0, cc, target == 127 ? 100 : 127, status, id, output));
                assert(id == page * kGrainKnobs + i);
            }
        }
    }
    assert(!selectGrainMidiPage(3));
    assert(!mapper.map(1, 0, 21, 0, status, id, output));
    assert(!mapper.map(0, 9, 21, 0, status, id, output));
    assert(!mapper.map(0, 0, 37, 0, status, id, output));
    assert(touchGrainControl(16, 30));
    assert(!mapper.map(0, 0, 29, 126, status, id, output));
    mapper.sync(status.generation + 1, 2, 2, 1);
    assert(!mapper.map(0, 0, 29, 126, status, id, output));

    amy::UsbInput usb;
    usb.enableControls();
    usb.setLegacyProfile(true);
    usb.identifyDevice(0x4353, 0x4b4d);
    usb.setGrainActive(true);
    usb.setGrainPads(true);
    const auto packet = [&](bool down, uint8_t note) {
        const uint8_t bytes[]{uint8_t(down ? 9 : 8), uint8_t(down ? 0x99 : 0x89), note, uint8_t(down ? 127 : 0)};
        assert(usb.packet(bytes, 1));
    };
    amy::MidiControlEvent event;
    amy::Command musical;
    packet(true, 36);
    assert(!usb.popControl(event) && usb.commands.pop(musical) && musical.id == 36);
    packet(true, 44);
    assert(!usb.commands.pop(musical) && usb.popControl(event) && event.kind == amy::MidiControlKind::GrainPadOn);
    packet(true, 44);
    assert(!usb.popControl(event));
    usb.setGrainPads(false);
    packet(false, 44);
    assert(usb.popControl(event) && event.kind == amy::MidiControlKind::GrainPadOff && !usb.commands.pop(musical));
    packet(true, 44);
    assert(!usb.popControl(event) && usb.commands.pop(musical));
    usb.setGrainPads(true);
    packet(false, 44);
    assert(!usb.popControl(event) && usb.commands.pop(musical) && musical.type == amy::CommandType::NoteOff);
    usb.setGrainActive(false);
    packet(true, 44);
    assert(usb.popControl(event) && event.kind == amy::MidiControlKind::PadOn && !usb.commands.pop(musical));
}

} // namespace

bool capture::requestLibrary(capture::LibraryAction action, unsigned, unsigned) { last_library = action; return true; }
bool capture::readCatalog(capture::Catalog& value) { value = catalog; return true; }
bool capture::readWaveform(sample::Waveform& value) { value = waveform; return true; }
bool capture::readRecordingControls(capture::RecordingControls& value) { value = recording; return true; }
bool capture::requestRecording(capture::Command command) {
    last_recording = command;
    if (command.action == capture::Action::Start) recording.active = true;
    if (command.action == capture::Action::Stop) { recording.active = false; recording.take = true; }
    return true;
}

int main() {
    lv_init();
    auto* display = lv_display_create(kWidth, kHeight);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, framebuffer.data(), nullptr, sizeof framebuffer, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t*, uint8_t*) { lv_display_flush_ready(d); });
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_hex(0xf7f3e9), 0);
    sample::beginSamplePanel(true, [] { panic_called = true; router.panic(); });
    press("SAMPLE");
    refresh();
    assert(lv_obj_has_state(button("GRAIN"), LV_STATE_DISABLED));
    catalog.checked = true;
    refresh();
    captureScreen("g4-source-unavailable");
    catalog.available = true;
    catalog.revision = 1;
    catalog.count = 2;
    std::strcpy(catalog.files[0].name, "Voice 01.wav");
    std::strcpy(catalog.files[1].name, "Drone 02.wav");
    refresh();
    auto* files = findDropdown(lv_layer_top(), "Voice 01.wav\nDrone 02.wav");
    assert(files);
    lv_dropdown_open(files);
    refresh();
    captureScreen("g4-source-browser");
    lv_dropdown_close(files);
    press("Recording");
    refresh();
    press("REC");
    assert(last_recording.action == capture::Action::Start);
    refresh();
    assert(lv_obj_has_state(button("REC"), LV_STATE_DISABLED));
    assert(!lv_obj_has_state(button("STOP REC"), LV_STATE_DISABLED));
    refresh();
    captureScreen("g4-recording");
    press("STOP REC");
    assert(last_recording.action == capture::Action::Stop);
    refresh();
    press("Voltar");
    refresh();
    press("Fixture");
    assert(last_library == capture::LibraryAction::Fixture);
    for (unsigned i = 0; i < kFrames; ++i) {
        const auto envelope = 0.4 + 0.6 * std::sin(i * 0.0001) * std::sin(i * 0.0001);
        fixture_pcm[i] = int16_t(std::sin(i * 0.029) * envelope * 30000);
    }
    sample::View view{fixture_pcm.data(), kFrames, 48000};
    std::strcpy(view.name, "Bench fixture");
    assert(sample::samples.offer(view, nullptr, &waveform.generation));
    sample::summarize(view, waveform);
    audio();
    refresh();
    press("GRAIN");
    audio();
    assert(sample::confirmed.transitioning);
    refresh();
    captureScreen("g4-engine-transition");
    audio();
    assert(sample::confirmed.engine == sample::Engine::Granular);
    refresh();
    assert(sample::touchGrainControl(0, 70));
    audio();
    assert(sample::confirmed.grain_controls[0] == 70);
    router.note(1, 60, 105, 0);
    router.note(2, 67, 100, 0);
    audio(22);
    refresh();
    assert(sample::confirmed.grains && sample::confirmed.sample.pcm == nullptr);
    captureScreen("g4-grains");
    press("FREEZE");
    audio();
    refresh();
    assert(sample::confirmed.frozen);
    captureScreen("g4-freeze");
    choose("View GRAIN\nView SAMPLE\nView SHAPE", 1);
    assert(sample::grain_midi_page == 0);
    refresh();
    captureScreen("g4-sample");
    choose("View GRAIN\nView SAMPLE\nView SHAPE", 2);
    choose("MIDI GRAIN\nMIDI SAMPLE\nMIDI SHAPE", 1);
    choose("MUSIC\nGRAIN CONTROL", 1);
    assert(sample::grain_midi_page == 1 && sample::grain_pad_controls);
    refresh();
    captureScreen("g4-shape-midi-pads");
    char pool[40];
    std::snprintf(pool, sizeof pool, "GRAINS %u/%u%s", sample::confirmed.grains, sample::confirmed.grain_pool,
                  sample::confirmed.grain_guard < .99f ? " !" : "");
    auto* performance = find(lv_layer_top(), pool);
    assert(performance);
    lv_obj_send_event(performance, LV_EVENT_CLICKED, nullptr);
    refresh();
    captureScreen("g4-diagnostics");
    press("Voltar");
    refresh();
    press("PANIC");
    audio();
    assert(panic_called && !sample::confirmed.grains);
    verifyMidi();
    std::puts("PASS G4 LVGL real engine, waveform, Freeze, page independence, SMK25 banks/pads, Panic");
}
