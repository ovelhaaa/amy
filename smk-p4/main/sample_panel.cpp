#include "sample_panel.h"
#include "sample_library.h"
#include "sample_midi.h"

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
Slider sliders[]{{nullptr,0},{nullptr,1},{nullptr,4},{nullptr,5},{nullptr,6},{nullptr,7}};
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

    for (unsigned i = 0; i < sizeof sliders / sizeof *sliders; ++i) {
        auto& slider = sliders[i];
        const int x = 5 + int(i % 3) * 230, y = 174 + int(i / 3) * 84;
        slider.label = lv_label_create(panel);
        lv_label_set_text(slider.label, kKnobNames[slider.id]);
        lv_obj_set_pos(slider.label, x, y);
        slider.object = lv_slider_create(panel);
        lv_obj_set_pos(slider.object, x + 4, y + 38);
        lv_obj_set_size(slider.object, 196, 16);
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
    for (const auto& slider : sliders) {
        disable(slider.object, !view.frames);
        if (!lv_obj_has_state(slider.object, LV_STATE_PRESSED)) {
            const auto value = knobValue(s.parameters, slider.id);
            if (lv_slider_get_value(slider.object) != value)
                lv_slider_set_value(slider.object, value, LV_ANIM_OFF);
        }
    }
    updating = false;
}

} // namespace smk::p4::sample
