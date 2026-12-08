#pragma once

#include "esp_err.h"

namespace smk::p4::capture {

class SampleStore;

struct SdResult {
    esp_err_t mount = ESP_OK;
    esp_err_t cleanup = ESP_OK;
    int file_error = 0;
    unsigned number = 0;
};

// A null store probes the FAT volume. Each request owns the mount and LDO.
using SdVisit = int (*)(const char* mount, void* context);
SdResult accessRecordingCard(const SampleStore* store, SdVisit visit = nullptr, void* context = nullptr);

} // namespace smk::p4::capture
