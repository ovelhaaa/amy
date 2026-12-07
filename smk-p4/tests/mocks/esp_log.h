#pragma once
#include <cstdio>
inline const char* esp_err_to_name(int) { return "test"; }
#define ESP_LOGI(tag, ...) do { (void)(tag); if (false) std::printf(__VA_ARGS__); } while (false)
#define ESP_LOGE(...) ((void)0)
