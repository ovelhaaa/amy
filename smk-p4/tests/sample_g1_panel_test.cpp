#include "lvgl.h"
#include "sample_panel.h"
#include "sample_library.h"
#include <cassert>
#include <cstring>
#include <cstdio>

using namespace smk::p4;
namespace {
capture::Catalog catalog;
capture::LibraryAction last_request{};
unsigned requested_revision = 0;
unsigned requests = 0;

lv_obj_t* buttonLabel(lv_obj_t* object, const char* text) {
    if (lv_obj_check_type(object, &lv_label_class) &&
        !std::strcmp(lv_label_get_text(object), text)) return lv_obj_get_parent(object);
    for (uint32_t i = 0; i < lv_obj_get_child_count(object); ++i) {
        if (auto* button = buttonLabel(lv_obj_get_child(object, int32_t(i)), text)) return button;
    }
    return nullptr;
}
lv_obj_t* button(const char* text) {
    auto* found = buttonLabel(lv_layer_top(), text);
    assert(found);
    return found;
}
void press(const char* text) { lv_obj_send_event(button(text), LV_EVENT_CLICKED, nullptr); }
void update() {
    lv_tick_inc(150);
    sample::serviceSamplePanel();
    lv_timer_handler();
}
} // namespace

bool capture::readCatalog(capture::Catalog& result) { result = catalog; return true; }
bool capture::requestLibrary(capture::LibraryAction action, unsigned index, unsigned revision) {
    assert(index == 0);
    last_request = action;
    requested_revision = revision;
    ++requests;
    return true;
}

int main() {
    lv_init();
    assert(lv_display_create(800, 480));
    sample::beginSamplePanel(true);
    press("SAMPLE");
    update();
    assert(lv_obj_has_state(button("Play"), LV_STATE_DISABLED));
    assert(lv_obj_has_state(button("Carregar"), LV_STATE_DISABLED));
    press("Listar SD");
    assert(requests == 1 && last_request == capture::LibraryAction::List);
    catalog.count = 1;
    catalog.revision = 2;
    catalog.checked = catalog.available = true;
    std::strcpy(catalog.files[0].name, "bench.wav");
    sample::confirmed.sample.frames = 24000;
    sample::confirmed.sample.rate = 48000;
    std::strcpy(sample::confirmed.sample.name, "bench.wav");
    update();
    assert(!lv_obj_has_state(button("Play"), LV_STATE_DISABLED));
    assert(!lv_obj_has_state(button("Carregar"), LV_STATE_DISABLED));
    press("Carregar");
    assert(requests == 2 && last_request == capture::LibraryAction::Load && requested_revision == 2);
    press("Play");
    press("Stop");
    sample::Command command{};
    assert(sample::commands.pop(command) && command.action == sample::Action::Play);
    assert(sample::stop_requested.exchange(false));
    assert(!sample::commands.pop(command));
    press("Fechar");
    update();
    assert(!buttonLabel(lv_layer_top(), "Play"));
    press("SAMPLE");
    update();
    assert(!lv_obj_has_state(button("Play"), LV_STATE_DISABLED));
    std::puts("PASS LVGL SAMPLE panel: lifecycle, disabled controls, file revision, Play and Stop");
}
