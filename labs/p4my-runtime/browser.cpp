#include "build_info.h"

#include <cstdint>

extern "C" {
void* p4my_workspace() {
    alignas(float) static uint8_t data[4096];
    return data;
}
const char* p4my_browser_options() { return P4MY_BROWSER_OPTIONS; }
}
