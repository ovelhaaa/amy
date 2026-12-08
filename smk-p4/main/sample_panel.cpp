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
#else
Slider sliders[]{{nullptr,0},{nullptr,1},{nullptr,4},{nullptr,5},{nullptr,6},{nullptr,7}};
#endif
capture::Catalog catalog;
lv_obj_t *panel, *text, *sd, *files, *load, *pcm, *play, *reverse;
uint32_t last_update = 0;
char last_summary[190]{}, last_sd[100]{};
bool storage = false, updating = false;

lv_obj_t* button(lv_obj_t* parent, const char* name, int x, int y, int width,
                 lv_event_cb_t action, void* context = nullptr) {
    auto* object = lv_button_create(parent);
    lv_obj_set_pos(object, x, y);
    lv_obj_set_size(object, width, 42);
    lv_obj_set_style_bg_color(object, lv_color_hex(0xba4c20), LV_PART_MAIN);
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
    request(action, action == Action::Reverse ? !confirmed.parameters.reverse : 0);
}

void libraryAction(lv_event_t* event) {
    const auto action = *static_cast<const LibraryAction*>(lv_event_get_user_data(event));
    capture::requestLibrary(action, lv_dropdown_get_selected(files), catalog.revision);
}

void sliderAction(lv_event_t* event) {
    if (updating) return;
    auto& slider = *static_cast<Slider*>(lv_event_get_user_data(event));
    request(Action::Knob, uint8_t(lv_slider_get_value(slider.object)), slider.id);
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
    const auto region = playbackRegion(state.sample, state.parameters);
    const auto loop = subregion(region, state.parameters.loop_start, state.parameters.loop_end);
    if (!state.parameters.one_shot && state.parameters.loop != LoopMode::Off) {
        lv_draw_rect_dsc_t fill;
        lv_draw_rect_dsc_init(&fill);
        fill.bg_color = lv_color_hex(0x683822);
        const lv_area_t selected{x(loop.begin), area.y1 + 1, x(loop.end), area.y2 - 1};
        lv_draw_rect(layer, &fill, &selected);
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
    marker(loop.begin, 8, 0xc45025);
    marker(loop.end, 8, 0xc45025);
    if (state.playing) marker(state.position, 2, 0xffffff);
}

lv_obj_t* dropdown(const char* options, int x, int width, lv_event_cb_t action) {
    auto* object = lv_dropdown_create(panel);
    lv_obj_set_pos(object, x, 244);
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

void openPanel() {
    if (panel) return;
    catalog = {};
    last_summary[0] = 0;
    last_sd[0] = 0;
    panel = lv_obj_create(lv_layer_top());
    lv_obj_set_pos(panel, 30, 42);
    lv_obj_set_size(panel, 740, 393);
    lv_obj_remove_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(panel, lv_color_hex(0x2d2c29), 0);
    lv_obj_set_style_text_color(panel, lv_color_hex(0xf7f3e9), 0);
    text = lv_label_create(panel);
    lv_obj_set_pos(text, 2, 2);
    lv_obj_set_width(text, 552);
    sd = lv_label_create(panel);
    lv_obj_set_pos(sd, 2, 91);
    button(panel, "Fechar", 611, 0, 88, [](lv_event_t*) {
        lv_obj_delete_async(panel);
        panel = nullptr;
    });

    static Action amy = Action::Amy, pcm_action = Action::Pcm, play_action = Action::Play,
                  stop_action = Action::Stop, reverse_action = Action::Reverse;
    button(panel, "AMY", 2, 46, 106, engineAction, &amy);
    pcm = button(panel, "PCM", 118, 46, 106, engineAction, &pcm_action);
    play = button(panel, "Play", 234, 46, 106, engineAction, &play_action);
    button(panel, "Stop", 350, 46, 106, engineAction, &stop_action);
    reverse = button(panel, "Reverse", 466, 46, 106, engineAction, &reverse_action);

    files = lv_dropdown_create(panel);
    lv_obj_set_pos(files, 2, 116);
    lv_obj_set_width(files, 315);
    lv_dropdown_set_options(files, "");
    static LibraryAction list = LibraryAction::List, open = LibraryAction::Load,
                         recording = LibraryAction::Recording, fixture = LibraryAction::Fixture;
    disable(button(panel, "Listar SD", 322, 116, 86, libraryAction, &list), !storage);
    load = button(panel, "Carregar", 414, 116, 87, libraryAction, &open);
    disable(button(panel, "Gravacao", 507, 116, 98, libraryAction, &recording), !storage);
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
        lv_obj_set_style_bg_color(slider.object, lv_color_hex(0xf7f3e9), LV_PART_KNOB);
        lv_obj_add_event_cb(slider.object, sliderAction, LV_EVENT_VALUE_CHANGED, &slider);
    }
}

} // namespace

void beginSamplePanel(bool storage_ready) {
    storage = storage_ready;
    button(lv_layer_top(), "SAMPLE", 691, 51, 100, [](lv_event_t*) { openPanel(); });
}

void serviceSamplePanel() {
    if (!panel || lv_obj_has_flag(panel, LV_OBJ_FLAG_HIDDEN) || lv_tick_elaps(last_update) < 120) return;
    last_update = lv_tick_get();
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
    updateControlPage();
#endif
    for (const auto& slider : sliders) {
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
