#include "sample_panel.h"
#include "sample_library.h"
#include "sample_midi.h"
#ifdef CONFIG_SMKP4_SAMPLE_G2
#include "pcm_dsp.h"
#endif

#include <cstdio>
#include <cstring>
#include "lvgl.h"

namespace smk::p4::sample {
namespace {

using capture::LibraryAction;

struct Slider {
    lv_obj_t* object = nullptr;
    uint8_t id = 0;
    lv_obj_t* label = nullptr;
};
#ifdef CONFIG_SMKP4_SAMPLE_G2
Slider sliders[8];
Waveform waveform;
lv_obj_t *wave_area, *controls, *mode, *profile, *quality, *performance;
unsigned page = 0;
#ifdef CONFIG_SMKP4_GRANULAR_G3
unsigned grain_page = 0;
lv_obj_t *grain_select, *freeze, *hold, *panic_button, *grain_pages, *midi_pages, *grain_reverse, *pad_profile;
lv_obj_t *grain_diagnostics, *grain_diagnostics_text;
uint32_t shown_grain_generation = 0;
uint64_t last_grain_fired = 0, last_grain_frames = 0;
float effective_grain_rate = 0;
bool grain_visual_dirty = false;
void (*request_panic)() = nullptr;
GrainVisual grain_visual;
bool showing_grain = false;

bool grainActive() { return confirmed.engine == Engine::Granular; }

void visible(lv_obj_t* object, bool show) {
    if (show) lv_obj_remove_flag(object, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(object, LV_OBJ_FLAG_HIDDEN);
}

void buttonText(lv_obj_t* object, const char* text) {
    auto* label = lv_obj_get_child(object, 0);
    if (std::strcmp(lv_label_get_text(label), text)) lv_label_set_text(label, text);
}
#endif
#else
Slider sliders[]{{nullptr,0},{nullptr,1},{nullptr,4},{nullptr,5},{nullptr,6},{nullptr,7}};
#endif
capture::Catalog catalog;
lv_obj_t *panel, *text, *sd, *files, *load, *pcm, *play, *reverse, *launcher;
#if defined(CONFIG_SMKP4_GRANULAR_G3) && defined(CONFIG_SMKP4_CAPTURE_GUITION_JC4880P443C_I_W)
lv_obj_t *recording_button, *recording_panel, *recording_status, *recording_length, *recording_start,
         *recording_stop, *recording_use, *recording_save, *recording_discard;
bool confirm_discard = false;
#endif
uint32_t last_update = 0;
char last_summary[190]{}, last_sd[100]{};
bool storage = false, updating = false;

lv_obj_t* button(lv_obj_t* parent, const char* name, int x, int y, int width,
                 lv_event_cb_t action, void* context = nullptr) {
    auto* object = lv_button_create(parent);
    lv_obj_set_pos(object, x, y);
    lv_obj_set_size(object, width, 42);
    lv_obj_set_style_bg_color(object, lv_color_hex(0xba4c20), LV_PART_MAIN);
#ifdef CONFIG_SMKP4_GRANULAR_G3
    lv_obj_set_style_pad_all(object, 2, LV_PART_MAIN);
#endif
    auto* label = lv_label_create(object);
    lv_label_set_text(label, name);
    lv_obj_center(label);
    lv_obj_add_event_cb(object, action, LV_EVENT_CLICKED, context);
    return object;
}

void disable(lv_obj_t* object, bool disabled) {
    if (disabled) {
        if (!lv_obj_has_state(object, LV_STATE_DISABLED)) lv_obj_add_state(object, LV_STATE_DISABLED);
    } else if (lv_obj_has_state(object, LV_STATE_DISABLED)) {
        lv_obj_remove_state(object, LV_STATE_DISABLED);
    }
}

void engineAction(lv_event_t* event) {
    const auto action = *static_cast<const Action*>(lv_event_get_user_data(event));
#ifdef CONFIG_SMKP4_GRANULAR_G3
    if (action == Action::Play && grainActive()) {
        request(Action::GrainPlay);
        return;
    }
#endif
    request(action, action == Action::Reverse ? !confirmed.parameters.reverse : 0);
}

void libraryAction(lv_event_t* event) {
    const auto action = *static_cast<const LibraryAction*>(lv_event_get_user_data(event));
    capture::requestLibrary(action, lv_dropdown_get_selected(files), catalog.revision);
}

void sliderAction(lv_event_t* event) {
    if (updating) return;
    auto& slider = *static_cast<Slider*>(lv_event_get_user_data(event));
    const auto value = uint8_t(lv_slider_get_value(slider.object));
#ifdef CONFIG_SMKP4_GRANULAR_G3
    if (showing_grain) {
        if (grainActive() && !confirmed.transitioning) touchGrainControl(slider.id, value);
        return;
    }
    if (grainActive() || confirmed.transitioning) return;
#endif
    request(Action::Knob, value, slider.id);
}

#ifdef CONFIG_SMKP4_SAMPLE_G2
void drawWaveform(lv_event_t* event) {
    const auto& state = confirmed;
    if (!state.sample.frames || state.sample.generation != waveform.generation) return;
    lv_area_t area;
    lv_obj_get_coords(wave_area, &area);
    const auto width = lv_area_get_width(&area), height = lv_area_get_height(&area);
    auto* layer = lv_event_get_layer(event);
    const auto x = [&](double frame) {
        return area.x1 + int(std::clamp(frame / state.sample.frames, 0., 1.) * (width - 1));
    };
    auto region = playbackRegion(state.sample, state.parameters);
#ifdef CONFIG_SMKP4_GRANULAR_G3
    if (grainActive()) region = {state.grain_region_start, state.grain_region_end};
#endif
    const auto loop = subregion(region, state.parameters.loop_start, state.parameters.loop_end);
    bool highlight = !state.parameters.one_shot && state.parameters.loop != LoopMode::Off;
    auto selected = loop;
#ifdef CONFIG_SMKP4_GRANULAR_G3
    if (grainActive()) { highlight = true; selected = region; }
#endif
    if (highlight) {
        lv_draw_rect_dsc_t fill;
        lv_draw_rect_dsc_init(&fill);
        fill.bg_color = lv_color_hex(0x683822);
        const lv_area_t bounds{x(selected.begin), area.y1 + 1, x(selected.end), area.y2 - 1};
        lv_draw_rect(layer, &fill, &bounds);
#ifdef CONFIG_SMKP4_GRANULAR_G3
        if (grainActive() && region.size()) {
            const double center = std::clamp(state.position, double(region.begin), double(region.end));
            const double reach = double(state.grain_spray) * (region.size() - 1);
            fill.bg_color = lv_color_hex(0x97502b);
            for (int wrap = -1; wrap <= 1; ++wrap) {
                const double shifted = center + wrap * double(region.size());
                const double first = std::max(double(region.begin), shifted - reach);
                const double last = std::min(double(region.end), shifted + reach);
                if (last <= first) continue;
                const lv_area_t spray{x(first), area.y1 + 2, x(last), area.y2 - 2};
                lv_draw_rect(layer, &fill, &spray);
            }
        }
#endif
    }
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = lv_color_hex(0xf7f3e9);
    const int middle = area.y1 + height / 2;
    for (unsigned bin = 0; bin < Waveform::kBins; ++bin) {
        const int px = area.x1 + int(bin * unsigned(width - 1) / Waveform::kBins);
        const auto peak = waveform.peaks[bin];
        const auto y = [&](int16_t amplitude) { return middle - amplitude * (height / 2 - 2) / 32768; };
        line.p1 = {px, y(peak.high)};
        line.p2 = {px, std::max(y(peak.high) + 1, y(peak.low))};
        lv_draw_line(layer, &line);
    }
    const auto marker = [&](double frame, int offset, uint32_t color) {
        line.color = lv_color_hex(color);
        line.p1 = {x(frame), area.y1 + offset};
        line.p2 = {x(frame), area.y2 - offset};
        lv_draw_line(layer, &line);
    };
    marker(region.begin, 1, 0xffb38a);
    marker(region.end, 1, 0xffb38a);
#ifdef CONFIG_SMKP4_GRANULAR_G3
    if (grainActive()) {
        if (region.size()) marker(region.begin + double(state.grain_position) * (region.size() - 1), 14, 0xf7f3e9);
        marker(state.position, 3, 0xff8546);
        if (grain_visual.generation != state.generation) return;
        for (unsigned i = 0; i < grain_visual.count; ++i) {
            const auto& grain = grain_visual.markers[i];
            const int start = x(double(grain.start) * state.sample.frames / 65535);
            const int cursor = x(double(grain.cursor) * state.sample.frames / 65535);
            const int y = area.y1 + 12 + (height - 25) * grain.emitter / (kGrainEmitters - 1);
            const int tail = std::clamp(cursor + (grain.reverse ? 5 : -5), int(area.x1), int(area.x2));
            line.color = lv_color_hex(grain.life >= 204 ? 0xac9684 : 0xffb38a);
            line.p1 = {start, y};
            line.p2 = {cursor, y};
            if (start != cursor) lv_draw_line(layer, &line);
            line.p1 = {tail, y - 3};
            line.p2 = {cursor, y};
            lv_draw_line(layer, &line);
            line.p1 = {tail, y + 3};
            lv_draw_line(layer, &line);
        }
        return;
    }
#endif
    marker(loop.begin, 8, 0xc45025);
    marker(loop.end, 8, 0xc45025);
    if (state.playing) marker(state.position, 2, 0xffffff);
}

lv_obj_t* dropdown(const char* options, int x, int width, lv_event_cb_t action) {
    auto* object = lv_dropdown_create(panel);
    lv_obj_set_pos(object, x, 242);
    lv_obj_set_width(object, width);
    lv_dropdown_set_options_static(object, options);
    lv_obj_add_event_cb(object, action, LV_EVENT_VALUE_CHANGED, nullptr);
    return object;
}

void updateControlPage() {
    for (unsigned i = 0; i < 8; ++i) {
        auto& slider = sliders[i];
        slider.id = uint8_t(page * 8 + i);
        char display[40];
        const auto& p = confirmed.parameters;
        const auto value = knobValue(p, slider.id);
#ifdef CONFIG_SMKP4_GRANULAR_G3
        if (showing_grain) {
            slider.id = uint8_t(grain_page * kGrainKnobs + i);
            const unsigned id = slider.id;
            const auto target = confirmed.grain_controls[id];
            const unsigned choices = grainChoices(id);
            if (choices) std::snprintf(display, sizeof display, "%s  %s", kGrainControlNames[id],
                                       grainChoiceName(id, grainChoice(choices, target)));
            else std::snprintf(display, sizeof display, "%s  %u", kGrainControlNames[id], target);
            if (std::strcmp(lv_label_get_text(slider.label), display)) lv_label_set_text(slider.label, display);
            continue;
        }
#endif
        if (slider.id == 13 && p.vintage)
            std::snprintf(display, sizeof display, "Bit Depth  %u", vintageBits(value));
        else if (slider.id == 14 && p.vintage)
            std::snprintf(display, sizeof display, "Rate  %u Hz", vintageRate(value));
        else
            std::snprintf(display, sizeof display, "%s", kKnobNames[slider.id]);
        if (std::strcmp(lv_label_get_text(slider.label), display)) lv_label_set_text(slider.label, display);
    }
}
#endif

#if defined(CONFIG_SMKP4_GRANULAR_G3) && defined(CONFIG_SMKP4_CAPTURE_GUITION_JC4880P443C_I_W)
void updateRecording() {
    if (!recording_panel) return;
    capture::RecordingControls state;
    if (!capture::readRecordingControls(state)) return;
    char message[160];
    std::snprintf(message, sizeof message, "ES8311 %s   |   %s\nDuracao: %u s   |   Codec %d / RX %d\nCaptura %d   |   SD %d",
                  state.ready ? "pronto" : "indisponivel", state.active ? "gravando" :
                  state.saving ? "exportando" : state.take ? "tomada pronta" : "sem tomada",
                  state.seconds, state.codec, state.rx, state.error, state.card_error);
    if (std::strcmp(lv_label_get_text(recording_status), message)) lv_label_set_text(recording_status, message);
    disable(recording_length, !state.ready || state.active || state.take || state.saving);
    disable(recording_start, !state.ready || state.active || state.take || state.saving);
    disable(recording_stop, !state.active);
    disable(recording_use, !state.take || state.active || state.saving);
    disable(recording_save, !state.take || state.active || state.saving);
    disable(recording_discard, !state.take || state.active || state.saving || state.pinned);
    if (!state.take || state.saving || state.pinned) confirm_discard = false;
    buttonText(recording_discard, confirm_discard ? "Confirmar descarte" : "Descartar");
    const unsigned index = state.seconds == 30 ? 4 : state.seconds == 10 ? 3 : state.seconds == 5 ? 2 : state.seconds == 2 ? 1 : 0;
    lv_dropdown_set_selected(recording_length, index);
}

void openRecording() {
    if (recording_panel) return;
    capture::RecordingControls state;
    if (!capture::readRecordingControls(state)) return;
    confirm_discard = false;
    recording_panel = lv_obj_create(panel);
    lv_obj_set_pos(recording_panel, 0, 44);
    lv_obj_set_size(recording_panel, 702, 325);
    lv_obj_remove_flag(recording_panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(recording_panel, lv_color_hex(0x2d2c29), 0);
    lv_obj_set_style_text_color(recording_panel, lv_color_hex(0xf7f3e9), 0);
    recording_status = lv_label_create(recording_panel);
    lv_obj_set_pos(recording_status, 5, 13);
    button(recording_panel, "Voltar", 555, 0, 105, [](lv_event_t*) {
        lv_obj_delete_async(recording_panel);
        recording_panel = nullptr;
    });
    recording_length = lv_dropdown_create(recording_panel);
    lv_obj_set_pos(recording_length, 5, 92);
    lv_obj_set_width(recording_length, 126);
    lv_dropdown_set_options_static(recording_length, state.max_seconds >= 30 ? "1 s\n2 s\n5 s\n10 s\n30 s" : "1 s\n2 s\n5 s");
    lv_obj_add_event_cb(recording_length, [](lv_event_t*) {
        constexpr unsigned seconds[]{1, 2, 5, 10, 30};
        const unsigned index = lv_dropdown_get_selected(recording_length);
        if (index < sizeof seconds / sizeof *seconds) capture::requestRecording({capture::Action::Length, seconds[index]});
    }, LV_EVENT_VALUE_CHANGED, nullptr);
    recording_start = button(recording_panel, "REC", 142, 92, 112, [](lv_event_t*) {
        capture::requestRecording({capture::Action::Start});
    });
    recording_stop = button(recording_panel, "STOP REC", 264, 92, 128, [](lv_event_t*) {
        capture::requestRecording({capture::Action::Stop});
    });
    recording_use = button(recording_panel, "Usar tomada", 5, 153, 145, [](lv_event_t*) {
        capture::requestLibrary(LibraryAction::Recording);
    });
    recording_save = button(recording_panel, "Exportar WAV", 163, 153, 145, [](lv_event_t*) {
        capture::requestRecording({capture::Action::Save});
    });
    recording_discard = button(recording_panel, "Descartar", 321, 153, 175, [](lv_event_t*) {
        if (confirm_discard) {
            if (capture::requestRecording({capture::Action::Discard})) confirm_discard = false;
        } else confirm_discard = true;
        updateRecording();
    });
    updateRecording();
}
#endif

void openPanel() {
    if (panel) return;
    catalog = {};
    last_summary[0] = 0;
    last_sd[0] = 0;
    panel = lv_obj_create(lv_layer_top());
    lv_obj_add_flag(launcher, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_pos(panel, 30, 42);
    lv_obj_set_size(panel, 740, 393);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(panel, lv_color_hex(0x2d2c29), 0);
    lv_obj_set_style_text_color(panel, lv_color_hex(0xf7f3e9), 0);
    text = lv_label_create(panel);
    lv_obj_set_pos(text, 2, 2);
    lv_obj_set_width(text, 552);
#ifdef CONFIG_SMKP4_GRANULAR_G3
    lv_obj_set_height(text, 39);
    lv_label_set_long_mode(text, LV_LABEL_LONG_DOT);
#endif
    sd = lv_label_create(panel);
    lv_obj_set_pos(sd, 2, 91);
    button(panel, "Fechar", 611, 0, 88, [](lv_event_t*) {
        lv_obj_delete_async(panel);
        panel = nullptr;
#ifdef CONFIG_SMKP4_GRANULAR_G3
        grain_diagnostics = nullptr;
#endif
        lv_obj_remove_flag(launcher, LV_OBJ_FLAG_HIDDEN);
#if defined(CONFIG_SMKP4_GRANULAR_G3) && defined(CONFIG_SMKP4_CAPTURE_GUITION_JC4880P443C_I_W)
        recording_panel = nullptr;
#endif
    });

    static Action amy = Action::Amy, pcm_action = Action::Pcm, play_action = Action::Play,
                  stop_action = Action::Stop, reverse_action = Action::Reverse;
#ifdef CONFIG_SMKP4_GRANULAR_G3
    grain_page = 0;
    grain_visual_dirty = true;
    showing_grain = grainActive();
    static Action grain_action = Action::Granular;
    button(panel, "AMY", 2, 46, 78, engineAction, &amy);
    pcm = button(panel, "PCM", 89, 46, 78, engineAction, &pcm_action);
    grain_select = button(panel, "GRAIN", 176, 46, 78, engineAction, &grain_action);
    play = button(panel, "Play", 263, 46, 78, engineAction, &play_action);
    button(panel, "Stop", 350, 46, 78, engineAction, &stop_action);
    reverse = button(panel, "Reverse", 437, 46, 118, engineAction, &reverse_action);
    freeze = button(panel, "FREEZE", 437, 46, 78, [](lv_event_t*) {
        request(Action::GrainFreeze, !confirmed.frozen);
    });
    hold = button(panel, "HOLD", 524, 46, 78, [](lv_event_t*) {
        request(Action::GrainHold, !confirmed.grain_holding);
    });
    panic_button = button(panel, "PANIC", 611, 46, 88, [](lv_event_t*) { if (request_panic) request_panic(); });
    visible(freeze, showing_grain);
    visible(hold, showing_grain);
    visible(reverse, !showing_grain);
    disable(panic_button, !request_panic);
    disable(grain_select, !confirmed.sample.frames);
#else
    button(panel, "AMY", 2, 46, 106, engineAction, &amy);
    pcm = button(panel, "PCM", 118, 46, 106, engineAction, &pcm_action);
    play = button(panel, "Play", 234, 46, 106, engineAction, &play_action);
    button(panel, "Stop", 350, 46, 106, engineAction, &stop_action);
    reverse = button(panel, "Reverse", 466, 46, 106, engineAction, &reverse_action);
#endif

    files = lv_dropdown_create(panel);
    lv_obj_set_pos(files, 2, 116);
    lv_obj_set_width(files, 315);
    lv_dropdown_set_options(files, "");
    static LibraryAction list = LibraryAction::List, open = LibraryAction::Load,
                         recording = LibraryAction::Recording, fixture = LibraryAction::Fixture;
    disable(button(panel, "Listar SD", 322, 116, 86, libraryAction, &list), !storage);
    load = button(panel, "Carregar", 414, 116, 87, libraryAction, &open);
    disable(button(panel, "Gravacao", 507, 116, 98, libraryAction, &recording), !storage);
#if defined(CONFIG_SMKP4_GRANULAR_G3) && defined(CONFIG_SMKP4_CAPTURE_GUITION_JC4880P443C_I_W)
    recording_button = button(panel, "Recording", 498, 0, 105, [](lv_event_t*) { openRecording(); });
    disable(recording_button, !storage);
    lv_obj_set_width(text, 485);
#endif
    disable(button(panel, "Fixture", 611, 116, 88, libraryAction, &fixture), !storage);

#ifdef CONFIG_SMKP4_SAMPLE_G2
    page = 0;
    wave_area = lv_obj_create(panel);
    lv_obj_set_pos(wave_area, 2, 154);
    lv_obj_set_size(wave_area, 697, 83);
    lv_obj_set_style_bg_color(wave_area, lv_color_hex(0x1e1d1b), 0);
    lv_obj_set_style_radius(wave_area, 0, 0);
    lv_obj_remove_flag(wave_area, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(wave_area, drawWaveform, LV_EVENT_DRAW_MAIN, nullptr);
    controls = dropdown("Sample\nShape / Vintage", 2, 159, [](lv_event_t*) {
        page = lv_dropdown_get_selected(controls);
        updateControlPage();
        last_update = lv_tick_get() - 120;
        serviceSamplePanel();
    });
    mode = dropdown("Gate\nOne-shot\nForward Loop\nPing-pong", 169, 148, [](lv_event_t*) {
        request(Action::Playback, uint8_t(lv_dropdown_get_selected(mode)));
    });
    profile = dropdown("CLASSIC\nSK", 325, 109, [](lv_event_t*) {
        request(Action::Vintage, uint8_t(lv_dropdown_get_selected(profile)));
    });
    quality = dropdown("Linear\nCubic", 442, 105, [](lv_event_t*) {
        request(Action::Cubic, uint8_t(lv_dropdown_get_selected(quality)));
    });
    performance = lv_label_create(panel);
    lv_obj_set_pos(performance, 555, 248);
#ifdef CONFIG_SMKP4_GRANULAR_G3
    grain_pages = dropdown("View GRAIN\nView SAMPLE\nView SHAPE", 2, 145, [](lv_event_t*) {
        grain_page = lv_dropdown_get_selected(grain_pages);
        updateControlPage();
        last_update = lv_tick_get() - 120;
        serviceSamplePanel();
    });
    midi_pages = dropdown("MIDI GRAIN\nMIDI SAMPLE\nMIDI SHAPE", 155, 150, [](lv_event_t*) {
        selectGrainMidiPage(lv_dropdown_get_selected(midi_pages));
    });
    pad_profile = dropdown("MUSIC\nGRAIN CONTROL", 313, 158, [](lv_event_t*) {
        grain_pad_controls = lv_dropdown_get_selected(pad_profile) != 0;
    });
    grain_reverse = button(panel, "REVERSE", 479, 240, 110, [](lv_event_t*) {
        if (request(Action::GrainReverse)) ++grain_touch_revision[13];
    });
    lv_obj_set_height(grain_reverse, 36);
    for (auto* object : {grain_pages, midi_pages, grain_reverse, pad_profile}) visible(object, showing_grain);
    for (auto* object : {controls, mode, profile, quality}) visible(object, !showing_grain);
    if (showing_grain) lv_obj_set_pos(performance, 595, 248);
    lv_obj_add_flag(performance, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(performance, 8);
    lv_obj_add_event_cb(performance, [](lv_event_t*) {
        if (!grainActive() || grain_diagnostics) return;
        grain_diagnostics = lv_obj_create(panel);
        lv_obj_set_pos(grain_diagnostics, 0, 44);
        lv_obj_set_size(grain_diagnostics, 702, 325);
        lv_obj_remove_flag(grain_diagnostics, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_bg_color(grain_diagnostics, lv_color_hex(0x2d2c29), 0);
        lv_obj_set_style_text_color(grain_diagnostics, lv_color_hex(0xf7f3e9), 0);
        grain_diagnostics_text = lv_label_create(grain_diagnostics);
        lv_obj_set_pos(grain_diagnostics_text, 5, 12);
        button(grain_diagnostics, "Voltar", 555, 0, 105, [](lv_event_t*) {
            lv_obj_delete_async(grain_diagnostics);
            grain_diagnostics = nullptr;
        });
        last_update = lv_tick_get() - 120;
        serviceSamplePanel();
    }, LV_EVENT_CLICKED, nullptr);
#endif
#endif
    for (unsigned i = 0; i < sizeof sliders / sizeof *sliders; ++i) {
        auto& slider = sliders[i];
#ifdef CONFIG_SMKP4_SAMPLE_G2
        slider.id = uint8_t(i);
        const int x = 6 + int(i % 4) * 175, y = 286 + int(i / 4) * 42;
#else
        const int x = 5 + int(i % 3) * 230, y = 174 + int(i / 3) * 84;
#endif
        slider.label = lv_label_create(panel);
        lv_label_set_text(slider.label, kKnobNames[slider.id]);
        lv_obj_set_pos(slider.label, x, y);
#ifdef CONFIG_SMKP4_GRANULAR_G3
        lv_obj_set_width(slider.label, 170);
        lv_obj_set_height(slider.label, 18);
        lv_label_set_long_mode(slider.label, LV_LABEL_LONG_DOT);
#endif
        slider.object = lv_slider_create(panel);
#ifdef CONFIG_SMKP4_SAMPLE_G2
        lv_obj_set_pos(slider.object, x + 5, y + 23);
        lv_obj_set_size(slider.object, 145, 12);
#else
        lv_obj_set_pos(slider.object, x + 4, y + 38);
        lv_obj_set_size(slider.object, 196, 16);
#endif
        lv_slider_set_range(slider.object, 0, 127);
        lv_obj_set_style_bg_color(slider.object, lv_color_hex(0xc45025), LV_PART_INDICATOR);
#ifdef CONFIG_SMKP4_GRANULAR_G3
        lv_obj_set_style_bg_color(slider.object, lv_color_hex(0x524a44), LV_PART_MAIN);
        lv_obj_set_ext_click_area(slider.object, 8);
#endif
        lv_obj_set_style_bg_color(slider.object, lv_color_hex(0xf7f3e9), LV_PART_KNOB);
        lv_obj_add_event_cb(slider.object, sliderAction, LV_EVENT_VALUE_CHANGED, &slider);
    }
}

} // namespace

void beginSamplePanel(bool storage_ready, void (*panic)()) {
    storage = storage_ready;
#ifdef CONFIG_SMKP4_GRANULAR_G3
    request_panic = panic;
#else
    (void)panic;
#endif
    launcher = button(lv_layer_top(), "SAMPLE", 691, 51, 100, [](lv_event_t*) {
        openPanel();
        last_update = lv_tick_get() - 120;
        serviceSamplePanel();
    });
}

void serviceSamplePanel() {
#ifdef CONFIG_SMKP4_GRANULAR_G3
    GrainVisual visual;
    while (grain_visuals.pop(visual)) {
        grain_visual_dirty |= visual.count || grain_visual.count || visual.generation != grain_visual.generation;
        grain_visual = visual;
    }
#endif
    if (!panel || lv_obj_has_flag(panel, LV_OBJ_FLAG_HIDDEN) || lv_tick_elaps(last_update) < 120) return;
    last_update = lv_tick_get();
#if defined(CONFIG_SMKP4_GRANULAR_G3) && defined(CONFIG_SMKP4_CAPTURE_GUITION_JC4880P443C_I_W)
    updateRecording();
#endif
    static capture::Catalog next;
    if (capture::readCatalog(next)) {
        if (next.revision != catalog.revision) {
            static char options[capture::Catalog::kCapacity * 76];
            size_t used = 0;
            options[0] = 0;
            for (unsigned i = 0; i < next.count; ++i) {
                const auto& file = next.files[i];
                used += size_t(std::snprintf(options + used, sizeof options - used, "%s%s%s",
                                             i ? "\n" : "", file.recording ? "REC / " : "", file.name));
            }
            lv_dropdown_set_options(files, options);
        }
        catalog = next;
    }
    char summary[sizeof last_summary], card[sizeof last_sd];
    const auto& s = confirmed;
    const auto& view = s.sample;
    const char* origin = view.origin == Origin::Recording ? "gravacao" :
                         view.origin == Origin::File ? "SD" : "fixture";
#ifdef CONFIG_SMKP4_GRANULAR_G3
    if (grainActive()) {
        std::snprintf(summary, sizeof summary, "GRAIN%s | %s\n%s  %lu Hz  %.2f s  %s  Root %u%s",
                      s.transitioning ? " ..." : "", view.frames ? view.name : "Sem sample",
                      view.frames ? origin : "", (unsigned long)view.rate,
                      view.rate ? double(view.frames) / view.rate : 0,
                      view.channels == 2 ? "Stereo" : "Mono", s.grain_root, s.grain_sustain ? "  Pedal" : "");
    } else
#endif
    std::snprintf(summary, sizeof summary, "%s%s | %s%s\n%s  %lu Hz  %.2f s  Root %u",
                  s.engine == Engine::Pcm ? "PCM SAMPLE" : "AMY", s.transitioning ? " ... " : "",
                  view.frames ? view.name : "Sem sample", s.parameters.reverse ? " (reverse)" : "",
                  view.frames ? origin : "", (unsigned long)view.rate,
                  view.rate ? double(view.frames) / view.rate : 0, s.parameters.root);
    if (std::strcmp(summary, last_summary)) {
        std::strcpy(last_summary, summary);
        lv_label_set_text(text, summary);
    }
    std::snprintf(card, sizeof card, "SD %s | arquivos %u | erro %d%s",
                  catalog.busy ? "ocupado" : !catalog.checked ? "a verificar" :
                  catalog.available ? "disponivel" : "indisponivel", catalog.count,
                  catalog.error, catalog.limited ? " | limite atingido" : "");
    if (std::strcmp(card, last_sd)) {
        std::strcpy(last_sd, card);
        lv_label_set_text(sd, card);
    }
    disable(load, !storage || !catalog.count || catalog.busy);
    disable(pcm, !view.frames || s.transitioning);
    disable(play, !view.frames || s.transitioning);
    disable(reverse, !view.frames);
    updating = true;
#ifdef CONFIG_SMKP4_SAMPLE_G2
    static Waveform next_wave;
    if (waveform.generation != view.generation && capture::readWaveform(next_wave) &&
        next_wave.generation == view.generation)
        waveform = next_wave;
    const auto& p = s.parameters;
#ifdef CONFIG_SMKP4_GRANULAR_G3
    if (showing_grain != grainActive()) {
        showing_grain = grainActive();
        for (auto* object : {freeze, hold, grain_pages, midi_pages, grain_reverse, pad_profile}) visible(object, showing_grain);
        for (auto* object : {reverse, controls, mode, profile, quality}) visible(object, !showing_grain);
        lv_obj_set_pos(performance, showing_grain ? 595 : 555, 248);
        lv_obj_invalidate(wave_area);
    }
    disable(grain_select, !view.frames || s.transitioning);
    buttonText(play, s.grain_audition && showing_grain ? "Playing" : "Play");
    if (showing_grain) {
        buttonText(freeze, s.frozen ? "FROZEN" : "FREEZE");
        buttonText(hold, s.grain_holding ? "HELD" : "HOLD");
        buttonText(grain_reverse, s.grain_controls[13] == 127 ? "REVERSED" : "REVERSE");
        lv_dropdown_set_selected(midi_pages, grain_midi_page);
        lv_dropdown_set_selected(pad_profile, grain_pad_controls);
        for (auto* object : {freeze, hold, grain_reverse}) disable(object, s.transitioning || !view.frames);
        char info[40];
        std::snprintf(info, sizeof info, "GRAINS %u/%u%s", s.grains, s.grain_pool, s.grain_guard < .99f ? " !" : "");
        if (std::strcmp(lv_label_get_text(performance), info)) lv_label_set_text(performance, info);
        if (shown_grain_generation != s.generation || s.grain_frames < last_grain_frames) {
            shown_grain_generation = s.generation;
            last_grain_fired = s.grain_fired;
            last_grain_frames = s.grain_frames;
            effective_grain_rate = 0;
        }
        if (s.grain_frames > last_grain_frames) {
            effective_grain_rate = float(s.grain_fired - last_grain_fired) * Player::kRate /
                float(s.grain_frames - last_grain_frames);
            last_grain_fired = s.grain_fired;
            last_grain_frames = s.grain_frames;
        }
        if (grain_diagnostics) {
            char report[360];
            std::snprintf(report, sizeof report,
                "DIAGNOSTICS / GRAIN\n\nGrains %u/%u   |   Emitters %u/%u\n"
                "Requested %.2f Hz   |   Effective %.2f grains/s\n"
                "Capacity drops %llu   |   Fairness drops %llu\nClips %llu   |   Peak guard %.2f\n"
                "DSP mean %.1f us / max %lu us\nDropped visual snapshots %lu",
                s.grains, s.grain_pool, s.active_voices, s.capacity, s.grain_density_hz, effective_grain_rate,
                (unsigned long long)s.grain_capacity_drops, (unsigned long long)s.grain_fairness_drops,
                (unsigned long long)s.grain_clipped, s.grain_guard, s.grain_render_mean_us,
                (unsigned long)s.grain_render_max_us, (unsigned long)s.grain_visual_drops);
            if (std::strcmp(lv_label_get_text(grain_diagnostics_text), report)) lv_label_set_text(grain_diagnostics_text, report);
        }
        const bool has_wave = waveform.generation == view.generation;
        static uint32_t shown_wave = 0, region_begin = 0, region_end = 0;
        static float position_requested = -1, position_effective = -1, spray = -1;
        const uint32_t current_wave = has_wave ? view.generation : 0;
        if (grain_visual_dirty || shown_wave != current_wave || region_begin != s.grain_region_start ||
            region_end != s.grain_region_end || position_requested != s.grain_position ||
            position_effective != s.position || spray != s.grain_spray) {
            lv_obj_invalidate(wave_area);
            grain_visual_dirty = false;
            shown_wave = current_wave;
            region_begin = s.grain_region_start;
            region_end = s.grain_region_end;
            position_requested = s.grain_position;
            position_effective = float(s.position);
            spray = s.grain_spray;
        }
    } else {
#endif
    static uint32_t previous_generation = 0, previous_markers = 0;
    static bool previous_playing = false;
    const uint32_t markers = unsigned(p.start) | unsigned(p.end) << 7 |
        unsigned(p.loop_start) << 14 | unsigned(p.loop_end) << 21 |
        unsigned(p.loop) << 28 | unsigned(p.one_shot) << 30;
    const uint32_t shown_generation = waveform.generation == view.generation ? view.generation : 0;
    if (previous_generation != shown_generation || markers != previous_markers ||
        s.playing || previous_playing) {
        lv_obj_invalidate(wave_area);
        previous_generation = shown_generation;
        previous_markers = markers;
        previous_playing = s.playing;
    }
    lv_dropdown_set_selected(mode, p.one_shot ? 1 : p.loop == LoopMode::Off ? 0 : unsigned(p.loop) + 1);
    lv_dropdown_set_selected(profile, p.vintage);
    lv_dropdown_set_selected(quality, p.cubic);
    char info[44];
    std::snprintf(info, sizeof info, "Banco %c   %u/%u%s", physical_knob_bank,
                  s.active_voices, s.capacity, s.playing ? "  Play" : "");
    if (std::strcmp(lv_label_get_text(performance), info)) lv_label_set_text(performance, info);
    disable(mode, !view.frames);
    disable(profile, !view.frames);
    disable(quality, !view.frames);
#ifdef CONFIG_SMKP4_GRANULAR_G3
    }
#endif
    updateControlPage();
#endif
    for (const auto& slider : sliders) {
#ifdef CONFIG_SMKP4_GRANULAR_G3
        if (showing_grain) {
            disable(slider.object, !view.frames || s.transitioning);
            const auto value = s.grain_controls[slider.id];
            if (!lv_obj_has_state(slider.object, LV_STATE_PRESSED) && lv_slider_get_value(slider.object) != value)
                lv_slider_set_value(slider.object, value, LV_ANIM_OFF);
            continue;
        }
#endif
        disable(slider.object, !view.frames || !knobAvailable(s.parameters, slider.id));
        if (!lv_obj_has_state(slider.object, LV_STATE_PRESSED)) {
            const auto value = knobValue(s.parameters, slider.id);
            if (lv_slider_get_value(slider.object) != value)
                lv_slider_set_value(slider.object, value, LV_ANIM_OFF);
        }
    }
    updating = false;
}

} // namespace smk::p4::sample
